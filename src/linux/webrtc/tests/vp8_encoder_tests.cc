// What reaches the VP8 encoder through FewThreadsEncoder. A program without GoogleTest, whose
// build uses another C++ library.
#include "vp8_encoder.h"

#include <cstdio>
#include <optional>

using namespace kannu_webrtc;

namespace {

int failures = 0;

void expect(bool holds, const char* what, int line) {
    if (holds) return;
    ++failures;
    std::printf("line %d: %s\n", line, what);
}
#define EXPECT(holds) expect(holds, #holds, __LINE__)

struct Heard {
    std::optional<webrtc::VideoEncoder::Settings> settings;
    int releases = 0;
    int rates = 0;
    int calls = 0;
};

class HearingEncoder : public webrtc::VideoEncoder {
public:
    explicit HearingEncoder(Heard& heard) : heard_(heard) {}

    int InitEncode(const webrtc::VideoCodec*, const Settings& settings) override {
        heard_.settings = settings;
        return 7;
    }
    void SetFecControllerOverride(webrtc::FecControllerOverride*) override { ++heard_.calls; }
    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback*) override {
        ++heard_.calls;
        return 3;
    }
    int32_t Release() override { return ++heard_.releases; }
    int32_t Encode(const webrtc::VideoFrame&,
                   const std::vector<webrtc::VideoFrameType>*) override {
        return 0;
    }
    void SetRates(const RateControlParameters&) override { ++heard_.rates; }
    void OnPacketLossRateUpdate(float) override { ++heard_.calls; }
    void OnRttUpdate(int64_t) override { ++heard_.calls; }
    void OnLossNotification(const LossNotification&) override { ++heard_.calls; }
    EncoderInfo GetEncoderInfo() const override {
        EncoderInfo info;
        info.implementation_name = "hearing";
        return info;
    }

private:
    Heard& heard_;
};

void theEncoderHearsOfTwoCoresAtMost() {
    Heard heard;
    FewThreadsEncoder encoder(std::make_unique<HearingEncoder>(heard));
    const webrtc::VideoCodec codec;
    for (const auto [cores, told] : {std::pair(12, 2), std::pair(2, 2), std::pair(1, 1)}) {
        webrtc::VideoEncoder::Settings settings(webrtc::VideoEncoder::Capabilities(true), cores,
                                                1200);
        settings.encoder_thread_limit = 5;
        EXPECT(encoder.InitEncode(&codec, settings) == 7);
        EXPECT(heard.settings && heard.settings->number_of_cores == told);
        EXPECT(heard.settings->max_payload_size == 1200);
        EXPECT(heard.settings->capabilities.loss_notification);
        EXPECT(heard.settings->encoder_thread_limit == 5);
    }
}

void theRestReachesTheEncoder() {
    Heard heard;
    FewThreadsEncoder encoder(std::make_unique<HearingEncoder>(heard));
    encoder.SetRates({});
    encoder.SetFecControllerOverride(nullptr);
    encoder.OnPacketLossRateUpdate(0.5f);
    encoder.OnRttUpdate(20);
    encoder.OnLossNotification({});
    EXPECT(encoder.RegisterEncodeCompleteCallback(nullptr) == 3);
    EXPECT(encoder.Release() == 1);
    EXPECT(encoder.GetEncoderInfo().implementation_name == "hearing");
    EXPECT(heard.rates == 1);
    EXPECT(heard.calls == 5);
}

}  // namespace

int main() {
    theEncoderHearsOfTwoCoresAtMost();
    theRestReachesTheEncoder();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
