#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "api/environment/environment.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_encoder.h"
#include "api/video_codecs/video_encoder_factory_template_libvpx_vp8_adapter.h"

namespace kannu_webrtc {

// Tells the encoder of at most two processor cores, for which WebRTC gives libvpx one thread
// whatever the picture's size. With the threads for all the cores a busy computer encodes fewer
// pictures.
class FewThreadsEncoder : public webrtc::VideoEncoder {
public:
    static constexpr int mostCores = 2;

    explicit FewThreadsEncoder(std::unique_ptr<webrtc::VideoEncoder> encoder)
        : encoder_(std::move(encoder)) {}

    int InitEncode(const webrtc::VideoCodec* codec, const Settings& settings) override {
        auto fewer = settings;
        fewer.number_of_cores = std::min(fewer.number_of_cores, mostCores);
        return encoder_->InitEncode(codec, fewer);
    }

    void SetFecControllerOverride(webrtc::FecControllerOverride* controller) override {
        encoder_->SetFecControllerOverride(controller);
    }
    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override {
        return encoder_->RegisterEncodeCompleteCallback(callback);
    }
    int32_t Release() override { return encoder_->Release(); }
    int32_t Encode(const webrtc::VideoFrame& frame,
                   const std::vector<webrtc::VideoFrameType>* types) override {
        return encoder_->Encode(frame, types);
    }
    void SetRates(const RateControlParameters& rates) override { encoder_->SetRates(rates); }
    void OnPacketLossRateUpdate(float rate) override { encoder_->OnPacketLossRateUpdate(rate); }
    void OnRttUpdate(int64_t milliseconds) override { encoder_->OnRttUpdate(milliseconds); }
    void OnLossNotification(const LossNotification& loss) override {
        encoder_->OnLossNotification(loss);
    }
    EncoderInfo GetEncoderInfo() const override { return encoder_->GetEncoderInfo(); }

private:
    const std::unique_ptr<webrtc::VideoEncoder> encoder_;
};

// WebRTC's VP8 for its VideoEncoderFactoryTemplate, with few threads.
struct Vp8EncoderAdapter : webrtc::LibvpxVp8EncoderTemplateAdapter {
    static std::unique_ptr<webrtc::VideoEncoder> CreateEncoder(
        const webrtc::Environment& environment, const webrtc::SdpVideoFormat& format) {
        return std::make_unique<FewThreadsEncoder>(
            LibvpxVp8EncoderTemplateAdapter::CreateEncoder(environment, format));
    }
};

}  // namespace kannu_webrtc
