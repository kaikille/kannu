#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>

#include "api/audio/audio_processing.h"
#include "modules/audio_processing/audio_buffer.h"
#include "modules/audio_processing/rms_level.h"

namespace kannu_webrtc {

// How loud the sound is that this device sends, in the numbers a link's packets carry: decibels
// below the loudest there is, 127 for silence.
class OwnLoudness {
public:
    void set(int loudness) {
        loudness_ = loudness;
        measuredAt_ = now();
    }

    // -1 where nothing was recorded just now, as with a closed microphone.
    int get() const { return now() - measuredAt_ < lasts ? loudness_.load() : -1; }

private:
    static constexpr int64_t lasts = 200;

    static int64_t now() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    std::atomic<int> loudness_{127};
    std::atomic<int64_t> measuredAt_{-lasts};
};

// Reads the microphone's sound after everything WebRTC does to it, 20 ms at a time, as it does for
// a packet. Changes nothing of it.
class LoudnessMeter final : public webrtc::CustomProcessing {
public:
    explicit LoudnessMeter(std::shared_ptr<OwnLoudness> own) : own_(std::move(own)) {}

    void Initialize(int, int) override {}
    void Process(webrtc::AudioBuffer* sound) override {
        level_.Analyze(std::span<const float>(sound->channels_const()[0], sound->num_frames()));
        isHalf_ = !isHalf_;
        if (!isHalf_) own_->set(level_.Average());
    }
    std::string ToString() const override { return "LoudnessMeter"; }

private:
    const std::shared_ptr<OwnLoudness> own_;
    webrtc::RmsLevel level_;
    bool isHalf_ = false;
};

}  // namespace kannu_webrtc
