#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

#include "api/audio/audio_device_defines.h"

namespace kannu_webrtc {

// Stands between the sound device and WebRTC, changes nothing, and keeps when each side last ran.
// WebRTC's modules go on saying that a stream runs after the system has ended it.
class StreamWatch final : public webrtc::AudioTransport {
public:
    // In milliseconds, on any thread.
    using Clock = std::function<int64_t()>;

    explicit StreamWatch(Clock now) : now_(std::move(now)) {}

    void handTo(webrtc::AudioTransport* transport) { transport_ = transport; }

    int64_t recordedAt() const { return recordedAt_; }
    int64_t playedAt() const { return playedAt_; }

    int32_t RecordedDataIsAvailable(const void* samples, size_t count, size_t bytes,
                                    size_t channels, uint32_t rate, uint32_t delay, int32_t drift,
                                    uint32_t level, bool isKeyPressed,
                                    uint32_t& newLevel) override {
        return RecordedDataIsAvailable(samples, count, bytes, channels, rate, delay, drift, level,
                                       isKeyPressed, newLevel, std::nullopt);
    }
    int32_t RecordedDataIsAvailable(const void* samples, size_t count, size_t bytes,
                                    size_t channels, uint32_t rate, uint32_t delay, int32_t drift,
                                    uint32_t level, bool isKeyPressed, uint32_t& newLevel,
                                    std::optional<int64_t> capturedAt) override {
        recordedAt_ = now_();
        auto* transport = transport_.load();
        if (!transport) return 0;
        return transport->RecordedDataIsAvailable(samples, count, bytes, channels, rate, delay,
                                                  drift, level, isKeyPressed, newLevel, capturedAt);
    }
    int32_t NeedMorePlayData(size_t count, size_t bytes, size_t channels, uint32_t rate,
                             void* samples, size_t& given, int64_t* elapsed,
                             int64_t* ntp) override {
        playedAt_ = now_();
        given = 0;
        auto* transport = transport_.load();
        if (!transport) return 0;
        return transport->NeedMorePlayData(count, bytes, channels, rate, samples, given, elapsed,
                                           ntp);
    }
    void PullRenderData(int bits, int rate, size_t channels, size_t frames, void* sound,
                        int64_t* elapsed, int64_t* ntp) override {
        playedAt_ = now_();
        if (auto* transport = transport_.load())
            transport->PullRenderData(bits, rate, channels, frames, sound, elapsed, ntp);
    }

private:
    const Clock now_;
    std::atomic<webrtc::AudioTransport*> transport_{nullptr};
    std::atomic<int64_t> recordedAt_{0};
    std::atomic<int64_t> playedAt_{0};
};

}  // namespace kannu_webrtc
