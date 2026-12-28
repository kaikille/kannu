#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// WebRTC's own speech detector, for one microphone.
typedef struct KannuSpeechDetector KannuSpeechDetector;

/// For sound of this many samples a second.
KannuSpeechDetector *_Nonnull kannu_speech_detector_create(int rate);
void kannu_speech_detector_destroy(KannuSpeechDetector *_Nonnull detector);

/// How certain it is, 0 to 1, that the next 10 ms are speech. The samples come in the range of
/// 16-bit ones, rate / 100 of them.
float kannu_speech_detector_analyze(KannuSpeechDetector *_Nonnull detector, const float *_Nonnull samples);

#ifdef __cplusplus
}
#endif
