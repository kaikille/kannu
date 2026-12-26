// How much of an echo and of steady noise is left after WebRTC's processing. A program without GoogleTest, whose
// build uses another C++ library.
#include "sound_processing.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include "api/environment/environment_factory.h"

using namespace kannu_webrtc;

namespace {

constexpr int rate = 48000;
constexpr int samples = rate / 100;

double decibels(double power) { return 10 * std::log10(power + 1e-9); }

// By how many decibels the echo of a speaker heard this late fell in the last 5 of 15 seconds.
double fall(int late) {
    const auto processing =
        soundProcessing(webrtc::CreateEnvironment(), std::make_shared<OwnLoudness>());
    webrtc::AudioProcessing::Config settings;
    settings.echo_canceller.enabled = true;
    processing->ApplyConfig(settings);

    // Noise that comes and goes four times a second, as syllables do.
    std::mt19937 random(1);
    std::normal_distribution<double> noise(0, 3000);
    std::vector<int16_t> played(15 * rate);
    for (int i = 0; i < int(played.size()); ++i)
        played[i] = int16_t(noise(random) * (0.5 + 0.5 * std::sin(8 * 3.14159265 * i / rate)));

    const webrtc::StreamConfig config(rate, 1);
    const int behind = late * (rate / 1000);
    double before = 0, after = 0;
    std::vector<int16_t> sound(samples);
    for (int at = 0; at < int(played.size()); at += samples) {
        std::copy_n(played.begin() + at, samples, sound.begin());
        processing->ProcessReverseStream(sound.data(), config, config, sound.data());
        for (int i = 0; i < samples; ++i)
            sound[i] = at + i < behind ? 0 : int16_t(played[at + i - behind] * 0.3);
        const bool counts = at >= 10 * rate;
        for (const int16_t one : sound) before += counts ? double(one) * one : 0;
        processing->set_stream_delay_ms(0);
        processing->ProcessStream(sound.data(), config, config, sound.data());
        for (const int16_t one : sound) after += counts ? double(one) * one : 0;
    }
    return decibels(before) - decibels(after);
}

// By how many decibels steady noise fell in the last 2 of 6 seconds.
double fallOfNoise(bool isSuppressed) {
    const auto processing =
        soundProcessing(webrtc::CreateEnvironment(), std::make_shared<OwnLoudness>());
    suppressNoise(*processing, isSuppressed);
    std::mt19937 random(1);
    std::normal_distribution<double> noise(0, 300);
    const webrtc::StreamConfig config(rate, 1);
    double before = 0, after = 0;
    std::vector<int16_t> sound(samples);
    for (int piece = 0; piece < 600; ++piece) {
        for (int16_t& one : sound) one = int16_t(noise(random));
        const bool counts = piece >= 400;
        for (const int16_t one : sound) before += counts ? double(one) * one : 0;
        processing->ProcessStream(sound.data(), config, config, sound.data());
        for (const int16_t one : sound) after += counts ? double(one) * one : 0;
    }
    return decibels(before) - decibels(after);
}

}  // namespace

int main() {
    int failures = 0;
    const double suppressed = fallOfNoise(true), left = fallOfNoise(false);
    std::printf("noise fell by %.0f dB, and by %.0f with that switched off\n", suppressed, left);
    if (suppressed < 8 || left > 1) ++failures;
    for (const int late : {20, 250, 600, 1800}) {
        const double fell = fall(late);
        std::printf("an echo %d ms late fell by %.0f dB\n", late, fell);
        if (fell < 25) ++failures;
    }
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
