#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "api/audio/audio_device.h"
#include "kannu_webrtc.h"
#if defined(WEBRTC_LINUX)
#include "pulse_devices.h"
#endif

// Which microphone and which speaker an audio device module uses. Everything here runs on the
// thread that made the module, once it is initialized.
namespace kannu_webrtc {

struct Device {
    // Empty when it is not known.
    std::string id;
    std::string name;
};

// WebRTC's PulseAudio and ALSA lists begin with the system's default as an entry of its own, the
// Windows list has none.
#if defined(WEBRTC_WIN)
constexpr uint16_t firstDevice = 0;
#else
constexpr uint16_t firstDevice = 1;
#endif

// The system's default left out.
inline std::vector<Device> devices(webrtc::AudioDeviceModule& module, KannuCallDeviceKind kind) {
    const bool records = kind == KANNU_CALL_MICROPHONE;
    const int count = records ? module.RecordingDevices() : module.PlayoutDevices();
    std::vector<Device> found;
    for (int index = firstDevice; index < count; ++index) {
        char name[webrtc::kAdmMaxDeviceNameSize] = {};
        char id[webrtc::kAdmMaxGuidSize] = {};
        const int32_t result = records ? module.RecordingDeviceName(uint16_t(index), name, id)
                                       : module.PlayoutDeviceName(uint16_t(index), name, id);
        // A device that went away since the count has no name. It keeps its place, by which the
        // module picks the ones after it.
        found.push_back(result == 0 ? Device{id, name} : Device{});
    }
#if defined(WEBRTC_LINUX)
    // On Linux WebRTC tells what people call a device and leaves its id empty. PulseAudio is
    // asked for the names in the same order, and a list that changed in between gives no ids.
    auto layer = webrtc::AudioDeviceModule::kDummyAudio;
    module.ActiveAudioLayer(&layer);
    if (layer == webrtc::AudioDeviceModule::kLinuxPulseAudio) {
        const auto asked = pulseDevices();
        if (!asked) return found;
        const auto& named = records ? asked->sources : asked->sinks;
        if (named.size() != found.size()) return found;
        for (size_t i = 0; i < found.size(); ++i)
            if (named[i].description.starts_with(found[i].name)) found[i].id = named[i].name;
    } else {
        for (auto& device : found)
            if (device.id.empty()) device.id = device.name;
    }
#endif
    return found;
}

// Has the module record from or play through the device with that id, or the system's default
// when id is empty or no such device is there, and go on doing what it did. current is the id
// it uses so far. Returns the one it uses then, empty for the default.
inline std::string useDevice(webrtc::AudioDeviceModule& module, KannuCallDeviceKind kind,
                             const std::string& id, const std::string& current) {
    const bool records = kind == KANNU_CALL_MICROPHONE;
    std::optional<uint16_t> index;
    if (!id.empty()) {
        const auto all = devices(module, kind);
        for (size_t i = 0; i < all.size() && !index; ++i)
            if (all[i].id == id) index = uint16_t(firstDevice + i);
    }
    if ((index ? id : std::string()) == current) return current;

    const bool wasReady = records ? module.RecordingIsInitialized() : module.PlayoutIsInitialized();
    const bool wasRunning = records ? module.Recording() : module.Playing();
    // A module takes another device only while it is stopped.
    const auto stop = [&] { records ? module.StopRecording() : module.StopPlayout(); };
    const auto resume = [&] {
        if (wasReady && (records ? module.InitRecording() : module.InitPlayout()) != 0)
            return false;
        return !wasRunning || (records ? module.StartRecording() : module.StartPlayout()) == 0;
    };
    stop();
    if (index) {
        const auto picked = records ? module.SetRecordingDevice(*index)
                                    : module.SetPlayoutDevice(*index);
        if (picked == 0 && resume()) return id;
        stop();
    }
#if defined(WEBRTC_WIN)
    const auto standard = webrtc::AudioDeviceModule::kDefaultCommunicationDevice;
#else
    const uint16_t standard = 0;
#endif
    records ? module.SetRecordingDevice(standard) : module.SetPlayoutDevice(standard);
    resume();
    return {};
}

}  // namespace kannu_webrtc
