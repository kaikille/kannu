#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/functional/any_invocable.h"
#include "api/task_queue/pending_task_safety_flag.h"
#include "api/task_queue/task_queue_base.h"
#include "api/units/time_delta.h"
#include "chimes.h"
#include "devices.h"
#include "forwarding_audio_device.h"
#include "rtc_base/time_utils.h"
#include "stream_watch.h"

namespace kannu_webrtc {

// The devices to use and those that run, by their ids, empty for the system's default. Any thread
// reads and writes them.
struct DevicePicks {
    struct Side {
        std::string wanted;
        // Nothing while none runs.
        std::optional<std::string> used;
    };

    std::mutex mutex;
    Side microphone;
    Side speaker;
};

// How a system's sound differs from PulseAudio's, for ChosenDevices.
struct SoundSystem {
    // Whether no microphone records while no speaker plays, as with WebRTC's echo canceller on
    // Windows. The speaker then plays for as long as the microphone is open, also with nobody to
    // hear, and the microphone is opened again with another speaker, since the canceller hears the
    // one that was there as it opened.
    bool needsSpeaker = false;
    // Whether the default tells which device it is, as on Windows, where an open stream stays with
    // the device that was the default as it opened. PulseAudio's streams go with the default.
    bool tellsDefault = false;
    // Whether a stream can end while its device stays in the list, as on Windows when the device's
    // format is changed, another program takes the device for itself or a headset is away between
    // two readings. PulseAudio's list tells such a device apart by its serial.
    bool endsStreams = false;
};

// Records from and plays through the wanted devices. WebRTC keeps a pick as a place in its list
// and looks the place up when it opens the device, by when the list may have moved, so the wanted
// device's place is found here each time one is opened. One that is not there or does not open
// gives way to the system's default, and one that did not open is tried again once the devices or
// the pick changed. So is a side that WebRTC wants and that no device opened for: WebRTC asks
// again only as a link opens or the person unmutes. With no device in the list none is opened,
// since PulseAudio's default microphone is then a monitor, which records what the computer plays.
class ChosenDevices : public ForwardingAudioDevice {
public:
    static constexpr SoundSystem windows{
        .needsSpeaker = true, .tellsDefault = true, .endsStreams = true};
#if defined(WEBRTC_WIN)
    static constexpr SoundSystem here = windows;
#else
    static constexpr SoundSystem here{};
#endif

    ChosenDevices(webrtc::scoped_refptr<webrtc::AudioDeviceModule> module,
                  std::shared_ptr<DevicePicks> picks, SoundSystem system = here,
                  std::shared_ptr<Chimes> chimes = nullptr,
                  StreamWatch::Clock now = webrtc::TimeMillis)
        : ForwardingAudioDevice(std::move(module)),
          picks_(std::move(picks)),
          chimes_(std::move(chimes)),
          needsSpeaker_(system.needsSpeaker),
          tellsDefault_(system.tellsDefault),
          endsStreams_(system.endsStreams),
          now_(now),
          watch_(std::move(now)) {}

    int32_t RegisterAudioCallback(webrtc::AudioTransport* transport) override {
        const int32_t registered = module().RegisterAudioCallback(transport ? &watch_ : nullptr);
        // The module refuses another one while a stream runs.
        if (registered == 0) watch_.handTo(transport);
        return registered;
    }

    // How WebRTC itself sets the default on Windows, as it starts.
    int32_t SetRecordingDevice(WindowsDeviceType) override { return setDefault(microphone_); }
    int32_t SetPlayoutDevice(WindowsDeviceType) override { return setDefault(speaker_); }
    using ForwardingAudioDevice::SetPlayoutDevice;
    using ForwardingAudioDevice::SetRecordingDevice;

    int32_t InitRecording() override { return openWanted(microphone_); }
    int32_t StartRecording() override { return begin(microphone_); }
    int32_t StopRecording() override { return end(microphone_); }
    int32_t InitPlayout() override { return openWanted(speaker_); }
    int32_t StartPlayout() override { return begin(speaker_); }
    // A speaker that is no longer wanted plays a chime to its end first.
    int32_t StopPlayout() override {
        if (chimes_ && chimes_->isSounding() && isRunning(speaker_)) linger();
        return end(speaker_);
    }
    // WebRTC asks for the speaker only where none plays.
    bool Playing() const override {
        return module().Playing() && (speaker_.isWanted || !(needsSpeaker_ || isLingering_));
    }
    int32_t Terminate() override {
        isLingering_ = false;
        end(microphone_);
        end(speaker_);
        return module().Terminate();
    }

    // Closes both for good, as the call ends. A link that is still being made lives on for a
    // while: it opens none after this, and its own end says nothing about the next call's.
    void retire() {
        isLingering_ = false;
        end(microphone_);
        end(speaker_);
        isRetired_ = true;
    }

    // Has what WebRTC wants running go on with the devices wanted now. An open device keeps its
    // stream when its place in the list moves.
    void follow() {
        // The speaker first, by needsSpeaker_.
        if (follow(speaker_) && follow(microphone_)) return;
        connectAgain();
        follow(speaker_);
        follow(microphone_);
    }

    // Keeps the microphone closed while muted, whatever WebRTC asks for meanwhile.
    void setMuted(bool isMuted) {
        if (isMuted == isMuted_) return;
        isMuted_ = isMuted;
        if (isMuted) {
            close(microphone_);
            closeUnneededSpeaker();
        } else if (microphone_.isWanted) {
            playForMicrophone();
            if (open(microphone_) == 0) begin(microphone_);
        }
    }

private:
    struct Side {
        const KannuCallDeviceKind kind;
        // Whether WebRTC asked for it to run, also when no device opened.
        bool isWanted = false;
        // The open device, and its place when it was opened.
        std::optional<std::string> opened;
        std::optional<uint16_t> place;
        // The device that was the default as that was opened, where tellsDefault_.
        std::string standard;
        std::vector<Device> listed;
        // The list the open device was last seen in.
        std::vector<Device> stood;
        // The device that did not open and the list it stood in.
        std::optional<std::pair<std::string, std::vector<Device>>> refused;
        // The pick and the list for which no device opened, not even the default, and when.
        std::optional<std::pair<std::string, std::vector<Device>>> failed;
        int64_t failedAt = 0;
        int64_t startedAt = 0;
        // How long the stream may hand over nothing before it counts as ended.
        int64_t patience = shortestPatience;
    };

    struct Place {
        Listing listing = Listing::whole;
        std::optional<uint16_t> index;
    };

    // In milliseconds.
    static constexpr int64_t shortestPatience = 2000;
    static constexpr int64_t longestPatience = 60000;
    static constexpr int64_t retriesAfter = 10000;

    static bool records(const Side& side) { return side.kind == KANNU_CALL_MICROPHONE; }

    bool isOpen(const Side& side) const {
        return records(side) ? module().RecordingIsInitialized() || module().Recording()
                             : module().PlayoutIsInitialized() || module().Playing();
    }

    bool isRunning(const Side& side) const {
        return records(side) ? module().Recording() : module().Playing();
    }

    std::string wanted(const Side& side) const {
        std::lock_guard lock(picks_->mutex);
        return (records(side) ? picks_->microphone : picks_->speaker).wanted;
    }

    void setUsed(const Side& side, const std::optional<std::string>& id) {
        if (isRetired_) return;
        std::lock_guard lock(picks_->mutex);
        (records(side) ? picks_->microphone : picks_->speaker).used = id;
    }

    Listing list(Side& side) {
        Listing listing = Listing::changed;
        for (int reading = 0; reading < 3 && listing == Listing::changed; ++reading)
            listing = listDevices(module(), side.kind, side.listed);
        return listing;
    }

    static std::optional<uint16_t> placeOf(const Side& side, const std::string& id) {
        for (size_t i = 0; i < side.listed.size(); ++i)
            if (side.listed[i].id == id) return uint16_t(firstDevice + i);
        return {};
    }

    Place find(Side& side, const std::string& id) {
        if (side.refused && side.refused->first != id) side.refused.reset();
        Place place{.listing = list(side)};
        if (place.listing != Listing::whole) return place;
        if (side.refused && side.refused->second != side.listed) side.refused.reset();
        if (!id.empty() && !side.refused) place.index = placeOf(side, id);
        return place;
    }

    int32_t set(const Side& side, uint16_t place) {
        return records(side) ? module().SetRecordingDevice(place)
                             : module().SetPlayoutDevice(place);
    }

    // Where the default tells which device it is, that one is set by its place, as a picked one is.
    // Windows lowers what other programs play for as long as a stream runs on the device it gave
    // out as the one for calls.
    int32_t setDefault(Side& side) {
        side.place.reset();
        if (!tellsDefault_) return set(side, 0);
        side.standard = standardOf(side);
        if (list(side) == Listing::whole) side.place = placeOf(side, side.standard);
        if (side.place && set(side, *side.place) == 0) return 0;
        side.place.reset();
        const auto standard = webrtc::AudioDeviceModule::kDefaultCommunicationDevice;
        return records(side) ? module().SetRecordingDevice(standard)
                             : module().SetPlayoutDevice(standard);
    }

    bool isHeld(const Side& side) const { return isMuted_ && records(side); }

    // Whether the side is to run now.
    bool isNeeded(const Side& side) const {
        if (records(side)) return side.isWanted && !isMuted_;
        return side.isWanted || isLingering_ || (needsSpeaker_ && isNeeded(microphone_));
    }

    // Keeps the speaker until the chime was heard, what it was handed last included.
    void linger() {
        isLingering_ = true;
        after(50, [this] {
            if (chimes_->isSounding()) return linger();
            after(200, [this] {
                if (chimes_->isSounding()) return linger();
                isLingering_ = false;
                if (!isNeeded(speaker_)) close(speaker_);
            });
        });
    }

    // On the worker thread, which every call here comes on.
    void after(int milliseconds, absl::AnyInvocable<void() &&> work) {
        webrtc::TaskQueueBase::Current()->PostDelayedTask(
            webrtc::SafeTask(alive_.flag(), std::move(work)),
            webrtc::TimeDelta::Millis(milliseconds));
    }

    void playForMicrophone() {
        if (needsSpeaker_ && !isRunning(speaker_) && open(speaker_) == 0) begin(speaker_);
    }

    void closeUnneededSpeaker() {
        if (needsSpeaker_ && !isNeeded(speaker_)) close(speaker_);
    }

    std::string standardOf(const Side& side) const {
        return tellsDefault_ ? defaultDevice(module(), side.kind) : std::string();
    }

    // Whether the open device was there all the time since it was last seen. One that was away has
    // another serial, and the sound server ended its stream or moved it to another device. Where
    // nobody tells which one the system's default is, it counts as gone once all the others are.
    bool hasStayedThere(const Side& side) const {
        if (side.opened->empty() && standardOf(side) != side.standard) return false;
        const auto isThere = [&](const Device& device) {
            return (side.opened->empty() || device.id == *side.opened) &&
                   std::find(side.listed.begin(), side.listed.end(), device) != side.listed.end();
        };
        return std::any_of(side.stood.begin(), side.stood.end(), isThere);
    }

    // Whether the system has ended the stream. One that never ran is given twice the time after
    // each try, since a Bluetooth headset can take seconds to start.
    bool hasEnded(Side& side) {
        if (!endsStreams_ || !isRunning(side)) return false;
        const int64_t ranAt = records(side) ? watch_.recordedAt() : watch_.playedAt();
        const bool hasRun = ranAt >= side.startedAt;
        if (hasRun) side.patience = shortestPatience;
        if (now_() - std::max(ranAt, side.startedAt) < side.patience) return false;
        if (!hasRun) side.patience = std::min(side.patience * 2, longestPatience);
        return true;
    }

    // Whether nothing opened for this pick and this list. Where a stream can end by itself, a
    // device can also come free again with the list as it was.
    bool isHopeless(const Side& side, const std::string& id) const {
        return side.failed == std::pair(id, side.listed) &&
               !(endsStreams_ && now_() - side.failedAt >= retriesAfter);
    }

    // WebRTC connects to the sound server once, as the module starts.
    void connectAgain() {
        for (Side* side : {&microphone_, &speaker_}) {
            close(*side);
            side->refused.reset();
            side->failed.reset();
        }
        module().Terminate();
        module().Init();
    }

    int32_t init(const Side& side) {
        return records(side) ? module().InitRecording() : module().InitPlayout();
    }

    int32_t start(const Side& side) {
        return records(side) ? module().StartRecording() : module().StartPlayout();
    }

    int32_t close(Side& side) {
        side.opened.reset();
        side.place.reset();
        setUsed(side, {});
        return records(side) ? module().StopRecording() : module().StopPlayout();
    }

    int32_t openWanted(Side& side) {
        if (isRetired_) return -1;
        side.isWanted = true;
        if (isHeld(side)) return 0;
        if (records(side)) playForMicrophone();
        return open(side);
    }

    int32_t end(Side& side) {
        side.isWanted = false;
        side.failed.reset();
        const int32_t closed = isNeeded(side) ? 0 : close(side);
        if (records(side)) closeUnneededSpeaker();
        return closed;
    }

    int32_t open(Side& side) {
        if (isOpen(side)) return init(side);
        const auto id = wanted(side);
        const auto place = find(side, id);
        if (place.listing == Listing::noAnswer || side.listed.empty()) return -1;
        if (place.index) {
            if (set(side, *place.index) == 0 && init(side) == 0) {
                side.opened = id;
                side.place = place.index;
                side.stood = side.listed;
                return 0;
            }
            side.refused.emplace(id, side.listed);
            close(side);
        }
        return openDefault(side);
    }

    int32_t openDefault(Side& side) {
        setDefault(side);
        if (init(side) != 0) {
            close(side);
            return -1;
        }
        side.opened.emplace();
        side.stood = side.listed;
        return 0;
    }

    // Whether the place WebRTC opened still is the device's. WebRTC looks a place up again when
    // the device starts, and by then another one may stand there.
    bool hasStayed(Side& side) {
        if (!side.place) return true;
        const auto& id = side.opened->empty() ? side.standard : *side.opened;
        return list(side) != Listing::whole || placeOf(side, id) == side.place;
    }

    int32_t begin(Side& side) {
        if (isHeld(side)) return 0;
        if (isRunning(side)) return start(side);
        for (int tries = 1; side.opened; ++tries) {
            side.startedAt = now_();
            const bool hasStarted = start(side) == 0;
            if (hasStarted && hasStayed(side)) {
                setUsed(side, side.opened);
                // It may have failed for want of a speaker.
                if (needsSpeaker_ && !records(side)) microphone_.failed.reset();
                return 0;
            }
            const bool isDefault = side.opened->empty();
            const bool isEarly = needsSpeaker_ && records(side) && !module().Playing();
            if (!hasStarted && !isDefault && !isEarly)
                side.refused.emplace(*side.opened, side.listed);
            close(side);
            if (isDefault && (!hasStarted || tries >= 3)) break;
            tries < 3 && (hasStarted || !isEarly) ? open(side) : openDefault(side);
        }
        return -1;
    }

    // False when WebRTC's connection to the sound server is gone.
    bool follow(Side& side) {
        if (!isNeeded(side)) return true;
        const auto id = wanted(side);
        const auto place = find(side, id);
        if (place.listing == Listing::lost) return false;
        if (place.listing != Listing::whole) return true;
        const bool wasOpen = isOpen(side);
        if (wasOpen && side.opened == (place.index ? id : std::string()) &&
            hasStayedThere(side) && !hasEnded(side)) {
            side.stood = side.listed;
            return true;
        }
        if (!wasOpen && isHopeless(side, id)) return true;
        const bool runs = !wasOpen || isRunning(side);
        // It is followed next, and opened with the new speaker.
        if (needsSpeaker_ && !records(side)) close(microphone_);
        close(side);
        if (open(side) == 0 && runs) begin(side);
        side.failed.reset();
        if (!isOpen(side)) {
            side.failed.emplace(id, side.listed);
            side.failedAt = now_();
        }
        return true;
    }

    const std::shared_ptr<DevicePicks> picks_;
    const std::shared_ptr<Chimes> chimes_;
    const bool needsSpeaker_;
    const bool tellsDefault_;
    const bool endsStreams_;
    const StreamWatch::Clock now_;
    StreamWatch watch_;
    bool isMuted_ = false;
    bool isRetired_ = false;
    // Whether the speaker plays a chime to its end, for nobody else.
    bool isLingering_ = false;
    Side microphone_{.kind = KANNU_CALL_MICROPHONE};
    Side speaker_{.kind = KANNU_CALL_SPEAKER};
    webrtc::ScopedTaskSafetyDetached alive_;
};

}  // namespace kannu_webrtc
