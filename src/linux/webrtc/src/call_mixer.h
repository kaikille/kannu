#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

// As both builds of WebRTC have it: the limiter's header asks.
#if !defined(WEBRTC_APM_DEBUG_DUMP)
#define WEBRTC_APM_DEBUG_DUMP 0
#endif

#include "api/audio/audio_frame.h"
#include "api/audio/audio_mixer.h"
#include "api/audio/audio_view.h"
#include "api/scoped_refptr.h"
#include "chimes.h"
#include "common_audio/include/audio_util.h"
#include "modules/audio_mixer/audio_mixer_impl.h"
#include "modules/audio_processing/agc2/limiter.h"
#include "modules/audio_processing/logging/apm_data_dumper.h"

namespace kannu_webrtc {

// WebRTC's mixer with room above what a sound was sent at, and the chimes among the links' sounds.
// WebRTC cuts off what a volume above 1 lifts over the loudest there is, which is heard as a
// crackle. So every sound comes in at 1 / headroom of its volume, and is brought back up here, in
// front of a limiter.
class CallMixer : public webrtc::AudioMixer {
public:
    static constexpr int headroom = 2;

    explicit CallMixer(std::shared_ptr<Chimes> chimes)
        : chimes_(std::move(chimes)), mixer_(webrtc::AudioMixerImpl::Create()) {
        mixer_->AddSource(&chimes_);
    }
    ~CallMixer() override { mixer_->RemoveSource(&chimes_); }

    bool AddSource(Source* source) override { return mixer_->AddSource(source); }
    void RemoveSource(Source* source) override { mixer_->RemoveSource(source); }

    void Mix(size_t channels, webrtc::AudioFrame* sound) override {
        mixer_->Mix(channels, sound);
        if (sound->muted()) return;
        const size_t length = sound->samples_per_channel();
        samples_.resize(length * channels);
        webrtc::DeinterleavedView<float> lifted(samples_.data(), length, channels);
        int16_t* mixed = sound->mutable_data();
        for (size_t channel = 0; channel < channels; ++channel)
            for (size_t i = 0; i < length; ++i)
                lifted[channel][i] = float(mixed[i * channels + channel]) * headroom;
        if (length != length_) limiter_.SetSamplesPerChannel(length);
        length_ = length;
        limiter_.Process(lifted);
        for (size_t channel = 0; channel < channels; ++channel)
            for (size_t i = 0; i < length; ++i)
                mixed[i * channels + channel] = webrtc::FloatS16ToS16(lifted[channel][i]);
    }

private:
    class ChimeSource final : public Source {
    public:
        explicit ChimeSource(std::shared_ptr<Chimes> chimes) : chimes_(std::move(chimes)) {}

        AudioFrameInfo GetAudioFrameWithInfo(int rate, webrtc::AudioFrame* sound) override {
            const size_t length = size_t(rate / 100);
            float samples[maxLength];
            const bool isSounding =
                length <= maxLength && chimes_->read(samples, length, rate, loudest / headroom);
            sound->UpdateFrame(0, nullptr, length, rate, webrtc::AudioFrame::kNormalSpeech,
                               webrtc::AudioFrame::kVadActive, 1);
            if (!isSounding) return AudioFrameInfo::kMuted;
            std::transform(samples, samples + length, sound->mutable_data(),
                           [](float sample) { return webrtc::FloatS16ToS16(sample); });
            return AudioFrameInfo::kNormal;
        }
        int Ssrc() const override { return -1; }
        int PreferredSampleRate() const override { return 48000; }

    private:
        static constexpr size_t maxLength = 480;
        // A seventh of the loudest there is, about as loud as speech.
        static constexpr float loudest = 4700;

        const std::shared_ptr<Chimes> chimes_;
    };

    ChimeSource chimes_;
    const webrtc::scoped_refptr<webrtc::AudioMixerImpl> mixer_;
    size_t length_ = 480;
    webrtc::ApmDataDumper unused_{0};
    webrtc::Limiter limiter_{&unused_, length_, "Kannu"};
    std::vector<float> samples_;
};

}  // namespace kannu_webrtc
