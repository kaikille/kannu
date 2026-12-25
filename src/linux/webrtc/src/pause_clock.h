#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

#include "api/frame_transformer_interface.h"
#include "api/scoped_refptr.h"

namespace kannu_webrtc {

// Has the time in a link's sound packets go on over a pause. WebRTC counts it by the sound it
// sends, so the packet after a pause says it follows the one before by 20 ms. The other end takes
// a pause of up to two seconds for a delay of the network and plays all that comes after it so
// much later.
class PauseClock : public webrtc::FrameTransformerInterface {
public:
    using Clock = std::chrono::steady_clock;

    // How often this device stopped sending on purpose, for every link of an engine.
    using Pauses = std::atomic<uint32_t>;

    explicit PauseClock(std::shared_ptr<const Pauses> pauses, Clock::time_point (*now)() = Clock::now)
        : pauses_(std::move(pauses)), now_(now) {}

    void RegisterTransformedFrameCallback(
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> next) override {
        std::lock_guard lock(mutex_);
        next_ = std::move(next);
    }
    void UnregisterTransformedFrameCallback() override {
        std::lock_guard lock(mutex_);
        next_ = nullptr;
    }

    void Transform(std::unique_ptr<webrtc::TransformableFrameInterface> packet) override {
        const uint32_t time = packet->GetTimestamp();
        const auto now = now_();
        const uint32_t pauses = *pauses_;
        // Only over a pause this device made: a computer that was busy sends its sound late, and
        // the other end has to wait for that.
        if (last_ && pauses != seen_) {
            const auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(now - sentAt_);
            const int64_t missing = passed.count() * samplesPerMs - int32_t(time - *last_);
            if (missing > shortest) {
                shift_ += uint32_t(missing);
                seen_ = pauses;
            }
        }
        last_ = time;
        sentAt_ = now;
        packet->SetRTPTimestamp(time + shift_);
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> next;
        {
            std::lock_guard lock(mutex_);
            next = next_;
        }
        if (next) next->OnTransformedFrame(std::move(packet));
    }

private:
    // Of Opus, whatever the rate it sends at.
    static constexpr int samplesPerMs = 48;
    static constexpr int64_t shortest = 40 * samplesPerMs;

    const std::shared_ptr<const Pauses> pauses_;
    Clock::time_point (*const now_)();
    std::mutex mutex_;
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> next_;
    std::optional<uint32_t> last_;
    Clock::time_point sentAt_;
    uint32_t seen_ = 0;
    uint32_t shift_ = 0;
};

}  // namespace kannu_webrtc
