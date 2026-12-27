#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/audio_devices.h"
#include "kannu/call_engine.h"
#include "kannu/configuration.h"
#include "kannu/screen_source.h"

namespace kannu {

// A server that passes on what two devices send each other where neither reaches the other. It sees
// their addresses and encrypted packets.
struct TurnServer {
    // Such as turn:host:3478 and turn:host:3478?transport=tcp.
    std::vector<std::string> addresses;
    std::string user;
    std::string password;
};

struct WebRTCCallEngineOptions {
    enum class Audio {
        // The system's microphone and speakers.
        devices,
        // No audio device at all: the engine sends a low hum and plays nothing. For tests, which
        // must never open the microphone.
        silent,
    };

    std::vector<std::string> stunServers = Configuration::defaultStunServers();
    // No app sets one, see src/docs/call-tests.md.
    TurnServer turnServer;
    // A link goes through the TURN server or not at all. For tests.
    bool turnOnly = false;
    Audio audio = Audio::devices;
    // Offers only this machine's loopback addresses, so a test stays off the network.
    bool loopbackOnly = false;
    // How long an offer or an answer waits for the device's candidates before it goes out with
    // the ones found so far.
    std::chrono::milliseconds gatheringTimeout{2000};
    // What this device shares. Null where it shares nothing, as on Windows so far.
#ifdef _WIN32
    std::shared_ptr<ScreenSource> screen;
#else
    std::shared_ptr<ScreenSource> screen = std::make_shared<PortalScreenSource>();
#endif
    // A share whose source delivered nothing for this long sends its last picture again.
    std::chrono::milliseconds screenRefresh{1000};
    // A link's screen is off once no picture arrived on it for this long.
    std::chrono::milliseconds screenTimeout{3000};
    // Which microphone and speaker a call uses, followed while it runs. Null for the system's
    // default.
    std::shared_ptr<AudioDevices> audioDevices;
};

// The system's devices as WebRTC's own audio device code lists them.
class WebRTCAudioDeviceSource final : public AudioDeviceSource {
public:
    AudioDeviceList devices() override;
};

// The call engine on WebRTC, through the C functions of libkannu_webrtc.so, as
// WebRTCCallEngine.swift is on the Mac.
class WebRTCCallEngine final : public CallEngine {
public:
    using Options = WebRTCCallEngineOptions;

    // Audio packets a link has sent and received, as WebRTC's statistics count them.
    struct AudioCounters {
        std::uint64_t packetsSent = 0;
        std::uint64_t packetsReceived = 0;
        // The energy of the sound the link has played, which stands still while it plays silence.
        double played = 0;
    };

    WebRTCCallEngine();
    explicit WebRTCCallEngine(Options options);
    ~WebRTCCallEngine() override;

    WebRTCCallEngine(const WebRTCCallEngine&) = delete;
    WebRTCCallEngine& operator=(const WebRTCCallEngine&) = delete;

    void start() override;
    void stop() override;
    void setMuted(bool muted) override;
    void setPlaying(bool playing, const std::string& link) override;
    void setVolume(int percent, const std::string& link) override;
    void setTalking(bool isTalking, std::chrono::milliseconds delay) override;
    void setSending(const CallSending& sending) override;
    void setNoiseSuppression(bool isOn) override;
    void play(CallChime chime) override;
    std::optional<CallSound> sound(const std::string& link) override;
    std::optional<LinkRoute> route(const std::string& link) override;
    MicrophoneLevel microphone() override;
    void sayBack(const std::string& link) override;
    SayBack sayBackState() override;
    std::string offer(const std::string& link) override;
    std::string answer(const std::string& link, const std::string& offer) override;
    void accept(const std::string& answer, const std::string& link) override;
    void close(const std::string& link) override;
    std::unique_ptr<Subscription> updates(
        std::function<void(const CallLinkUpdate&)> onUpdate) override;

    bool canShareScreen() override;
    bool startScreenShare() override;
    void stopScreenShare() override;
    void setShareSettings(const ShareSettings& settings) override;
    std::unique_ptr<Subscription> screenUpdates(
        std::function<void(const CallScreenUpdate&)> onUpdate) override;
    std::unique_ptr<Subscription> screenFrames(
        const std::string& link, std::function<void(const ScreenFrame&)> onFrame) override;

    // What goes out of this device's share on a link, as WebRTC's statistics count it.
    struct ShareCounters {
        std::uint64_t pictures = 0;
        int width = 0;
        int height = 0;
        int bitsPerSecond = 0;
        ShareSettings::Priority priority = ShareSettings::Priority::movement;
        // The most the link's sender may send.
        int mostPicturesPerSecond = 0;
        int mostBitsPerSecond = 0;
        // Whether a busy computer sends no fewer pictures.
        bool keepsRate = false;
    };

    std::optional<AudioCounters> audioCounters(const std::string& link);
    std::optional<ShareCounters> shareCounters(const std::string& link);
    // Whether the link plays the sound that arrives on it. Empty for a link it does not have.
    std::optional<bool> isPlaying(const std::string& link);
    // The links offered or answered and not closed since, in name order.
    std::vector<std::string> openLinks();

    // The ids of the devices that record and play, empty for the system's default. Nothing where
    // none does, as before the first link opens.
    using UsedDevices = AudioDevices::Used;
    UsedDevices usedDevices();

    struct Listeners;
    struct Share;

private:
    struct Handle;
    class Worker;

    void useDevices();
    bool endShare();
    void endPick();
    void sourceEnded(const std::shared_ptr<Share>& share);

    const std::shared_ptr<ScreenSource> screen_;
    std::shared_ptr<Listeners> listeners_;
    std::unique_ptr<Handle> handle_;
    std::mutex mutex_;
    std::set<std::string> open_;
    bool isStarted_ = false;
    bool isPicking_ = false;
    std::condition_variable pickEnded_;
    // Counts the engine's stops, so a pick that outlived the call is not shared.
    int generation_ = 0;
    std::shared_ptr<Share> share_;
    // Held while settings reach the engine and the source, so both end with the newest.
    std::mutex settingsMutex_;
    const std::shared_ptr<AudioDevices> audioDevices_;
    // Held from reading the choice to the engine's answer, so the newest choice is the last one
    // the engine hears.
    std::mutex devicesMutex_;
    // Where a source's end is handled, since the source's own thread may not stop it, and where
    // a call changes its devices.
    std::unique_ptr<Worker> worker_;
    std::unique_ptr<Subscription> deviceChanges_;
};

}  // namespace kannu
