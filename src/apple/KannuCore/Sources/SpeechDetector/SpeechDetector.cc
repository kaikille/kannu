#include "SpeechDetector.h"

#include <cstddef>

#include "api/audio/audio_view.h"
#include "modules/audio_processing/agc2/cpu_features.h"
#include "modules/audio_processing/agc2/vad_wrapper.h"

// WebRTC's cpu_features.cc is left out: it looks for the parts of Intel's processors, and every
// device Kannu runs on has Arm's NEON.
webrtc::AvailableCpuFeatures webrtc::NoAvailableCpuFeatures() { return {false, false, false}; }

struct KannuSpeechDetector {
    explicit KannuSpeechDetector(int rate)
        : length(size_t(rate) / 100),
          detector(webrtc::AvailableCpuFeatures(/*sse2=*/false, /*avx2=*/false, /*neon=*/true), rate) {}

    const size_t length;
    webrtc::VoiceActivityDetectorWrapper detector;
};

KannuSpeechDetector *kannu_speech_detector_create(int rate) { return new KannuSpeechDetector(rate); }

void kannu_speech_detector_destroy(KannuSpeechDetector *detector) { delete detector; }

float kannu_speech_detector_analyze(KannuSpeechDetector *detector, const float *samples) {
    return detector->detector.Analyze(webrtc::DeinterleavedView<const float>(samples, detector->length, 1));
}
