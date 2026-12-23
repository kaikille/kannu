#pragma once

#include <optional>
#include <string>
#include <vector>

namespace kannu_webrtc {

struct PulseDevice {
    // PulseAudio's stable name for the device, such as alsa_input.usb-..., and its words for it.
    std::string name;
    std::string description;
};

struct PulseDevices {
    std::vector<PulseDevice> sources;
    std::vector<PulseDevice> sinks;
};

// The sources and sinks of the PulseAudio server, or of PipeWire in its place, in the server's
// order, the monitors of sinks left out. Asks the server and opens no stream. Nothing when no
// server answers.
std::optional<PulseDevices> pulseDevices();

}  // namespace kannu_webrtc
