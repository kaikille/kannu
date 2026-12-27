// The call engine on WebRTC behind kannu_webrtc.h, as WebRTCCallEngine.swift is on the Mac: links,
// sound, and a screen either way on the video section every description carries. screen.cc
// holds what moves a screen's pictures, portal_screen_source.cc the desktop's capture.

#include "kannu_webrtc.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "api/audio/audio_device.h"
#include "api/audio/create_audio_device_module.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/create_peerconnection_factory.h"
#include "api/environment/environment_factory.h"
#include "api/field_trials_view.h"
#include "api/jsep.h"
#include "api/media_stream_interface.h"
#include "api/peer_connection_interface.h"
#include "api/rtp_transceiver_interface.h"
#include "api/set_local_description_observer_interface.h"
#include "api/set_remote_description_observer_interface.h"
#include "api/stats/rtc_stats_collector_callback.h"
#include "api/stats/rtcstats_objects.h"
#include "api/transport/bitrate_settings.h"
#include "api/video_codecs/video_decoder_factory_template.h"
#include "api/video_codecs/video_decoder_factory_template_libvpx_vp8_adapter.h"
#include "api/video_codecs/video_encoder_factory_template.h"
#include "call_mixer.h"
#include "chimes.h"
#include "chosen_devices.h"
#include "devices.h"
#include "own_loudness.h"
#include "pause_clock.h"
#include "pc/session_description.h"
#include "rtc_base/network_constants.h"
#include "rtc_base/ssl_adapter.h"
#include "rtc_base/thread.h"
#include "say_back.h"
#include "screen.h"
#include "silent_audio_device.h"
#include "sound_processing.h"
#include "talk_gate.h"
#include "vp8_encoder.h"

#if defined(WEBRTC_WIN)
#include "rtc_base/win32_socket_init.h"
#endif

#define KANNU_EXPORT extern "C" KANNU_CALL_API

namespace {

using kannu_webrtc::Clock;
using kannu_webrtc::ScreenFeed;
using kannu_webrtc::ScreenRenderer;
using kannu_webrtc::ScreenTrackSource;
using std::chrono::milliseconds;
using LinkCallback = decltype(KannuCallCallbacks::on_link);

// How long a step of WebRTC's own, such as making a description, may take before the engine
// gives up on it.
constexpr milliseconds stepTimeout(10000);
// WebRTC assumes 300 kbit/s until it has measured a link, and on the Mac the encoder, having
// spent seconds of that on a share's first picture, dropped the pictures after it.
constexpr int assumedBitrate = 1500000;

KannuCallShareLimits limitsOf(KannuCallShareQuality quality) {
    switch (quality) {
    case KANNU_CALL_SHARE_LIGHTER:
        return {1280, 30, 1500000};
    case KANNU_CALL_SHARE_HIGHER:
        return {1920, 60, 6000000};
    case KANNU_CALL_SHARE_NORMAL:
        break;
    }
    return {1920, 30, 2500000};
}

webrtc::VideoTrackInterface::ContentHint hintFor(KannuCallSharePriority priority) {
    using Hint = webrtc::VideoTrackInterface::ContentHint;
    return priority == KANNU_CALL_SHARE_SHARPNESS ? Hint::kText : Hint::kFluid;
}

char* copied(const std::string& text) {
    char* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (out) std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}

KannuCallStatus failed(char** error, const std::string& text,
                       KannuCallStatus status = KANNU_CALL_FAILED) {
    if (error) *error = copied(text);
    return status;
}

constexpr const char* noMicrophone = "no device to record from";

#if defined(WEBRTC_LINUX)
// Why the sound server named no devices. WebRTC uses PulseAudio's servers alone on Linux.
const char* without(kannu_webrtc::PulseAnswer answer) {
    return answer == kannu_webrtc::PulseAnswer::noAnswer ? "the sound server does not answer"
                                                         : "there is no sound server";
}
#endif

// One value that a WebRTC thread delivers and a caller waits for.
template <typename Value>
class Pending {
public:
    void set(Value value) {
        std::lock_guard lock(mutex_);
        if (value_) return;
        value_ = std::move(value);
        ready_.notify_all();
    }

    std::optional<Value> wait(milliseconds timeout) {
        std::unique_lock lock(mutex_);
        ready_.wait_for(lock, timeout, [this] { return value_.has_value(); });
        return std::move(value_);
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    std::optional<Value> value_;
};

struct Made {
    std::unique_ptr<webrtc::SessionDescriptionInterface> description;
    std::string error;
};

class MakeObserver : public webrtc::CreateSessionDescriptionObserver {
public:
    void OnSuccess(webrtc::SessionDescriptionInterface* description) override {
        result.set(Made{std::unique_ptr<webrtc::SessionDescriptionInterface>(description), {}});
    }
    void OnFailure(webrtc::RTCError error) override {
        result.set(Made{nullptr, error.message()});
    }

    Pending<Made> result;
};

class SetLocalObserver : public webrtc::SetLocalDescriptionObserverInterface {
public:
    void OnSetLocalDescriptionComplete(webrtc::RTCError error) override {
        result.set(error.ok() ? std::string() : std::string(error.message()));
    }

    Pending<std::string> result;
};

class SetRemoteObserver : public webrtc::SetRemoteDescriptionObserverInterface {
public:
    void OnSetRemoteDescriptionComplete(webrtc::RTCError error) override {
        result.set(error.ok() ? std::string() : std::string(error.message()));
    }

    Pending<std::string> result;
};

// WebRTC's own settings, all as they come but one. What waits over 2 seconds to be sent, WebRTC
// would send faster than it measured the connection to carry, and on a poor one a whole screen
// is then lost again and again.
struct WebRTCSettings : webrtc::FieldTrialsView {
    std::string Lookup(absl::string_view key) const override {
        return key == "WebRTC-Pacer-DrainQueue" ? "Disabled" : "";
    }
    std::unique_ptr<webrtc::FieldTrialsView> CreateCopy() const override {
        return std::make_unique<WebRTCSettings>();
    }
};

struct Counters {
    uint64_t sent = 0;
    uint64_t received = 0;
    double played = 0;
    uint64_t signs = 0;
    KannuCallRoute route = KANNU_CALL_ROUTE_NONE;
    KannuCallShareCounters share{};
};

// By the pair of addresses the link uses.
KannuCallRoute routeOf(const webrtc::RTCStatsReport& report) {
    for (const auto* transport : report.GetStatsOfType<webrtc::RTCTransportStats>()) {
        if (!transport->selected_candidate_pair_id) continue;
        const auto* pair = report.GetAs<webrtc::RTCIceCandidatePairStats>(
            *transport->selected_candidate_pair_id);
        if (!pair) continue;
        const auto candidate = [&](const std::optional<std::string>& id) {
            const auto* stats = id ? report.Get(*id) : nullptr;
            return static_cast<const webrtc::RTCIceCandidateStats*>(stats);
        };
        const auto* own = candidate(pair->local_candidate_id);
        const auto* other = candidate(pair->remote_candidate_id);
        if (!own || !other) continue;
        if (own->candidate_type == "relay")
            return own->relay_protocol == "udp" ? KANNU_CALL_ROUTE_TURN : KANNU_CALL_ROUTE_TURN_TCP;
        return other->candidate_type == "relay" ? KANNU_CALL_ROUTE_TURN : KANNU_CALL_ROUTE_DIRECT;
    }
    return KANNU_CALL_ROUTE_NONE;
}

class StatsObserver : public webrtc::RTCStatsCollectorCallback {
public:
    void OnStatsDelivered(const webrtc::scoped_refptr<const webrtc::RTCStatsReport>& report) override {
        Counters counters;
        for (const auto* stream : report->GetStatsOfType<webrtc::RTCOutboundRtpStreamStats>()) {
            if (stream->kind == "audio") counters.sent += stream->packets_sent.value_or(0);
            if (stream->kind != "video") continue;
            counters.share = {stream->frames_encoded.value_or(0), stream->frame_width.value_or(0),
                              stream->frame_height.value_or(0),
                              uint32_t(stream->target_bitrate.value_or(0)),
                              stream->content_type == "screenshare" ? KANNU_CALL_SHARE_SHARPNESS
                                                                    : KANNU_CALL_SHARE_MOVEMENT,
                              {},
                              0};
        }
        for (const auto* stream : report->GetStatsOfType<webrtc::RTCInboundRtpStreamStats>()) {
            if (stream->kind != "audio") continue;
            counters.received += stream->packets_received.value_or(0);
            // Counted once the sound is at its volume, which leaves the mixer room.
            counters.played += stream->total_audio_energy.value_or(0) *
                               (kannu_webrtc::CallMixer::headroom *
                                kannu_webrtc::CallMixer::headroom);
        }
        for (const auto* pair : report->GetStatsOfType<webrtc::RTCIceCandidatePairStats>())
            counters.signs +=
                pair->requests_received.value_or(0) + pair->responses_received.value_or(0);
        for (const auto* transport : report->GetStatsOfType<webrtc::RTCTransportStats>())
            counters.signs += transport->packets_received.value_or(0);
        counters.route = routeOf(*report);
        result.set(counters);
    }

    Pending<Counters> result;
};

// Opens once; everyone waiting, before or after, goes on.
class Gate {
public:
    void open() {
        std::lock_guard lock(mutex_);
        open_ = true;
        opened_.notify_all();
    }

    void wait(milliseconds timeout) {
        std::unique_lock lock(mutex_);
        opened_.wait_for(lock, timeout, [this] { return open_; });
    }

private:
    std::mutex mutex_;
    std::condition_variable opened_;
    bool open_ = false;
};

// WebRTC calls it on its signaling thread; it hands on the two changes the engine needs.
class LinkObserver final : public webrtc::PeerConnectionObserver {
public:
    LinkObserver(std::string link, LinkCallback onLink, void* context)
        : link_(std::move(link)), onLink_(onLink), context_(context) {}

    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override {}
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override {}
    void OnIceCandidate(const webrtc::IceCandidate*) override {}

    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState state) override {
        if (state == webrtc::PeerConnectionInterface::kIceGatheringComplete) gathered.open();
    }

    void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState state) override {
        using State = webrtc::PeerConnectionInterface::PeerConnectionState;
        KannuCallLinkState reported;
        switch (state) {
        case State::kConnected:
            reported = KANNU_CALL_LINK_CONNECTED;
            break;
        case State::kFailed:
            reported = KANNU_CALL_LINK_FAILED;
            break;
        // WebRTC keeps trying a link that lost its packets, and reports failed when it gives up.
        case State::kConnecting:
        case State::kDisconnected:
            reported = KANNU_CALL_LINK_CONNECTING;
            break;
        default:
            return;
        }
        std::lock_guard lock(mutex_);
        if (!closed_ && onLink_) onLink_(context_, link_.c_str(), reported);
    }

    // After this returns, the engine's callback hears nothing more of the link.
    void close() {
        std::lock_guard lock(mutex_);
        closed_ = true;
    }

    Gate gathered;

private:
    std::string link_;
    LinkCallback onLink_;
    void* context_;
    std::mutex mutex_;
    bool closed_ = false;
};

// Hands the sound that arrives on a link to a SayBack.
class ArrivingSound final : public webrtc::AudioTrackSinkInterface {
public:
    ArrivingSound(webrtc::scoped_refptr<webrtc::AudioTrackInterface> track,
                  std::shared_ptr<kannu_webrtc::SayBack> sayBack)
        : track_(std::move(track)), sayBack_(std::move(sayBack)) {
        track_->AddSink(this);
    }
    ~ArrivingSound() override {
        track_->RemoveSink(this);
        sayBack_->end();
    }

    void OnData(const void* samples, int bits, int rate, size_t channels,
                size_t length) override {
        if (bits != 16) return;
        sayBack_->hear({{static_cast<const int16_t*>(samples), length * channels}, channels, rate});
    }

private:
    const webrtc::scoped_refptr<webrtc::AudioTrackInterface> track_;
    const std::shared_ptr<kannu_webrtc::SayBack> sayBack_;
};

struct Link {
    // The video section: where this device's screen goes out and the other's comes in.
    struct Screen {
        webrtc::scoped_refptr<webrtc::RtpSenderInterface> sender;
        webrtc::scoped_refptr<webrtc::VideoTrackInterface> track;
        std::shared_ptr<ScreenRenderer> renderer;
    };

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> connection;
    std::unique_ptr<LinkObserver> observer;
    webrtc::Thread* worker = nullptr;
    // Set once, under the engine's mutex.
    std::optional<Screen> screen;
    std::unique_ptr<ArrivingSound> saidBack;

    ~Link() {
        saidBack.reset();
        if (screen) {
            if (screen->track)
                worker->BlockingCall([&] { screen->track->RemoveSink(screen->renderer.get()); });
            screen->renderer->close();
        }
        if (observer) observer->close();
        if (connection) connection->Close();
    }
};

struct Share {
    Share(webrtc::scoped_refptr<webrtc::VideoTrackInterface> track,
          webrtc::scoped_refptr<ScreenTrackSource> source, int longestSide)
        : track(std::move(track)), feed(std::move(source), longestSide) {}

    const webrtc::scoped_refptr<webrtc::VideoTrackInterface> track;
    ScreenFeed feed;
};

// Runs the engine's timed work, a share's repeated pictures and the end of a link's screen, on a
// thread of its own: work returns when it is due again, nothing when only a wake starts it.
class Ticker {
public:
    explicit Ticker(std::function<std::optional<Clock::time_point>()> work)
        : work_(std::move(work)), thread_([this] { run(); }) {}

    ~Ticker() {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_all();
        thread_.join();
    }

    void wake() {
        {
            std::lock_guard lock(mutex_);
            woken_ = true;
        }
        wake_.notify_all();
    }

private:
    void run() {
        while (true) {
            const auto next = work_();
            std::unique_lock lock(mutex_);
            const auto ready = [this] { return woken_ || stopping_; };
            if (next)
                wake_.wait_until(lock, *next, ready);
            else
                wake_.wait(lock, ready);
            if (stopping_) return;
            woken_ = false;
        }
    }

    const std::function<std::optional<Clock::time_point>()> work_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool woken_ = false;
    bool stopping_ = false;
    std::thread thread_;
};

std::string keepingLoopbackCandidates(const std::string& sdp) {
    std::istringstream lines(sdp);
    std::string out;
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("a=candidate:", 0) == 0) {
            std::istringstream fields(line);
            std::string field;
            std::vector<std::string> all;
            while (fields >> field) all.push_back(field);
            if (all.size() <= 4 || (all[4] != "127.0.0.1" && all[4] != "::1")) continue;
        }
        out += line;
        out += "\r\n";
    }
    return out;
}

bool sameName(const std::string& left, const char* right) {
    return left.size() == std::strlen(right) &&
           std::equal(left.begin(), left.end(), right, [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) ==
                      std::tolower(static_cast<unsigned char>(b));
           });
}

}  // namespace

struct KannuCallEngine {
#if defined(WEBRTC_WIN)
    // WebRTC leaves starting Winsock to the program; without it no socket opens and an offer
    // carries no candidates. Declared first, so it outlives the threads below.
    webrtc::WinsockInitializer winsock;
#endif
    KannuCallAudio audio = KANNU_CALL_AUDIO_DEVICES;
    bool loopbackOnly = false;
    std::vector<std::string> stunServers;
    webrtc::PeerConnectionInterface::IceServer turnServer;
    bool turnOnly = false;
    milliseconds gatheringTimeout{2000};
    milliseconds screenRefresh{1000};
    milliseconds screenTimeout{3000};
    KannuCallCallbacks callbacks{};
    void* context = nullptr;

    std::unique_ptr<webrtc::Thread> network;
    std::unique_ptr<webrtc::Thread> worker;
    std::unique_ptr<webrtc::Thread> signaling;
    std::unique_ptr<Ticker> ticker;

    // Held while a share starts, stops or changes and while a link takes the share's track, so
    // no link keeps the track of a share that ended or the limits of an earlier quality. Taken
    // before mutex, never after it.
    std::mutex shareMutex;
    KannuCallShareQuality quality = KANNU_CALL_SHARE_NORMAL;
    KannuCallSharePriority priority = KANNU_CALL_SHARE_MOVEMENT;
    // Held while the microphone is muted or unmuted and while the noise suppression is switched, so
    // that two calls do not mix. Taken before mutex.
    std::mutex muteMutex;
    // Held while the last link's devices are closed and while a link is added, whose devices open
    // after that. Taken before mutex.
    std::mutex lastLinkMutex;
    // Guards the members below. Never held while waiting on WebRTC, apart from start(), before
    // which there is nothing to do.
    std::mutex mutex;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    webrtc::scoped_refptr<webrtc::AudioTrackInterface> track;
    std::map<std::string, std::shared_ptr<Link>> links;
    std::shared_ptr<Share> share;
    // Null with the silent audio device.
    webrtc::scoped_refptr<webrtc::AudioProcessing> processing;
    bool suppressesNoise = true;
    // Used and released on the worker thread.
    webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> module;

    // The worker thread takes its mutex, so it is never held while waiting on WebRTC.
    const std::shared_ptr<kannu_webrtc::DevicePicks> picks =
        std::make_shared<kannu_webrtc::DevicePicks>();
    const std::shared_ptr<kannu_webrtc::OwnLoudness> ownLoudness =
        std::make_shared<kannu_webrtc::OwnLoudness>();
    const std::shared_ptr<kannu_webrtc::GateChoices> gate =
        std::make_shared<kannu_webrtc::GateChoices>();
    const std::shared_ptr<kannu_webrtc::PauseClock::Pauses> pauses =
        std::make_shared<kannu_webrtc::PauseClock::Pauses>(0);
    const std::shared_ptr<kannu_webrtc::Chimes> chimes = std::make_shared<kannu_webrtc::Chimes>();
    const std::shared_ptr<kannu_webrtc::SayBack> saying = std::make_shared<kannu_webrtc::SayBack>();

    KannuCallStatus start(char** error);
    void stop();
    void setMuted(bool muted);
    void setNoiseSuppression(bool isOn);
    KannuCallStatus sayBack(const std::string& id);
    KannuCallStatus setPlaying(const std::string& id, bool playing);
    KannuCallStatus setVolume(const std::string& id, int percent);
    KannuCallStatus isPlaying(const std::string& id, int* playing);
    KannuCallStatus offer(const std::string& id, char** sdp, char** error);
    KannuCallStatus answer(const std::string& id, const std::string& offer, char** sdp,
                           char** error);
    KannuCallStatus accept(const std::string& id, const std::string& answer, char** error);
    void close(const std::string& id);
    void closeUnusedDevices();
    KannuCallStatus abandon(const std::string& id, std::shared_ptr<Link> link, char** error,
                            const std::string& problem);
    std::optional<Counters> counters(const std::string& id, KannuCallStatus& status);
    int loudness(const std::string& id);

    using UsedDevices = std::pair<std::optional<std::string>, std::optional<std::string>>;
    void setDevices(std::string wantedMicrophone, std::string wantedSpeaker);
    UsedDevices usedDevices();

    KannuCallStatus shareStart();
    void setShare(KannuCallShareQuality quality, KannuCallSharePriority priority);
    void sharePicture(const KannuCallPicture& picture);
    void shareStop();
    void watch(const std::string& id, bool watching);
    std::optional<Clock::time_point> tick();

private:
    std::shared_ptr<Link> open(const std::string& id, bool offering, std::string& error);
    Link::Screen readyScreen(webrtc::RtpTransceiverInterface& transceiver, const std::string& id);
    void attachShare(Link& link);
    void limit(webrtc::RtpSenderInterface& sender);
    void preferScreenCodecs(webrtc::RtpTransceiverInterface& transceiver);
    void preferSoundCodecs(webrtc::RtpTransceiverInterface& transceiver);
    std::optional<std::string> describe(const std::shared_ptr<Link>& link, bool offering,
                                        std::string& error);
    bool isCurrent(const std::string& id, const std::shared_ptr<Link>& link);
};

KannuCallStatus KannuCallEngine::start(char** error) {
    std::lock_guard lock(mutex);
    if (factory) return KANNU_CALL_OK;

#if defined(WEBRTC_LINUX)
    if (audio == KANNU_CALL_AUDIO_DEVICES) {
        kannu_webrtc::PulseDevices heard;
        const auto answer = kannu_webrtc::pulseDevices(heard);
        if (answer != kannu_webrtc::PulseAnswer::devices)
            return failed(error, without(answer));
        // WebRTC's own count is never 0 here, since it counts the system's default as a device.
        if (heard.sources.empty()) return failed(error, noMicrophone, KANNU_CALL_NO_MICROPHONE);
    }
#endif
    const webrtc::Environment environment = webrtc::CreateEnvironment();
    auto device = worker->BlockingCall([&]() -> webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> {
        webrtc::scoped_refptr<webrtc::AudioDeviceModule> system;
        if (audio == KANNU_CALL_AUDIO_SILENT)
            system = webrtc::make_ref_counted<kannu_webrtc::SilentAudioDevice>();
        else
            system = webrtc::CreateAudioDeviceModule(
                environment, webrtc::AudioDeviceModule::kPlatformDefaultAudio);
        // The factory below ends the program when its device does not start.
        if (!system || system->Init() != 0) return nullptr;
        return webrtc::make_ref_counted<kannu_webrtc::ChosenDevices>(
            std::move(system), picks, kannu_webrtc::ChosenDevices::here, chimes);
    });
    if (!device) return failed(error, "WebRTC started no audio device module");

    // WebRTC makes one of its own when it gets none.
    const auto processing = kannu_webrtc::soundProcessing(environment, ownLoudness);

    auto made = webrtc::CreatePeerConnectionFactory(
        network.get(), worker.get(), signaling.get(), device,
        webrtc::CreateBuiltinAudioEncoderFactory(), webrtc::CreateBuiltinAudioDecoderFactory(),
        std::make_unique<
            webrtc::VideoEncoderFactoryTemplate<kannu_webrtc::Vp8EncoderAdapter>>(),
        std::make_unique<
            webrtc::VideoDecoderFactoryTemplate<webrtc::LibvpxVp8DecoderTemplateAdapter>>(),
        webrtc::make_ref_counted<kannu_webrtc::CallMixer>(chimes, saying), processing,
        std::make_unique<kannu_webrtc::TalkGate>(gate, pauses),
        std::make_unique<WebRTCSettings>());
    if (!made) return failed(error, "WebRTC made no peer connection factory");
    if (processing) kannu_webrtc::suppressNoise(*processing, suppressesNoise);

    if (audio == KANNU_CALL_AUDIO_DEVICES &&
        worker->BlockingCall([&] { return device->RecordingDevices(); }) <= 0)
        return failed(error, noMicrophone, KANNU_CALL_NO_MICROPHONE);

    if (loopbackOnly) {
        // Loopback is the one kind WebRTC ignores by default. An adapter whose kind WebRTC
        // cannot tell is not ignored, so describe() also drops its candidates.
        webrtc::PeerConnectionFactoryInterface::Options options;
        options.disable_network_monitor = true;
        options.network_ignore_mask = webrtc::ADAPTER_TYPE_ETHERNET | webrtc::ADAPTER_TYPE_WIFI |
                                      webrtc::ADAPTER_TYPE_CELLULAR | webrtc::ADAPTER_TYPE_VPN;
        made->SetOptions(options);
    }

    auto source = made->CreateAudioSource(webrtc::AudioOptions());
    track = made->CreateAudioTrack("audio", source.get());
    factory = made;
    module = device;
    this->processing = processing;
    return KANNU_CALL_OK;
}

void KannuCallEngine::stop() {
    std::map<std::string, std::shared_ptr<Link>> closing;
    std::shared_ptr<Share> ended;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> released;
    webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> device;
    {
        std::lock_guard sharing(shareMutex);
        std::lock_guard lock(mutex);
        closing.swap(links);
        ended = std::move(share);
        track = nullptr;
        released = std::move(factory);
        device = std::move(module);
        processing = nullptr;
    }
    closing.clear();
    ended.reset();
    released = nullptr;
    if (!device) return;
    worker->BlockingCall([&] {
        device->retire();
        device = nullptr;
    });
}

void KannuCallEngine::setDevices(std::string wantedMicrophone, std::string wantedSpeaker) {
    {
        std::lock_guard lock(picks->mutex);
        picks->microphone.wanted = std::move(wantedMicrophone);
        picks->speaker.wanted = std::move(wantedSpeaker);
    }
    webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> device;
    {
        std::lock_guard lock(mutex);
        device = module;
    }
    if (!device) return;
    worker->BlockingCall([&] {
        device->follow();
        // The last reference when the call ended meanwhile.
        device = nullptr;
    });
}

KannuCallEngine::UsedDevices KannuCallEngine::usedDevices() {
    std::lock_guard lock(picks->mutex);
    return {picks->microphone.used, picks->speaker.used};
}

void KannuCallEngine::setMuted(bool muted) {
    std::lock_guard muting(muteMutex);
    webrtc::scoped_refptr<webrtc::AudioTrackInterface> track;
    webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> device;
    {
        std::lock_guard lock(mutex);
        track = this->track;
        device = module;
    }
    if (!track) return;
    // Off first and on last: nothing goes out that was recorded while muted.
    if (muted) track->set_enabled(false);
    worker->BlockingCall([&] {
        device->setMuted(muted);
        device = nullptr;
    });
    if (muted) {
        ++*pauses;
        ++gate->mutes;
    }
    if (!muted) track->set_enabled(true);
}

void KannuCallEngine::setNoiseSuppression(bool isOn) {
    std::lock_guard muting(muteMutex);
    webrtc::scoped_refptr<webrtc::AudioProcessing> processing;
    {
        std::lock_guard lock(mutex);
        suppressesNoise = isOn;
        processing = this->processing;
    }
    if (processing) kannu_webrtc::suppressNoise(*processing, isOn);
}

namespace {

// Another device's description. WebRTC gives each audio section a track of its own, and
// setPlaying switches one, so a description with a second one is refused. WebRTC puts the packet
// before into each sound packet when the description names "red" before Opus.
std::unique_ptr<webrtc::SessionDescriptionInterface> received(webrtc::SdpType type,
                                                              const std::string& sdp,
                                                              std::string& error) {
    auto description = webrtc::CreateSessionDescription(type, sdp);
    if (!description) {
        error = "not a session description";
        return nullptr;
    }
    int sounds = 0;
    for (auto& content : description->description()->contents()) {
        auto* media = content.media_description();
        if (!media || media->type() != webrtc::MediaType::AUDIO) continue;
        ++sounds;
        // Left in, they are the only streams the track's volume holds for, and one that comes
        // under another SSRC plays at full volume.
        for (auto& stream : media->mutable_streams()) {
            stream.ssrcs.clear();
            stream.ssrc_groups.clear();
        }
        auto codecs = media->codecs();
        std::stable_partition(codecs.begin(), codecs.end(),
                              [](const auto& codec) { return sameName(codec.name, "red"); });
        media->set_codecs(codecs);
    }
    if (sounds < 2) return description;
    error = "a description with more than one audio section";
    return nullptr;
}

webrtc::scoped_refptr<webrtc::RtpReceiverInterface> audioReceiver(const Link& link) {
    for (const auto& transceiver : link.connection->GetTransceivers())
        if (transceiver->media_type() == webrtc::MediaType::AUDIO && !transceiver->stopped())
            return transceiver->receiver();
    return nullptr;
}

// The track of the link's incoming sound. A disabled remote audio track plays at volume 0.
webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> incomingAudio(const Link& link) {
    const auto receiver = audioReceiver(link);
    return receiver ? receiver->track() : nullptr;
}

bool playAt(const Link& link, int percent) {
    const auto track = incomingAudio(link);
    if (!track || track->kind() != webrtc::MediaStreamTrackInterface::kAudioKind) return false;
    static_cast<webrtc::AudioTrackInterface*>(track.get())
        ->GetSource()
        ->SetVolume(std::clamp(percent, 0, 100 * kannu_webrtc::CallMixer::headroom) /
                    (100.0 * kannu_webrtc::CallMixer::headroom));
    return true;
}

}  // namespace

KannuCallStatus KannuCallEngine::setVolume(const std::string& id, int percent) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    if (!link) return KANNU_CALL_NO_SUCH_LINK;
    return playAt(*link, percent) ? KANNU_CALL_OK : KANNU_CALL_FAILED;
}

KannuCallStatus KannuCallEngine::setPlaying(const std::string& id, bool playing) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    if (!link) return KANNU_CALL_NO_SUCH_LINK;
    auto track = incomingAudio(*link);
    if (!track) return KANNU_CALL_FAILED;
    track->set_enabled(playing);
    return KANNU_CALL_OK;
}

KannuCallStatus KannuCallEngine::sayBack(const std::string& id) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    if (!link) return KANNU_CALL_NO_SUCH_LINK;
    const auto track = incomingAudio(*link);
    if (!track || track->kind() != webrtc::MediaStreamTrackInterface::kAudioKind)
        return KANNU_CALL_FAILED;
    track->set_enabled(false);
    auto arriving = std::make_unique<ArrivingSound>(
        webrtc::scoped_refptr<webrtc::AudioTrackInterface>(
            static_cast<webrtc::AudioTrackInterface*>(track.get())),
        saying);
    std::lock_guard lock(mutex);
    std::swap(link->saidBack, arriving);
    return KANNU_CALL_OK;
}

KannuCallStatus KannuCallEngine::isPlaying(const std::string& id, int* playing) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    if (!link) return KANNU_CALL_NO_SUCH_LINK;
    auto track = incomingAudio(*link);
    if (!track) return KANNU_CALL_FAILED;
    if (playing) *playing = track->enabled() ? 1 : 0;
    return KANNU_CALL_OK;
}

std::shared_ptr<Link> KannuCallEngine::open(const std::string& id, bool offering,
                                            std::string& error) {
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    webrtc::scoped_refptr<webrtc::AudioTrackInterface> track;
    std::shared_ptr<Link> replaced;
    {
        std::lock_guard lock(mutex);
        factory = this->factory;
        track = this->track;
        if (auto found = links.find(id); found != links.end()) {
            replaced = std::move(found->second);
            links.erase(found);
        }
    }
    replaced.reset();
    if (!factory) return nullptr;

    webrtc::PeerConnectionInterface::RTCConfiguration configuration;
    configuration.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
    configuration.bundle_policy = webrtc::PeerConnectionInterface::kBundlePolicyMaxBundle;
    configuration.rtcp_mux_policy = webrtc::PeerConnectionInterface::kRtcpMuxPolicyRequire;
    configuration.tcp_candidate_policy = webrtc::PeerConnectionInterface::kTcpCandidatePolicyDisabled;
    configuration.continual_gathering_policy = webrtc::PeerConnectionInterface::GATHER_ONCE;
    if (!stunServers.empty()) {
        webrtc::PeerConnectionInterface::IceServer server;
        server.urls = stunServers;
        configuration.servers.push_back(server);
    }
    if (!turnServer.urls.empty()) configuration.servers.push_back(turnServer);
    if (turnOnly) configuration.type = webrtc::PeerConnectionInterface::kRelay;

    auto link = std::make_shared<Link>();
    link->observer = std::make_unique<LinkObserver>(id, callbacks.on_link, context);
    link->worker = worker.get();
    webrtc::PeerConnectionDependencies dependencies(link->observer.get());
    auto connection = factory->CreatePeerConnectionOrError(configuration, std::move(dependencies));
    if (!connection.ok()) {
        error = std::string("WebRTC could not open a link: ") + connection.error().message();
        return nullptr;
    }
    link->connection = connection.MoveValue();
    webrtc::BitrateSettings bitrate;
    bitrate.start_bitrate_bps = assumedBitrate;
    link->connection->SetBitrate(bitrate);
    // One transceiver that sends this device's audio and receives the other's. On an answering
    // link the offer's audio section takes it over.
    auto added = link->connection->AddTrack(track, {"kannu"});
    if (!added.ok()) {
        error = std::string("WebRTC took no audio track: ") + added.error().message();
        return nullptr;
    }
    added.value()->SetFrameTransformer(webrtc::make_ref_counted<kannu_webrtc::PauseClock>(pauses));
    playAt(*link, 100);
    if (offering) {
        // The video section of src/docs/design.md's Screen sharing, open both ways from the
        // start.
        webrtc::RtpTransceiverInit both;
        both.direction = webrtc::RtpTransceiverDirection::kSendRecv;
        auto video = link->connection->AddTransceiver(webrtc::MediaType::VIDEO, both);
        if (video.ok()) link->screen = readyScreen(*video.value(), id);
    }

    {
        std::lock_guard adding(lastLinkMutex);
        std::lock_guard lock(mutex);
        links[id] = link;
    }
    if (link->screen) attachShare(*link);
    return link;
}

// Readies a video section to carry a screen either way.
Link::Screen KannuCallEngine::readyScreen(webrtc::RtpTransceiverInterface& transceiver,
                                          const std::string& id) {
    preferScreenCodecs(transceiver);
    Link::Screen screen{transceiver.sender(), nullptr,
                        std::make_shared<ScreenRenderer>(id, callbacks, context,
                                                         Clock::duration(screenTimeout),
                                                         [this] { ticker->wake(); })};
    auto received = transceiver.receiver()->track();
    if (received && received->kind() == webrtc::MediaStreamTrackInterface::kVideoKind) {
        screen.track = webrtc::scoped_refptr<webrtc::VideoTrackInterface>(
            static_cast<webrtc::VideoTrackInterface*>(received.get()));
        worker->BlockingCall([&] {
            screen.track->AddOrUpdateSink(screen.renderer.get(), webrtc::VideoSinkWants());
        });
    }
    return screen;
}

// Holds what a link sends of a share to the quality's limits. Called with shareMutex held.
void KannuCallEngine::limit(webrtc::RtpSenderInterface& sender) {
    auto parameters = sender.GetParameters();
    if (parameters.encodings.empty()) return;
    const auto limits = limitsOf(quality);
    // Left unset, the encoder plans for 60 pictures a second, and on the Mac it then dropped
    // more of the pictures that follow a large one.
    parameters.encodings.front().max_framerate = limits.pictures_per_second;
    parameters.encodings.front().max_bitrate_bps = int(limits.bits_per_second);
    // For sharpness WebRTC sends fewer pictures once the encoder is busy, down to 8 to 12 a second
    // on a computer that manages 17 to 25. For movement it sends smaller ones, which helps.
    parameters.degradation_preference =
        priority == KANNU_CALL_SHARE_SHARPNESS
            ? std::optional(webrtc::DegradationPreference::MAINTAIN_FRAMERATE_AND_RESOLUTION)
            : std::nullopt;
    sender.SetParameters(parameters);
}

// Puts the share's track on a link's video section, or takes it off when nothing is shared.
void KannuCallEngine::attachShare(Link& link) {
    std::lock_guard sharing(shareMutex);
    webrtc::scoped_refptr<webrtc::RtpSenderInterface> sender;
    webrtc::scoped_refptr<webrtc::VideoTrackInterface> shared;
    {
        std::lock_guard lock(mutex);
        if (!link.screen) return;
        sender = link.screen->sender;
        if (share) shared = share->track;
    }
    limit(*sender);
    sender->SetTrack(shared.get());
}

// VP8 with the entries that resend and protect its packets. Without the other codecs a
// description stays far below what one group event may carry.
void KannuCallEngine::preferScreenCodecs(webrtc::RtpTransceiverInterface& transceiver) {
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    {
        std::lock_guard lock(mutex);
        factory = this->factory;
    }
    if (!factory) return;
    const auto all = factory->GetRtpReceiverCapabilities(webrtc::MediaType::VIDEO).codecs;
    std::vector<webrtc::RtpCodecCapability> chosen;
    for (const char* name : {"VP8", "rtx", "red", "ulpfec"})
        for (const auto& codec : all)
            if (sameName(codec.name, name)) chosen.push_back(codec);
    transceiver.SetCodecPreferences(chosen);
}

// All of them in WebRTC's own order, Opus first.
void KannuCallEngine::preferSoundCodecs(webrtc::RtpTransceiverInterface& transceiver) {
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    {
        std::lock_guard lock(mutex);
        factory = this->factory;
    }
    if (!factory) return;
    auto all = factory->GetRtpReceiverCapabilities(webrtc::MediaType::AUDIO).codecs;
    transceiver.SetCodecPreferences(all);
}

bool KannuCallEngine::isCurrent(const std::string& id, const std::shared_ptr<Link>& link) {
    std::lock_guard lock(mutex);
    auto found = links.find(id);
    return found != links.end() && found->second == link;
}

// Makes the offer or the answer, sets it as the local description and returns it once every
// candidate is in it, or after the gathering timeout with the ones found by then.
std::optional<std::string> KannuCallEngine::describe(const std::shared_ptr<Link>& link,
                                                     bool offering, std::string& error) {
    auto make = webrtc::make_ref_counted<MakeObserver>();
    if (offering)
        link->connection->CreateOffer(make.get(), {});
    else
        link->connection->CreateAnswer(make.get(), {});
    auto made = make->result.wait(stepTimeout);
    if (!made || !made->description) {
        error = made ? "WebRTC made no description: " + made->error : "WebRTC made no description";
        return std::nullopt;
    }
    auto setting = webrtc::make_ref_counted<SetLocalObserver>();
    link->connection->SetLocalDescription(std::move(made->description), setting);
    auto set = setting->result.wait(stepTimeout);
    if (!set || !set->empty()) {
        error = "WebRTC refused its own description: " + set.value_or("timed out");
        return std::nullopt;
    }
    link->observer->gathered.wait(gatheringTimeout);
    std::string sdp;
    const auto* local = link->connection->local_description();
    if (!local || !local->ToString(&sdp)) {
        error = "WebRTC made no session description";
        return std::nullopt;
    }
    return loopbackOnly ? keepingLoopbackCandidates(sdp) : sdp;
}

KannuCallStatus KannuCallEngine::offer(const std::string& id, char** sdp, char** error) {
    std::string problem;
    auto link = open(id, true, problem);
    if (!link) return problem.empty() ? KANNU_CALL_NOT_STARTED : failed(error, problem);
    auto described = describe(link, true, problem);
    if (!described) return abandon(id, std::move(link), error, problem);
    if (!isCurrent(id, link)) return abandon(id, std::move(link), error, "the link was closed");
    *sdp = copied(*described);
    return KANNU_CALL_OK;
}

KannuCallStatus KannuCallEngine::answer(const std::string& id, const std::string& offer,
                                        char** sdp, char** error) {
    std::string problem;
    auto link = open(id, false, problem);
    if (!link) return problem.empty() ? KANNU_CALL_NOT_STARTED : failed(error, problem);
    auto remote = received(webrtc::SdpType::kOffer, offer, problem);
    if (!remote) return abandon(id, std::move(link), error, problem);
    auto setting = webrtc::make_ref_counted<SetRemoteObserver>();
    link->connection->SetRemoteDescription(std::move(remote), setting);
    auto set = setting->result.wait(stepTimeout);
    if (!set || !set->empty())
        return abandon(id, std::move(link), error,
                       "WebRTC refused the offer: " + set.value_or("timed out"));
    // The answer uses the video section the offer made: a transceiver added here would get a
    // section of its own. An offer without one leaves the link without a screen.
    for (const auto& transceiver : link->connection->GetTransceivers()) {
        // An answer names the codecs in the offer's order otherwise, "red" first.
        if (transceiver->media_type() == webrtc::MediaType::AUDIO) preferSoundCodecs(*transceiver);
        if (transceiver->media_type() != webrtc::MediaType::VIDEO || transceiver->stopped())
            continue;
        transceiver->SetDirectionWithError(webrtc::RtpTransceiverDirection::kSendRecv);
        auto screen = readyScreen(*transceiver, id);
        {
            std::lock_guard lock(mutex);
            link->screen = std::move(screen);
        }
        attachShare(*link);
        break;
    }
    auto described = describe(link, false, problem);
    if (!described) return abandon(id, std::move(link), error, problem);
    if (!isCurrent(id, link)) return abandon(id, std::move(link), error, "the link was closed");
    *sdp = copied(*described);
    return KANNU_CALL_OK;
}

KannuCallStatus KannuCallEngine::accept(const std::string& id, const std::string& answer,
                                        char** error) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    if (!link) return failed(error, "no such link", KANNU_CALL_NO_SUCH_LINK);
    std::string problem;
    auto remote = received(webrtc::SdpType::kAnswer, answer, problem);
    if (!remote) return failed(error, problem);
    auto setting = webrtc::make_ref_counted<SetRemoteObserver>();
    link->connection->SetRemoteDescription(std::move(remote), setting);
    auto set = setting->result.wait(stepTimeout);
    if (!set || !set->empty())
        return failed(error, "WebRTC refused the answer: " + set.value_or("timed out"));
    return KANNU_CALL_OK;
}

void KannuCallEngine::close(const std::string& id) {
    std::shared_ptr<Link> closing;
    {
        std::lock_guard lock(mutex);
        auto found = links.find(id);
        if (found == links.end()) return;
        closing = std::move(found->second);
        links.erase(found);
    }
    closing.reset();
    closeUnusedDevices();
}

// Ends a link whose offer or answer came to nothing, also one that was closed or replaced while
// it was being made and opened the devices after that.
KannuCallStatus KannuCallEngine::abandon(const std::string& id, std::shared_ptr<Link> link,
                                         char** error, const std::string& problem) {
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end() && found->second == link)
            links.erase(found);
    }
    link.reset();
    closeUnusedDevices();
    return failed(error, problem);
}

// WebRTC opens the devices at the offer and closes them only after a link that connected.
void KannuCallEngine::closeUnusedDevices() {
    std::lock_guard adding(lastLinkMutex);
    webrtc::scoped_refptr<kannu_webrtc::ChosenDevices> device;
    {
        std::lock_guard lock(mutex);
        if (links.empty()) device = module;
    }
    if (!device) return;
    worker->BlockingCall([&] {
        device->StopRecording();
        device->StopPlayout();
        device = nullptr;
    });
}

std::optional<Counters> KannuCallEngine::counters(const std::string& id,
                                                  KannuCallStatus& status) {
    std::shared_ptr<Link> link;
    webrtc::scoped_refptr<webrtc::RtpSenderInterface> sender;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
        if (link && link->screen) sender = link->screen->sender;
    }
    status = KANNU_CALL_NO_SUCH_LINK;
    if (!link) return std::nullopt;
    auto stats = webrtc::make_ref_counted<StatsObserver>();
    link->connection->GetStats(stats.get());
    auto counted = stats->result.wait(stepTimeout);
    status = counted ? KANNU_CALL_OK : KANNU_CALL_FAILED;
    if (!counted || !sender) return counted;
    if (const auto parameters = sender->GetParameters(); !parameters.encodings.empty()) {
        const auto& encoding = parameters.encodings.front();
        counted->share.most.pictures_per_second = uint32_t(encoding.max_framerate.value_or(0));
        counted->share.most.bits_per_second = uint32_t(encoding.max_bitrate_bps.value_or(0));
        counted->share.keeps_rate =
            parameters.degradation_preference ==
            webrtc::DegradationPreference::MAINTAIN_FRAMERATE_AND_RESOLUTION;
    }
    return counted;
}

int KannuCallEngine::loudness(const std::string& id) {
    std::shared_ptr<Link> link;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end()) link = found->second;
    }
    const auto receiver = link ? audioReceiver(*link) : nullptr;
    if (!receiver) return -1;
    // One for each sender of the sound, the newest first.
    for (const auto& source : receiver->GetSources())
        if (source.source_type() == webrtc::RtpSourceType::SSRC)
            return source.audio_level() ? int(*source.audio_level()) : -1;
    return -1;
}

KannuCallStatus KannuCallEngine::shareStart() {
    std::lock_guard sharing(shareMutex);
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    {
        std::lock_guard lock(mutex);
        if (share) return KANNU_CALL_OK;
        factory = this->factory;
    }
    if (!factory) return KANNU_CALL_NOT_STARTED;
    auto source = webrtc::make_ref_counted<ScreenTrackSource>();
    auto made = std::make_shared<Share>(factory->CreateVideoTrack(source, "screen"), source,
                                        int(limitsOf(quality).longest_side));
    made->track->set_content_hint(hintFor(priority));
    std::vector<webrtc::scoped_refptr<webrtc::RtpSenderInterface>> senders;
    {
        std::lock_guard lock(mutex);
        // The call may have ended meanwhile.
        if (this->factory != factory) return KANNU_CALL_NOT_STARTED;
        share = made;
        for (const auto& [id, link] : links)
            if (link->screen) senders.push_back(link->screen->sender);
    }
    for (const auto& sender : senders) sender->SetTrack(made->track.get());
    ticker->wake();
    return KANNU_CALL_OK;
}

void KannuCallEngine::setShare(KannuCallShareQuality quality, KannuCallSharePriority priority) {
    std::lock_guard sharing(shareMutex);
    this->quality = quality;
    this->priority = priority;
    std::shared_ptr<Share> current;
    std::vector<webrtc::scoped_refptr<webrtc::RtpSenderInterface>> senders;
    {
        std::lock_guard lock(mutex);
        current = share;
        for (const auto& [id, link] : links)
            if (link->screen) senders.push_back(link->screen->sender);
    }
    for (const auto& sender : senders) limit(*sender);
    if (!current) return;
    // Every sender hears of the hint and sets its encoder anew.
    current->track->set_content_hint(hintFor(priority));
    current->feed.setLongestSide(int(limitsOf(quality).longest_side));
    ticker->wake();
}

void KannuCallEngine::sharePicture(const KannuCallPicture& picture) {
    std::shared_ptr<Share> current;
    {
        std::lock_guard lock(mutex);
        current = share;
    }
    if (!current) return;
    if (auto buffer = kannu_webrtc::sendable(picture))
        current->feed.send(std::move(buffer), Clock::now());
}

void KannuCallEngine::shareStop() {
    std::lock_guard sharing(shareMutex);
    std::shared_ptr<Share> ended;
    std::vector<webrtc::scoped_refptr<webrtc::RtpSenderInterface>> senders;
    {
        std::lock_guard lock(mutex);
        ended = std::move(share);
        if (!ended) return;
        for (const auto& [id, link] : links)
            if (link->screen) senders.push_back(link->screen->sender);
    }
    for (const auto& sender : senders) sender->SetTrack(nullptr);
}

void KannuCallEngine::watch(const std::string& id, bool watching) {
    std::shared_ptr<ScreenRenderer> renderer;
    {
        std::lock_guard lock(mutex);
        if (auto found = links.find(id); found != links.end() && found->second->screen)
            renderer = found->second->screen->renderer;
    }
    if (renderer) renderer->watch(watching);
}

std::optional<Clock::time_point> KannuCallEngine::tick() {
    const auto now = Clock::now();
    std::shared_ptr<Share> current;
    std::vector<std::shared_ptr<ScreenRenderer>> renderers;
    {
        std::lock_guard lock(mutex);
        current = share;
        for (const auto& [id, link] : links)
            if (link->screen) renderers.push_back(link->screen->renderer);
    }
    std::optional<Clock::time_point> next;
    const auto sooner = [&next](Clock::time_point at) {
        if (!next || at < *next) next = at;
    };
    if (current) sooner(current->feed.refresh(now, screenRefresh));
    for (const auto& renderer : renderers)
        if (auto at = renderer->untilOff(now)) sooner(*at);
    return next;
}

KANNU_EXPORT void kannu_call_string_free(char* text) {
    std::free(text);
}

KANNU_EXPORT KannuCallEngine* kannu_call_engine_new(const KannuCallOptions* options,
                                                    const KannuCallCallbacks* callbacks,
                                                    void* context) {
    static const bool ssl = webrtc::InitializeSSL();
    (void)ssl;
    auto engine = std::make_unique<KannuCallEngine>();
    if (options) {
        engine->audio = options->audio;
        engine->loopbackOnly = options->loopback_only != 0;
        for (size_t i = 0; i < options->stun_server_count; ++i)
            if (options->stun_servers[i]) engine->stunServers.emplace_back(options->stun_servers[i]);
        for (size_t i = 0; i < options->turn_server_count; ++i)
            if (options->turn_servers[i])
                engine->turnServer.urls.emplace_back(options->turn_servers[i]);
        if (options->turn_user) engine->turnServer.username = options->turn_user;
        if (options->turn_password) engine->turnServer.password = options->turn_password;
        engine->turnOnly = options->turn_only != 0;
        if (options->gathering_timeout_ms > 0)
            engine->gatheringTimeout = milliseconds(options->gathering_timeout_ms);
        if (options->screen_refresh_ms > 0)
            engine->screenRefresh = milliseconds(options->screen_refresh_ms);
        if (options->screen_timeout_ms > 0)
            engine->screenTimeout = milliseconds(options->screen_timeout_ms);
    }
    if (callbacks) engine->callbacks = *callbacks;
    engine->context = context;
    engine->network = webrtc::Thread::CreateWithSocketServer();
    engine->worker = webrtc::Thread::Create();
    engine->signaling = webrtc::Thread::Create();
    engine->network->SetName("kannu-network", nullptr);
    engine->worker->SetName("kannu-worker", nullptr);
    engine->signaling->SetName("kannu-signaling", nullptr);
    if (!engine->network->Start() || !engine->worker->Start() || !engine->signaling->Start())
        return nullptr;
    engine->ticker = std::make_unique<Ticker>([raw = engine.get()] { return raw->tick(); });
    return engine.release();
}

KANNU_EXPORT void kannu_call_engine_free(KannuCallEngine* engine) {
    if (!engine) return;
    engine->stop();
    engine->ticker.reset();
    engine->signaling->Stop();
    engine->worker->Stop();
    engine->network->Stop();
    delete engine;
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_start(KannuCallEngine* engine, char** error) {
    return engine->start(error);
}

KANNU_EXPORT void kannu_call_engine_stop(KannuCallEngine* engine) {
    engine->stop();
}

KANNU_EXPORT void kannu_call_engine_set_muted(KannuCallEngine* engine, int muted) {
    engine->setMuted(muted != 0);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_set_playing(KannuCallEngine* engine,
                                                           const char* link, int playing) {
    return engine->setPlaying(link, playing != 0);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_set_volume(KannuCallEngine* engine,
                                                          const char* link, int percent) {
    return engine->setVolume(link, percent);
}

KANNU_EXPORT void kannu_call_engine_set_talking(KannuCallEngine* engine, int talking,
                                                uint32_t delay_ms) {
    engine->gate->millisecondsAfterKey = int(std::min<uint32_t>(delay_ms, 10000));
    engine->gate->isTalking = talking != 0;
}

KANNU_EXPORT void kannu_call_engine_set_sending(KannuCallEngine* engine, KannuCallSending sending,
                                                int quietest) {
    engine->gate->quietest = quietest;
    engine->gate->sending = sending;
}

KANNU_EXPORT int kannu_call_engine_is_sending(KannuCallEngine* engine) {
    return engine->gate->isOpen ? 1 : 0;
}

KANNU_EXPORT void kannu_call_engine_set_noise_suppression(KannuCallEngine* engine, int on) {
    engine->setNoiseSuppression(on != 0);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_say_back(KannuCallEngine* engine,
                                                        const char* link) {
    return engine->sayBack(link);
}

KANNU_EXPORT KannuCallSayBack kannu_call_engine_say_back_state(KannuCallEngine* engine) {
    return engine->saying->state();
}

KANNU_EXPORT void kannu_call_engine_play_chime(KannuCallEngine* engine, KannuCallChime chime) {
    engine->chimes->play(chime);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_is_playing(KannuCallEngine* engine,
                                                          const char* link, int* playing) {
    return engine->isPlaying(link, playing);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_offer(KannuCallEngine* engine, const char* link,
                                                     char** sdp, char** error) {
    return engine->offer(link, sdp, error);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_answer(KannuCallEngine* engine, const char* link,
                                                      const char* offer, char** sdp,
                                                      char** error) {
    return engine->answer(link, offer, sdp, error);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_accept(KannuCallEngine* engine, const char* link,
                                                      const char* answer, char** error) {
    return engine->accept(link, answer, error);
}

KANNU_EXPORT void kannu_call_engine_close(KannuCallEngine* engine, const char* link) {
    engine->close(link);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_audio_counters(KannuCallEngine* engine,
                                                              const char* link, uint64_t* sent,
                                                              uint64_t* received, double* played) {
    KannuCallStatus status = KANNU_CALL_OK;
    if (const auto counted = engine->counters(link, status)) {
        if (sent) *sent = counted->sent;
        if (received) *received = counted->received;
        if (played) *played = counted->played;
    }
    return status;
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_route(KannuCallEngine* engine, const char* link,
                                                     KannuCallRoute* route) {
    KannuCallStatus status = KANNU_CALL_OK;
    if (const auto counted = engine->counters(link, status)) *route = counted->route;
    return status;
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_sound(KannuCallEngine* engine, const char* link,
                                                     KannuCallSound* sound) {
    KannuCallStatus status = KANNU_CALL_OK;
    if (const auto counted = engine->counters(link, status))
        *sound = {counted->received, counted->signs, engine->loudness(link)};
    return status;
}

KANNU_EXPORT int kannu_call_engine_own_loudness(KannuCallEngine* engine) {
    return engine->ownLoudness->get();
}

KANNU_EXPORT KannuCallStatus kannu_call_devices_list(
    void (*on_device)(void* context, KannuCallDeviceKind kind, const char* id, const char* name),
    void* context, char** error) {
#if defined(WEBRTC_LINUX)
    kannu_webrtc::PulseDevices found;
    const auto answer = kannu_webrtc::pulseDevices(found);
    if (answer != kannu_webrtc::PulseAnswer::devices) return failed(error, without(answer));
    for (const auto& source : found.sources)
        on_device(context, KANNU_CALL_MICROPHONE, source.name.c_str(), source.description.c_str());
    for (const auto& sink : found.sinks)
        on_device(context, KANNU_CALL_SPEAKER, sink.name.c_str(), sink.description.c_str());
    return KANNU_CALL_OK;
#else
    auto thread = webrtc::Thread::Create();
    thread->SetName("kannu-devices", nullptr);
    if (!thread->Start()) return failed(error, "WebRTC's thread did not start");
    const webrtc::Environment environment = webrtc::CreateEnvironment();
    const bool listed = thread->BlockingCall([&] {
        auto module = webrtc::CreateAudioDeviceModule(
            environment, webrtc::AudioDeviceModule::kPlatformDefaultAudio);
        if (!module || module->Init() != 0) return false;
        std::vector<kannu_webrtc::Device> microphones, speakers;
        const bool isWhole =
            kannu_webrtc::listDevices(*module, KANNU_CALL_MICROPHONE, microphones) ==
                kannu_webrtc::Listing::whole &&
            kannu_webrtc::listDevices(*module, KANNU_CALL_SPEAKER, speakers) ==
                kannu_webrtc::Listing::whole;
        module->Terminate();
        if (!isWhole) return false;
        for (const auto& device : microphones)
            on_device(context, KANNU_CALL_MICROPHONE, device.id.c_str(), device.name.c_str());
        for (const auto& device : speakers)
            on_device(context, KANNU_CALL_SPEAKER, device.id.c_str(), device.name.c_str());
        return true;
    });
    return listed ? KANNU_CALL_OK : failed(error, "no sound system answered");
#endif
}

KANNU_EXPORT void kannu_call_engine_set_devices(KannuCallEngine* engine, const char* microphone,
                                                const char* speaker) {
    engine->setDevices(microphone ? microphone : "", speaker ? speaker : "");
}

KANNU_EXPORT void kannu_call_engine_devices(KannuCallEngine* engine, char** microphone,
                                            char** speaker) {
    const auto [recording, playing] = engine->usedDevices();
    *microphone = recording ? copied(*recording) : nullptr;
    *speaker = playing ? copied(*playing) : nullptr;
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_share_start(KannuCallEngine* engine) {
    return engine->shareStart();
}

KANNU_EXPORT KannuCallShareLimits kannu_call_share_limits(KannuCallShareQuality quality) {
    return limitsOf(quality);
}

KANNU_EXPORT void kannu_call_engine_set_share(KannuCallEngine* engine,
                                              KannuCallShareQuality quality,
                                              KannuCallSharePriority priority) {
    engine->setShare(quality, priority);
}

KANNU_EXPORT KannuCallStatus kannu_call_engine_share_counters(KannuCallEngine* engine,
                                                              const char* link,
                                                              KannuCallShareCounters* counters) {
    KannuCallStatus status = KANNU_CALL_OK;
    if (const auto counted = engine->counters(link, status)) *counters = counted->share;
    return status;
}

KANNU_EXPORT void kannu_call_engine_share_picture(KannuCallEngine* engine,
                                                  const KannuCallPicture* picture) {
    if (picture) engine->sharePicture(*picture);
}

KANNU_EXPORT void kannu_call_engine_share_stop(KannuCallEngine* engine) {
    engine->shareStop();
}

KANNU_EXPORT void kannu_call_engine_watch_screen(KannuCallEngine* engine, const char* link,
                                                 int watching) {
    engine->watch(link, watching != 0);
}
