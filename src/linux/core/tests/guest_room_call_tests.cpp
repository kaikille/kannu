#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <ostream>
#include <set>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "fake_call_engine.h"
#include "fake_guest_room_transport.h"
#include "fake_uptime.h"
#include "gate.h"
#include "guest_test_rooms.h"
#include "kannu/guest_room_call.h"
#include "pause_watch.h"
#include "tasks.h"

// A guest room's rules against a fake engine and a relay in memory, as GuestRoomTests.swift has
// them. The device under test has the key made from 2; the other devices are played by the
// test. Of their keys the one made from 1 ranks lowest, then 2, then 3.
namespace kannu {

void PrintTo(const GuestSignal& signal, std::ostream* out) {
    static const char* const names[] = {"join", "leave", "offer", "answer", "remove", "mute", "end"};
    *out << names[static_cast<int>(signal.type)];
    if (!signal.name.empty()) *out << " " << signal.name;
    if (!signal.to.empty()) *out << " to " << signal.to.substr(0, 8) << " " << signal.link;
    if (!signal.sdp.empty()) *out << " " << signal.sdp;
    if (!signal.device.empty()) *out << " " << signal.device.substr(0, 8);
    if (signal.type == GuestSignal::Type::mute)
        *out << (signal.on ? " on" : " off") << " at " << signal.at;
}

namespace {

using namespace std::chrono_literals;
using test::FakeCallEngine;
using test::FakeGuestRelay;
using test::FakeGuestRoomTransport;
using test::guestNow;
using test::hostedRoom;
using test::numberedKey;
using test::visitedRoom;
using Role = GuestRoomCall::Role;
using Ending = GuestRoomCall::Ending;
using Type = GuestSignal::Type;
using States = std::vector<CallLinkState>;
using Signals = std::vector<GuestSignal>;

// The clock of every device in these tests, in milliseconds, as a mute's moment is written.
constexpr std::int64_t nowMs = guestNow * 1000;

bool eventually(const std::function<bool()>& condition) {
    for (int i = 0; i < 6000; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return condition();
}

// Lets everything already delivered be handled, before a test claims nothing happened.
void settle() { std::this_thread::sleep_for(40ms); }

std::string keyOf(unsigned number) { return numberedKey(number).publicKey(); }

GuestRoomCall::Timing timing(std::chrono::milliseconds connectTimeout = 30s,
                             std::chrono::milliseconds hostlessTimeout = 30s) {
    return {.maxEventAge = 60s, .connectTimeout = connectTimeout,
            .hostlessTimeout = hostlessTimeout};
}

// Answers a guest that goes on after it was put out each time, for a test that counts the events
// a host answers.
GuestRoomCall::Timing answeringAll() {
    auto out = timing();
    out.answerPause = 0ms;
    return out;
}

// A device the test plays: it says what the test tells it to.
struct Other {
    Other(unsigned number, std::shared_ptr<FakeGuestRelay> relay, bool host = false)
        : key(numberedKey(number)), relay(std::move(relay)) {
        if (host) proof = hostedRoom().hostProof(key.publicKey());
    }

    std::string id() const { return key.publicKey(); }

    // At a moment in seconds since 1970.
    void say(const GuestSignal& signal, std::int64_t at = guestNow) const {
        sayWith(proof, signal, at);
    }
    void sayWith(const std::optional<GuestHostProof>& host, const GuestSignal& signal,
                 std::int64_t at = guestNow) const {
        auto event = signal.sealed(visitedRoom(), key, host, at);
        if (!event) return;
        try {
            relay->carry(*event);
        } catch (const Error&) {
        }
    }

    GuestKey key;
    std::shared_ptr<FakeGuestRelay> relay;
    std::optional<GuestHostProof> proof;
};

// One device with the room and its fakes. Its links are named from a0 on, in order, and its key
// at its first join is the numbered one; later joins get random keys.
struct Device {
    explicit Device(unsigned number = 2, std::optional<Role> role = Role::host,
                    std::shared_ptr<FakeGuestRelay> shared = std::make_shared<FakeGuestRelay>(),
                    GuestRoomCall::Timing times = timing(), bool isMaker = false)
        : relay(std::move(shared)), id(numberedKey(number).publicKey()) {
        auto ids = std::make_shared<std::atomic<std::uint64_t>>(0xa0);
        auto first = std::make_shared<std::optional<GuestKey>>(numberedKey(number));
        call = std::make_unique<GuestRoomCall>(
            engine, [relay = relay] { return std::make_shared<FakeGuestRoomTransport>(relay); },
            times, [] { return nowMs; },
            [ids] {
                char text[17];
                std::snprintf(text, sizeof text, "%016llx",
                              static_cast<unsigned long long>((*ids)++));
                return std::string(text);
            },
            [first] {
                if (!*first) return GuestKey::make();
                GuestKey key = **first;
                first->reset();
                return key;
            },
            [uptime = uptime] { return uptime->read(); });
        if (role) {
            call->join(*role == Role::host ? hostedRoom() : visitedRoom(), *role, "Device",
                       nullptr, isMaker);
            const auto joined = state();
            if (!joined.room || joined.deviceKey != id)
                throw std::runtime_error("the device did not join");
        }
    }

    GuestRoomCall::State state() const { return call->state(); }

    States links() const {
        States out;
        for (const auto& participant : state().participants) out.push_back(participant.link);
        return out;
    }

    std::optional<GuestRoomCall::Participant> participant(const std::string& device) const {
        for (const auto& participant : state().participants)
            if (participant.id == device) return participant;
        return std::nullopt;
    }

    std::vector<std::string> participantIds() const {
        std::vector<std::string> out;
        for (const auto& participant : state().participants) out.push_back(participant.id);
        return out;
    }

    // What this device sent in its first stay, in order: every signal, or those of one type,
    // once there is one.
    Signals sent(std::optional<Type> type = std::nullopt) const {
        auto read = [&] {
            Signals out;
            for (const auto& event : relay->events()) {
                if (event.pubkey != id) continue;
                auto opened = GuestSignal::open(event, visitedRoom());
                if (opened && (!type || opened->signal.type == *type))
                    out.push_back(opened->signal);
            }
            return out;
        };
        if (type) eventually([&] { return !read().empty(); });
        return read();
    }

    // How many signals of a type this device has sent so far.
    std::size_t count(Type type) const {
        std::size_t out = 0;
        for (const auto& signal : sent())
            if (signal.type == type) ++out;
        return out;
    }

    // Whether it says its join that many times, which its room has taken note of by then.
    bool saysJoins(std::size_t count) const {
        const bool says = eventually([&] { return this->count(Type::join) == count; });
        uptime->pass(0s);
        return says;
    }

    // What the engine calls
    std::optional<std::string> engineLink(const std::string& peer) const {
        const std::string prefix = "offer:";
        auto find = [&]() -> std::optional<std::string> {
            for (const auto& signal : sent())
                if (signal.type == Type::offer && signal.to == peer &&
                    signal.sdp.starts_with(prefix))
                    return signal.sdp.substr(prefix.size());
            return std::nullopt;
        };
        eventually([&] { return find().has_value(); });
        return find();
    }

    std::shared_ptr<FakeGuestRelay> relay;
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<test::FakeUptime> uptime = std::make_shared<test::FakeUptime>();
    // The key of the device's first stay in the room.
    std::string id;
    std::unique_ptr<GuestRoomCall> call;
};

TEST(GuestRoomCall, theKeysRankAsTheTestsAssume) {
    EXPECT_LT(keyOf(1), keyOf(2));
    EXPECT_LT(keyOf(2), keyOf(3));
}

TEST(GuestRoomCall, aDeviceInTheRoomOffersToTheOneThatJoins) {
    Device device;
    EXPECT_EQ(device.sent(), Signals{GuestSignal::join("Device")});
    EXPECT_EQ(device.engine->startCount(), 1);
    EXPECT_EQ(device.state().role, Role::host);
    // The relay hands the device its own join back, which starts nothing.
    settle();
    EXPECT_TRUE(device.engine->offered().empty());

    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Random"));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    EXPECT_EQ(offers[0].to, guest.id());
    ASSERT_EQ(device.engine->offered().size(), 1u);
    const std::string engineLink = device.engine->offered().front();
    EXPECT_EQ(offers[0].sdp, "offer:" + engineLink);
    // The offer carries the name, so a device that joins after this one learns it.
    EXPECT_EQ(offers[0].name, "Device");
    EXPECT_EQ(device.links(), States{CallLinkState::connecting});
    EXPECT_EQ(device.state().participants.front().name, "Random");
    EXPECT_FALSE(device.state().participants.front().isHost);

    guest.say(GuestSignal::answer(device.id, offers[0].link, "the guest's answer"));
    ASSERT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));
    EXPECT_EQ(device.engine->accepted().front().second, "the guest's answer");
    device.engine->report(CallLinkState::connected, engineLink);
    EXPECT_TRUE(eventually([&] { return device.links() == States{CallLinkState::connected}; }));

    // Every event of a host carries the proof that it holds the room's key.
    for (const auto& event : device.relay->events()) {
        if (event.pubkey != device.id) continue;
        const auto opened = GuestSignal::open(event, visitedRoom());
        ASSERT_TRUE(opened && opened->host);
        EXPECT_TRUE(visitedRoom().isHost(*opened->host, device.id));
    }
}

TEST(GuestRoomCall, theDeviceThatJoinsAnswersAnOffer) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::offer(device.id, "00000000000000f1", "the host's offer"));
    const auto answers = device.sent(Type::answer);
    ASSERT_EQ(answers.size(), 1u);
    ASSERT_EQ(device.engine->answered().size(), 1u);
    const std::string engineLink = device.engine->answered().front().first;
    EXPECT_EQ(answers[0], GuestSignal::answer(host.id(), "00000000000000f1",
                                              "answer:" + engineLink, "Device"));
    EXPECT_EQ(device.engine->answered().front().second, "the host's offer");
    EXPECT_TRUE(device.engine->offered().empty());
    ASSERT_EQ(device.state().participants.size(), 1u);
    EXPECT_TRUE(device.state().participants.front().isHost);
    // A guest's events carry no proof.
    for (const auto& event : device.relay->events()) {
        if (event.pubkey != device.id) continue;
        const auto opened = GuestSignal::open(event, visitedRoom());
        ASSERT_TRUE(opened);
        EXPECT_FALSE(opened->host);
    }

    // An offer for another device is not this device's to answer.
    host.say(GuestSignal::offer(keyOf(3), "00000000000000f2", "for another"));
    settle();
    EXPECT_EQ(device.engine->answered().size(), 1u);
}

TEST(GuestRoomCall, aDeviceLearnsTheNameOfOneItJoinedAfterFromItsOffer) {
    // The host's join went out before this device listened, so only its offer arrives.
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::offer(device.id, "00000000000000f1", "the host's offer", "Alice"));
    ASSERT_EQ(device.state().participants.size(), 1u);
    EXPECT_EQ(device.state().participants.front().name, "Alice");

    // An offer without a name, from an app built before 2026-12-23, leaves the name the device
    // has.
    host.say(GuestSignal::offer(device.id, "00000000000000f2", "anew"));
    settle();
    ASSERT_EQ(device.state().participants.size(), 1u);
    EXPECT_EQ(device.state().participants.front().name, "Alice");
}

TEST(GuestRoomCall, aDeviceLearnsTheNameOfOneThatAnswersItsOffer) {
    // The device heard no join of the host's, so it offers first and gets no offer back.
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::mute(keyOf(5), true, nowMs));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    const auto name = [&] { return device.participant(host.id())->name; };
    EXPECT_EQ(name(), std::nullopt);
    // An answer without a name, from an app built before 2026-12-23, still links.
    host.say(GuestSignal::answer(device.id, offers[0].link, "the host's answer"));
    ASSERT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));
    EXPECT_EQ(name(), std::nullopt);

    // The newest name stands, also from an answer to another device.
    host.say(GuestSignal::answer(device.id, offers[0].link, "again", "Alice"));
    EXPECT_EQ(name(), "Alice");
    host.say(GuestSignal::answer(keyOf(3), "00000000000000f1", "for another", "Alicia"));
    EXPECT_EQ(name(), "Alicia");
    host.say(GuestSignal::answer(keyOf(3), "00000000000000f1", "for another"));
    EXPECT_EQ(name(), "Alicia");
    settle();
    EXPECT_EQ(device.engine->accepted().size(), 1u);
    EXPECT_EQ(device.engine->offered().size(), 1u);
}

TEST(GuestRoomCall, aNameThatShowsNothingCountsAsNone) {
    Device device(2, std::nullopt);
    device.call->join(visitedRoom(), Role::guest, " My\nname ");
    EXPECT_EQ(device.sent(Type::join).at(0).name, "My name");

    Other other(3, device.relay);
    const auto name = [&] { return device.participant(other.id())->name; };
    other.say(GuestSignal::join(" \n\xe2\x80\x8b"));
    ASSERT_TRUE(device.participant(other.id()));
    EXPECT_EQ(name(), std::nullopt);
    other.say(GuestSignal::join("Tall\n\n\nname"));
    EXPECT_EQ(name(), "Tall name");
    // It takes no known name away, from a join either.
    other.say(GuestSignal::join("\n"));
    EXPECT_EQ(name(), "Tall name");
}

TEST(GuestRoomCall, whenBothOfferTheOfferOfTheLowerKeyStands) {
    // The device ranks below the other: its offer stands and the other's is dropped.
    Device device;
    Other higher(3, device.relay);
    higher.say(GuestSignal::join("Higher"));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    higher.say(GuestSignal::offer(device.id, "00000000000000f1", "crossing"));
    settle();
    EXPECT_TRUE(device.engine->answered().empty());
    EXPECT_TRUE(device.engine->closed().empty());
    higher.say(GuestSignal::answer(device.id, offers[0].link, "the answer"));
    EXPECT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));

    // The device ranks above the other: it drops its own offer and answers.
    Device second;
    Other lower(1, second.relay);
    lower.say(GuestSignal::join("Lower"));
    const auto stale = second.sent(Type::offer);
    ASSERT_EQ(stale.size(), 1u);
    ASSERT_EQ(second.engine->offered().size(), 1u);
    const std::string dropped = second.engine->offered().front();
    lower.say(GuestSignal::offer(second.id, "00000000000000f2", "crossing"));
    const auto answers = second.sent(Type::answer);
    ASSERT_EQ(answers.size(), 1u);
    EXPECT_EQ(answers[0].to, lower.id());
    EXPECT_EQ(answers[0].link, "00000000000000f2");
    EXPECT_TRUE(eventually([&] { return second.engine->closed() == std::vector{dropped}; }));
    EXPECT_EQ(second.state().participants.size(), 1u);

    // An answer to the offer it dropped changes nothing.
    lower.say(GuestSignal::answer(second.id, stale[0].link, "late"));
    settle();
    EXPECT_TRUE(second.engine->accepted().empty());
}

TEST(GuestRoomCall, anOlderOfferThatComesAfterTheAnswerReplacesNoLinkThatLives) {
    // The other gave its offer up and answered, and a relay hands over the answer first.
    Device device;
    Other higher(3, device.relay);
    higher.say(GuestSignal::join("Higher"));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    ASSERT_EQ(device.engine->offered().size(), 1u);
    const std::string link = device.engine->offered().front();
    higher.say(GuestSignal::answer(device.id, offers[0].link, "the answer"));
    ASSERT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));
    higher.say(GuestSignal::offer(device.id, "00000000000000f1", "given up"));
    settle();
    EXPECT_TRUE(device.engine->answered().empty());
    EXPECT_TRUE(device.engine->closed().empty());

    // Once the link lost its packets, an offer is for a new one.
    device.engine->report(CallLinkState::connected, link);
    device.engine->report(CallLinkState::connecting, link);
    higher.say(GuestSignal::offer(device.id, "00000000000000f2", "again"));
    EXPECT_TRUE(eventually([&] { return device.engine->answered().size() == 1; }));
    EXPECT_TRUE(eventually([&] { return device.engine->closed() == std::vector{link}; }));
}

TEST(GuestRoomCall, anOfferSentAfterTheAnswerReplacesALinkThatStillReadsAsConnected) {
    // The device slept, and the other lost its end of the link meanwhile. The clock stands still in
    // these tests, so the answer is as old as the sleep was long.
    Device device(2, Role::guest);
    Other higher(3, device.relay);
    higher.say(GuestSignal::join("Higher"));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    ASSERT_EQ(device.engine->offered().size(), 1u);
    const std::string link = device.engine->offered().front();
    higher.say(GuestSignal::answer(device.id, offers[0].link, "the answer"), guestNow - 50);
    ASSERT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));
    device.engine->report(CallLinkState::connected, link);
    ASSERT_TRUE(eventually([&] { return device.links() == States{CallLinkState::connected}; }));
    higher.say(GuestSignal::offer(device.id, "00000000000000f1", "anew"));
    ASSERT_TRUE(eventually([&] { return device.engine->answered().size() == 1; }));
    EXPECT_EQ(device.engine->answered().front().second, "anew");
    EXPECT_TRUE(eventually([&] { return device.engine->closed() == std::vector{link}; }));
}

TEST(GuestRoomCall, aHostIsTheDeviceThatProvesIt) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::join("Alice"));
    ASSERT_TRUE(eventually([&] {
        const auto participants = device.state().participants;
        return participants.size() == 1 && participants.front().isHost;
    }));

    // No proof, a proof made for another device, a true signature by another key, and the
    // room's key named over that signature.
    Other stranger(3, device.relay);
    const GuestKey otherKey = GuestKey::make();
    const auto message = GuestRoom::hostMessage(hostedRoom().id, stranger.id());
    ASSERT_TRUE(message);
    const std::string signature = guest_crypto::hex(*otherKey.signature(*message));
    const std::vector<std::optional<GuestHostProof>> forgeries = {
        std::nullopt,
        hostedRoom().hostProof(host.id()),
        GuestHostProof{otherKey.publicKey(), signature},
        GuestHostProof{hostedRoom().key->publicKey(), signature},
    };
    for (const auto& forged : forgeries) {
        stranger.sayWith(forged, GuestSignal::join("Alice"));
        stranger.sayWith(forged, GuestSignal::mute(device.id, true, nowMs));
        stranger.sayWith(forged, GuestSignal::remove(device.id));
        stranger.sayWith(forged, GuestSignal::end());
    }
    settle();
    EXPECT_TRUE(device.state().room);
    EXPECT_FALSE(device.state().isSilenced);
    EXPECT_FALSE(device.state().ending);
    ASSERT_TRUE(device.participant(stranger.id()));
    EXPECT_FALSE(device.participant(stranger.id())->isHost);
    EXPECT_TRUE(device.participant(host.id())->isHost);
}

TEST(GuestRoomCall, aHostPutsAGuestOutAndNobodyElseDoes) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), answeringAll());
    Other guest(3, device.relay);
    Other stranger(4, device.relay);
    Other host(1, device.relay, true);
    guest.say(GuestSignal::join("Guest"));
    stranger.say(GuestSignal::join("Stranger"));
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 3; }));
    const auto toGuest = device.engineLink(guest.id());
    ASSERT_TRUE(toGuest);

    // A guest removes nobody, and nobody removes a host.
    stranger.say(GuestSignal::remove(guest.id()));
    host.say(GuestSignal::remove(device.id));
    stranger.say(GuestSignal::remove(host.id()));
    settle();
    EXPECT_EQ(device.state().participants.size(), 3u);
    EXPECT_TRUE(device.state().room);
    EXPECT_TRUE(device.engine->closed().empty());

    host.say(GuestSignal::remove(guest.id()));
    EXPECT_TRUE(eventually([&] { return device.engine->closed() == std::vector{*toGuest}; }));
    EXPECT_FALSE(device.participant(guest.id()));

    // Nothing the removed device sends is acted on from then on, but that a host says again that it
    // is out. A leave needs no such answer, nor does an event from another time.
    EXPECT_EQ(device.count(Type::remove), 0u);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 1; }));
    guest.say(GuestSignal::offer(device.id, "00000000000000f1", "again"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 2; }));
    guest.say(GuestSignal::join("Guest"), guestNow - 121);
    guest.say(GuestSignal::leave());
    settle();
    EXPECT_EQ(device.sent(Type::remove), Signals(2, GuestSignal::remove(guest.id())));
    EXPECT_TRUE(device.engine->answered().empty());
    EXPECT_EQ(device.engine->offered().size(), 3u);
    EXPECT_EQ(device.state().participants.size(), 2u);

    // The device, a host, puts the other guest out itself.
    const auto toStranger = device.engineLink(stranger.id());
    ASSERT_TRUE(toStranger);
    device.call->remove(stranger.id());
    EXPECT_EQ(device.sent().back(), GuestSignal::remove(stranger.id()));
    EXPECT_EQ(device.count(Type::remove), 3u);
    EXPECT_TRUE(eventually([&] {
        const auto closed = device.engine->closed();
        return std::find(closed.begin(), closed.end(), *toStranger) != closed.end();
    }));
    EXPECT_EQ(device.participantIds(), std::vector{host.id()});
    // Never a host.
    device.call->remove(host.id());
    EXPECT_EQ(device.count(Type::remove), 3u);
    EXPECT_EQ(device.participantIds(), std::vector{host.id()});
    // One put out before it proved to be a host stays out, and no host says so again.
    Other(4, device.relay, true).say(GuestSignal::join("Stranger"));
    settle();
    EXPECT_EQ(device.count(Type::remove), 3u);
    EXPECT_EQ(device.participantIds(), std::vector{host.id()});
}

TEST(GuestRoomCall, aRemovedDeviceLeavesAndSaysSo) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 1; }));
    host.say(GuestSignal::remove(device.id));
    ASSERT_TRUE(eventually([&] { return !device.state().room; }));
    EXPECT_EQ(device.state().ending, Ending::removed);
    EXPECT_TRUE(device.state().participants.empty());
    EXPECT_TRUE(eventually([&] { return device.engine->stopCount() == 1; }));
    EXPECT_EQ(device.count(Type::leave), 0u);
    EXPECT_TRUE(eventually([&] { return device.relay->subscriberCount() == 0; }));

    // It may join anew, as another device.
    device.call->join(visitedRoom(), Role::guest, "Device");
    EXPECT_TRUE(device.state().room);
    EXPECT_FALSE(device.state().ending);
}

TEST(GuestRoomCall, aHostSilencesAGuestAndNobodyElseDoes) {
    Device device;
    Other guest(3, device.relay);
    Other stranger(4, device.relay);
    Other host(1, device.relay, true);
    guest.say(GuestSignal::join("Guest"));
    stranger.say(GuestSignal::join("Stranger"));
    host.say(GuestSignal::join("Host"));
    const auto toGuest = device.engineLink(guest.id());
    const auto toStranger = device.engineLink(stranger.id());
    const auto toHost = device.engineLink(host.id());
    ASSERT_TRUE(toGuest && toStranger && toHost);

    stranger.say(GuestSignal::mute(guest.id(), true, nowMs));
    host.say(GuestSignal::mute(device.id, true, nowMs));
    stranger.say(GuestSignal::mute(host.id(), true, nowMs));
    guest.sayWith(hostedRoom().hostProof(host.id()), GuestSignal::mute(host.id(), true, nowMs));
    settle();
    for (const auto& link : {*toGuest, *toStranger, *toHost})
        EXPECT_TRUE(device.engine->isPlaying(link)) << link;
    EXPECT_FALSE(device.state().isSilenced);
    for (const auto& participant : device.state().participants)
        EXPECT_FALSE(participant.isSilenced) << participant.id;

    host.say(GuestSignal::mute(guest.id(), true, nowMs + 1));
    EXPECT_TRUE(eventually([&] { return !device.engine->isPlaying(*toGuest); }));
    EXPECT_TRUE(device.participant(guest.id())->isSilenced);
    EXPECT_TRUE(device.engine->isPlaying(*toStranger));
    // The link stays.
    EXPECT_TRUE(device.engine->closed().empty());
    host.say(GuestSignal::mute(guest.id(), false, nowMs + 2));
    EXPECT_TRUE(eventually([&] { return device.engine->isPlaying(*toGuest); }));
    EXPECT_FALSE(device.participant(guest.id())->isSilenced);

    // The device, a host, does it itself, and never to a host. Its decision comes after the
    // one it holds.
    device.call->setSilenced(true, guest.id());
    EXPECT_EQ(device.sent(Type::mute), Signals{GuestSignal::mute(guest.id(), true, nowMs + 3)});
    EXPECT_TRUE(eventually([&] { return !device.engine->isPlaying(*toGuest); }));
    device.call->setSilenced(true, host.id());
    settle();
    EXPECT_EQ(device.count(Type::mute), 1u);
    EXPECT_TRUE(device.engine->isPlaying(*toHost));

    // A link to a silenced device that is opened anew plays nothing either.
    std::string link;
    for (const auto& signal : device.sent(Type::offer))
        if (signal.to == guest.id()) link = signal.link;
    ASSERT_FALSE(link.empty());
    guest.say(GuestSignal::answer(device.id, link, "the answer"));
    ASSERT_TRUE(eventually([&] { return device.engine->accepted().size() == 1; }));
    device.engine->report(CallLinkState::failed, *toGuest);
    guest.say(GuestSignal::offer(device.id, "00000000000000f1", "anew"));
    ASSERT_TRUE(eventually([&] { return device.engine->answered().size() == 1; }));
    const std::string anew = device.engine->answered().front().first;
    EXPECT_TRUE(eventually([&] { return !device.engine->isPlaying(anew); }));
}

TEST(GuestRoomCall, aSilencedGuestIsToldSo) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    host.say(GuestSignal::mute(device.id, true, nowMs));
    EXPECT_TRUE(eventually([&] { return device.state().isSilenced; }));
    host.say(GuestSignal::mute(device.id, false, nowMs + 1));
    EXPECT_TRUE(eventually([&] { return !device.state().isSilenced; }));
    // A guest silences and removes nobody.
    device.call->setSilenced(true, keyOf(3));
    device.call->remove(keyOf(3));
    device.call->end();
    settle();
    EXPECT_EQ(device.count(Type::mute), 0u);
    EXPECT_EQ(device.count(Type::remove), 0u);
    EXPECT_EQ(device.count(Type::end), 0u);
    EXPECT_TRUE(device.state().room);
}

TEST(GuestRoomCall, aHostEndsTheRoomAndNobodyElseDoes) {
    Device device(2, Role::guest);
    Other stranger(3, device.relay);
    Other host(1, device.relay, true);
    host.say(GuestSignal::join("Host"));
    stranger.say(GuestSignal::end());
    settle();
    EXPECT_TRUE(device.state().room);

    host.say(GuestSignal::end());
    ASSERT_TRUE(eventually([&] { return !device.state().room; }));
    EXPECT_EQ(device.state().ending, Ending::ended);
    EXPECT_TRUE(eventually([&] { return device.engine->stopCount() == 1; }));
    EXPECT_EQ(device.count(Type::leave), 0u);
    // It takes no further event of the room.
    EXPECT_TRUE(eventually([&] { return device.relay->subscriberCount() == 0; }));
    host.say(GuestSignal::offer(device.id, "00000000000000f1", "after the end"));
    settle();
    EXPECT_TRUE(device.engine->answered().empty());
}

TEST(GuestRoomCall, theLastHostEndsTheRoomWhenItLeaves) {
    // Alone with a guest, the leave of the host that made the room is an end, at once.
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(), true);
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    EXPECT_TRUE(device.call->leave());
    EXPECT_EQ(device.sent().back(), GuestSignal::end());
    EXPECT_EQ(device.count(Type::leave), 0u);
    EXPECT_FALSE(device.state().room);
    EXPECT_FALSE(device.state().ending);
    EXPECT_EQ(device.engine->stopCount(), 1);

    // With another host in the room it only leaves, also with one it cannot reach.
    for (const bool isReached : {true, false}) {
        Device second(2, Role::host, std::make_shared<FakeGuestRelay>(),
                      timing(isReached ? 30000ms : 30ms), true);
        Other(1, second.relay, true).say(GuestSignal::join("Host"));
        ASSERT_TRUE(eventually([&] {
            return second.links() ==
                   States{isReached ? CallLinkState::connecting : CallLinkState::failed};
        }));
        EXPECT_FALSE(second.call->leave());
        EXPECT_EQ(second.sent().back(), GuestSignal::leave());
        EXPECT_EQ(second.count(Type::end), 0u);
    }

    // One whose link was lost is in the room no more once it had the time to say otherwise, until
    // its next event.
    auto times = timing();
    times.pauseCheck = 5ms;
    for (const bool isBack : {false, true}) {
        Device third(2, Role::host, std::make_shared<FakeGuestRelay>(), times, true);
        Other lost(1, third.relay, true);
        lost.say(GuestSignal::join("Host"));
        const auto link = third.engineLink(lost.id());
        ASSERT_TRUE(link);
        third.engine->report(CallLinkState::connected, *link);
        ASSERT_TRUE(eventually([&] { return third.links() == States{CallLinkState::connected}; }));
        third.engine->report(CallLinkState::failed, *link);
        ASSERT_TRUE(third.saysJoins(2));
        third.uptime->pass(30s);
        ASSERT_EQ(third.links(), States{CallLinkState::failed});
        if (isBack) {
            lost.say(GuestSignal::answer(keyOf(4), "00000000000000f1", "for another", "Back"));
            ASSERT_TRUE(eventually([&] { return third.participant(lost.id())->name == "Back"; }));
        }
        EXPECT_EQ(third.call->leave(), !isBack);
    }

    // So is one that left, whatever of its arrives late.
    Device sixth(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(), true);
    Other gone(1, sixth.relay, true);
    gone.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return sixth.state().participants.size() == 1; }));
    gone.say(GuestSignal::leave());
    gone.say(GuestSignal::offer(keyOf(4), "00000000000000f1", "late"));
    settle();
    EXPECT_TRUE(sixth.call->leave());

    // A host for whom there is no place is in the room.
    Device full(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(), true);
    for (unsigned number = 10; number < 18; ++number)
        Other(number, full.relay).say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return full.engine->offered().size() == 8; }));
    Other(1, full.relay, true).say(GuestSignal::join("Host"));
    settle();
    EXPECT_FALSE(full.call->leave());

    // Ending says end whoever is there, and a guest only ever leaves.
    Device fourth;
    Other(1, fourth.relay, true).say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return fourth.state().participants.size() == 1; }));
    fourth.call->end();
    EXPECT_EQ(fourth.sent().back(), GuestSignal::end());
    Device fifth(2, Role::guest);
    EXPECT_FALSE(fifth.call->leave());
    EXPECT_EQ(fifth.sent().back(), GuestSignal::leave());
}

TEST(GuestRoomCall, aHostThatCannotKnowItIsTheLastOnlyLeaves) {
    // Just joined, with nothing heard yet of a host that is there.
    Device device;
    EXPECT_FALSE(device.call->leave());
    EXPECT_EQ(device.sent().back(), GuestSignal::leave());
    EXPECT_EQ(device.count(Type::end), 0u);

    // Alone for as long as a link may take, also after a stay in which it knew another host.
    auto times = timing(60ms);
    times.pauseCheck = 5ms;
    Device patient(2, Role::host, std::make_shared<FakeGuestRelay>(), times);
    patient.uptime->pass(1s);
    EXPECT_TRUE(patient.call->leave());
    EXPECT_EQ(patient.sent().back(), GuestSignal::end());
    patient.call->join(hostedRoom(), Role::host, "Device");
    Other(1, patient.relay, true).say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return patient.links() == States{CallLinkState::failed}; }));
    patient.uptime->pass(1s);
    EXPECT_FALSE(patient.call->leave());
    patient.call->join(hostedRoom(), Role::host, "Device");
    patient.uptime->pass(1s);
    EXPECT_TRUE(patient.call->leave());

    // Its only fellow host left before it: there may be another it has not heard of yet.
    Device second(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(), true);
    Other host(1, second.relay, true);
    // The maker that comes again is as any other host.
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return second.engine->offered().size() == 1; }));
    second.call->leave();
    second.call->join(hostedRoom(), Role::host, "Device");
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return second.engine->offered().size() == 2; }));
    second.engine->report(CallLinkState::connected, second.engine->offered().back());
    ASSERT_TRUE(eventually([&] { return second.links() == States{CallLinkState::connected}; }));
    host.say(GuestSignal::leave());
    ASSERT_TRUE(eventually([&] { return second.state().participants.empty(); }));
    EXPECT_FALSE(second.call->leave());
}

TEST(GuestRoomCall, aHostKnowsWhetherItsLeaveEndsTheRoom) {
    auto times = timing();
    times.pauseCheck = 5ms;
    Device device(2, std::nullopt, std::make_shared<FakeGuestRelay>(), times);
    const auto ends = [&] { return device.state().leavingEndsRoom; };
    EXPECT_FALSE(ends());
    device.relay->setHolds(true);
    std::thread joining([&] {
        device.call->join(hostedRoom(), Role::host, "Device", nullptr, true);
    });
    EXPECT_TRUE(eventually([&] { return device.relay->waitingCount() == 1; }));
    EXPECT_FALSE(ends());
    device.relay->setHolds(false);
    joining.join();
    EXPECT_TRUE(ends());

    // A guest changes nothing. Another host does, until a link to it that had connected fails and
    // it stays unheard, and again once anything arrives from it.
    Other(3, device.relay).say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    EXPECT_TRUE(ends());
    Other host(1, device.relay, true);
    host.say(GuestSignal::join("Host"));
    const auto link = device.engineLink(host.id());
    ASSERT_TRUE(link);
    EXPECT_FALSE(ends());
    device.engine->report(CallLinkState::connected, *link);
    EXPECT_FALSE(ends());
    device.engine->report(CallLinkState::failed, *link);
    EXPECT_TRUE(device.saysJoins(2));
    device.uptime->pass(29s);
    EXPECT_FALSE(ends());
    device.uptime->pass(1s);
    EXPECT_TRUE(ends());
    host.say(GuestSignal::join("Host"));
    EXPECT_FALSE(ends());
    host.say(GuestSignal::leave());
    EXPECT_TRUE(eventually(ends));
    EXPECT_TRUE(device.call->leave());
    EXPECT_FALSE(ends());

    Device guest(2, Role::guest);
    EXPECT_FALSE(guest.state().leavingEndsRoom);
}

TEST(GuestRoomCall, aHostAloneForHalfAMinuteKnowsIt) {
    // By itself, with no event and no look for a pause.
    auto times = timing(60ms);
    times.pauseCheck = 1h;
    auto relay = std::make_shared<FakeGuestRelay>();
    GuestRoomCall call(
        std::make_shared<FakeCallEngine>(),
        [relay] { return std::make_shared<FakeGuestRoomTransport>(relay); }, times);
    call.join(hostedRoom(), Role::host, "Device");
    EXPECT_TRUE(eventually([&] { return call.state().leavingEndsRoom; }));

    // The time the computer sleeps counts, though no timer runs in it.
    times = timing();
    times.pauseCheck = 5ms;
    Device sleeper(2, Role::host, std::make_shared<FakeGuestRelay>(), times);
    sleeper.uptime->pass(29s);
    EXPECT_FALSE(sleeper.state().leavingEndsRoom);
    sleeper.uptime->pass(1s);
    EXPECT_TRUE(sleeper.state().leavingEndsRoom);

    // A guest ends nothing, however long it is there.
    Device guest(2, Role::guest, std::make_shared<FakeGuestRelay>(), times);
    guest.uptime->pass(30s);
    EXPECT_TRUE(guest.state().room);
    EXPECT_FALSE(guest.state().leavingEndsRoom);
}

TEST(GuestRoomCall, theLeaveDoesWhatTheStateSaid) {
    // The time is over, and nobody was told of it yet.
    auto times = timing();
    times.pauseCheck = 1h;
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times);
    device.uptime->passed += 60'000;
    EXPECT_FALSE(device.state().leavingEndsRoom);
    EXPECT_FALSE(device.call->leave());
    EXPECT_EQ(device.sent().back(), GuestSignal::leave());

    // Another host arrives while the question is up.
    Device maker(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(), true);
    std::vector<bool> shown;
    const auto changes = maker.call->changes(
        [&](const GuestRoomCall::State& state) { shown.push_back(state.leavingEndsRoom); });
    EXPECT_TRUE(maker.state().leavingEndsRoom);
    // It has no place here, so nothing else tells of it.
    for (unsigned number = 10; number < 18; ++number)
        Other(number, maker.relay).say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return maker.engine->offered().size() == 8; }));
    settle();
    ASSERT_FALSE(shown.empty());
    EXPECT_TRUE(shown.back());
    Other(1, maker.relay, true).say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return !maker.state().leavingEndsRoom; }));
    EXPECT_FALSE(shown.back());
    EXPECT_FALSE(maker.call->leave());
    EXPECT_EQ(maker.sent().back(), GuestSignal::leave());
}

// The link of two hosts fails on one side first. That one says its join while the other still holds
// the link for alive, and does nothing with it.
TEST(GuestRoomCall, twoHostsThatLoseTheirLinkFindEachOtherAgain) {
    auto times = timing();
    times.pauseCheck = 5ms;
    auto relay = std::make_shared<FakeGuestRelay>();
    Device first(1, Role::host, relay, times, true);
    Device second(2, Role::host, relay, times);
    // The one that came second answers the offer of the first.
    const auto toSecond = first.engineLink(second.id);
    ASSERT_TRUE(toSecond);
    ASSERT_TRUE(eventually([&] { return first.engine->accepted().size() == 1; }));
    const std::string toFirst = second.engine->answered().front().first;
    // Only now, or the second hears the first offer to the guest and makes an offer of its own.
    Other guest(3, relay);
    guest.say(GuestSignal::join("Guest"));
    for (Device* device : {&first, &second})
        ASSERT_TRUE(eventually([&] { return device->links().size() == 2; }));
    first.engine->report(CallLinkState::connected, *toSecond);
    second.engine->report(CallLinkState::connected, toFirst);
    for (Device* device : {&first, &second})
        device->engine->report(CallLinkState::connected, *device->engineLink(guest.id()));

    first.engine->report(CallLinkState::failed, *toSecond);
    ASSERT_TRUE(first.saysJoins(2));
    settle();
    EXPECT_EQ(first.participant(second.id)->link, CallLinkState::failed);
    second.engine->report(CallLinkState::failed, toFirst);
    for (Device* device : {&first, &second}) {
        const std::string other = device == &first ? second.id : first.id;
        EXPECT_TRUE(eventually([&] {
            return device->participant(other)->link == CallLinkState::connecting;
        }));
        device->uptime->pass(31s);
        EXPECT_FALSE(device->state().leavingEndsRoom);
    }
    EXPECT_FALSE(first.call->leave());
}

TEST(GuestRoomCall, aHostThatLosesALinkWaitsForTheHostsThatAreThere) {
    auto times = timing();
    times.pauseCheck = 200ms;
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times, true);
    const auto ends = [&] { return device.state().leavingEndsRoom; };
    const auto meet = [&](const Other& other) {
        other.say(GuestSignal::join("Other"));
        const auto link = device.engineLink(other.id());
        if (link) device.engine->report(CallLinkState::connected, *link);
        return link.value_or("");
    };
    Other host(1, device.relay, true);
    Other guest(3, device.relay);
    Other neighbour(4, device.relay);
    const std::string toHost = meet(host);
    const std::string toGuest = meet(guest);
    const std::string toNeighbour = meet(neighbour);

    // Another host, also when its own join had its link opened anew at once, and when no relay
    // took the join at first.
    const auto offers = device.count(Type::offer);
    device.engine->report(CallLinkState::failed, toHost);
    host.say(GuestSignal::join("Other"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::offer) == offers + 1; }));
    device.engine->report(CallLinkState::connected,
                          device.sent().back().sdp.substr(std::string("offer:").size()));
    device.relay->setRefuses(true);
    device.uptime->pass(1s);
    EXPECT_EQ(device.count(Type::join), 1u);
    device.relay->setRefuses(false);
    EXPECT_TRUE(device.saysJoins(2));
    host.say(GuestSignal::leave());
    settle();
    EXPECT_FALSE(ends());
    device.uptime->pass(30s);
    EXPECT_TRUE(ends());

    // A guest only when it was the last that was connected.
    device.engine->report(CallLinkState::failed, toGuest);
    device.uptime->pass(1s);
    EXPECT_TRUE(ends());
    EXPECT_EQ(device.count(Type::join), 2u);
    device.relay->setRefuses(true);
    device.engine->report(CallLinkState::failed, toNeighbour);
    EXPECT_FALSE(ends());
    // The 30 seconds begin when a relay takes the join.
    device.uptime->pass(40s);
    EXPECT_FALSE(ends());
    device.relay->setRefuses(false);
    EXPECT_TRUE(device.saysJoins(3));
    EXPECT_FALSE(ends());
    device.uptime->pass(30s);
    EXPECT_TRUE(ends());

    // A link that never connected says nothing of the room.
    Other stranger(5, device.relay);
    stranger.say(GuestSignal::join("Other"));
    device.engine->report(CallLinkState::failed, *device.engineLink(stranger.id()));
    device.uptime->pass(1s);
    EXPECT_TRUE(ends());
    EXPECT_EQ(device.count(Type::join), 3u);

    // Nor does a guest say its join for a lost link.
    Device visitor(2, Role::guest, std::make_shared<FakeGuestRelay>(), times);
    Other there(1, visitor.relay, true);
    there.say(GuestSignal::join("Host"));
    const auto link = visitor.engineLink(there.id());
    ASSERT_TRUE(link);
    visitor.engine->report(CallLinkState::connected, *link);
    visitor.engine->report(CallLinkState::failed, *link);
    visitor.uptime->pass(1s);
    EXPECT_EQ(visitor.count(Type::join), 1u);
}

TEST(GuestRoomCall, aLinkLostWhileTheJoinIsSaidCallsForAnother) {
    auto times = timing();
    times.pauseCheck = 5ms;
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times, true);
    Other host(1, device.relay, true);
    Other second(3, device.relay, true);
    std::vector<std::string> links;
    for (const Other* other : {&host, &second}) {
        other->say(GuestSignal::join("Host"));
        const auto link = device.engineLink(other->id());
        ASSERT_TRUE(link);
        device.engine->report(CallLinkState::connected, *link);
        links.push_back(*link);
    }
    // Neither offer waits for the relay any more.
    ASSERT_TRUE(eventually([&] { return device.count(Type::offer) == 2; }));
    device.relay->setHolds(true);
    device.engine->report(CallLinkState::failed, links[0]);
    const bool isSaying = eventually([&] { return device.relay->waitingCount() == 1; });
    device.engine->report(CallLinkState::failed, links[1]);
    device.relay->setHolds(false);
    EXPECT_TRUE(isSaying);
    EXPECT_TRUE(eventually([&] { return device.count(Type::join) == 3; }));
    settle();
    EXPECT_EQ(device.count(Type::join), 3u);
}

TEST(GuestRoomCall, aHostThatWasPausedCountsNothingAsSettled) {
    auto times = timing();
    times.pauseCheck = 5ms;
    for (const bool isMaker : {true, false}) {
        Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times, isMaker);
        const auto ends = [&] { return device.state().leavingEndsRoom; };
        device.uptime->pass(30s);
        Other guest(3, device.relay);
        guest.say(GuestSignal::join("Guest"));
        const auto link = device.engineLink(guest.id());
        ASSERT_TRUE(link);
        device.engine->report(CallLinkState::connected, *link);
        EXPECT_TRUE(ends());

        // Its link still reads as connected, so it says nothing yet.
        device.uptime->pass(61s);
        EXPECT_FALSE(ends());
        device.uptime->pass(31s);
        EXPECT_FALSE(ends());
        EXPECT_EQ(device.count(Type::join), 1u);
        device.engine->report(CallLinkState::connecting, *link);
        EXPECT_TRUE(device.saysJoins(2));
        device.uptime->pass(29s);
        EXPECT_FALSE(ends());
        device.uptime->pass(1s);
        EXPECT_TRUE(ends());
        EXPECT_TRUE(device.call->leave());
    }

    // The person leaves before the app looked at the clock.
    times.pauseCheck = 1h;
    Device woken(2, Role::host, std::make_shared<FakeGuestRelay>(), times, true);
    EXPECT_TRUE(woken.state().leavingEndsRoom);
    woken.uptime->passed += 61'000;
    EXPECT_FALSE(woken.call->leave());
    EXPECT_EQ(woken.sent().back(), GuestSignal::leave());
}

TEST(GuestRoomCall, aHostWhoseJoinNoRelayTookEndsNothing) {
    for (const bool ends : {false, true}) {
        Device device(2, std::nullopt);
        device.relay->setHolds(true);
        std::thread joining([&] {
            device.call->join(hostedRoom(), Role::host, "Device", nullptr, true);
        });
        ASSERT_TRUE(eventually([&] { return device.relay->waitingCount() == 1; }));
        std::thread leaving([&] { ends ? device.call->end() : (void)device.call->leave(); });
        EXPECT_TRUE(eventually([&] { return device.relay->waitingCount() == 2; }));
        device.relay->setHolds(false);
        joining.join();
        leaving.join();
        EXPECT_EQ(device.count(Type::leave), 1u);
        EXPECT_EQ(device.count(Type::end), 0u);
    }
}

TEST(GuestRoomCall, aGuestLeavesWhenNoHostIsThere) {
    // Nobody answers under the code of a room that has ended or not begun.
    Device device(2, Role::guest, std::make_shared<FakeGuestRelay>(), timing(30s, 800ms));
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto toGuest = device.engineLink(guest.id());
    ASSERT_TRUE(toGuest);
    device.engine->report(CallLinkState::connected, *toGuest);
    ASSERT_TRUE(eventually([&] { return !device.state().room; }));
    EXPECT_EQ(device.state().ending, Ending::over);
    EXPECT_TRUE(eventually([&] {
        const auto sent = device.sent();
        return !sent.empty() && sent.back() == GuestSignal::leave();
    }));
    EXPECT_TRUE(eventually([&] { return device.engine->stopCount() == 1; }));
}

TEST(GuestRoomCall, aGuestStaysWhileAHostIsConnectedAndCountsFromItsLoss) {
    Device device(2, Role::guest, std::make_shared<FakeGuestRelay>(), timing(30s, 500ms));
    Other host(1, device.relay, true);
    host.say(GuestSignal::join("Host"));
    const auto toHost = device.engineLink(host.id());
    ASSERT_TRUE(toHost);
    device.engine->report(CallLinkState::connected, *toHost);
    ASSERT_TRUE(eventually([&] { return device.links() == States{CallLinkState::connected}; }));
    std::this_thread::sleep_for(800ms);
    EXPECT_TRUE(device.state().room);

    const auto lostAt = std::chrono::steady_clock::now();
    host.say(GuestSignal::leave());
    ASSERT_TRUE(eventually([&] { return !device.state().room; }));
    EXPECT_GE(std::chrono::steady_clock::now() - lostAt, 500ms);
    EXPECT_EQ(device.state().ending, Ending::over);
}

TEST(GuestRoomCall, aDeviceKeepsLinksToEightOthers) {
    Device device;
    std::vector<Other> others;
    for (unsigned number = 10; number < 18; ++number) others.emplace_back(number, device.relay);
    for (const auto& other : others) other.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 8; }));
    EXPECT_EQ(device.state().participants.size(), 8u);

    Other ninth(30, device.relay);
    ninth.say(GuestSignal::join("Ninth"));
    ninth.say(GuestSignal::offer(device.id, "00000000000000f1", "one too many"));
    settle();
    EXPECT_EQ(device.engine->offered().size(), 8u);
    EXPECT_TRUE(device.engine->answered().empty());
    EXPECT_EQ(device.state().participants.size(), 8u);

    // A place comes free when a device leaves.
    others[0].say(GuestSignal::leave());
    ninth.say(GuestSignal::join("Ninth"), guestNow + 1);
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 9; }));
    EXPECT_TRUE(device.participant(ninth.id()));
}

TEST(GuestRoomCall, eventsBeyondSixtySecondsStartNothing) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    Other guest(3, device.relay);
    host.say(GuestSignal::join("Host"), guestNow - 61);
    guest.say(GuestSignal::join("Guest"), guestNow + 61);
    host.say(GuestSignal::offer(device.id, "00000000000000f1", "old"), guestNow - 61);
    host.say(GuestSignal::mute(device.id, true, nowMs), guestNow - 61);
    host.say(GuestSignal::remove(device.id), guestNow + 61);
    host.say(GuestSignal::end(), guestNow - 61);
    // The furthest times an event's JSON can carry.
    host.say(GuestSignal::join("Host"), GuestSignal::maxAt);
    host.say(GuestSignal::join("Host"), -GuestSignal::maxAt);
    settle();
    EXPECT_TRUE(device.engine->offered().empty());
    EXPECT_TRUE(device.engine->answered().empty());
    EXPECT_TRUE(device.state().participants.empty());
    EXPECT_FALSE(device.state().isSilenced);
    EXPECT_TRUE(device.state().room);

    host.say(GuestSignal::join("Host"), guestNow - 59);
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 1; }));
    host.say(GuestSignal::mute(device.id, true, nowMs), guestNow + 59);
    EXPECT_TRUE(eventually([&] { return device.state().isSilenced; }));
}

TEST(GuestRoomCall, aDeviceThatLeavesIsDroppedAndItsLateJoinIgnored) {
    Device device;
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto engineLink = device.engineLink(guest.id());
    ASSERT_TRUE(engineLink);

    // A leave counts however old it is.
    guest.say(GuestSignal::leave(), guestNow - 3600);
    EXPECT_TRUE(eventually([&] { return device.engine->closed() == std::vector{*engineLink}; }));
    EXPECT_TRUE(device.state().participants.empty());

    // Relays keep no order: the join may arrive after the leave.
    guest.say(GuestSignal::join("Guest"), guestNow + 1);
    guest.say(GuestSignal::offer(device.id, "00000000000000f1", "late"));
    settle();
    EXPECT_EQ(device.engine->offered().size(), 1u);
    EXPECT_TRUE(device.engine->answered().empty());
}

TEST(GuestRoomCall, aGuestThatGoesOnAfterItsLeaveIsPutOut) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), answeringAll());
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    guest.say(GuestSignal::leave());
    guest.say(GuestSignal::leave());
    guest.say(GuestSignal::join("Guest"), guestNow - 121);
    settle();
    EXPECT_EQ(device.count(Type::remove), 0u);
    // It offers to the devices that join after its leave, each of which learns that it is out.
    for (unsigned number = 4; number <= 6; ++number) {
        guest.say(GuestSignal::offer(keyOf(number), "00000000000000f1", "hidden"));
        ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == number - 3; }));
    }
    settle();
    EXPECT_EQ(device.sent(Type::remove), Signals(3, GuestSignal::remove(guest.id())));
    EXPECT_TRUE(device.state().participants.empty());

    // A guest that comes again has a new key.
    Other(6, device.relay).say(GuestSignal::join("Guest"));
    EXPECT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));

    // No host is put out so, and no guest puts anybody out.
    Other host(1, device.relay, true);
    host.say(GuestSignal::leave());
    host.say(GuestSignal::join("Host"));
    Device visitor(2, Role::guest);
    Other other(3, visitor.relay);
    other.say(GuestSignal::leave());
    other.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(visitor.count(Type::remove), 0u);
    EXPECT_EQ(std::ranges::count(device.sent(), GuestSignal::remove(host.id())), 0);
}

TEST(GuestRoomCall, aHostAnswersAGuestThatGoesOnAtMostOnceInFiveSeconds) {
    Device device;
    Other guest(3, device.relay);
    Other quiet(4, device.relay);
    guest.say(GuestSignal::leave());
    quiet.say(GuestSignal::leave());
    // The person's own choice starts no wait: the guest may not have heard it.
    device.call->remove(guest.id());
    EXPECT_EQ(device.sent(Type::remove), Signals(1, GuestSignal::remove(guest.id())));
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 2; }));
    for (int i = 0; i < 40; ++i) guest.say(GuestSignal::join("Guest"));
    // One that waits holds no other back.
    quiet.say(GuestSignal::join("Quiet"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 3; }));
    EXPECT_EQ(device.sent().back(), GuestSignal::remove(quiet.id()));
    device.uptime->passed += 4999;
    guest.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.count(Type::remove), 3u);
    // The computer may have slept through the rest.
    device.uptime->passed += 1;
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 4; }));
    EXPECT_EQ(device.sent().back(), GuestSignal::remove(guest.id()));
}

TEST(GuestRoomCall, whatAGuestSaysWhileItsAnswerWaitsIsAnsweredOnceAfterwards) {
    auto times = timing();
    times.answerPause = 100ms;
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times);
    Other guest(3, device.relay);
    Other quiet(4, device.relay);
    for (const Other* other : {&guest, &quiet}) {
        other->say(GuestSignal::leave());
        other->say(GuestSignal::join("Guest"));
    }
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 2; }));
    for (int i = 0; i < 40; ++i) guest.say(GuestSignal::join("Guest"));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(device.count(Type::remove), 2u);
    device.uptime->passed += 100;
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 3; }));
    EXPECT_EQ(device.sent().back(), GuestSignal::remove(guest.id()));
    device.uptime->passed += 100;
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(device.count(Type::remove), 3u);
}

TEST(GuestRoomCall, theNextStayAnswersAtOnce) {
    Device device;
    Other guest(3, device.relay);
    const auto goesOn = [&] {
        guest.say(GuestSignal::leave());
        guest.say(GuestSignal::join("Guest"));
    };
    goesOn();
    ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 1; }));
    device.call->leave();
    device.call->join(hostedRoom(), Role::host, "Device");
    const std::string next = device.state().deviceKey.value();
    ASSERT_NE(next, device.id);
    goesOn();
    EXPECT_TRUE(eventually([&] {
        return std::ranges::any_of(device.relay->events(), [&](const GuestRoomEvent& event) {
            const auto opened = GuestSignal::open(event, visitedRoom());
            return event.pubkey == next && opened &&
                   opened->signal == GuestSignal::remove(guest.id());
        });
    }));
}

TEST(GuestRoomCall, noAnswerOfAnEarlierStayIsSaid) {
    auto times = timing();
    times.answerPause = 100ms;
    for (const bool ends : {false, true}) {
        Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), times);
        Other guest(3, device.relay);
        guest.say(GuestSignal::leave());
        guest.say(GuestSignal::join("Guest"));
        ASSERT_TRUE(eventually([&] { return device.count(Type::remove) == 1; }));
        guest.say(GuestSignal::join("Guest"));
        if (ends)
            device.call->end();
        else
            device.call->leave();
        device.call->join(hostedRoom(), Role::host, "Device");
        device.uptime->passed += 100;
        std::this_thread::sleep_for(300ms);
        std::size_t removes = 0;
        for (const auto& event : device.relay->events())
            if (const auto opened = GuestSignal::open(event, visitedRoom());
                opened && opened->signal.type == Type::remove)
                ++removes;
        EXPECT_EQ(removes, 1u) << ends;
    }
}

TEST(GuestRoomCall, aHostAnswersWhatADeviceWithAnotherClockTakes) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), answeringAll());
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    device.call->remove(guest.id());
    std::size_t removes = 1;
    EXPECT_EQ(device.count(Type::remove), removes);

    // Fresh to a newcomer whose clock is up to a minute off the host's, the same way.
    const std::string link = "00000000000000f1";
    for (const std::int64_t apart : {61, 120, -61, -120})
        for (const auto& signal :
             {GuestSignal::join("Guest"), GuestSignal::offer(keyOf(5), link, "hidden"),
              GuestSignal::answer(keyOf(5), link, "hidden")}) {
            guest.say(signal, guestNow + apart);
            ++removes;
            EXPECT_TRUE(eventually([&] { return device.count(Type::remove) == removes; }))
                << apart;
        }
    for (const std::int64_t apart : {121, -121})
        guest.say(GuestSignal::join("Guest"), guestNow + apart);
    settle();
    EXPECT_EQ(device.count(Type::remove), removes);

    // One it has not heard of gets a row, from which it can be put out.
    Other other(4, device.relay);
    other.say(GuestSignal::join("Other"), guestNow + 121);
    settle();
    EXPECT_FALSE(device.participant(other.id()));
    other.say(GuestSignal::join("Other"), guestNow + 120);
    EXPECT_TRUE(eventually([&] { return device.participant(other.id()).has_value(); }));

    // What a host decides keeps to the minute, for a host too.
    Other host(1, device.relay, true);
    host.say(GuestSignal::mute(other.id(), true, nowMs), guestNow + 61);
    host.say(GuestSignal::remove(other.id()), guestNow - 61);
    host.say(GuestSignal::end(), guestNow + 61);
    settle();
    ASSERT_TRUE(device.participant(other.id()));
    EXPECT_FALSE(device.participant(other.id())->isSilenced);
    EXPECT_TRUE(device.state().room);
}

// A transport whose test hands over the room's events and holds what the device sends.
struct HeldTransport final : GuestRoomTransport {
    void open(const std::string&, std::function<void(const GuestRoomEvent&)> onEvent) override {
        receive = std::move(onEvent);
    }
    void send(const GuestRoomEvent& event) override {
        {
            std::lock_guard lock(mutex);
            events.push_back(event);
        }
        gate.pass();
    }
    void close() override {}

    std::vector<std::string> removed() {
        std::lock_guard lock(mutex);
        std::vector<std::string> out;
        for (const auto& event : events)
            if (const auto opened = GuestSignal::open(event, visitedRoom());
                opened && opened->signal.type == Type::remove)
                out.push_back(opened->signal.device);
        return out;
    }

    test::Gate gate;
    std::function<void(const GuestRoomEvent&)> receive;
    std::mutex mutex;
    std::vector<GuestRoomEvent> events;
};

TEST(GuestRoomCall, aGuestThatFloodsTheRoomHoldsNoAnswerBack) {
    const auto transport = std::make_shared<HeldTransport>();
    GuestRoomCall call(std::make_shared<FakeCallEngine>(), [&] { return transport; },
                       answeringAll(), [] { return nowMs; });
    call.join(hostedRoom(), Role::host, "Device");
    auto say = [&](unsigned number, const GuestSignal& signal) {
        transport->receive(*signal.sealed(visitedRoom(), numberedKey(number), std::nullopt, guestNow));
    };
    for (const unsigned number : {1u, 3u}) say(number, GuestSignal::leave());
    transport->gate.shut();
    say(1, GuestSignal::join("Flood"));
    ASSERT_TRUE(eventually([&] { return transport->gate.holdsOne(); }));
    // While that answer waits for the relays one more is due to each, in turn.
    for (int i = 0; i < 40; ++i) say(1, GuestSignal::join("Flood"));
    say(3, GuestSignal::join("Quiet"));
    settle();
    EXPECT_EQ(transport->removed(), std::vector{keyOf(1)});
    transport->gate.open();
    EXPECT_TRUE(eventually([&] { return transport->removed().size() == 3; }));
    settle();
    EXPECT_EQ(transport->removed(), (std::vector{keyOf(1), keyOf(3), keyOf(1)}));
}

TEST(GuestRoomCall, twoHostsDoNotAnswerEachOther) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device one(1, Role::host, relay, answeringAll());
    Device two(2, Role::host, relay, answeringAll());
    Other guest(3, relay);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] {
        return one.state().participants.size() == 2 && two.state().participants.size() == 2;
    }));
    guest.say(GuestSignal::leave());
    for (std::size_t joins = 1; joins <= 5; ++joins) {
        guest.say(GuestSignal::join("Guest"));
        ASSERT_TRUE(eventually([&] {
            return one.count(Type::remove) == joins && two.count(Type::remove) == joins;
        }));
    }
    const auto events = relay->events().size();
    settle();
    EXPECT_EQ(relay->events().size(), events);
    EXPECT_EQ(one.state().participants.size(), 1u);
    EXPECT_EQ(two.state().participants.size(), 1u);
}

TEST(GuestRoomCall, oneDeviceGetsAtMostEightNewLinksInTheTimeALinkHas) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(1500ms));
    Other greedy(1, device.relay);
    auto offer = [&](int number) {
        char id[17];
        std::snprintf(id, sizeof id, "%016x", number);
        greedy.say(GuestSignal::offer(device.id, id, "greedy"));
    };
    for (int number = 1; number <= 60; ++number) offer(number);
    // The newest it took stands, and another device is not held back.
    ASSERT_TRUE(eventually([&] {
        return device.engine->answered().size() == GuestRoomCall::maxNewLinks;
    }));
    Other(4, device.relay).say(GuestSignal::join("Other"));
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 1; }));
    EXPECT_EQ(device.state().participants.size(), 2u);
    EXPECT_EQ(device.engine->answered().size(), GuestRoomCall::maxNewLinks);
    // Once that time is over it may be linked again.
    ASSERT_TRUE(eventually([&] {
        return device.links() == States(2, CallLinkState::failed);
    }));
    offer(61);
    EXPECT_TRUE(eventually([&] {
        return device.engine->answered().size() == GuestRoomCall::maxNewLinks + 1;
    }));
}

TEST(GuestRoomCall, eachNewLinkCountsFromItsOwnStart) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(2000ms));
    Other greedy(1, device.relay);
    int number = 0;
    auto offer = [&](int count) {
        while (count-- > 0) {
            char id[17];
            std::snprintf(id, sizeof id, "%016x", ++number);
            greedy.say(GuestSignal::offer(device.id, id, "greedy"));
        }
    };
    const auto answered = [&] { return device.engine->answered().size(); };
    const auto start = std::chrono::steady_clock::now();
    offer(5);
    std::this_thread::sleep_until(start + 1200ms);
    offer(5);
    ASSERT_TRUE(eventually([&] { return answered() == 8; }));
    settle();
    EXPECT_EQ(answered(), 8u);
    // The first five count no more, the three of the 1200th millisecond do.
    std::this_thread::sleep_until(start + 2000ms);
    ASSERT_TRUE(eventually([&] {
        offer(1);
        return answered() == 13;
    }));
    offer(5);
    settle();
    EXPECT_EQ(answered(), 13u);
}

TEST(GuestRoomCall, devicesThatMeetAtOnceNeedTwoLinksToEach) {
    // Nine devices join within one moment, the worst case for offers that cross.
    auto relay = std::make_shared<FakeGuestRelay>();
    std::vector<std::unique_ptr<Device>> devices;
    for (unsigned number = 1; number <= 9; ++number)
        devices.push_back(std::make_unique<Device>(number, std::nullopt, relay));
    std::barrier start(9);
    std::vector<std::thread> joining;
    for (auto& device : devices)
        joining.emplace_back([&] {
            start.arrive_and_wait();
            device->call->join(hostedRoom(), Role::host, "Device");
        });
    for (auto& thread : joining) thread.join();
    ASSERT_TRUE(eventually([&] {
        return std::ranges::all_of(devices, [](const auto& device) {
            return device->state().participants.size() == 8;
        });
    }));
    settle();
    for (const auto& device : devices) {
        std::map<std::string, std::size_t> opened;
        for (const auto& signal : device->sent())
            if (signal.type == Type::offer || signal.type == Type::answer) ++opened[signal.to];
        for (const auto& [peer, count] : opened) EXPECT_LE(count, 2u) << peer;
        EXPECT_LE(device->engine->offered().size() + device->engine->answered().size(), 16u);
    }
}

// How many threads this process has, 0 where /proc does not say.
std::size_t threadCount() {
    std::error_code error;
    const std::filesystem::directory_iterator tasks("/proc/self/task", error);
    return error ? 0 : static_cast<std::size_t>(std::distance(begin(tasks), end(tasks)));
}

TEST(Tasks, theWaitsTakeOneThread) {
    std::mutex mutex;
    std::vector<int> ran;
    auto run = [&](int number) {
        return [&, number] {
            std::lock_guard lock(mutex);
            ran.push_back(number);
        };
    };
    auto hasRun = [&](const std::vector<int>& numbers) {
        std::lock_guard lock(mutex);
        return ran == numbers;
    };
    test::Gate slow;
    slow.shut();
    Tasks tasks;
    const std::size_t before = threadCount();
    for (int i = 0; i < 500; ++i) tasks.after(10min, run(0));
    EXPECT_LE(threadCount(), before + 1);
    // A shorter wait asked for later ends first, and none waits for the work of another.
    tasks.after(0ms, [&] { slow.pass(); });
    ASSERT_TRUE(eventually([&] { return slow.holdsOne(); }));
    tasks.after(10ms, run(1));
    EXPECT_TRUE(eventually([&] { return hasRun({1}); }));
    slow.open();
    tasks.stop();
    tasks.after(0ms, run(2));
    tasks.spawn(run(3));
    settle();
    EXPECT_TRUE(hasRun({1}));
}

TEST(GuestRoomCall, anyFreshEventShowsItsSenderIsInTheRoom) {
    // The other's join never arrived, its answer to a third device did.
    Device device;
    Other guest(3, device.relay);
    guest.say(GuestSignal::answer(keyOf(1), "00000000000000f1", "for another"));
    const auto offers = device.sent(Type::offer);
    ASSERT_EQ(offers.size(), 1u);
    EXPECT_EQ(offers[0].to, guest.id());
    EXPECT_TRUE(device.engine->accepted().empty());
    // It carried no name.
    ASSERT_EQ(device.state().participants.size(), 1u);
    EXPECT_FALSE(device.state().participants.front().name);
}

TEST(GuestRoomCall, whatDoesNotDecryptOrParseIsIgnored) {
    Device device;
    Other guest(3, device.relay);
    // The room's id under another room's key, as someone without the code would write it.
    const auto sealed =
        GuestSignal::join("Guest").sealed(test::elsewhereRoom(), guest.key, std::nullopt, guestNow);
    ASSERT_TRUE(sealed);
    const auto event = GuestRoomEvent::make(sealed->content, hostedRoom().id, guest.key, guestNow);
    ASSERT_TRUE(event);
    device.relay->carry(*event);
    // An event whose signature does not hold never reaches the device.
    auto unsigned_ =
        GuestSignal::join("Guest").sealed(visitedRoom(), guest.key, std::nullopt, guestNow);
    ASSERT_TRUE(unsigned_);
    unsigned_->sig = std::string(128, '0');
    device.relay->carry(*unsigned_);
    settle();
    EXPECT_TRUE(device.engine->offered().empty());
    EXPECT_TRUE(device.state().participants.empty());
}

TEST(GuestRoomCall, aLinkThatDoesNotConnectInTimeFails) {
    Device device(2, Role::host, std::make_shared<FakeGuestRelay>(), timing(30ms));
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    EXPECT_TRUE(eventually([&] { return device.links() == States{CallLinkState::failed}; }));
    EXPECT_TRUE(eventually([&] { return device.engine->closed().size() == 1; }));

    // The other offering anew replaces the failed link.
    guest.say(GuestSignal::offer(device.id, "00000000000000f1", "again"));
    ASSERT_TRUE(eventually([&] { return device.engine->answered().size() == 1; }));
    device.engine->report(CallLinkState::connected, device.engine->answered().front().first);
    EXPECT_TRUE(eventually([&] { return device.links() == States{CallLinkState::connected}; }));
}

TEST(GuestRoomCall, aLinkThatFailedIsClosedAndStaysFailed) {
    Device device;
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto engineLink = device.engineLink(guest.id());
    ASSERT_TRUE(engineLink);
    device.engine->report(CallLinkState::connected, *engineLink);
    EXPECT_EQ(device.links(), States{CallLinkState::connected});
    device.engine->report(CallLinkState::failed, *engineLink);
    EXPECT_EQ(device.links(), States{CallLinkState::failed});
    EXPECT_TRUE(eventually([&] { return device.engine->closed() == std::vector{*engineLink}; }));

    // What WebRTC said before it was closed may come after.
    device.engine->report(CallLinkState::connected, *engineLink);
    device.engine->report(CallLinkState::failed, *engineLink);
    settle();
    EXPECT_EQ(device.links(), States{CallLinkState::failed});
    EXPECT_EQ(device.engine->closed(), std::vector{*engineLink});
}

TEST(GuestRoomCall, nobodyJoinsWithoutARelayOrTheMicrophone) {
    auto codeOfJoin = [](Device& device, const GuestRoom& room) -> std::optional<Error::Code> {
        try {
            device.call->join(room, Role::host, "Device");
        } catch (const Error& error) {
            return error.code();
        }
        return std::nullopt;
    };

    Device device(2, std::nullopt);
    device.relay->setRefuses(true);
    EXPECT_EQ(codeOfJoin(device, hostedRoom()), Error::Code::guestRelaysUnreachable);
    EXPECT_FALSE(device.state().room);
    EXPECT_EQ(device.engine->stopCount(), 1);
    EXPECT_TRUE(eventually([&] { return device.relay->subscriberCount() == 0; }));

    Device second(2, std::nullopt);
    second.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no microphone"));
    EXPECT_EQ(codeOfJoin(second, hostedRoom()), Error::Code::microphoneUnavailable);
    EXPECT_FALSE(second.state().room);
    EXPECT_TRUE(second.relay->events().empty());

    // Without the room's key a device is no host.
    Device third(2, std::nullopt);
    EXPECT_EQ(codeOfJoin(third, visitedRoom()), std::nullopt);
    EXPECT_FALSE(third.state().room);
    EXPECT_EQ(third.engine->startCount(), 0);
}

TEST(GuestRoomCall, leavingSaysSoAndJoiningAgainIsANewDevice) {
    Device device(2, Role::guest);
    device.call->choices()->setMuted(true);
    EXPECT_TRUE(device.state().isMuted);
    EXPECT_TRUE(eventually([&] { return device.engine->isMuted(); }));
    device.call->leave();
    EXPECT_FALSE(device.state().room);
    // Whoever is muted stays so in the next room.
    EXPECT_TRUE(device.state().isMuted);
    EXPECT_EQ(device.sent(), (Signals{GuestSignal::join("Device"), GuestSignal::leave()}));
    EXPECT_EQ(device.engine->stopCount(), 1);

    device.call->join(visitedRoom(), Role::guest, std::string(40, 'x'));
    std::set<std::string> keys;
    for (const auto& event : device.relay->events()) keys.insert(event.pubkey);
    EXPECT_EQ(keys.size(), 2u);
    EXPECT_NE(device.state().deviceKey, device.id);
    // A name is cut to what an event may carry.
    const auto last = GuestSignal::open(device.relay->events().back(), visitedRoom());
    ASSERT_TRUE(last);
    EXPECT_EQ(last->signal, GuestSignal::join(std::string(32, 'x')));
}

TEST(GuestRoomCall, ofTwoQuickMutesTheEngineKeepsTheNewer) {
    // An engine that is busy most of the time holds calls up, which lets one overtake another.
    Device device;
    device.engine->offer(std::string(20000, 'x'));
    std::atomic<bool> isDone = false;
    std::thread busy([&] {
        while (!isDone) device.engine->offered();
    });
    int apart = 0;
    const auto choices = device.call->choices();
    for (int i = 0; i < 100; ++i) {
        std::vector<std::thread> callers;
        for (const bool isMuted : {true, false})
            callers.emplace_back([&] { choices->setMuted(isMuted); });
        for (auto& caller : callers) caller.join();
        if (!eventually([&] { return device.engine->isMuted() == choices->state().isMuted; }))
            ++apart;
    }
    isDone = true;
    busy.join();
    EXPECT_EQ(apart, 0);
}

TEST(GuestRoomCall, aRoomLeftOnItsWayInDoesNotComeUp) {
    Device device(2, std::nullopt);
    test::Gate opening;
    opening.shut();
    device.engine->onStart([&] { opening.pass(); });
    std::thread joining([&] { device.call->join(visitedRoom(), Role::guest, "Device"); });
    ASSERT_TRUE(eventually([&] { return opening.holdsOne(); }));
    device.call->leave();
    opening.open();
    joining.join();
    EXPECT_FALSE(device.state().room);
    EXPECT_FALSE(device.state().isJoining);
    EXPECT_EQ(device.engine->stopCount(), 1);
    EXPECT_TRUE(device.relay->events().empty());

    device.relay->setHolds(true);
    std::thread sending([&] { device.call->join(visitedRoom(), Role::guest, "Device"); });
    ASSERT_TRUE(eventually([&] { return device.relay->waitingCount() == 1; }));
    std::thread leaving([&] { device.call->leave(); });
    EXPECT_TRUE(eventually([&] { return device.engine->stopCount() == 2; }));
    device.relay->setHolds(false);
    sending.join();
    leaving.join();
    EXPECT_FALSE(device.state().room);
    EXPECT_EQ(device.relay->subscriberCount(), 0);
}

// A host and a guest, each with the room, on one relay.
TEST(GuestRoomCall, aHostAndAGuestMeetAndTheHostEndsTheRoom) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device host(1, Role::host, relay);
    Device guest(3, Role::guest, relay);
    // The host, already in the room, offers; the guest answers.
    EXPECT_TRUE(eventually([&] { return host.engine->offered().size() == 1; }));
    EXPECT_TRUE(eventually([&] { return guest.engine->answered().size() == 1; }));
    EXPECT_TRUE(eventually([&] { return host.engine->accepted().size() == 1; }));
    EXPECT_TRUE(guest.engine->offered().empty());
    ASSERT_EQ(host.state().participants.size(), 1u);
    EXPECT_EQ(host.state().participants.front().name, "Device");
    EXPECT_FALSE(host.state().participants.front().isHost);
    ASSERT_EQ(guest.state().participants.size(), 1u);
    EXPECT_TRUE(guest.state().participants.front().isHost);

    host.call->setSilenced(true, guest.id);
    EXPECT_TRUE(eventually([&] { return guest.state().isSilenced; }));
    host.call->end();
    ASSERT_TRUE(eventually([&] { return !guest.state().room; }));
    EXPECT_EQ(guest.state().ending, Ending::ended);
    EXPECT_FALSE(host.state().room);
}

// The mute rules of 2026-12-16 and 2026-12-23.

TEST(GuestRoomCall, aMuteStandsUntilANewerDecisionOfAnyHost) {
    Device device(2, Role::guest);
    Other host(1, device.relay, true);
    Other second(4, device.relay, true);
    host.say(GuestSignal::mute(device.id, true, nowMs + 10));
    ASSERT_TRUE(eventually([&] { return device.state().isSilenced; }));
    // An older decision, from another host, arrives late.
    second.say(GuestSignal::mute(device.id, false, nowMs + 5));
    settle();
    EXPECT_TRUE(device.state().isSilenced);
    // Of two at the same moment, silenced stands.
    host.say(GuestSignal::mute(device.id, false, nowMs + 10));
    settle();
    EXPECT_TRUE(device.state().isSilenced);
    second.say(GuestSignal::mute(device.id, false, nowMs + 11));
    ASSERT_TRUE(eventually([&] { return !device.state().isSilenced; }));
    host.say(GuestSignal::mute(device.id, true, nowMs + 11));
    EXPECT_TRUE(eventually([&] { return device.state().isSilenced; }));
}

TEST(GuestRoomCall, aHostSaysItsDecisionsToANewcomer) {
    Device device;
    Other guest(3, device.relay);
    Other host(1, device.relay, true);
    guest.say(GuestSignal::join("Guest"));
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 2; }));
    host.say(GuestSignal::mute(guest.id(), true, nowMs + 7));
    ASSERT_TRUE(eventually([&] { return device.participant(guest.id())->isSilenced; }));
    // A decision about a device whose join has not arrived yet, and one about a device that
    // never comes.
    Other late(4, device.relay);
    host.say(GuestSignal::mute(late.id(), true, nowMs + 8));
    host.say(GuestSignal::mute(keyOf(5), true, nowMs + 9));
    // And one put out, which is said again only once it goes on.
    device.call->remove(keyOf(6));
    settle();
    EXPECT_EQ(device.count(Type::mute), 0u);
    EXPECT_EQ(device.count(Type::remove), 1u);

    // Each with the moment it was decided, so that no device takes it for a newer one. The one
    // about the device that is not here too: it may be hiding from the hosts.
    late.say(GuestSignal::join("Late"));
    ASSERT_TRUE(eventually([&] { return device.count(Type::mute) == 3; }));
    settle();
    const auto mutes = device.sent(Type::mute);
    std::set<std::pair<std::string, std::int64_t>> said;
    for (const auto& mute : mutes) said.emplace(mute.device, mute.at);
    EXPECT_EQ(said, (std::set<std::pair<std::string, std::int64_t>>{
                        {guest.id(), nowMs + 7}, {late.id(), nowMs + 8}, {keyOf(5), nowMs + 9}}));
    for (const auto& mute : mutes) EXPECT_TRUE(mute.on);
    EXPECT_EQ(device.count(Type::remove), 1u);

    // A guest says nobody's decisions.
    Device visitor(2, Role::guest);
    Other visitorsHost(1, visitor.relay, true);
    Other other(3, visitor.relay);
    visitorsHost.say(GuestSignal::mute(other.id(), true, nowMs));
    other.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(visitor.count(Type::mute), 0u);
}

TEST(GuestRoomCall, aNewcomerWhoseJoinWasLostHearsTheDecisions) {
    Device device;
    const std::string silenced = keyOf(20);
    device.call->setSilenced(true, silenced);
    std::size_t said = 1;
    // Whatever it says first, and neither with a leave nor with an event from another time.
    Other host(1, device.relay, true);
    const std::vector<GuestSignal> firsts = {
        GuestSignal::offer(keyOf(9), "00000000000000f1", "for another"),
        GuestSignal::answer(keyOf(9), "00000000000000f1", "for another"),
        GuestSignal::remove(keyOf(9)),
        GuestSignal::mute(keyOf(9), true, nowMs),
        GuestSignal::end(),
    };
    unsigned number = 3;
    for (const auto& first : firsts) {
        Other newcomer(number++, device.relay);
        newcomer.say(first, guestNow - 121);
        settle();
        EXPECT_EQ(device.count(Type::mute), said) << number;
        newcomer.say(first);
        EXPECT_TRUE(eventually([&] { return device.count(Type::mute) == said + 1; })) << number;
        ++said;
        newcomer.say(GuestSignal::join("Late"));
    }
    Other(number, device.relay).say(GuestSignal::leave());
    settle();
    EXPECT_EQ(device.count(Type::mute), said);

    // Also one for whom there is no place.
    for (number = 10; device.state().participants.size() < 8; ++number) {
        const auto before = device.state().participants.size();
        Other(number, device.relay).say(GuestSignal::join("Guest"));
        ASSERT_TRUE(eventually([&] { return device.state().participants.size() == before + 1; }));
        ++said;
        ASSERT_TRUE(eventually([&] { return device.count(Type::mute) == said; }));
    }
    host.say(GuestSignal::join("Ninth"));
    EXPECT_TRUE(eventually([&] { return device.count(Type::mute) == said + 1; }));
    EXPECT_EQ(device.state().participants.size(), 8u);
}

TEST(GuestRoomCall, aHostSaysItsDecisionsOnceToEachDevice) {
    Device device;
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    device.call->setSilenced(true, guest.id());
    EXPECT_EQ(device.count(Type::mute), 1u);
    // The guest's first join came before the decision, and it heard the mute itself.
    guest.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.count(Type::mute), 1u);

    // However often a device says its join, and again for the next device.
    Other late(4, device.relay);
    for (int i = 0; i < 5; ++i) late.say(GuestSignal::join("Late"), guestNow + i);
    ASSERT_TRUE(eventually([&] { return device.count(Type::mute) == 2; }));
    settle();
    EXPECT_EQ(device.count(Type::mute), 2u);
    Other(5, device.relay).say(GuestSignal::join("Later"));
    EXPECT_TRUE(eventually([&] { return device.count(Type::mute) == 3; }));

    // The next stay begins with nobody told.
    device.call->leave();
    device.call->join(hostedRoom(), Role::host, "Device");
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    device.call->setSilenced(true, guest.id());
    const auto stay = *device.state().deviceKey;
    const auto said = [&] {
        std::size_t mutes = 0;
        for (const auto& event : device.relay->events()) {
            if (event.pubkey != stay) continue;
            const auto opened = GuestSignal::open(event, visitedRoom());
            if (opened && opened->signal.type == Type::mute) ++mutes;
        }
        return mutes;
    };
    EXPECT_EQ(said(), 1u);
    late.say(GuestSignal::join("Late"));
    EXPECT_TRUE(eventually([&] { return said() == 2; }));
}

TEST(GuestRoomCall, aDecisionEndsWhenItsDeviceProvesToBeAHost) {
    Device device;
    Other host(1, device.relay, true);
    Other second(3, device.relay, true);
    second.sayWith(std::nullopt, GuestSignal::join("Second"));
    const auto toSecond = device.engineLink(second.id());
    ASSERT_TRUE(toSecond);
    // Another host's decision, and one of this device's own after it.
    host.say(GuestSignal::mute(second.id(), true, nowMs));
    ASSERT_TRUE(eventually([&] { return !device.engine->isPlaying(*toSecond); }));
    device.call->setSilenced(true, second.id());
    EXPECT_EQ(device.count(Type::mute), 1u);
    EXPECT_TRUE(device.participant(second.id())->isSilenced);
    EXPECT_FALSE(device.participant(second.id())->isHost);

    second.say(GuestSignal::answer(host.id(), "00000000000000f1", "for another"));
    EXPECT_TRUE(eventually([&] { return device.engine->isPlaying(*toSecond); }));
    EXPECT_FALSE(device.participant(second.id())->isSilenced);
    EXPECT_TRUE(device.participant(second.id())->isHost);
    // No device that joins later hears of it.
    Other(4, device.relay).say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 3; }));
    settle();
    EXPECT_EQ(device.count(Type::mute), 1u);
}

TEST(PauseWatch, aPauseCountsForAsLongAsAnEventStaysFresh) {
    std::chrono::milliseconds now = 1h;
    PauseWatch watch(60s, [&] { return now; });
    watch.start();
    const auto looksAfter = [&](std::chrono::milliseconds time) {
        now += time;
        return watch.look();
    };
    EXPECT_FALSE(looksAfter(60s));
    EXPECT_TRUE(looksAfter(61s));
    EXPECT_TRUE(looksAfter(60s));
    EXPECT_FALSE(looksAfter(1ms));
    EXPECT_TRUE(looksAfter(61s));
    watch.answer();
    EXPECT_FALSE(looksAfter(1s));
}

TEST(PauseWatch, theClockIsTheComputersUptime) {
    // Linux counts its sleep in the first number of this file. Windows has none.
    std::ifstream file("/proc/uptime");
    double seconds = 0;
    if (!(file >> seconds)) GTEST_SKIP();
    EXPECT_NEAR(static_cast<double>(uptime().count()) / 1000, seconds, 1);
}

TEST(GuestRoomCall, aDeviceThatWasPausedSaysItsJoinAgain) {
    auto times = timing();
    times.pauseCheck = 5ms;
    for (const Role role : {Role::host, Role::guest}) {
        Device device(2, role, std::make_shared<FakeGuestRelay>(), times);
        const Signals once{GuestSignal::join("Device")};
        const Signals twice{GuestSignal::join("Device"), GuestSignal::join("Device")};
        device.uptime->pass(60s);
        settle();
        EXPECT_EQ(device.sent(Type::join), once);

        // Right after a pause the relays may not be connected yet.
        device.relay->setRefuses(true);
        device.uptime->pass(61s);
        settle();
        EXPECT_TRUE(device.state().room);
        EXPECT_EQ(device.sent(Type::join), once);
        device.relay->setRefuses(false);
        EXPECT_TRUE(eventually([&] { return device.sent(Type::join) == twice; }));

        // While every link lives it says nothing, and a new one does not make up for a dead one.
        Other host(1, device.relay, true);
        Other guest(3, device.relay);
        host.say(GuestSignal::join("Host"));
        const auto toHost = device.engineLink(host.id());
        ASSERT_TRUE(toHost);
        device.engine->report(CallLinkState::connected, *toHost);
        device.uptime->pass(61s);
        settle();
        EXPECT_EQ(device.count(Type::join), 2u);
        guest.say(GuestSignal::join("Guest"));
        device.engine->report(CallLinkState::connecting, *toHost);
        EXPECT_TRUE(eventually([&] { return device.count(Type::join) == 3; }));

        EXPECT_EQ(device.count(Type::leave) + device.count(Type::end), 0u);
        device.call->leave();
        device.uptime->passed += 61'000;
        settle();
        EXPECT_EQ(device.count(Type::join), 3u);
    }
}

TEST(GuestRoomCall, aSecondJoinReplacesOnlyADeadLink) {
    Device device;
    Other guest(3, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto link = device.engineLink(guest.id());
    ASSERT_TRUE(link);
    guest.say(GuestSignal::join("Guest"));
    device.engine->report(CallLinkState::connected, *link);
    guest.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.engine->offered(), std::vector{*link});

    device.engine->report(CallLinkState::failed, *link);
    guest.say(GuestSignal::answer(keyOf(4), "00000000000000f1", "for another"));
    guest.say(GuestSignal::join("Guest"), guestNow - 121);
    settle();
    EXPECT_EQ(device.engine->offered().size(), 1u);
    guest.say(GuestSignal::join("Guest"));
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 2; }));
    EXPECT_EQ(device.links(), States{CallLinkState::connecting});
    EXPECT_EQ(device.participant(guest.id())->name, "Guest");

    // Nor does one that lost its packets count, before WebRTC gives it up.
    const std::string second = device.engine->offered().back();
    device.engine->report(CallLinkState::connected, second);
    device.engine->report(CallLinkState::connecting, second);
    guest.say(GuestSignal::join("Guest"));
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 3; }));
    EXPECT_TRUE(eventually([&] {
        const auto closed = device.engine->closed();
        return std::find(closed.begin(), closed.end(), second) != closed.end();
    }));

    // A guest that lets its links die gets no more of them than one that offers.
    for (std::size_t i = 3; i < 12; ++i) {
        device.engine->report(CallLinkState::failed, device.engine->offered().back());
        guest.say(GuestSignal::join("Guest"));
        const auto links = std::min(i + 1, GuestRoomCall::maxNewLinks);
        EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == links; }));
    }
    settle();
    EXPECT_EQ(device.engine->offered().size(), GuestRoomCall::maxNewLinks);
    EXPECT_EQ(device.links(), States{CallLinkState::failed});
}

TEST(GuestRoomCall, aHostSaysItsDecisionsAgainToADeviceThatComesBack) {
    Device device;
    Other guest(3, device.relay);
    Other paused(4, device.relay);
    for (const Other* other : {&guest, &paused}) other->say(GuestSignal::join("Guest"));
    const auto link = device.engineLink(paused.id());
    ASSERT_TRUE(link);
    device.engine->report(CallLinkState::connected, *link);
    device.call->setSilenced(true, guest.id());
    const auto decision = device.sent(Type::mute).at(0);

    // While its link lives it hears the decision once, by the mute itself.
    paused.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.sent(Type::mute), Signals{decision});

    device.engine->report(CallLinkState::failed, *link);
    paused.say(GuestSignal::join("Guest"));
    const Signals twice{decision, decision};
    EXPECT_TRUE(eventually([&] { return device.sent(Type::mute) == twice; }));
    paused.say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.sent(Type::mute), twice);

    // A device there was no place for has no dead link, so its joins call for no repeats.
    auto said = twice.size();
    for (unsigned number = 5; number < 12; ++number) {
        Other(number, device.relay).say(GuestSignal::join("Guest"));
        ++said;
        ASSERT_TRUE(eventually([&] { return device.count(Type::mute) == said; }));
    }
    ASSERT_EQ(device.state().participants.size(), GuestRoomCall::maxLinks);
    ASSERT_FALSE(device.participant(keyOf(11)));
    Other(11, device.relay).say(GuestSignal::join("Guest"));
    settle();
    EXPECT_EQ(device.count(Type::mute), said);
}

TEST(GuestRoomCall, aDeviceThatComesBackToAFullRoomKeepsItsRow) {
    Device device;
    Other paused(3, device.relay);
    paused.say(GuestSignal::join("Guest"));
    const auto link = device.engineLink(paused.id());
    ASSERT_TRUE(link);
    device.engine->report(CallLinkState::connected, *link);
    device.engine->report(CallLinkState::failed, *link);
    std::vector<Other> others;
    for (unsigned number = 10; number < 18; ++number) others.emplace_back(number, device.relay);
    for (const auto& other : others) other.say(GuestSignal::join("Other"));
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 9; }));
    device.call->setSilenced(true, others[1].id());
    ASSERT_EQ(device.count(Type::mute), 1u);

    // The host can still put it out or silence it, and tells it once what stands.
    paused.say(GuestSignal::join("Back"));
    EXPECT_TRUE(eventually([&] { return device.count(Type::mute) == 2; }));
    for (int i = 0; i < 5; ++i) paused.say(GuestSignal::join("Back"));
    paused.say(GuestSignal::offer(device.id, "00000000000000f1", "one too many"));
    settle();
    EXPECT_EQ(device.count(Type::mute), 2u);
    EXPECT_EQ(device.engine->offered().size(), 9u);
    EXPECT_TRUE(device.engine->answered().empty());

    // One of the eight gets its new link in its own place.
    const auto lost = device.engineLink(others[0].id());
    ASSERT_TRUE(lost);
    device.engine->report(CallLinkState::connected, *lost);
    device.engine->report(CallLinkState::connecting, *lost);
    others[0].say(GuestSignal::join("Other"));
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 10; }));
    const auto row = device.participant(paused.id());
    ASSERT_TRUE(row);
    EXPECT_EQ(row->link, CallLinkState::failed);
    EXPECT_EQ(row->name, "Back");

    others[0].say(GuestSignal::leave());
    for (int i = 0; i < 2; ++i) paused.say(GuestSignal::join("Back"));
    EXPECT_TRUE(eventually([&] { return device.engine->offered().size() == 11; }));
    settle();
    EXPECT_EQ(device.engine->offered().size(), 11u);
    EXPECT_EQ(device.participant(paused.id())->link, CallLinkState::connecting);
}

TEST(GuestRoomCall, aDevicesVolumeHoldsForTheStay) {
    Device device;
    const Other guest(3, device.relay);
    device.call->setVolume(guest.id(), 40);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.participant(guest.id()).has_value(); }));
    EXPECT_EQ(device.participant(guest.id())->volume, 100);
    device.call->setVolume(guest.id(), 40);
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 1; }));
    const auto first = device.engine->offered().front();
    EXPECT_TRUE(eventually([&] { return device.engine->volume(first) == 40; }));
    device.engine->report(CallLinkState::connected, first);
    device.call->setVolume(guest.id(), 250);
    EXPECT_TRUE(eventually([&] { return device.engine->volume(first) == 200; }));
    EXPECT_EQ(device.participant(guest.id())->volume, 200);
    // Its next link in this stay as well.
    device.engine->report(CallLinkState::failed, first);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 2; }));
    EXPECT_TRUE(eventually(
        [&] { return device.engine->volume(device.engine->offered().back()) == 200; }));
    device.call->leave();
    device.call->join(hostedRoom(), Role::host, "Device");
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.participant(guest.id()).has_value(); }));
    EXPECT_EQ(device.participant(guest.id())->volume, 100);
}

TEST(GuestRoomCall, pushToTalkHoldsInAGuestRoomToo) {
    Device device;
    auto choices = std::make_shared<CallChoices>(CallChoices::State{{}, true});
    device.call->setChoices(choices);
    EXPECT_EQ(device.state().talking, Talking::closed);
    EXPECT_FALSE(device.engine->isTalking());
    choices->press();
    EXPECT_EQ(device.state().talking, Talking::held);
    EXPECT_TRUE(device.engine->isTalking());
    choices->setMuted(true);
    EXPECT_EQ(device.state().talking, Talking::closed);
    device.call->leave();
    EXPECT_TRUE(eventually([&] { return !choices->state().isKeyHeld; }));
}

TEST(GuestRoomCall, theChoicesForTheMicrophoneHoldInAGuestRoomToo) {
    Device device;
    auto choices = std::make_shared<CallChoices>();
    choices->setSuppressesNoise(false);
    choices->setReleaseDelay(700ms);
    device.call->setChoices(choices);
    EXPECT_EQ(device.engine->sending(), (CallSending{CallSending::Kind::speech, 0}));
    EXPECT_FALSE(device.engine->suppressesNoise());
    EXPECT_EQ(device.engine->talkingDelay(), 700ms);
    device.engine->setOwnLoudness(30, false);
    EXPECT_EQ(device.call->microphone(), (MicrophoneLevel{30, false}));
    choices->setFindsSpeech(false);
    EXPECT_EQ(device.engine->sending(), (CallSending{CallSending::Kind::loud, 50}));
    const auto before = device.engine->chimes().size();
    choices->setPushToTalk(true);
    choices->press();
    choices->release();
    const auto chimes = device.engine->chimes();
    ASSERT_EQ(chimes.size(), before + 2);
    EXPECT_EQ(chimes[before], CallChime::keyDown);
    EXPECT_EQ(chimes[before + 1], CallChime::keyUp);
}

TEST(GuestRoomCall, aTestOfTheMicrophoneSilencesTheGuestRoomToo) {
    Device device;
    const Other guest(3, device.relay);
    const Other second(4, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto toGuest = device.engineLink(guest.id()).value_or("");
    device.engine->report(CallLinkState::connected, toGuest);
    EXPECT_TRUE(eventually([&] { return device.engine->isPlaying(toGuest); }));
    const auto sent = device.sent().size();
    const auto chimes = device.engine->chimes().size();
    const auto choices = device.call->choices();
    choices->setTesting(true);
    EXPECT_TRUE(eventually(
        [&] { return device.engine->isMuted() && !device.engine->isPlaying(toGuest); }));
    EXPECT_FALSE(device.state().isMuted || device.state().isDeafened);
    EXPECT_EQ(device.sent().size(), sent);
    device.uptime->passed += 1'000;
    second.say(GuestSignal::join("Second"));
    const auto toSecond = device.engineLink(second.id()).value_or("");
    device.engine->report(CallLinkState::connected, toSecond);
    EXPECT_TRUE(eventually([&] { return !device.engine->isPlaying(toSecond); }));
    EXPECT_EQ(device.engine->chimes().size(), chimes);
    choices->setTesting(false);
    EXPECT_TRUE(eventually([&] {
        return !device.engine->isMuted() && device.engine->isPlaying(toGuest) &&
               device.engine->isPlaying(toSecond);
    }));
}

TEST(GuestRoomCall, whoIsDeafenedHearsNobodyInAGuestRoomToo) {
    Device device(2, std::nullopt);
    const auto choices = device.call->choices();
    choices->setDeafened(true);
    device.call->join(hostedRoom(), Role::host, "Device");
    EXPECT_TRUE(device.engine->isMuted());
    EXPECT_TRUE(device.state().isDeafened);
    EXPECT_EQ(device.state().talking, Talking::closed);
    EXPECT_EQ(device.state().connection, RoomConnection::alone);
    const Other guest(3, device.relay);
    const Other second(4, device.relay);
    guest.say(GuestSignal::join("Guest"));
    const auto toGuest = device.engineLink(guest.id()).value_or("");
    EXPECT_EQ(device.state().connection, RoomConnection::connecting);
    second.say(GuestSignal::join("Second"));
    const auto toSecond = device.engineLink(second.id()).value_or("");
    for (const auto& link : {toGuest, toSecond})
        device.engine->report(CallLinkState::connected, link);
    EXPECT_EQ(device.state().connection, RoomConnection::connected);
    EXPECT_FALSE(device.engine->isPlaying(toGuest));
    EXPECT_FALSE(device.engine->isPlaying(toSecond));
    EXPECT_TRUE(device.engine->chimes().empty());
    // Letting a guest be heard again is no undeafening, and that lets no silenced one be heard.
    device.call->setSilenced(true, guest.id());
    device.call->setSilenced(true, second.id());
    device.call->setSilenced(false, second.id());
    settle();
    EXPECT_FALSE(device.engine->isPlaying(toSecond));
    const auto before = device.sent().size();
    choices->setDeafened(false);
    EXPECT_TRUE(eventually([&] { return device.engine->isPlaying(toSecond); }));
    settle();
    EXPECT_FALSE(device.engine->isPlaying(toGuest));
    EXPECT_FALSE(device.engine->isMuted());
    // Nobody is told.
    EXPECT_EQ(device.sent().size(), before);
    device.engine->report(CallLinkState::failed, toGuest);
    EXPECT_EQ(device.state().connection, RoomConnection::incomplete);
}

TEST(GuestRoomCall, aChimeSaysWhoComesAndWhoGoesInAGuestRoom) {
    using Chimed = std::vector<CallChime>;
    Device device;
    const Other early(1, device.relay);
    const Other guest(3, device.relay);
    const Other another(4, device.relay);
    // One that was there before this device, whose join reached it late.
    early.say(GuestSignal::join("Early"), guestNow - 5);
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 1; }));
    device.engine->report(CallLinkState::connected, device.engine->offered().front());
    EXPECT_EQ(device.engine->chimes(), Chimed{});
    guest.say(GuestSignal::join("Guest"));
    another.say(GuestSignal::join("Another"));
    ASSERT_TRUE(eventually([&] { return device.engine->offered().size() == 3; }));
    for (const auto& link : device.engine->offered())
        device.engine->report(CallLinkState::connected, link);
    EXPECT_EQ(device.engine->chimes(), Chimed{CallChime::came});
    // One that leaves and one that is put out.
    guest.say(GuestSignal::leave());
    EXPECT_TRUE(eventually(
        [&] { return device.engine->chimes() == Chimed{CallChime::came, CallChime::went}; }));
    device.uptime->passed += 1'000;
    device.call->remove(another.id());
    EXPECT_EQ(device.engine->chimes(),
              (Chimed{CallChime::came, CallChime::went, CallChime::went}));
    // None once they are switched off.
    auto choices = std::make_shared<CallChoices>();
    choices->setChimes(false);
    device.call->setChoices(choices);
    device.uptime->passed += 1'000;
    device.call->remove(early.id());
    EXPECT_EQ(device.engine->chimes().size(), 3u);
}

TEST(GuestRoomCall, noDecisionOfAHostGoesPastTheLastMoment) {
    Device device;
    Other guest(3, device.relay);
    Other host(1, device.relay, true);
    guest.say(GuestSignal::join("Guest"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 1; }));
    host.say(GuestSignal::mute(guest.id(), false, GuestSignal::maxAt));
    device.call->setSilenced(true, guest.id());
    EXPECT_EQ(device.sent(Type::mute),
              Signals{GuestSignal::mute(guest.id(), true, GuestSignal::maxAt)});
    EXPECT_TRUE(device.participant(guest.id())->isSilenced);
    // Nothing comes after it, and of two at the same moment silenced stands.
    device.call->setSilenced(false, guest.id());
    EXPECT_EQ(device.count(Type::mute), 1u);
    EXPECT_TRUE(device.participant(guest.id())->isSilenced);
}

TEST(GuestRoomCall, aHostsOwnDecisionComesAfterTheOneItHolds) {
    Device device;
    Other guest(3, device.relay);
    Other host(1, device.relay, true);
    guest.say(GuestSignal::join("Guest"));
    host.say(GuestSignal::join("Host"));
    ASSERT_TRUE(eventually([&] { return device.state().participants.size() == 2; }));
    // With nothing held, the decision takes this device's clock.
    device.call->setSilenced(true, guest.id());
    EXPECT_EQ(device.sent(Type::mute), Signals{GuestSignal::mute(guest.id(), true, nowMs)});

    // Another host, whose clock runs a minute ahead, lifts it.
    host.say(GuestSignal::mute(guest.id(), false, nowMs + 60'000));
    ASSERT_TRUE(eventually([&] { return !device.participant(guest.id())->isSilenced; }));
    device.call->setSilenced(true, guest.id());
    EXPECT_EQ(device.sent(Type::mute), (Signals{GuestSignal::mute(guest.id(), true, nowMs),
                                                GuestSignal::mute(guest.id(), true,
                                                                  nowMs + 60'001)}));
    EXPECT_TRUE(device.participant(guest.id())->isSilenced);
}

}  // namespace
}  // namespace kannu
