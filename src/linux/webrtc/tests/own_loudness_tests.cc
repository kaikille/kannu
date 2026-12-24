// How loud this device's own sound is found to be after WebRTC's processing. A program without
// GoogleTest, whose build uses another C++ library.
#include "own_loudness.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

#include "api/audio/builtin_audio_processing_builder.h"
#include "api/environment/environment_factory.h"

using namespace kannu_webrtc;

namespace {

int failures = 0;

void expect(bool holds, const char* what, int line) {
    if (holds) return;
    ++failures;
    std::printf("line %d: %s\n", line, what);
}
#define EXPECT(holds) expect(holds, #holds, __LINE__)

constexpr int rate = 48000;
constexpr int samples = rate / 100;

// A second of a tone in 10 ms pieces, as a microphone gives it.
void speak(webrtc::AudioProcessing& processing, double amplitude) {
    const webrtc::StreamConfig config(rate, 1);
    std::vector<int16_t> sound(samples);
    for (int piece = 0; piece < 100; ++piece) {
        for (int i = 0; i < samples; ++i)
            sound[i] = int16_t(amplitude * std::sin(2 * M_PI * 440 * (piece * samples + i) / rate));
        processing.ProcessStream(sound.data(), config, config, sound.data());
    }
}

void aToneIsAsLoudAsItIs() {
    const auto own = std::make_shared<OwnLoudness>();
    EXPECT(own->get() == -1);
    // Nothing of the processing is on, so the tone comes through as it is.
    const auto processing =
        webrtc::BuiltinAudioProcessingBuilder()
            .SetCapturePostProcessing(std::make_unique<LoudnessMeter>(own))
            .Build(webrtc::CreateEnvironment());
    // A sine is 3 dB below its peak: 20 below the loudest here, and 40.
    speak(*processing, 32767 * std::pow(10, -17 / 20.0));
    EXPECT(own->get() == 20);
    speak(*processing, 32767 * std::pow(10, -37 / 20.0));
    EXPECT(own->get() == 40);
    speak(*processing, 0);
    EXPECT(own->get() == 127);
    // The microphone closed.
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    EXPECT(own->get() == -1);
}

}  // namespace

int main() {
    aToneIsAsLoudAsItIs();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
