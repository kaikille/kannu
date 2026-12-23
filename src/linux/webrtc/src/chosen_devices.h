#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "devices.h"
#include "forwarding_audio_device.h"

namespace kannu_webrtc {

// The devices to use and those in use, by their ids, empty for the system's default. Any thread
// reads and writes them.
struct DevicePicks {
    struct Side {
        std::string wanted;
        std::string used;
    };

    std::mutex mutex;
    Side microphone;
    Side speaker;
};

// Records from and plays through the wanted devices. WebRTC keeps a pick as a place in its list
// and looks the place up when it opens the device, by when the list may have moved, so the wanted
// device's place is found here each time one is opened. One that is not there or does not open
// gives way to the system's default, and one that did not open is tried again once the devices or
// the pick changed.
class ChosenDevices : public ForwardingAudioDevice {
public:
    ChosenDevices(webrtc::scoped_refptr<webrtc::AudioDeviceModule> module,
                  std::shared_ptr<DevicePicks> picks)
        : ForwardingAudioDevice(std::move(module)), picks_(std::move(picks)) {}

    int32_t InitRecording() override { return open(microphone_); }
    int32_t StartRecording() override { return begin(microphone_); }
    int32_t InitPlayout() override { return open(speaker_); }
    int32_t StartPlayout() override { return begin(speaker_); }

    // Has what runs go on with the devices wanted now. An open device keeps its stream when its
    // place in the list moves.
    void follow() {
        follow(microphone_);
        follow(speaker_);
    }

private:
    struct Side {
        const KannuCallDeviceKind kind;
        std::vector<Device> listed;
        // The device that did not open and the list it stood in.
        std::optional<std::pair<std::string, std::vector<Device>>> refused;
    };

    struct Place {
        Listing listing = Listing::whole;
        std::optional<uint16_t> index;
    };

    static bool records(const Side& side) { return side.kind == KANNU_CALL_MICROPHONE; }

    bool isOpen(const Side& side) const {
        return records(side) ? module().RecordingIsInitialized() || module().Recording()
                             : module().PlayoutIsInitialized() || module().Playing();
    }

    DevicePicks::Side picked(const Side& side) const {
        std::lock_guard lock(picks_->mutex);
        return records(side) ? picks_->microphone : picks_->speaker;
    }

    void setUsed(const Side& side, const std::string& id) {
        std::lock_guard lock(picks_->mutex);
        (records(side) ? picks_->microphone : picks_->speaker).used = id;
    }

    Place find(Side& side, const std::string& id) {
        if (side.refused && side.refused->first != id) side.refused.reset();
        if (id.empty()) return {};
        Place place;
        for (int reading = 0; reading < 3; ++reading) {
            place.listing = listDevices(module(), side.kind, side.listed);
            if (place.listing != Listing::changed) break;
        }
        if (place.listing != Listing::whole) return place;
        if (side.refused && side.refused->second != side.listed) side.refused.reset();
        if (side.refused) return place;
        for (size_t i = 0; i < side.listed.size() && !place.index; ++i)
            if (side.listed[i].id == id) place.index = uint16_t(firstDevice + i);
        return place;
    }

    int32_t init(const Side& side) {
        return records(side) ? module().InitRecording() : module().InitPlayout();
    }

    int32_t start(const Side& side) {
        return records(side) ? module().StartRecording() : module().StartPlayout();
    }

    void stop(const Side& side) {
        records(side) ? module().StopRecording() : module().StopPlayout();
    }

    int32_t open(Side& side) {
        if (isOpen(side)) return init(side);
        const auto id = picked(side).wanted;
        const auto place = find(side, id);
        if (place.listing == Listing::noAnswer) return -1;
        if (place.index) {
            const auto set = records(side) ? module().SetRecordingDevice(*place.index)
                                           : module().SetPlayoutDevice(*place.index);
            if (set == 0 && init(side) == 0) {
                setUsed(side, id);
                return 0;
            }
            side.refused.emplace(id, side.listed);
            stop(side);
        }
        return openDefault(side);
    }

    int32_t openDefault(const Side& side) {
#if defined(WEBRTC_WIN)
        const auto standard = webrtc::AudioDeviceModule::kDefaultCommunicationDevice;
#else
        const uint16_t standard = 0;
#endif
        records(side) ? module().SetRecordingDevice(standard) : module().SetPlayoutDevice(standard);
        setUsed(side, {});
        return init(side);
    }

    int32_t begin(Side& side) {
        const auto result = start(side);
        const auto id = picked(side).used;
        if (result == 0 || id.empty()) return result;
        side.refused.emplace(id, side.listed);
        stop(side);
        return openDefault(side) == 0 ? start(side) : -1;
    }

    void follow(Side& side) {
        const auto pick = picked(side);
        const bool wasOpen = isOpen(side);
        if (wasOpen && pick.wanted == pick.used) return;
        const auto place = find(side, pick.wanted);
        if (place.listing != Listing::whole) return;
        const auto next = place.index ? pick.wanted : std::string();
        if (next == pick.used) return;
        if (!wasOpen) return setUsed(side, next);
        const bool wasRunning = records(side) ? module().Recording() : module().Playing();
        stop(side);
        if (open(side) == 0 && wasRunning) begin(side);
    }

    const std::shared_ptr<DevicePicks> picks_;
    Side microphone_{KANNU_CALL_MICROPHONE, {}, {}};
    Side speaker_{KANNU_CALL_SPEAKER, {}, {}};
};

}  // namespace kannu_webrtc
