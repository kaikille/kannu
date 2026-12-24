#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "api/audio/audio_device.h"
#include "kannu_webrtc.h"
#if defined(WEBRTC_LINUX)
#include "pulse_devices.h"
#endif

namespace kannu_webrtc {

struct Device {
    std::string id;
    std::string name;
    // The sound server's number for it, another one each time it is plugged in. 0 on Windows.
    uint32_t serial = 0;

    bool operator==(const Device&) const = default;
};

// WebRTC's PulseAudio list begins with the system's default as an entry of its own, the Windows
// list has none.
#if defined(WEBRTC_WIN)
constexpr uint16_t firstDevice = 0;
#else
constexpr uint16_t firstDevice = 1;
#endif

enum class Listing {
    whole,
    // A device came or went while the list was read.
    changed,
    // The sound server is there and does not answer. WebRTC would wait 30 seconds for it.
    noAnswer,
    // The server names devices and WebRTC hears of none: its connection ended, as when the server
    // was started again.
    lost,
};

// The devices of one kind in the module's order, the system's default left out. The module has to
// be initialized, and this runs on the thread that made it.
inline Listing listDevices(webrtc::AudioDeviceModule& module, KannuCallDeviceKind kind,
                           std::vector<Device>& found) {
    const bool records = kind == KANNU_CALL_MICROPHONE;
    found.clear();
#if defined(WEBRTC_LINUX)
    // On Linux WebRTC tells what people call a device and leaves its id empty. PulseAudio is
    // asked for the names in the same order.
    auto layer = webrtc::AudioDeviceModule::kDummyAudio;
    module.ActiveAudioLayer(&layer);
    const bool isPulse = layer == webrtc::AudioDeviceModule::kLinuxPulseAudio;
    PulseDevices asked;
    if (isPulse) {
        const auto answer = pulseDevices(asked);
        if (answer != PulseAnswer::devices)
            return answer == PulseAnswer::noAnswer ? Listing::noAnswer : Listing::changed;
    }
    const auto& named = records ? asked.sources : asked.sinks;
#endif
    const int count = records ? module.RecordingDevices() : module.PlayoutDevices();
    for (int index = firstDevice; index < count; ++index) {
        char name[webrtc::kAdmMaxDeviceNameSize] = {};
        char id[webrtc::kAdmMaxGuidSize] = {};
        const int32_t result = records ? module.RecordingDeviceName(uint16_t(index), name, id)
                                       : module.PlayoutDeviceName(uint16_t(index), name, id);
        if (result != 0) return Listing::changed;
        found.push_back({id, name, 0});
#if defined(WEBRTC_LINUX)
        auto& device = found.back();
        if (isPulse) {
            if (found.size() > named.size() ||
                !named[found.size() - 1].description.starts_with(device.name))
                return Listing::changed;
            device.id = named[found.size() - 1].name;
            device.serial = named[found.size() - 1].serial;
        }
#endif
    }
#if defined(WEBRTC_LINUX)
    if (isPulse && found.size() != named.size())
        return found.empty() ? Listing::lost : Listing::changed;
#endif
    return Listing::whole;
}

// The id of the system's default for calls, from a module that tells it, as the one on Windows.
// Empty when there is none.
inline std::string defaultDevice(webrtc::AudioDeviceModule& module, KannuCallDeviceKind kind) {
    const auto standard = uint16_t(webrtc::AudioDeviceModule::kDefaultCommunicationDevice);
    char name[webrtc::kAdmMaxDeviceNameSize] = {};
    char id[webrtc::kAdmMaxGuidSize] = {};
    const int32_t result = kind == KANNU_CALL_MICROPHONE
                               ? module.RecordingDeviceName(standard, name, id)
                               : module.PlayoutDeviceName(standard, name, id);
    return result == 0 ? id : std::string();
}

}  // namespace kannu_webrtc
