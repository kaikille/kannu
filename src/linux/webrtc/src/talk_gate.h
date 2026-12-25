#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

#include "api/audio/audio_frame.h"
#include "api/audio/audio_frame_processor.h"
#include "pause_clock.h"

namespace kannu_webrtc {

// Lets what the microphone recorded go out, or not. It stands after the echo canceller, which goes
// on hearing the room, and before the encoder, which makes no packet of a frame that ends here.
class TalkGate final : public webrtc::AudioFrameProcessor {
public:
    TalkGate(std::shared_ptr<const std::atomic<bool>> isTalking,
             std::shared_ptr<PauseClock::Pauses> pauses)
        : isTalking_(std::move(isTalking)), pauses_(std::move(pauses)) {}

    void SetSink(OnAudioFrameCallback sink) override {
        std::lock_guard lock(mutex_);
        sink_ = std::move(sink);
    }

    // The next 10 ms, on WebRTC's own queue.
    void Process(std::unique_ptr<webrtc::AudioFrame> sound) override {
        if (*isTalking_)
            left_ = framesAfter;
        else if (left_ > 0)
            --left_;
        const float level = left_ > 0 ? 1.0f : 0.0f;
        if (level == 0 && level_ == 0) {
            if (isClosed_) return;
            isClosed_ = true;
            // The encoder may keep these 10 ms until the gate opens again.
            sound->Mute();
            ++*pauses_;
        } else {
            isClosed_ = false;
            if (level != level_) fade(*sound, level_, level);
            level_ = level;
        }
        std::lock_guard lock(mutex_);
        if (sink_) sink_(std::move(sound));
    }

private:
    // With the fade and the silence after it, 200 ms.
    static constexpr int framesAfter = 19;

    static void fade(webrtc::AudioFrame& sound, float from, float to) {
        const size_t length = sound.samples_per_channel();
        const size_t channels = sound.num_channels();
        int16_t* samples = sound.mutable_data();
        for (size_t i = 0; i < length; ++i) {
            const float level = from + (to - from) * float(i) / float(length);
            for (size_t channel = 0; channel < channels; ++channel)
                samples[i * channels + channel] = int16_t(samples[i * channels + channel] * level);
        }
    }

    const std::shared_ptr<const std::atomic<bool>> isTalking_;
    const std::shared_ptr<PauseClock::Pauses> pauses_;
    std::mutex mutex_;
    OnAudioFrameCallback sink_;
    int left_ = 0;
    float level_ = 0;
    bool isClosed_ = true;
};

}  // namespace kannu_webrtc
