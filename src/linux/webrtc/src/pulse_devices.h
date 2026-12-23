#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kannu_webrtc {

struct PulseDevice {
    // PulseAudio's stable name for the device, such as alsa_input.usb-..., and its words for it.
    std::string name;
    std::string description;
    // The server's index, which it gives to one device only.
    uint32_t serial = 0;
};

struct PulseDevices {
    std::vector<PulseDevice> sources;
    std::vector<PulseDevice> sinks;
};

enum class PulseAnswer {
    devices,
    // No server is there, or libpulse is not.
    noServer,
    // A server is there and told nothing within 2 seconds.
    noAnswer,
};

// The sources and sinks of the PulseAudio server, or of PipeWire in its place, in the server's
// order, the monitors of sinks left out. Asks the server and opens no stream.
PulseAnswer pulseDevices(PulseDevices& found);

}  // namespace kannu_webrtc
