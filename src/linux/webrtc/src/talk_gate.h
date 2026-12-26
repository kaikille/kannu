#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

#include "api/audio/audio_frame.h"
#include "api/audio/audio_frame_processor.h"
#include "kannu_webrtc.h"
#include "pause_clock.h"
#include "speech_finder.h"

namespace kannu_webrtc {

// What the gate goes by, set from any thread, and what it says of itself.
struct GateChoices {
    // Whether the key is held, or none is needed.
    std::atomic<bool> isTalking{true};
    // How long the gate stays open after the key.
    std::atomic<int> millisecondsAfterKey{200};
    std::atomic<KannuCallSending> sending{KANNU_CALL_SEND_ALL};
    // For KANNU_CALL_SEND_LOUD, in decibels below the loudest there is.
    std::atomic<int> quietest{100};
    // Goes up at each mute: what was recorded before it never goes out after it.
    std::atomic<int> mutes{0};
    // Whether the newest 10 ms went out as they were.
    std::atomic<bool> isOpen{false};
};

// Lets what the microphone recorded go out, or not. It stands after the echo canceller, which goes
// on hearing the room, and before the encoder. With the key up nothing leaves it, so no packet is
// made. While only the person does not speak, it hands on silence, whose packets tell the others
// that the microphone is open.
class TalkGate final : public webrtc::AudioFrameProcessor {
public:
    TalkGate(std::shared_ptr<GateChoices> choices, std::shared_ptr<PauseClock::Pauses> pauses)
        : choices_(std::move(choices)), pauses_(std::move(pauses)) {}

    void SetSink(OnAudioFrameCallback sink) override {
        std::lock_guard lock(mutex_);
        sink_ = std::move(sink);
    }

    // The next 10 ms, on WebRTC's own queue.
    void Process(std::unique_ptr<webrtc::AudioFrame> sound) override {
        const bool isKeyOpen = opensForKey();
        const bool isVoiceOpen = opensForVoice(sound);
        const float level = isKeyOpen && isVoiceOpen ? 1.0f : 0.0f;
        choices_->isOpen = level > 0;
        if (level == 0 && level_ == 0) {
            sound->Mute();
            // The encoder may keep these 10 ms until the key opens the gate again.
            if (!isKeyOpen && std::exchange(isClosed_, true)) return;
            if (!isKeyOpen) ++*pauses_;
        } else if (level != level_) {
            fade(*sound, level_, level);
        }
        if (isKeyOpen) isClosed_ = false;
        level_ = level;
        std::lock_guard lock(mutex_);
        if (sink_) sink_(std::move(sound));
    }

private:
    // Of 10 ms each. The gate opens this long before what it found, so all sound is late by it.
    static constexpr size_t framesBefore = 6;
    // How long it stays open after the last that counted, that sound being as late as the rest.
    static constexpr int framesHeld = 60 + int(framesBefore);

    bool opensForKey() {
        if (choices_->isTalking) {
            // The fade and the silence after it are the last two.
            left_ = std::max(0, choices_->millisecondsAfterKey / 10 - 1);
            return true;
        }
        if (left_ > 0) --left_;
        return left_ > 0;
    }

    // Puts the sound of framesBefore earlier in the place of this one.
    bool opensForVoice(std::unique_ptr<webrtc::AudioFrame>& sound) {
        const auto sending = choices_->sending.load();
        const int mutes = choices_->mutes;
        if (std::exchange(sending_, sending) != sending || std::exchange(mutes_, mutes) != mutes) {
            held_.end();
            for (auto& earlier : earlier_) earlier.reset();
        }
        if (sending == KANNU_CALL_SEND_ALL) return true;
        const Sound now{{sound->data(), sound->samples_per_channel() * sound->num_channels()},
                        sound->num_channels(),
                        sound->sample_rate_hz()};
        const bool isOpen = held_.next(sending == KANNU_CALL_SEND_SPEECH
                                           ? finder_.isSpeech(now, held_.isOn())
                                           : finder_.loudness(now) <= choices_->quietest);
        auto& place = earlier_[next_];
        next_ = (next_ + 1) % framesBefore;
        if (!place) {
            place = std::make_unique<webrtc::AudioFrame>();
            place->CopyFrom(*sound);
            place->Mute();
        }
        std::swap(place, sound);
        return isOpen;
    }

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

    const std::shared_ptr<GateChoices> choices_;
    const std::shared_ptr<PauseClock::Pauses> pauses_;
    std::mutex mutex_;
    OnAudioFrameCallback sink_;
    SpeechFinder finder_;
    Holding held_{framesHeld};
    KannuCallSending sending_ = KANNU_CALL_SEND_ALL;
    int mutes_ = 0;
    std::array<std::unique_ptr<webrtc::AudioFrame>, framesBefore> earlier_;
    size_t next_ = 0;
    int left_ = 0;
    float level_ = 0;
    bool isClosed_ = true;
};

}  // namespace kannu_webrtc
