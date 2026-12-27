#include <gtest/gtest.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "fake_audio_device_source.h"
#include "fake_chat_service.h"
#include "generated_screen_source.h"
#include "kannu/microphone_test.h"
#include "kannu/voice_room.h"
#include "kannu/webrtc_call_engine.h"

// Real WebRTC, every engine in this one process, as WebRTCCallEngineTests.swift does it. The
// engines run without an audio device and offer only loopback addresses, so the tests open no
// microphone and send nothing to a network. A screen they share is a generated one.
namespace kannu {
namespace {

using namespace std::chrono_literals;
using Script = test::GeneratedScreenSource::Script;

// A still screen is sent again ten times as often as in the app and counts as off three times
// as soon.
WebRTCCallEngine::Options testOptions(std::shared_ptr<ScreenSource> screen = nullptr) {
    WebRTCCallEngine::Options options;
    options.stunServers = {};
    options.audio = WebRTCCallEngine::Options::Audio::silent;
    options.loopbackOnly = true;
    options.gatheringTimeout = 5s;
    options.screen = std::move(screen);
    options.screenRefresh = 100ms;
    options.screenTimeout = 1s;
    return options;
}

bool until(const std::function<bool()>& condition, std::chrono::seconds limit = 20s) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(50ms);
    }
    return condition();
}

// Every state each link of an engine reported, in order.
class States {
public:
    explicit States(CallEngine& engine)
        : subscription_(engine.updates([this](const CallLinkUpdate& update) {
              std::lock_guard lock(mutex_);
              seen_[update.link].push_back(update.state);
          })) {}

    std::optional<CallLinkState> last(const std::string& link) {
        std::lock_guard lock(mutex_);
        auto& all = seen_[link];
        if (all.empty()) return std::nullopt;
        return all.back();
    }

    std::vector<CallLinkState> all(const std::string& link) {
        std::lock_guard lock(mutex_);
        return seen_[link];
    }

private:
    std::mutex mutex_;
    std::map<std::string, std::vector<CallLinkState>> seen_;
    std::unique_ptr<Subscription> subscription_;
};

// Every screen update of an engine, in order.
class Screens {
public:
    explicit Screens(CallEngine& engine)
        : subscription_(engine.screenUpdates([this](const CallScreenUpdate& update) {
              std::lock_guard lock(mutex_);
              all_.push_back(update);
          })) {}

    std::vector<CallScreenUpdate> all() {
        std::lock_guard lock(mutex_);
        return all_;
    }

    bool lastIs(const CallScreenUpdate& update) {
        std::lock_guard lock(mutex_);
        return !all_.empty() && all_.back() == update;
    }

private:
    std::mutex mutex_;
    std::vector<CallScreenUpdate> all_;
    std::unique_ptr<Subscription> subscription_;
};

CallScreenUpdate screen(const std::string& link, bool isOn) {
    return {CallScreenUpdate::Kind::screen, link, isOn};
}

const CallScreenUpdate shareEnded{CallScreenUpdate::Kind::shareEnded, "", false};

// The first picture that arrives on a link, or the newest one already there.
std::optional<ScreenFrame> firstPicture(CallEngine& engine, const std::string& link) {
    std::mutex mutex;
    std::optional<ScreenFrame> first;
    auto reading = engine.screenFrames(link, [&](const ScreenFrame& frame) {
        std::lock_guard lock(mutex);
        if (!first) first = frame;
    });
    until([&] {
        std::lock_guard lock(mutex);
        return first.has_value();
    });
    reading.reset();
    return first;
}

long long millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - start)
        .count();
}

std::uint64_t received(WebRTCCallEngine& engine, const std::string& link) {
    auto counters = engine.audioCounters(link);
    return counters ? counters->packetsReceived : 0;
}

std::vector<std::string> lines(const std::string& sdp, const std::string& prefix) {
    std::vector<std::string> found;
    std::istringstream stream(sdp);
    for (std::string line; std::getline(stream, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind(prefix, 0) == 0) found.push_back(line);
    }
    return found;
}

// The section of a description that starts at its m= line of that kind, to the next m= line.
std::string section(const std::string& sdp, const std::string& kind) {
    const auto start = sdp.find("m=" + kind);
    if (start == std::string::npos) return {};
    const auto end = sdp.find("\r\nm=", start);
    return sdp.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

std::vector<std::string> codecNames(const std::string& video) {
    std::vector<std::string> names;
    for (const auto& line : lines(video, "a=rtpmap:")) {
        const auto space = line.find(' ');
        names.push_back(line.substr(space + 1, line.find('/', space) - space - 1));
    }
    return names;
}

// Flips one hex digit of the certificate fingerprint in a description.
std::string withAnotherFingerprint(std::string sdp) {
    const std::string marker = "a=fingerprint:sha-256 ";
    const auto at = sdp.find(marker) + marker.size();
    sdp[at] = sdp[at] == '0' ? '1' : '0';
    return sdp;
}

// Which sound libraries this process has loaded, by its memory map.
std::set<std::string> soundLibraries() {
    std::set<std::string> found;
    std::ifstream maps("/proc/self/maps");
    for (std::string line; std::getline(maps, line);)
        for (const char* name : {"libpulse", "libasound", "libpipewire", "libjack"})
            if (line.find(name) != std::string::npos) found.insert(name);
    return found;
}

struct Linked {
    std::string offer;
    std::string answer;
};

// Links two started engines and waits until audio arrives at both ends.
Linked link(WebRTCCallEngine& offering, const std::string& offeringLink,
            WebRTCCallEngine& answering, const std::string& answeringLink) {
    Linked made;
    made.offer = offering.offer(offeringLink);
    made.answer = answering.answer(answeringLink, made.offer);
    offering.accept(made.answer, offeringLink);
    EXPECT_TRUE(until([&] { return received(offering, offeringLink) > 0; }));
    EXPECT_TRUE(until([&] { return received(answering, answeringLink) > 0; }));
    return made;
}

TEST(WebRTCCallEngine, twoEnginesConnectAndCarryAudio) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    States aliceStates(alice);
    States bobStates(bob);
    alice.start();
    bob.start();

    const std::string offer = alice.offer("to-bob");
    EXPECT_NE(offer.find("m=audio"), std::string::npos);
    EXPECT_NE(offer.find("a=fingerprint:sha-256 "), std::string::npos);
    const auto candidates = lines(offer, "a=candidate:");
    EXPECT_FALSE(candidates.empty());
    for (const auto& candidate : candidates)
        EXPECT_TRUE(candidate.find(" 127.0.0.1 ") != std::string::npos ||
                    candidate.find(" ::1 ") != std::string::npos)
            << candidate;

    const std::string answer = bob.answer("to-alice", offer);
    EXPECT_NE(answer.find("a=fingerprint:sha-256 "), std::string::npos);
    alice.accept(answer, "to-bob");
    std::printf("[webrtc test] offer %zu bytes with %zu candidates, answer %zu bytes\n",
                offer.size(), candidates.size(), answer.size());

    EXPECT_TRUE(until([&] { return aliceStates.last("to-bob") == CallLinkState::connected; }));
    EXPECT_TRUE(until([&] { return bobStates.last("to-alice") == CallLinkState::connected; }));

    // Encrypted audio packets arriving at both ends: the link carries media.
    EXPECT_TRUE(until([&] { return received(alice, "to-bob") > 20; }));
    EXPECT_TRUE(until([&] { return received(bob, "to-alice") > 20; }));
    const auto atAlice = alice.audioCounters("to-bob").value_or(WebRTCCallEngine::AudioCounters{});
    const auto atBob = bob.audioCounters("to-alice").value_or(WebRTCCallEngine::AudioCounters{});
    std::printf("[webrtc test] audio packets: alice sent %llu received %llu, bob sent %llu "
                "received %llu\n",
                (unsigned long long)atAlice.packetsSent, (unsigned long long)atAlice.packetsReceived,
                (unsigned long long)atBob.packetsSent, (unsigned long long)atBob.packetsReceived);
    EXPECT_EQ(soundLibraries(), std::set<std::string>());
    EXPECT_EQ(alice.route("to-bob"), LinkRoute::direct);
    EXPECT_EQ(bob.route("to-alice"), LinkRoute::direct);
    EXPECT_EQ(alice.route("to-carol"), std::nullopt);

    EXPECT_EQ(alice.openLinks(), std::vector<std::string>{"to-bob"});
    alice.stop();
    bob.stop();
    EXPECT_TRUE(alice.openLinks().empty());
}

// A call through a TURN server is tested in src/call-lab, which has one.
TEST(WebRTCCallEngine, aLinkThroughTurnAloneTellsNoAddressOfTheDevice) {
    auto options = testOptions();
    options.turnOnly = true;
    options.gatheringTimeout = 1s;
    WebRTCCallEngine alice(options);
    alice.start();
    EXPECT_TRUE(lines(alice.offer("to-bob"), "a=candidate:").empty());
    EXPECT_EQ(alice.route("to-bob"), std::nullopt);
    alice.stop();
}

// What the design rests on: a device only links to the holder of the certificate whose
// fingerprint came in the description it was given. Alice gets a forged answer, then Bob a
// forged offer.
class ForgedFingerprint : public testing::TestWithParam<bool> {};

TEST_P(ForgedFingerprint, aLinkNeverConnectsToACertificateItsDescriptionDoesNotName) {
    const bool forgedAnswer = GetParam();
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    States aliceStates(alice);
    States bobStates(bob);
    alice.start();
    bob.start();

    const std::string offer = alice.offer("to-bob");
    const std::string answer =
        bob.answer("to-alice", forgedAnswer ? offer : withAnotherFingerprint(offer));
    alice.accept(forgedAnswer ? withAnotherFingerprint(answer) : answer, "to-bob");

    WebRTCCallEngine& deceived = forgedAnswer ? alice : bob;
    States& deceivedStates = forgedAnswer ? aliceStates : bobStates;
    const std::string deceivedLink = forgedAnswer ? "to-bob" : "to-alice";
    WebRTCCallEngine& other = forgedAnswer ? bob : alice;
    States& otherStates = forgedAnswer ? bobStates : aliceStates;
    const std::string otherLink = forgedAnswer ? "to-alice" : "to-bob";

    const auto started = std::chrono::steady_clock::now();
    EXPECT_TRUE(until([&] { return deceivedStates.last(deceivedLink) == CallLinkState::failed; },
                      40s));
    const auto failedAfter = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    for (auto state : deceivedStates.all(deceivedLink)) EXPECT_NE(state, CallLinkState::connected);
    EXPECT_EQ(received(deceived, deceivedLink), 0u);
    // The other device checked a true description, so it may get as far as connected before
    // the refusal reaches it. It does not stay there and hears nothing.
    EXPECT_TRUE(until([&] { return otherStates.last(otherLink) != CallLinkState::connected; }, 40s));
    EXPECT_EQ(received(other, otherLink), 0u);
    std::printf("[webrtc test] forged %s: the deceived device's link failed after %lld ms\n",
                forgedAnswer ? "answer" : "offer", (long long)failedAfter.count());

    alice.stop();
    bob.stop();
}

INSTANTIATE_TEST_SUITE_P(WebRTCCallEngine, ForgedFingerprint, testing::Values(true, false),
                         [](const testing::TestParamInfo<bool>& info) {
                             return info.param ? "inTheAnswer" : "inTheOffer";
                         });

// The rules of src/docs/design.md for a share: every description carries the video section,
// open both ways, with VP8 alone, and the sound works beside it.
TEST(WebRTCCallEngine, everyDescriptionCarriesTheVideoSectionOpenBothWays) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();

    const auto [offer, answer] = link(alice, "to-bob", bob, "to-alice");
    for (const std::string& description : {offer, answer}) {
        EXPECT_LE(description.size(), CallSignal::maxDescriptionBytes);
        const std::string video = section(description, "video");
        ASSERT_FALSE(video.empty());
        EXPECT_NE(video.find("a=sendrecv"), std::string::npos);
        const auto codecs = codecNames(video);
        ASSERT_FALSE(codecs.empty());
        EXPECT_EQ(codecs.front(), "VP8");
        for (const auto& codec : codecs)
            EXPECT_TRUE(std::set<std::string>({"VP8", "rtx", "red", "ulpfec"}).contains(codec))
                << codec;
        std::string named;
        for (const auto& codec : codecs) named += (named.empty() ? "" : " ") + codec;
        std::printf("[webrtc test] video codecs: %s\n", named.c_str());
    }
    std::printf("[webrtc test] with a video section: offer %zu bytes, answer %zu bytes\n",
                offer.size(), answer.size());
    EXPECT_TRUE(until([&] { return received(bob, "to-alice") > 20; }));
    EXPECT_TRUE(until([&] { return received(alice, "to-bob") > 20; }));

    alice.stop();
    bob.stop();
}

// The silent device lists silent-1 and silent-2 of each kind and, like the real ones, takes
// another only while it is stopped.
TEST(WebRTCCallEngine, aCallFollowsTheChosenDevicesWhileItRuns) {
    const AudioDevice first{"silent-1", "Silent device 1"};
    const AudioDevice second{"silent-2", "Silent device 2"};
    const AudioDeviceList both{{first, second}, {first, second}};
    auto source = std::make_shared<test::FakeAudioDeviceSource>(both);
    auto devices = std::make_shared<AudioDevices>(source, second);
    auto options = testOptions();
    options.audioDevices = devices;
    WebRTCCallEngine alice(options);
    WebRTCCallEngine bob(testOptions());
    using Used = WebRTCCallEngine::UsedDevices;
    EXPECT_EQ(alice.usedDevices(), Used());
    alice.start();
    bob.start();
    EXPECT_EQ(alice.usedDevices(), Used());
    link(alice, "to-bob", bob, "to-alice");
    // The remembered choice holds from the first link.
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"silent-2", ""}; }));

    const auto goesOn = [&] {
        const auto atBob = received(bob, "to-alice");
        const auto atAlice = received(alice, "to-bob");
        return until([&] {
            return received(bob, "to-alice") > atBob + 20 && received(alice, "to-bob") > atAlice + 20;
        });
    };
    devices->choose(AudioDevices::Kind::speaker, first);
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"silent-2", "silent-1"}; }));
    EXPECT_TRUE(goesOn());

    source->plug(AudioDeviceList{{first}, {first}});
    devices->refresh();
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"", "silent-1"}; }));
    EXPECT_TRUE(goesOn());

    source->plug(both);
    devices->refresh();
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"silent-2", "silent-1"}; }));
    EXPECT_TRUE(goesOn());

    // A later call uses them too, and a device WebRTC does not find is the system's default.
    alice.stop();
    bob.stop();
    EXPECT_EQ(alice.usedDevices(), Used());
    devices->choose(AudioDevices::Kind::microphone, {"silent-3", "Unplugged"});
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"", "silent-1"}; }));
    EXPECT_EQ(soundLibraries(), std::set<std::string>());

    // One the app finds and WebRTC cannot open is refused for as long as the call runs.
    source->plug(AudioDeviceList{{first, second, {"silent-3", "Broken"}}, {first, second}});
    devices->refresh();
    EXPECT_TRUE(until([&] { return devices->state().microphone.isRefused; }));
    EXPECT_FALSE(devices->state().speaker.isRefused);
    alice.stop();
    EXPECT_FALSE(devices->state().microphone.isRefused);
    bob.stop();
}

// No build has offered sound alone since the video section came, so this offer is a made one:
// Alice's own, cut short. Bob answers it without a video section, also while he shares.
TEST(WebRTCCallEngine, anOfferWithoutAVideoSectionIsAnsweredWithSoundAlone) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::moving)));
    alice.start();
    bob.start();
    EXPECT_TRUE(bob.startScreenShare());

    const std::string offer = alice.offer("to-bob");
    std::string audioOnly = offer.substr(0, offer.find("m=video"));
    const auto bundle = audioOnly.find("a=group:BUNDLE 0 1");
    ASSERT_NE(bundle, std::string::npos);
    audioOnly.replace(bundle, std::string("a=group:BUNDLE 0 1").size(), "a=group:BUNDLE 0");
    const std::string answer = bob.answer("to-alice", audioOnly);
    EXPECT_NE(answer.find("m=audio"), std::string::npos);
    EXPECT_EQ(answer.find("m=video"), std::string::npos);

    alice.stop();
    bob.stop();
}

// The Mac offers H.264 first and VP8 after it.
TEST(WebRTCCallEngine, anOfferWithH264FirstIsAnsweredWithVP8AndCarriesTheScreen) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::moving)));
    Screens aliceScreens(alice);
    alice.start();
    bob.start();
    EXPECT_TRUE(bob.startScreenShare());

    std::string offer = alice.offer("to-bob");
    const std::string formats = " UDP/TLS/RTP/SAVPF";
    const auto at = offer.find(formats, offer.find("m=video")) + formats.size();
    offer.insert(offer.find("a=rtpmap:", at),
                 "a=rtpmap:35 H264/90000\r\n"
                 "a=fmtp:35 level-asymmetry-allowed=1;packetization-mode=1;"
                 "profile-level-id=42e01f\r\n");
    offer.insert(at, " 35");
    ASSERT_EQ(codecNames(section(offer, "video")).front(), "H264");
    const std::string answer = bob.answer("to-alice", offer);
    const auto codecs = codecNames(section(answer, "video"));
    ASSERT_FALSE(codecs.empty());
    EXPECT_EQ(codecs.front(), "VP8");
    EXPECT_EQ(std::find(codecs.begin(), codecs.end(), "H264"), codecs.end());

    alice.accept(answer, "to-bob");
    EXPECT_TRUE(until([&] { return aliceScreens.all() == std::vector{screen("to-bob", true)}; }));
    EXPECT_TRUE(firstPicture(alice, "to-bob").has_value());

    alice.stop();
    bob.stop();
}

// The rules of src/docs/design.md for a share: the track goes on the link that is there, with no
// new offer or answer, its pictures arrive at their size, and the other side's screen goes off
// after the share stops.
TEST(WebRTCCallEngine, aShareReachesTheOtherDeviceWithoutANewOfferAndStops) {
    auto source = std::make_shared<test::GeneratedScreenSource>(Script::moving);
    WebRTCCallEngine alice(testOptions(source));
    WebRTCCallEngine bob(testOptions());
    EXPECT_TRUE(alice.canShareScreen());
    EXPECT_FALSE(bob.canShareScreen());
    Screens aliceScreens(alice);
    Screens bobScreens(bob);
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    EXPECT_TRUE(bobScreens.all().empty());
    EXPECT_FALSE(bob.startScreenShare());

    const auto shared = std::chrono::steady_clock::now();
    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return bobScreens.all() == std::vector{screen("to-alice", true)}; }));
    const long long onAfter = millisecondsSince(shared);
    const auto picture = firstPicture(bob, "to-alice");
    ASSERT_TRUE(picture.has_value());
    EXPECT_EQ(picture->width, test::GeneratedScreenSource::defaultWidth);
    EXPECT_EQ(picture->height, test::GeneratedScreenSource::defaultHeight);
    ASSERT_TRUE(picture->pixels);
    EXPECT_EQ(picture->pixels->size(), std::size_t(picture->width * picture->height * 4));
    std::printf("[webrtc test] the screen came on at the other end %lld ms after the share "
                "began; its first picture %d by %d\n",
                onAfter, picture->width, picture->height);
    std::atomic<int> arrived = 0;
    auto counting = bob.screenFrames("to-alice", [&](const ScreenFrame&) { ++arrived; });
    std::this_thread::sleep_for(2s);
    counting.reset();
    EXPECT_GT(arrived, 10);
    std::printf("[webrtc test] a screen that changes 20 times a second: %d pictures arrived in "
                "2 s\n",
                arrived.load());
    EXPECT_EQ(alice.openLinks(), std::vector<std::string>{"to-bob"});
    EXPECT_EQ(bob.openLinks(), std::vector<std::string>{"to-alice"});

    alice.stopScreenShare();
    const auto stopped = std::chrono::steady_clock::now();
    EXPECT_TRUE(until([&] { return bobScreens.lastIs(screen("to-alice", false)); }));
    std::printf("[webrtc test] the screen went off %lld ms after the share stopped\n",
                millisecondsSince(stopped));
    EXPECT_EQ(source->stopCount(), 1);
    EXPECT_TRUE(aliceScreens.all().empty());

    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return bobScreens.lastIs(screen("to-alice", true)); }));
    alice.stop();
    EXPECT_EQ(source->stopCount(), 2);
    EXPECT_TRUE(until([&] { return bobScreens.lastIs(screen("to-alice", false)); }));
    bob.stop();
}

TEST(WebRTCCallEngine, aLinkOpenedOrAnsweredWhileSharingCarriesTheScreen) {
    WebRTCCallEngine alice(
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::moving)));
    WebRTCCallEngine bob(testOptions());
    WebRTCCallEngine carol(testOptions());
    Screens bobScreens(bob);
    Screens carolScreens(carol);
    alice.start();
    bob.start();
    carol.start();
    EXPECT_TRUE(alice.startScreenShare());

    link(alice, "to-bob", bob, "to-alice");
    EXPECT_TRUE(until([&] { return bobScreens.all() == std::vector{screen("to-alice", true)}; }));
    link(carol, "to-alice", alice, "to-carol");
    EXPECT_TRUE(
        until([&] { return carolScreens.all() == std::vector{screen("to-alice", true)}; }));
    const auto picture = firstPicture(carol, "to-alice");
    ASSERT_TRUE(picture.has_value());
    EXPECT_EQ(picture->width, test::GeneratedScreenSource::defaultWidth);
    EXPECT_EQ(picture->height, test::GeneratedScreenSource::defaultHeight);

    alice.stop();
    bob.stop();
    carol.stop();
}

// At the app's own timings and a full screen's size, where on the Mac a still screen's pictures
// were once dropped by the encoder for longer than a screen may go without one.
TEST(WebRTCCallEngine, aScreenThatStandsStillStaysOn) {
    auto sharing =
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::still, 1920, 1080));
    sharing.screenRefresh = 1s;
    auto watching = testOptions();
    watching.screenTimeout = 3s;
    WebRTCCallEngine alice(sharing);
    WebRTCCallEngine bob(watching);
    Screens bobScreens(bob);
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");

    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return bobScreens.all() == std::vector{screen("to-alice", true)}; }));
    std::mutex mutex;
    int pictures = 0;
    int width = 0;
    int height = 0;
    auto last = std::chrono::steady_clock::now();
    long long longestGap = 0;
    auto reading = bob.screenFrames("to-alice", [&](const ScreenFrame& frame) {
        std::lock_guard lock(mutex);
        ++pictures;
        width = frame.width;
        height = frame.height;
        longestGap = std::max(longestGap, millisecondsSince(last));
        last = std::chrono::steady_clock::now();
    });
    std::this_thread::sleep_for(9s);
    reading.reset();
    EXPECT_EQ(bobScreens.all(), std::vector{screen("to-alice", true)});
    EXPECT_EQ(width, 1920);
    EXPECT_EQ(height, 1080);
    std::printf("[webrtc test] one still picture of 1920 by 1080 kept the screen on for 9 s, in "
                "which %d pictures arrived, at most %lld ms apart\n",
                pictures, longestGap);

    alice.stop();
    bob.stop();
}

TEST(WebRTCCallEngine, aShareEndsWhenItsSourceDoes) {
    auto source = std::make_shared<test::GeneratedScreenSource>(
        Script::ending, test::GeneratedScreenSource::defaultWidth,
        test::GeneratedScreenSource::defaultHeight, 10);
    WebRTCCallEngine alice(testOptions(source));
    WebRTCCallEngine bob(testOptions());
    Screens aliceScreens(alice);
    Screens bobScreens(bob);
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");

    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return aliceScreens.all() == std::vector{shareEnded}; }));
    EXPECT_EQ(source->stopCount(), 1);
    EXPECT_TRUE(until([&] {
        return bobScreens.all() ==
               std::vector{screen("to-alice", true), screen("to-alice", false)};
    }));

    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return aliceScreens.all() == std::vector{shareEnded, shareEnded}; }));
    alice.stop();
    bob.stop();
}

TEST(WebRTCCallEngine, nothingPickedSharesNothing) {
    auto source = std::make_shared<test::GeneratedScreenSource>(Script::nothingPicked);
    WebRTCCallEngine alice(testOptions(source));
    // No call, no picker.
    EXPECT_FALSE(alice.startScreenShare());
    EXPECT_EQ(source->startCount(), 0);

    alice.start();
    try {
        alice.startScreenShare();
        ADD_FAILURE() << "a picker closed with nothing chosen started a share";
    } catch (const Error& error) {
        EXPECT_EQ(error.code(), Error::Code::screenNotPicked);
    }
    EXPECT_EQ(source->startCount(), 1);
    EXPECT_EQ(source->stopCount(), 0);
    alice.stop();
}

// Kannu would otherwise stay open for as long as the picker does.
TEST(WebRTCCallEngine, leavingTakesThePickerDown) {
    auto source = std::make_shared<test::GeneratedScreenSource>(Script::waiting);
    WebRTCCallEngine alice(testOptions(source));
    for (const bool isUp : {true, false}) {
        alice.start();
        const int before = source->startCount();
        auto shared = std::async(std::launch::async, [&] { return alice.startScreenShare(); });
        // Also in the moment before the picker is up.
        if (isUp) EXPECT_TRUE(until([&] { return source->startCount() == before + 1; }));
        auto left = std::async(std::launch::async, [&] { alice.stop(); });
        const bool isOver = left.wait_for(5s) == std::future_status::ready &&
                            shared.wait_for(5s) == std::future_status::ready;
        EXPECT_TRUE(isOver);
        if (!isOver) source->stop();
        // Nobody closed it, so nothing says so.
        EXPECT_FALSE(shared.get());
    }
}

// The first stop comes before there is a picker to take down.
TEST(WebRTCCallEngine, leavingTakesDownAPickerThatComesUpLate) {
    class LatePicker final : public ScreenSource {
    public:
        bool start(std::function<void(const ScreenPicture&)>, std::function<void()>) override {
            std::unique_lock lock(mutex_);
            isAsked_ = true;
            const int before = stops_;
            changed_.wait(lock, [&] { return stops_ >= before + 2; });
            hasGone_ = true;
            return false;
        }
        void stop() override {
            {
                std::lock_guard lock(mutex_);
                ++stops_;
            }
            changed_.notify_all();
        }
        void setRate(int) override {}
        bool isAsked() {
            std::lock_guard lock(mutex_);
            return isAsked_;
        }
        bool hasGone() {
            std::lock_guard lock(mutex_);
            return hasGone_;
        }

    private:
        std::mutex mutex_;
        std::condition_variable changed_;
        bool isAsked_ = false;
        bool hasGone_ = false;
        int stops_ = 0;
    };
    auto picker = std::make_shared<LatePicker>();
    WebRTCCallEngine alice(testOptions(picker));
    alice.start();
    auto shared = std::async(std::launch::async, [&] { return alice.startScreenShare(); });
    EXPECT_TRUE(until([&] { return picker->isAsked(); }));
    auto left = std::async(std::launch::async, [&] { alice.stop(); });
    EXPECT_EQ(left.wait_for(5s), std::future_status::ready);
    EXPECT_TRUE(picker->hasGone());
    picker->stop();
    picker->stop();
    EXPECT_FALSE(shared.get());
}

// A screen larger than 1920 pixels on its longer side goes out smaller, in proportion.
TEST(WebRTCCallEngine, aLargeScreenIsSentAtMost1920PixelsWide) {
    WebRTCCallEngine alice(
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::moving, 2560, 1440)));
    WebRTCCallEngine bob(testOptions());
    Screens bobScreens(bob);
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");

    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return bobScreens.lastIs(screen("to-alice", true)); }));
    const auto picture = firstPicture(bob, "to-alice");
    ASSERT_TRUE(picture.has_value());
    EXPECT_EQ(picture->width, 1920);
    EXPECT_EQ(picture->height, 1080);

    alice.stop();
    bob.stop();
}

// The quality changes a share that runs, on the link as it is, also of a screen that stands still.
TEST(WebRTCCallEngine, aShareFollowsTheChosenQualityWithoutANewOffer) {
    using Quality = ShareSettings::Quality;
    // Sharpness, so a busy machine does not make the pictures smaller.
    const auto sharp = ShareSettings::Priority::sharpness;
    auto source = std::make_shared<test::GeneratedScreenSource>(Script::still, 2560, 1440);
    WebRTCCallEngine alice(testOptions(source));
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    alice.setShareSettings({Quality::normal, sharp});
    EXPECT_TRUE(alice.startScreenShare());
    std::atomic<int> width = 0;
    auto watching = bob.screenFrames("to-alice", [&](const ScreenFrame& f) { width = f.width; });
    EXPECT_TRUE(until([&] { return width == 1920; }));
    EXPECT_EQ(source->rate(), 30);
    using Most = std::pair<int, int>;
    const auto most = [&] {
        const auto sent = alice.shareCounters("to-bob");
        return sent ? Most{sent->mostPicturesPerSecond, sent->mostBitsPerSecond} : Most{};
    };
    EXPECT_EQ(most(), Most(30, 2500000));

    alice.setShareSettings({Quality::lighter, sharp});
    EXPECT_TRUE(until([&] { return width == 1280; }));
    EXPECT_EQ(source->rate(), 30);
    EXPECT_EQ(most(), Most(30, 1500000));
    EXPECT_TRUE(until([&] {
        const auto sent = alice.shareCounters("to-bob");
        return sent && sent->width == 1280 && sent->height == 720 && sent->bitsPerSecond > 0 &&
               sent->bitsPerSecond <= 1500000;
    }));

    alice.setShareSettings({Quality::higher, sharp});
    EXPECT_TRUE(until([&] { return width == 1920; }));
    EXPECT_EQ(source->rate(), 60);
    EXPECT_EQ(most(), Most(60, 6000000));
    EXPECT_EQ(alice.openLinks(), std::vector<std::string>{"to-bob"});

    // What was picked holds for the next share too.
    alice.stopScreenShare();
    alice.setShareSettings({Quality::lighter, sharp});
    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return width == 1280; }));

    watching.reset();
    alice.stop();
    bob.stop();
}

TEST(WebRTCCallEngine, aShareFavoursMovementUntilSharpnessIsChosen) {
    using Priority = ShareSettings::Priority;
    WebRTCCallEngine alice(
        testOptions(std::make_shared<test::GeneratedScreenSource>(Script::moving)));
    WebRTCCallEngine bob(testOptions());
    WebRTCCallEngine carol(testOptions());
    alice.start();
    bob.start();
    carol.start();
    link(alice, "to-bob", bob, "to-alice");
    const auto favours = [&](Priority priority, const std::string& link) {
        return until([&] {
            const auto sent = alice.shareCounters(link);
            return sent && sent->pictures > 0 && sent->priority == priority &&
                   sent->keepsRate == (priority == Priority::sharpness);
        });
    };
    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(favours(Priority::movement, "to-bob"));

    alice.setShareSettings({ShareSettings::Quality::normal, Priority::sharpness});
    EXPECT_TRUE(favours(Priority::sharpness, "to-bob"));
    link(carol, "to-alice", alice, "to-carol");
    EXPECT_TRUE(favours(Priority::sharpness, "to-carol"));

    alice.setShareSettings({});
    EXPECT_TRUE(favours(Priority::movement, "to-bob"));
    EXPECT_TRUE(favours(Priority::movement, "to-carol"));

    alice.stop();
    bob.stop();
    carol.stop();
}

TEST(WebRTCCallEngine, aSlowLinkMakesNoOtherLinksPictureSmallerAndGetsAScreenAtRestWhole) {
    auto source = std::make_shared<test::GeneratedScreenSource>(Script::scrolling);
    WebRTCCallEngine alice(testOptions(source));
    WebRTCCallEngine bob(testOptions());
    WebRTCCallEngine carol(testOptions());
    alice.start();
    bob.start();
    carol.start();
    link(alice, "to-bob", bob, "to-alice");
    // Carol's answer allows 200 kilobits a second for the screen. With 100 a busy computer sent
    // one picture in three seconds, too few for WebRTC to ask for smaller ones.
    std::string answer = carol.answer("to-alice", alice.offer("to-carol"));
    const auto address = answer.find("c=IN", answer.find("m=video"));
    ASSERT_NE(address, std::string::npos);
    answer.insert(answer.find("\r\n", address) + 2, "b=AS:200\r\n");
    alice.accept(answer, "to-carol");

    std::atomic<int> bobsNarrowest = 1000;
    std::atomic<int> carolsNarrowest = 1000;
    std::atomic<int> carols = 0;
    auto bobWatches = bob.screenFrames("to-alice", [&](const ScreenFrame& f) {
        bobsNarrowest = std::min(bobsNarrowest.load(), f.width);
    });
    auto carolWatches = carol.screenFrames("to-alice", [&](const ScreenFrame& f) {
        carols = f.width;
        carolsNarrowest = std::min(carolsNarrowest.load(), f.width);
    });
    EXPECT_TRUE(alice.startScreenShare());
    EXPECT_TRUE(until([&] { return bobsNarrowest <= 640 && carolsNarrowest < 640; }, 60s))
        << bobsNarrowest << " and " << carolsNarrowest << " pixels wide";

    source->rest();
    const auto stood = std::chrono::steady_clock::now();
    EXPECT_TRUE(until([&] { return carols == 640; }));
    std::printf("[webrtc test] over a slow link a scrolled page was whole %lld ms after it stood "
                "still\n",
                millisecondsSince(stood));
    EXPECT_EQ(bobsNarrowest, 640);

    bobWatches.reset();
    carolWatches.reset();
    alice.stop();
    bob.stop();
    carol.stop();
}

TEST(WebRTCCallEngine, aCallWithoutStartOrAfterStopIsRefused) {
    WebRTCCallEngine alice(testOptions());
    EXPECT_THROW(alice.offer("to-bob"), Error);
    alice.start();
    alice.stop();
    EXPECT_THROW(alice.offer("to-bob"), Error);
    EXPECT_THROW(alice.accept("v=0\r\n", "to-bob"), Error);
}

TEST(WebRTCCallEngine, aRefusalSaysWhy) {
    WebRTCCallEngine alice(testOptions());
    alice.start();
    alice.offer("to-bob");
    try {
        alice.accept("hello", "to-bob");
        FAIL() << "the answer was taken";
    } catch (const Error& error) {
        EXPECT_STREQ(error.what(), "not a session description");
    }
}

// Each audio section would be a sound of its own, and a guest room's mute reaches one.
TEST(WebRTCCallEngine, aDescriptionWithASecondAudioSectionIsRefused) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    std::string offer = alice.offer("to-bob");
    std::string second = section(offer, "audio");
    second.replace(second.find("a=mid:0"), 7, "a=mid:9");
    // WebRTC itself refuses two sections of one track.
    const std::string track = "msid:kannu ";
    for (auto at = second.find(track); at != std::string::npos; at = second.find(track, at + 1))
        second.insert(at + track.size(), "second-");
    offer.insert(offer.find(" ", offer.find("a=group:BUNDLE")), " 9");
    offer += second + "\r\n";
    ASSERT_EQ(lines(offer, "m=audio").size(), 2u);
    try {
        bob.answer("to-alice", offer);
        FAIL() << "the offer was taken";
    } catch (const Error& error) {
        EXPECT_STREQ(error.what(), "a description with more than one audio section");
    }
    EXPECT_TRUE(bob.openLinks().empty());
    alice.stop();
    bob.stop();
}

// A guest room's mute: a link plays nothing of what it receives, and stays.
TEST(WebRTCCallEngine, aLinkThatPlaysNothingKeepsReceiving) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    EXPECT_EQ(alice.isPlaying("to-bob"), std::nullopt);

    // Set before the link is made, it holds once it is.
    const std::string offer = alice.offer("to-bob");
    EXPECT_EQ(alice.isPlaying("to-bob"), true);
    alice.setPlaying(false, "to-bob");
    alice.accept(bob.answer("to-alice", offer), "to-bob");
    EXPECT_TRUE(until([&] { return received(alice, "to-bob") > 20; }));
    EXPECT_EQ(alice.isPlaying("to-bob"), false);
    EXPECT_EQ(bob.isPlaying("to-alice"), true);

    const auto before = received(alice, "to-bob");
    EXPECT_TRUE(until([&] { return received(alice, "to-bob") > before + 20; }));
    alice.setPlaying(true, "to-bob");
    EXPECT_EQ(alice.isPlaying("to-bob"), true);
    alice.stop();
    bob.stop();
    EXPECT_EQ(alice.isPlaying("to-bob"), std::nullopt);
}

// A guest's own program may send its sound under another SSRC than its description names.
TEST(WebRTCCallEngine, aLinkThatPlaysNothingPlaysNoUnannouncedSoundEither) {
    for (const bool isAnnounced : {true, false}) {
        SCOPED_TRACE(isAnnounced);
        WebRTCCallEngine alice(testOptions());
        WebRTCCallEngine bob(testOptions());
        alice.start();
        bob.start();
        std::string offer = bob.offer("to-alice");
        if (!isAnnounced) {
            const auto announced = lines(section(offer, "audio"), "a=ssrc:");
            ASSERT_FALSE(announced.empty());
            const auto ssrc = announced[0].substr(7, announced[0].find(' ') - 7);
            for (auto at = offer.find(ssrc); at != std::string::npos; at = offer.find(ssrc, at + 4))
                offer.replace(at, ssrc.size(), "1234");
        }
        bob.accept(alice.answer("to-bob", offer), "to-alice");
        const auto played = [&] {
            const auto counters = alice.audioCounters("to-bob");
            return counters ? counters->played : 0;
        };
        const auto hears = [&] {
            const double before = played();
            return until([&] { return played() > before; });
        };
        EXPECT_TRUE(hears());

        alice.setPlaying(false, "to-bob");
        // WebRTC's measure of the level fades out over half a second.
        EXPECT_TRUE(until([&] {
            const double before = played();
            const auto packets = received(alice, "to-bob");
            std::this_thread::sleep_for(500ms);
            return received(alice, "to-bob") > packets && played() == before;
        }));
        alice.setPlaying(true, "to-bob");
        EXPECT_TRUE(hears());
        alice.stop();
        bob.stop();
    }
}

TEST(WebRTCCallEngine, aLinkIsPlayedAtItsVolumeAndHeardAsItWasSent) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    WebRTCCallEngine carol(testOptions());
    alice.start();
    bob.start();
    carol.start();
    // Alice and Carol hear the same from Bob, Carol as it was sent.
    const std::string offer = alice.offer("to-bob");
    alice.setVolume(200, "to-bob");
    alice.accept(bob.answer("to-alice", offer), "to-bob");
    link(carol, "to-bob", bob, "to-carol");
    // Every device sends the same hum, and an engine that plays another's takes its own out as an
    // echo, by an amount that changes. So nobody else sends while Bob's is measured.
    alice.setMuted(true);
    carol.setMuted(true);
    const auto played = [](WebRTCCallEngine& engine) {
        const auto counters = engine.audioCounters("to-bob");
        return counters ? counters->played : 0;
    };
    // The energy against Carol's over a second. WebRTC's measure of the level takes half a second
    // to follow.
    const auto energy = [&] {
        std::this_thread::sleep_for(700ms);
        const double atAlice = played(alice), atCarol = played(carol);
        std::this_thread::sleep_for(1s);
        const double sent = played(carol) - atCarol;
        EXPECT_GT(sent, 0);
        return (played(alice) - atAlice) / sent;
    };
    // Set before the link was made, it holds once it is.
    EXPECT_NEAR(energy(), 4, 0.6);
    alice.setVolume(100, "to-bob");
    EXPECT_NEAR(energy(), 1, 0.15);
    alice.setVolume(50, "to-bob");
    EXPECT_NEAR(energy(), 0.25, 0.05);
    alice.setVolume(0, "to-bob");
    EXPECT_EQ(energy(), 0);
    EXPECT_NEAR(alice.sound("to-bob").value_or(CallSound{}).loudness.value_or(-1),
                carol.sound("to-bob").value_or(CallSound{}).loudness.value_or(-100), 5);

    // Stopped is silent whatever the volume, which holds once it is played again.
    alice.setPlaying(false, "to-bob");
    alice.setVolume(200, "to-bob");
    EXPECT_EQ(energy(), 0);
    alice.setPlaying(true, "to-bob");
    EXPECT_NEAR(energy(), 4, 0.6);
    alice.setVolume(200, "to-nobody");
    alice.stop();
    bob.stop();
    carol.stop();
}

// The key of push to talk, let go and held: the microphone is open all the while.
TEST(WebRTCCallEngine, aDeviceThatIsNotTalkingSendsNothingWithItsMicrophoneOpen) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    using Used = WebRTCCallEngine::UsedDevices;
    alice.setTalking(false, 200ms);
    for (const bool startsAgain : {false, true}) {
        SCOPED_TRACE(startsAgain);
        alice.start();
        bob.start();
        alice.accept(bob.answer("to-alice", alice.offer("to-bob")), "to-bob");
        const auto heard = [&] { return bob.sound("to-alice").value_or(CallSound{}); };
        EXPECT_TRUE(until([&] { return received(alice, "to-bob") > 20 && heard().signs > 3; }));
        EXPECT_EQ(heard().packets, 0u);
        EXPECT_EQ(alice.usedDevices(), Used("", ""));

        alice.setTalking(true, 200ms);
        EXPECT_TRUE(until([&] { return heard().packets > 20; }));
        alice.setTalking(false, 200ms);
        std::this_thread::sleep_for(400ms);
        const auto before = heard();
        EXPECT_TRUE(until([&] { return heard().signs > before.signs + 3; }));
        EXPECT_EQ(heard().packets, before.packets);

        // As long as the person chose, the others go on hearing what follows the key.
        alice.setTalking(true, 1200ms);
        EXPECT_TRUE(until([&] { return heard().packets > before.packets + 20; }));
        alice.setTalking(false, 1200ms);
        std::this_thread::sleep_for(700ms);
        const auto late = heard().packets;
        EXPECT_TRUE(until([&] { return heard().packets > late + 5; }));
        std::this_thread::sleep_for(700ms);
        const auto after = heard();
        EXPECT_TRUE(until([&] { return heard().signs > after.signs + 3; }));
        EXPECT_EQ(heard().packets, after.packets);

        // Muted, the key opens nothing.
        alice.setMuted(true);
        alice.setTalking(true, 200ms);
        std::this_thread::sleep_for(300ms);
        EXPECT_EQ(heard().packets, after.packets);
        EXPECT_EQ(alice.usedDevices(), Used(std::nullopt, ""));
        alice.setTalking(false, 200ms);
        alice.setMuted(false);
        std::this_thread::sleep_for(300ms);
        EXPECT_EQ(heard().packets, after.packets);
        alice.stop();
        bob.stop();
    }
}

// What the others hear between the words is silence and no mute.
TEST(WebRTCCallEngine, whatIsTooQuietGoesOutAsSilence) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    const auto heard = [&] { return bob.sound("to-alice").value_or(CallSound{}); };
    const auto isHumHeard = [&] {
        const int loudness = heard().loudness.value_or(127);
        return loudness > 20 && loudness < 80;
    };
    const auto isSilenceHeard = [&] { return heard().loudness == 127; };
    EXPECT_TRUE(until(isHumHeard));

    using Kind = CallSending::Kind;
    alice.setSending({Kind::loud, 20});
    EXPECT_TRUE(until(isSilenceHeard));
    const auto before = heard().packets;
    std::this_thread::sleep_for(500ms);
    EXPECT_GE(heard().packets, before + 15);
    EXPECT_TRUE(isSilenceHeard());
    // What the bar beside the slider shows goes on.
    EXPECT_FALSE(alice.microphone().isSending);
    EXPECT_LT(alice.microphone().loudness.value_or(127), 80);
    alice.setSending({Kind::loud, 80});
    EXPECT_TRUE(until(isHumHeard));
    alice.setSending({Kind::loud, 20});
    EXPECT_TRUE(until(isSilenceHeard));
    alice.setSending({});
    EXPECT_TRUE(until(isHumHeard));
    alice.stop();
    bob.stop();
}

// Sound goes out 60 ms after it was recorded, so some is still held at a mute. Without it a link
// begins with silence again, which the look every millisecond finds among the first packets.
TEST(WebRTCCallEngine, nothingFromBeforeAMuteIsHeardAfterIt) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.setSending({CallSending::Kind::loud, 80});
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    const auto heard = [&] { return bob.sound("to-alice").value_or(CallSound{}); };
    int beginsWithSilence = 0;
    for (int i = 0; i < 5; ++i) {
        EXPECT_TRUE(until([&] { return heard().loudness.value_or(127) < 80; }));
        alice.setMuted(true);
        std::this_thread::sleep_for(200ms);
        const auto muted = heard().packets;
        alice.setMuted(false);
        CallSound now;
        bool isSilent = false;
        while (!isSilent && now.packets < muted + 4) {
            std::this_thread::sleep_for(1ms);
            now = heard();
            isSilent = now.packets > muted && now.loudness == 127;
        }
        beginsWithSilence += isSilent;
    }
    EXPECT_GE(beginsWithSilence, 3);
    alice.stop();
    bob.stop();
}

// The hum never changes, so it counts as noise.
TEST(WebRTCCallEngine, noiseIsSuppressedUnlessThePersonSwitchedItOff) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    const auto loudness = [&] {
        return bob.sound("to-alice").value_or(CallSound{}).loudness.value_or(-1);
    };
    const auto isLoud = [&] { return loudness() > 0 && loudness() < 28; };
    const auto isSuppressed = [&] { return loudness() > 38 && loudness() < 100; };
    for (const bool isOnAtFirst : {true, false}) {
        SCOPED_TRACE(isOnAtFirst);
        alice.setNoiseSuppression(isOnAtFirst);
        alice.start();
        bob.start();
        link(alice, "to-bob", bob, "to-alice");
        for (const int switches : {0, 1, 2}) {
            SCOPED_TRACE(switches);
            const bool isOn = isOnAtFirst == (switches != 1);
            if (switches > 0) alice.setNoiseSuppression(isOn);
            // The first second of a link is as loud with it as without.
            std::this_thread::sleep_for(1500ms);
            EXPECT_TRUE(until([&] { return isOn ? isSuppressed() : isLoud(); }));
        }
        alice.stop();
        bob.stop();
    }
}

// A device linked to itself, as the test of the microphone does it.
TEST(WebRTCCallEngine, aMicrophoneTestKeepsAndPlaysWhatWasSaid) {
    const auto choices = std::make_shared<CallChoices>();
    choices->setFindsSpeech(false);
    WebRTCCallEngine* engine = nullptr;
    MicrophoneTest test(
        [&] {
            auto made = std::make_unique<WebRTCCallEngine>(testOptions());
            engine = made.get();
            return made;
        },
        choices);
    using Phase = MicrophoneTest::Phase;
    const auto is = [&](Phase phase) {
        return until([&] { return test.state().phase == phase; });
    };
    test.start();
    // The hum is louder than the slider asks for, and as loud as speech.
    EXPECT_TRUE(is(Phase::keeping));
    std::this_thread::sleep_for(500ms);
    const auto played = [&] {
        return engine->audioCounters("microphone-test-in").value_or(
            WebRTCCallEngine::AudioCounters{}).played;
    };
    EXPECT_EQ(played(), 0);
    choices->setQuietest(20);
    EXPECT_TRUE(is(Phase::playing));
    EXPECT_TRUE(is(Phase::waiting));
    EXPECT_EQ(engine->openLinks().size(), 2u);
    test.stop();
    EXPECT_TRUE(until([&] { return !choices->state().isTesting; }));
}

// The last other person goes, and their link with them.
TEST(WebRTCCallEngine, theSpeakerPlaysAChimeToItsEnd) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    using Used = WebRTCCallEngine::UsedDevices;
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"", ""}; }));
    const auto closed = std::chrono::steady_clock::now();
    alice.play(CallChime::went);
    alice.close("to-bob");
    EXPECT_EQ(alice.usedDevices(), Used(std::nullopt, ""));
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used(); }, 3s));
    EXPECT_GE(millisecondsSince(closed), 300);
    // Without a speaker there is none to play one, and none is opened for it.
    alice.play(CallChime::went);
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(alice.usedDevices(), Used());
    alice.stop();
    bob.stop();
}

// Muted, a device sends nothing and its microphone stays closed, also as a link opens.
TEST(WebRTCCallEngine, aMutedDeviceOpensNoMicrophone) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    WebRTCCallEngine carol(testOptions());
    using Used = WebRTCCallEngine::UsedDevices;
    alice.start();
    bob.start();
    carol.start();
    link(alice, "to-bob", bob, "to-alice");
    EXPECT_TRUE(until([&] { return alice.usedDevices() == Used{"", ""}; }));

    alice.setMuted(true);
    EXPECT_EQ(alice.usedDevices(), Used(std::nullopt, ""));
    carol.accept(alice.answer("to-carol", carol.offer("to-alice")), "to-alice");
    EXPECT_TRUE(until([&] { return received(alice, "to-carol") > 20; }));
    EXPECT_EQ(alice.usedDevices(), Used(std::nullopt, ""));
    EXPECT_EQ(received(carol, "to-alice"), 0u);

    alice.setMuted(false);
    EXPECT_EQ(alice.usedDevices(), Used("", ""));
    EXPECT_TRUE(until([&] { return received(carol, "to-alice") > 20; }));
    const auto before = received(bob, "to-alice");
    EXPECT_TRUE(until([&] { return received(bob, "to-alice") > before + 20; }));
    alice.stop();
    bob.stop();
    carol.stop();
}

// The silent device hums 30 dB below the loudest, and is sent at 23 to 65.
TEST(WebRTCCallEngine, aLinksSoundSaysHowLoudItWasSent) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    EXPECT_EQ(alice.sound("to-bob"), std::nullopt);
    link(alice, "to-bob", bob, "to-alice");
    CallSound heard;
    EXPECT_TRUE(until([&] {
        heard = bob.sound("to-alice").value_or(CallSound{});
        return heard.packets > 20 && heard.loudness;
    }));
    EXPECT_GE(heard.loudness.value_or(-1), 20);
    EXPECT_LE(heard.loudness.value_or(-1), 80);
    const auto own = alice.microphone();
    EXPECT_TRUE(own.isSending);
    EXPECT_GE(own.loudness.value_or(-1), 20);
    EXPECT_LE(own.loudness.value_or(-1), 80);
    alice.stop();
    bob.stop();
    EXPECT_EQ(bob.sound("to-alice"), std::nullopt);
}

// By which a room tells a muted person from a link that is dying.
TEST(WebRTCCallEngine, aMutedDevicesLinkBringsNoSoundAndGoesOnShowingThatItLives) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    const auto heard = [&] { return bob.sound("to-alice").value_or(CallSound{}); };
    EXPECT_TRUE(until([&] { return heard().packets > 20; }));
    alice.setMuted(true);
    std::this_thread::sleep_for(200ms);
    const auto muted = heard();
    EXPECT_TRUE(until([&] { return heard().signs > muted.signs + 3; }));
    EXPECT_EQ(heard().packets, muted.packets);
    alice.setMuted(false);
    EXPECT_TRUE(until([&] { return heard().packets > muted.packets; }));
    alice.stop();
    bob.stop();
}

TEST(WebRTCCallEngine, aRoomShowsWhoIsMuted) {
    auto hub = std::make_shared<test::FakeGroupHub>();
    std::map<std::string, std::unique_ptr<VoiceRoom>> rooms;
    for (const std::string name : {"alice", "bob"}) {
        auto service = std::make_shared<test::FakeChatService>();
        service->setMembers({"alice", "bob"}, "group");
        service->setHub(hub);
        hub->add(service, name);
        rooms[name] = std::make_unique<VoiceRoom>(
            test::testAccount(name), service, std::make_shared<WebRTCCallEngine>(testOptions()));
        rooms[name]->join("group");
    }
    const auto isMuted = [&]() -> std::optional<bool> {
        const auto seen = rooms["bob"]->state().participants;
        if (seen.size() != 1 || seen[0].link != CallLinkState::connected) return std::nullopt;
        return seen[0].isMuted;
    };
    ASSERT_TRUE(until([&] { return isMuted().has_value(); }));
    std::this_thread::sleep_for(2s);
    EXPECT_EQ(isMuted(), false);
    rooms["alice"]->choices()->setMuted(true);
    EXPECT_TRUE(until([&] { return isMuted() == true; }));
    rooms["alice"]->choices()->setMuted(false);
    EXPECT_TRUE(until([&] { return isMuted() == false; }));

    // Nobody hears who holds no key, and the word for it is the same.
    const auto choices = std::make_shared<CallChoices>();
    rooms["alice"]->setChoices(choices);
    choices->setPushToTalk(true);
    EXPECT_TRUE(until([&] { return isMuted() == true; }));
    choices->press();
    EXPECT_TRUE(until([&] { return isMuted() == false; }));
}

TEST(WebRTCCallEngine, noDeviceStaysOpenAfterAnOfferNobodyAnswered) {
    WebRTCCallEngine alice(testOptions());
    using Used = WebRTCCallEngine::UsedDevices;
    alice.start();
    alice.offer("to-bob");
    alice.offer("to-carol");
    EXPECT_NE(alice.usedDevices().microphone, std::nullopt);
    alice.close("to-bob");
    EXPECT_NE(alice.usedDevices().microphone, std::nullopt);
    alice.close("to-carol");
    EXPECT_EQ(alice.usedDevices(), Used());

    WebRTCCallEngine bob(testOptions());
    bob.start();
    link(alice, "to-bob", bob, "to-alice");
    alice.stop();
    bob.stop();
}

// A close that comes while WebRTC still makes the offer or the answer, before it opens the
// devices for it.
TEST(WebRTCCallEngine, noDeviceStaysOpenAfterALinkClosedAsItIsMade) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    const std::string offer = bob.offer("to-alice");
    for (const bool answers : {false, true}) {
        SCOPED_TRACE(answers);
        // On a busy machine a link can be made before this thread closes it, which tests nothing.
        int closedInTime = 0;
        for (int i = 0; i < 100 && closedInTime < 5; ++i) {
            std::atomic<bool> isMade = false, hasFailed = false;
            std::thread making([&] {
                try {
                    answers ? alice.answer("to-bob", offer) : alice.offer("to-bob");
                } catch (const std::exception&) {
                    hasFailed = true;
                }
                isMade = true;
            });
            while (!isMade) alice.close("to-bob");
            making.join();
            if (hasFailed)
                ++closedInTime;
            else
                alice.close("to-bob");
            EXPECT_EQ(alice.usedDevices(), WebRTCCallEngine::UsedDevices());
        }
        EXPECT_EQ(closedInTime, 5);
    }
    alice.stop();
    bob.stop();
}

#ifndef _WIN32
// Passes on what two engines on loopback send each other and keeps the format each sound packet from
// an engine names, which stays readable in an encrypted one.
class Between {
public:
    Between() : ends_{End(), End()}, thread_([this] { pass(); }) {}
    ~Between() {
        going_ = false;
        thread_.join();
        for (const End& end : ends_) close(end.socket);
    }

    // The engine's description as the other one is to get it, with this in the engine's place.
    std::string from(int engine, std::string description) {
        static const std::regex sixth("a=candidate:[^\r\n]* ::1 [^\r\n]*\r\n");
        static const std::regex fourth("a=candidate:[^\r\n]* 127\\.0\\.0\\.1 (\\d+) typ host");
        description = std::regex_replace(description, sixth, "");
        std::smatch found;
        if (!std::regex_search(description, found, fourth)) return "";
        const std::string port = found[1];
        ends_[engine].engine = std::stoi(port);
        return std::regex_replace(description, std::regex(" " + port + " "),
                                  " " + std::to_string(ends_[1 - engine].port) + " ");
    }

    // How much longer the longest stretch between two sound packets of an engine was than what their
    // times tell, which is what the other end takes for a delay on the way.
    std::chrono::milliseconds longestDelay(int engine) {
        std::lock_guard lock(mutex_);
        return delays_[engine];
    }

    std::set<int> formats(int engine) {
        std::lock_guard lock(mutex_);
        return formats_[engine];
    }

private:
    static sockaddr_in local(int port) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<std::uint16_t>(port));
        return address;
    }

    // Where one engine sends to, in the other's place.
    struct End {
        End() : socket(::socket(AF_INET, SOCK_DGRAM, 0)) {
            sockaddr_in address = local(0);
            socklen_t length = sizeof address;
            const timeval wait{0, 1000};
            setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
            bind(socket, reinterpret_cast<const sockaddr*>(&address), length);
            getsockname(socket, reinterpret_cast<sockaddr*>(&address), &length);
            port = ntohs(address.sin_port);
        }

        int socket;
        int port = 0;
        std::atomic<int> engine = 0;
    };

    void pass() {
        std::array<unsigned char, 2048> packet;
        while (going_) {
            for (int engine : {0, 1}) {
                const auto size = recv(ends_[engine].socket, packet.data(), packet.size(), 0);
                if (size < 2) continue;
                // Those of the video section come too, once WebRTC tries how fast the link is.
                const int format = packet[1] & 0x7f;
                if (packet[0] >> 6 == 2 && (format == 63 || format == 111)) {
                    std::lock_guard lock(mutex_);
                    formats_[engine].insert(format);
                    const auto now = std::chrono::steady_clock::now();
                    const std::uint32_t time = std::uint32_t(packet[4]) << 24 | packet[5] << 16 |
                                               packet[6] << 8 | packet[7];
                    if (auto& last = last_[engine]) {
                        const auto told = std::chrono::milliseconds(int32_t(time - last->time) / 48);
                        delays_[engine] = std::max(
                            delays_[engine],
                            std::chrono::duration_cast<std::chrono::milliseconds>(now - last->at) -
                                told);
                    }
                    last_[engine] = {now, time};
                }
                const sockaddr_in to = local(ends_[1 - engine].engine);
                sendto(ends_[1 - engine].socket, packet.data(), static_cast<std::size_t>(size), 0,
                       reinterpret_cast<const sockaddr*>(&to), sizeof to);
            }
        }
    }

    std::array<End, 2> ends_;
    std::mutex mutex_;
    std::array<std::set<int>, 2> formats_;
    struct Packet {
        std::chrono::steady_clock::time_point at;
        std::uint32_t time;
    };
    std::array<std::optional<Packet>, 2> last_;
    std::array<std::chrono::milliseconds, 2> delays_{};
    std::atomic<bool> going_ = true;
    std::thread thread_;
};

// 63 is the format whose packets carry the one before too, 111 Opus alone.
TEST(WebRTCCallEngine, eachSoundPacketCarriesTheOneBefore) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    const std::string opusFirst = "SAVPF 111 63 ";
    Between between;
    const std::string offer = alice.offer("to-bob");
    EXPECT_NE(offer.find(opusFirst), std::string::npos);
    EXPECT_NE(offer.find("a=rtpmap:63 red/48000/2"), std::string::npos);
    const std::string answer = bob.answer("to-alice", between.from(0, offer));
    // What the other device sends stays its own choice.
    EXPECT_NE(answer.find(opusFirst), std::string::npos);
    alice.accept(between.from(1, answer), "to-bob");
    const auto heard = [](WebRTCCallEngine& engine, const std::string& link) {
        return engine.sound(link).value_or(CallSound{}).packets;
    };
    EXPECT_TRUE(until([&] { return heard(bob, "to-alice") > 20 && heard(alice, "to-bob") > 20; }));
    EXPECT_EQ(between.formats(0), std::set<int>{63});
    EXPECT_EQ(between.formats(1), std::set<int>{63});
    alice.stop();
    bob.stop();
}

// The other end would put off all that comes after a pause by the length of it.
TEST(WebRTCCallEngine, aPauseInTheSoundIsNoDelayForTheOtherEnd) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    Between between;
    const std::string offer = between.from(0, alice.offer("to-bob"));
    alice.accept(between.from(1, bob.answer("to-alice", offer)), "to-bob");
    const auto packets = [&] { return bob.sound("to-alice").value_or(CallSound{}).packets; };
    for (const bool byKey : {true, false}) {
        SCOPED_TRACE(byKey);
        EXPECT_TRUE(until([&] { return packets() > 20; }));
        byKey ? alice.setTalking(false, 200ms) : alice.setMuted(true);
        std::this_thread::sleep_for(1200ms);
        const auto before = packets();
        byKey ? alice.setTalking(true, 200ms) : alice.setMuted(false);
        EXPECT_TRUE(until([&] { return packets() > before + 20; }));
        EXPECT_LT(between.longestDelay(0), 400ms);
    }
    alice.stop();
    bob.stop();
}

// A browser that cannot read the doubled packets gets single ones.
TEST(WebRTCCallEngine, anEndThatNamesNoDoubledSoundGetsOpusAlone) {
    WebRTCCallEngine alice(testOptions());
    WebRTCCallEngine bob(testOptions());
    alice.start();
    bob.start();
    const auto without = [](std::string description) {
        description = std::regex_replace(description, std::regex("SAVPF 111 63 "), "SAVPF 111 ");
        return std::regex_replace(description, std::regex("a=[a-z]+:63 [^\r\n]*\r\n"), "");
    };
    Between between;
    const std::string offer = without(between.from(0, alice.offer("to-bob")));
    const std::string answer = bob.answer("to-alice", offer);
    EXPECT_EQ(answer.find("red/48000"), std::string::npos);
    alice.accept(between.from(1, answer), "to-bob");
    EXPECT_TRUE(until([&] {
        return bob.sound("to-alice").value_or(CallSound{}).packets > 20 &&
               alice.sound("to-bob").value_or(CallSound{}).packets > 20;
    }));
    EXPECT_EQ(between.formats(0), std::set<int>{111});
    EXPECT_EQ(between.formats(1), std::set<int>{111});
    alice.stop();
    bob.stop();
}

// The offer waits for a STUN server, a socket here that never answers. Its link goes on being made
// after the call has ended, and into the next one.
TEST(WebRTCCallEngine, noDeviceStaysOpenAfterACallEndedAsItsLinkIsMade) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    const int server = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_EQ(bind(server, reinterpret_cast<const sockaddr*>(&address), length), 0);
    ASSERT_EQ(getsockname(server, reinterpret_cast<sockaddr*>(&address), &length), 0);
    auto options = testOptions();
    options.gatheringTimeout = 3s;
    options.stunServers = {"stun:127.0.0.1:" + std::to_string(ntohs(address.sin_port))};
    WebRTCCallEngine alice(options);
    const auto isRecording = [&] { return alice.usedDevices().microphone.has_value(); };
    alice.start();
    std::atomic<bool> isMade = false;
    const auto offer = [&](const std::string& link) {
        return std::thread([&alice, &isMade, link] {
            try {
                alice.offer(link);
            } catch (const std::exception&) {
            }
            isMade = true;
        });
    };
    std::thread making = offer("to-bob");
    EXPECT_TRUE(until(isRecording));
    alice.stop();
    EXPECT_FALSE(isMade);
    EXPECT_EQ(alice.usedDevices(), WebRTCCallEngine::UsedDevices());

    alice.start();
    std::thread next = offer("to-carol");
    EXPECT_TRUE(until(isRecording));
    EXPECT_FALSE(isMade);
    making.join();
    EXPECT_TRUE(isRecording());
    alice.stop();
    next.join();
    close(server);
}
#endif

// Three accounts, each with the room over a real engine, the group a table in memory. All join
// at the same moment, so offers cross, and every device still ends up linked to both others.
TEST(WebRTCCallEngine, threeDevicesFormAMesh) {
    auto hub = std::make_shared<test::FakeGroupHub>();
    const std::vector<std::string> names{"alice", "bob", "carol"};
    std::vector<std::unique_ptr<VoiceRoom>> rooms;
    for (const auto& name : names) {
        auto service = std::make_shared<test::FakeChatService>();
        service->setMembers(names, "group");
        service->setHub(hub);
        hub->add(service, name);
        rooms.push_back(std::make_unique<VoiceRoom>(test::testAccount(name), service,
                                                    std::make_shared<WebRTCCallEngine>(testOptions())));
    }

    std::vector<std::thread> joining;
    for (auto& room : rooms) joining.emplace_back([&room] { room->join("group"); });
    for (auto& thread : joining) thread.join();

    for (std::size_t i = 0; i < rooms.size(); ++i) {
        EXPECT_EQ(rooms[i]->state().joinedGroupId, std::optional<std::string>("group"));
        EXPECT_TRUE(until([&] {
            const auto state = rooms[i]->state();
            return state.participants.size() == 2 &&
                   state.participants[0].link == CallLinkState::connected &&
                   state.participants[1].link == CallLinkState::connected;
        })) << names[i];
        std::set<std::string> others;
        for (const auto& participant : rooms[i]->state().participants)
            others.insert(participant.id.accountId);
        std::set<std::string> expected(names.begin(), names.end());
        expected.erase(names[i]);
        EXPECT_EQ(others, expected);
    }

    rooms[2]->leave();
    EXPECT_TRUE(until([&] {
        return rooms[0]->state().participants.size() == 1 &&
               rooms[1]->state().participants.size() == 1;
    }));
    EXPECT_EQ(rooms[0]->state().participants.front().link, CallLinkState::connected);
}

}  // namespace
}  // namespace kannu
