#!/bin/sh
# Copies the files of WebRTC's speech detector into KannuCore as they are, each at its own path,
# with their licences. To move them, take WEBRTC_COMMIT from the file VERSION of the commit of
# webrtc-sdk/webrtc-build that the notes of a release of livekit/webrtc-xcframework name.
# Usage, from the repository root: src/apple/scripts/sync-speech-detector.sh
set -eu

# Release 150.7871.10, which Package.swift pins.
commit="45da21b2e48019b9b7c4ef158e73aad7cfb7793e"

target="$(cd "$(dirname "$0")/../KannuCore/Sources/SpeechDetector" && pwd)/webrtc"
webrtc="https://raw.githubusercontent.com/webrtc-sdk/webrtc/${commit}"
work="$(mktemp -d)"
cd "$work"

# The files for Intel's processors stay out: MarmotKit's binaries have none for them either.
curl --fail --silent --show-error --create-dirs --output "webrtc/#1" "${webrtc}/{$(tr '\n' ',' <<'EOF' | sed 's/,$//'
LICENSE
PATENTS
api/audio/audio_view.h
api/function_view.h
common_audio/audio_util.cc
common_audio/include/audio_util.h
common_audio/resampler/include/push_resampler.h
common_audio/resampler/push_resampler.cc
common_audio/resampler/push_sinc_resampler.cc
common_audio/resampler/push_sinc_resampler.h
common_audio/resampler/sinc_resampler.cc
common_audio/resampler/sinc_resampler.h
common_audio/resampler/sinc_resampler_neon.cc
modules/audio_processing/agc2/agc2_common.h
modules/audio_processing/agc2/biquad_filter.cc
modules/audio_processing/agc2/biquad_filter.h
modules/audio_processing/agc2/cpu_features.h
modules/audio_processing/agc2/rnn_vad/auto_correlation.cc
modules/audio_processing/agc2/rnn_vad/auto_correlation.h
modules/audio_processing/agc2/rnn_vad/common.h
modules/audio_processing/agc2/rnn_vad/features_extraction.cc
modules/audio_processing/agc2/rnn_vad/features_extraction.h
modules/audio_processing/agc2/rnn_vad/lp_residual.cc
modules/audio_processing/agc2/rnn_vad/lp_residual.h
modules/audio_processing/agc2/rnn_vad/pitch_search.cc
modules/audio_processing/agc2/rnn_vad/pitch_search.h
modules/audio_processing/agc2/rnn_vad/pitch_search_internal.cc
modules/audio_processing/agc2/rnn_vad/pitch_search_internal.h
modules/audio_processing/agc2/rnn_vad/ring_buffer.h
modules/audio_processing/agc2/rnn_vad/rnn.cc
modules/audio_processing/agc2/rnn_vad/rnn.h
modules/audio_processing/agc2/rnn_vad/rnn_fc.cc
modules/audio_processing/agc2/rnn_vad/rnn_fc.h
modules/audio_processing/agc2/rnn_vad/rnn_gru.cc
modules/audio_processing/agc2/rnn_vad/rnn_gru.h
modules/audio_processing/agc2/rnn_vad/sequence_buffer.h
modules/audio_processing/agc2/rnn_vad/spectral_features.cc
modules/audio_processing/agc2/rnn_vad/spectral_features.h
modules/audio_processing/agc2/rnn_vad/spectral_features_internal.cc
modules/audio_processing/agc2/rnn_vad/spectral_features_internal.h
modules/audio_processing/agc2/rnn_vad/symmetric_matrix_buffer.h
modules/audio_processing/agc2/rnn_vad/vector_math.h
modules/audio_processing/agc2/vad_wrapper.cc
modules/audio_processing/agc2/vad_wrapper.h
modules/audio_processing/utility/pffft_wrapper.cc
modules/audio_processing/utility/pffft_wrapper.h
rtc_base/cpu_info.h
rtc_base/gtest_prod_util.h
rtc_base/memory/aligned_malloc.cc
rtc_base/memory/aligned_malloc.h
rtc_base/numerics/safe_compare.h
rtc_base/numerics/safe_conversions.h
rtc_base/numerics/safe_conversions_impl.h
rtc_base/system/arch.h
rtc_base/system/inline.h
rtc_base/system/rtc_export.h
rtc_base/type_traits.h
EOF
)}"

# WebRTC names the commit of Chromium's libraries that it is built with.
libraries="$(curl --fail --silent --show-error "${webrtc}/DEPS" |
    sed -n "s|.*chromium/src/third_party@\([0-9a-f]\{40\}\)'.*|\1|p")"
for library in pffft rnnoise; do
    mkdir -p "$library"
    curl --fail --silent --show-error \
        "https://chromium.googlesource.com/chromium/src/third_party/+archive/${libraries}/${library}.tar.gz" |
        tar -xz -C "$library"
done
mkdir -p webrtc/third_party/pffft/src webrtc/third_party/rnnoise/src
cp pffft/LICENSE webrtc/third_party/pffft/
cp pffft/src/pffft.c pffft/src/pffft.h webrtc/third_party/pffft/src/
cp rnnoise/COPYING webrtc/third_party/rnnoise/
cp rnnoise/src/rnn_activations.h rnnoise/src/rnn_vad_weights.cc rnnoise/src/rnn_vad_weights.h \
    webrtc/third_party/rnnoise/src/

rm -rf "$target"
mv webrtc "$target"
echo "SpeechDetector is on WebRTC ${commit}"
