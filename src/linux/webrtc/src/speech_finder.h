#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "api/audio/audio_view.h"
#include "modules/audio_processing/agc2/cpu_features.h"
#include "modules/audio_processing/agc2/vad_wrapper.h"
#include "modules/audio_processing/rms_level.h"

namespace kannu_webrtc {

// 10 ms of sound, its channels one sample after the other.
struct Sound {
    std::span<const int16_t> samples;
    size_t channels = 1;
    int rate = 48000;

    size_t length() const { return samples.size() / channels; }
};

// Whether a sound is speech, by WebRTC's own detector, and how loud it is. src/docs/design.md has
// the measurement behind the numbers.
class SpeechFinder {
public:
    // The next 10 ms. Speech that goes on is taken for speech at a lower certainty than speech that
    // begins.
    bool isSpeech(const Sound& sound, bool goesOn) {
        const size_t length = sound.length();
        if (length > maxLength) return false;
        if (!detector_ || sound.rate != rate_) {
            rate_ = sound.rate;
            detector_ = std::make_unique<webrtc::VoiceActivityDetectorWrapper>(
                webrtc::GetAvailableCpuFeatures(), rate_);
        }
        std::array<float, maxLength> samples;
        for (size_t i = 0; i < length; ++i) samples[i] = sound.samples[i * sound.channels];
        return detector_->Analyze(webrtc::DeinterleavedView<const float>(samples.data(), length,
                                                                        1)) >
               (goesOn ? goesOnAbove : beginsAbove);
    }

    // In decibels below the loudest there is, 127 for silence.
    int loudness(const Sound& sound) {
        level_.Analyze(sound.samples);
        return level_.Average();
    }

    // What came is no part of what comes.
    void forget() { detector_.reset(); }

private:
    static constexpr size_t maxLength = 480;
    static constexpr float beginsAbove = 0.8f;
    static constexpr float goesOnAbove = 0.5f;

    int rate_ = 0;
    std::unique_ptr<webrtc::VoiceActivityDetectorWrapper> detector_;
    webrtc::RmsLevel level_;
};

// Holds on for a number of pieces after the last that counted.
class Holding {
public:
    explicit Holding(int pieces) : pieces_(pieces) {}

    bool next(bool counts) {
        if (counts)
            left_ = pieces_;
        else if (left_ > 0)
            --left_;
        return isOn();
    }
    bool isOn() const { return left_ > 0; }
    void end() { left_ = 0; }

private:
    const int pieces_;
    int left_ = 0;
};

}  // namespace kannu_webrtc
