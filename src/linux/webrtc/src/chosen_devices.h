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

// Records from and plays through the wanted devices. WebRTC keeps a pick as a place in its list
// and looks the place up when it opens the device, by when the list may have moved, so the wanted
// device's place is found here each time one is opened. One that is not there or does not open
// gives way to the system's default, and one that did not open is tried again once the devices or
// the pick changed. So is a side that WebRTC wants and that no device opened for: WebRTC itself
// asks once.
class ChosenDevices : public ForwardingAudioDevice {
public:
    ChosenDevices(webrtc::scoped_refptr<webrtc::AudioDeviceModule> module,
                  std::shared_ptr<DevicePicks> picks)
        : ForwardingAudioDevice(std::move(module)), picks_(std::move(picks)) {}

    int32_t InitRecording() override { return openWanted(microphone_); }
    int32_t StartRecording() override { return begin(microphone_); }
    int32_t StopRecording() override { return end(microphone_); }
    int32_t InitPlayout() override { return openWanted(speaker_); }
    int32_t StartPlayout() override { return begin(speaker_); }
    int32_t StopPlayout() override { return end(speaker_); }
    int32_t Terminate() override {
        end(microphone_);
        end(speaker_);
        return module().Terminate();
    }

    // Has what WebRTC wants running go on with the devices wanted now. An open device keeps its
    // stream when its place in the list moves.
    void follow() {
        follow(microphone_);
        follow(speaker_);
    }

private:
    struct Side {
        const KannuCallDeviceKind kind;
        // Whether WebRTC asked for it to run, also when no device opened.
        bool isWanted = false;
        // The open device, and its place when it was opened.
        std::optional<std::string> opened;
        std::optional<uint16_t> place;
        std::vector<Device> listed;
        // The device that did not open and the list it stood in.
        std::optional<std::pair<std::string, std::vector<Device>>> refused;
        // The pick and the list for which no device opened, not even the default.
        std::optional<std::pair<std::string, std::vector<Device>>> failed;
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

    bool isRunning(const Side& side) const {
        return records(side) ? module().Recording() : module().Playing();
    }

    std::string wanted(const Side& side) const {
        std::lock_guard lock(picks_->mutex);
        return (records(side) ? picks_->microphone : picks_->speaker).wanted;
    }

    void setUsed(const Side& side, const std::optional<std::string>& id) {
        std::lock_guard lock(picks_->mutex);
        (records(side) ? picks_->microphone : picks_->speaker).used = id;
    }

    Place find(Side& side, const std::string& id) {
        if (side.refused && side.refused->first != id) side.refused.reset();
        Place place;
        for (int reading = 0; reading < 3; ++reading) {
            place.listing = listDevices(module(), side.kind, side.listed);
            if (place.listing != Listing::changed) break;
        }
        if (place.listing != Listing::whole) return place;
        if (side.refused && side.refused->second != side.listed) side.refused.reset();
        if (id.empty() || side.refused) return place;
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

    int32_t close(Side& side) {
        side.opened.reset();
        side.place.reset();
        setUsed(side, {});
        return records(side) ? module().StopRecording() : module().StopPlayout();
    }

    int32_t openWanted(Side& side) {
        side.isWanted = true;
        return open(side);
    }

    int32_t end(Side& side) {
        side.isWanted = false;
        side.failed.reset();
        return close(side);
    }

    int32_t open(Side& side) {
        if (isOpen(side)) return init(side);
        const auto id = wanted(side);
        const auto place = find(side, id);
        if (place.listing == Listing::noAnswer) return -1;
        if (place.index) {
            const auto set = records(side) ? module().SetRecordingDevice(*place.index)
                                           : module().SetPlayoutDevice(*place.index);
            if (set == 0 && init(side) == 0) {
                side.opened = id;
                side.place = place.index;
                return 0;
            }
            side.refused.emplace(id, side.listed);
            close(side);
        }
        return openDefault(side);
    }

    int32_t openDefault(Side& side) {
#if defined(WEBRTC_WIN)
        const auto standard = webrtc::AudioDeviceModule::kDefaultCommunicationDevice;
#else
        const uint16_t standard = 0;
#endif
        records(side) ? module().SetRecordingDevice(standard) : module().SetPlayoutDevice(standard);
        if (init(side) != 0) {
            close(side);
            return -1;
        }
        side.opened.emplace();
        return 0;
    }

    // Whether the place WebRTC opened still is the device's. WebRTC looks a place up again when
    // the device starts, and by then another one may stand there.
    bool hasStayed(Side& side) {
        if (!side.place) return true;
        const auto now = find(side, *side.opened);
        return now.listing != Listing::whole || now.index == side.place;
    }

    int32_t begin(Side& side) {
        if (isRunning(side)) return start(side);
        for (int tries = 1; side.opened; ++tries) {
            const bool hasStarted = start(side) == 0;
            if (hasStarted && hasStayed(side)) {
                setUsed(side, side.opened);
                return 0;
            }
            const bool isDefault = !side.place;
            if (!hasStarted && !isDefault) side.refused.emplace(*side.opened, side.listed);
            close(side);
            if (isDefault) break;
            tries < 3 ? open(side) : openDefault(side);
        }
        return -1;
    }

    void follow(Side& side) {
        if (!side.isWanted) return;
        const auto id = wanted(side);
        const bool wasOpen = isOpen(side);
        if (wasOpen && side.opened == id) return;
        const auto place = find(side, id);
        if (place.listing != Listing::whole) return;
        if (wasOpen && side.opened == (place.index ? id : std::string())) return;
        if (!wasOpen && side.failed == std::pair(id, side.listed)) return;
        const bool runs = !wasOpen || isRunning(side);
        close(side);
        if (open(side) == 0 && runs) begin(side);
        side.failed.reset();
        if (!isOpen(side)) side.failed.emplace(id, side.listed);
    }

    const std::shared_ptr<DevicePicks> picks_;
    Side microphone_{.kind = KANNU_CALL_MICROPHONE};
    Side speaker_{.kind = KANNU_CALL_SPEAKER};
};

}  // namespace kannu_webrtc
