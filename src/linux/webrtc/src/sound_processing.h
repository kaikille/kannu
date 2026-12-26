#pragma once

#include <memory>
#include <utility>

#include "api/audio/builtin_audio_processing_builder.h"
#include "api/audio/echo_canceller3_config.h"
#include "api/environment/environment.h"
#include "own_loudness.h"

namespace kannu_webrtc {

// Each filter looks for an echo 96 ms further back. WebRTC's 5 end 512 ms after the sound, these
// at 1952: PipeWire lets an AirPlay speaker play 1750 ms late.
inline webrtc::EchoCanceller3Config findingLateEchoes(webrtc::EchoCanceller3Config config) {
    config.delay.num_filters = 20;
    return config;
}

// What WebRTC does to a microphone's sound before it goes out.
inline webrtc::scoped_refptr<webrtc::AudioProcessing> soundProcessing(
    const webrtc::Environment& environment, std::shared_ptr<OwnLoudness> own) {
    return webrtc::BuiltinAudioProcessingBuilder()
        .SetEchoCancellerConfig(
            findingLateEchoes({}),
            findingLateEchoes(webrtc::EchoCanceller3Config::CreateDefaultMultichannelConfig()))
        .SetCapturePostProcessing(std::make_unique<LoudnessMeter>(std::move(own)))
        .Build(environment);
}

// WebRTC turns it on as it takes the processing over, and leaves it alone from then on.
inline void suppressNoise(webrtc::AudioProcessing& processing, bool isOn) {
    auto config = processing.GetConfig();
    config.noise_suppression.enabled = isOn;
    processing.ApplyConfig(config);
}

}  // namespace kannu_webrtc
