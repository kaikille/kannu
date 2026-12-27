#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kannu/chat_service.h"

namespace kannu {

enum class CallLinkState { connecting, connected, failed };

// Which way a link's sound and pictures go.
enum class LinkRoute {
    // From one device to the other.
    direct,
    // Through a TURN server, this device's or the other's.
    turn,
    // The same, with this device's way to its server over TCP.
    turnOverTcp,
};

inline const char* routeName(LinkRoute route) {
    switch (route) {
        case LinkRoute::turn: return "turn";
        case LinkRoute::turnOverTcp: return "turn over tcp";
        case LinkRoute::direct: break;
    }
    return "direct";
}

struct CallLinkUpdate {
    std::string link;
    CallLinkState state = CallLinkState::connecting;

    bool operator==(const CallLinkUpdate&) const = default;
};

struct CallScreenUpdate {
    enum class Kind {
        // Pictures of the other device's screen began to arrive on a link, or stopped.
        screen,
        // This device's own share ended without stopScreenShare: the person stopped it in the
        // desktop, or what was shared went away.
        shareEnded,
    };

    Kind kind = Kind::screen;
    std::string link;
    bool isOn = false;

    bool operator==(const CallScreenUpdate&) const = default;
};

// What arrived of a link's sound, all since the link was opened.
struct CallSound {
    std::uint64_t packets = 0;
    // All that arrived, such as checks of the connection, reports and a screen's packets too. It
    // goes on while the device at the other end is muted and stops with the network.
    std::uint64_t signs = 0;
    // How loud the newest one played was, as its sender wrote it into the packet: decibels below
    // the loudest there is, so 0 is the loudest and 127 silence. Empty before the first and for a
    // sender that writes none.
    std::optional<int> loudness;

    bool operator==(const CallSound&) const = default;
};

// The short sounds a call plays to the person at this device alone.
enum class CallChime { came, went, keyDown, keyUp };

// What a device sends of its microphone's sound while the person is not muted.
struct CallSending {
    enum class Kind {
        all,
        // While the engine finds speech in it.
        speech,
        // While it is at least as loud as quietest.
        loud,
    };

    Kind kind = Kind::all;
    // In the numbers of CallSound::loudness.
    int quietest = 0;

    bool operator==(const CallSending&) const = default;
};

// What the microphone hears at this moment.
struct MicrophoneLevel {
    // In the numbers of CallSound. Empty while the microphone is closed.
    std::optional<int> loudness;
    // Whether it goes out, by CallSending and the push-to-talk key.
    bool isSending = false;

    bool operator==(const MicrophoneLevel&) const = default;
};

// How far a link that says back is.
enum class SayBack { waiting, keeping, playing };

// What this device sends of its screen. The person picks both, before or during a share.
struct ShareSettings {
    enum class Quality { lighter, normal, higher };
    // What stays when the device or a connection cannot keep up: the picture rate, for which the
    // picture gets coarser and smaller, or its sharpness, for which pictures are left out.
    enum class Priority { movement, sharpness };

    Quality quality = Quality::normal;
    Priority priority = Priority::movement;

    bool operator==(const ShareSettings&) const = default;
};

// One picture of a screen as it arrived: 4 bytes a pixel, blue, green, red and one unused, row
// after row with no gap, which is Qt's QImage::Format_RGB32 on this machine.
struct ScreenFrame {
    int width = 0;
    int height = 0;
    std::shared_ptr<const std::vector<std::uint8_t>> pixels;
};

// The media side of a voice room: one direct link per other device. VoiceRoom decides which links
// exist and carries the session descriptions; the engine knows nothing of groups or members.
// WebRTCCallEngine is the real one, tests use a fake. Every call blocks, and throws Error.
class CallEngine {
public:
    virtual ~CallEngine() = default;

    // Throws Error::Code::microphoneUnavailable where there is nothing to record from.
    virtual void start() = 0;
    // Closes every link, ends this device's share and releases the audio device.
    virtual void stop() = 0;
    virtual void setMuted(bool muted) = 0;
    // Stopped, the sound that arrives on the link is not played. The link stays as it is.
    virtual void setPlaying(bool playing, const std::string& link) = 0;
    // How loud a link's sound is played, in percent, from 0 to 200. A link starts out at 100, and
    // one that is not to be played stays silent. CallSound tells the loudness before this.
    virtual void setVolume(int percent, const std::string& link) {
        (void)percent;
        (void)link;
    }
    // Whether the others hear what the microphone records, as at first. While they do not, it
    // stays open and nothing goes out from delay on; muted, it is closed all the same. Holds from
    // one start to the next, before the first too. Does not block.
    virtual void setTalking(bool isTalking, std::chrono::milliseconds delay) {
        (void)isTalking;
        (void)delay;
    }
    // What of it they hear, everything at first. Silence goes out in the place of the rest. Holds
    // and does not block, as setTalking.
    virtual void setSending(const CallSending& sending) { (void)sending; }
    // Whether steady noise is taken out of the microphone's sound, as at first. Holds and does not
    // block, as setTalking.
    virtual void setNoiseSuppression(bool isOn) { (void)isOn; }
    // Plays a chime through the speaker of the call, or nothing where none is open. It ends also
    // when the last link closes meanwhile. Does not block.
    virtual void play(CallChime chime) { (void)chime; }

    // What tells who is speaking and who is muted, empty for a link the engine does not have. Read
    // several times a second.
    virtual std::optional<CallSound> sound(const std::string& link) {
        (void)link;
        return std::nullopt;
    }
    // Which way a link goes, empty for one that is not connected.
    virtual std::optional<LinkRoute> route(const std::string& link) {
        (void)link;
        return std::nullopt;
    }
    // What this device's own microphone hears. Does not block.
    virtual MicrophoneLevel microphone() { return {}; }

    // For a link of this device to itself, whose own sound is stopped: what arrives on it is played
    // once the person paused, sentence by sentence. One link at a time.
    virtual void sayBack(const std::string& link) { (void)link; }
    virtual SayBack sayBackState() { return SayBack::waiting; }

    // Opens a link and returns its offer, complete with this device's network candidates.
    virtual std::string offer(const std::string& link) = 0;
    // Opens a link from the other device's offer and returns the answer, complete as above.
    virtual std::string answer(const std::string& link, const std::string& offer) = 0;
    virtual void accept(const std::string& answer, const std::string& link) = 0;
    virtual void close(const std::string& link) = 0;

    // Every change of a link's state, on a thread of the engine's own.
    virtual std::unique_ptr<Subscription> updates(
        std::function<void(const CallLinkUpdate&)> onUpdate) = 0;

    // Whether this device can show its screen to the others.
    virtual bool canShareScreen() = 0;
    // Lets the person pick what to share, then sends it on every link, those opened later too.
    // False when the engine was not started or stopped while the person picked. Throws
    // Error::Code::screenNotPicked when they closed the picker, screenUnavailable when the
    // desktop offers no screen sharing.
    virtual bool startScreenShare() = 0;
    virtual void stopScreenShare() = 0;
    // For the share that runs, on its links as they are, and for later ones.
    virtual void setShareSettings(const ShareSettings& settings) = 0;
    // Whose screen is on and the end of this device's own share, on threads of the engine's own.
    virtual std::unique_ptr<Subscription> screenUpdates(
        std::function<void(const CallScreenUpdate&)> onUpdate) = 0;
    // The pictures of the screen a link carries, the newest at once, on threads of the engine's
    // own or inside this call.
    virtual std::unique_ptr<Subscription> screenFrames(
        const std::string& link, std::function<void(const ScreenFrame&)> onFrame) = 0;
};

}  // namespace kannu
