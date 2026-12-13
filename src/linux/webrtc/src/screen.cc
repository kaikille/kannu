#include "screen.h"

#include <algorithm>

#include "libyuv/convert.h"
#include "libyuv/convert_argb.h"
#include "rtc_base/time_utils.h"

namespace kannu_webrtc {

namespace {

// The encoder drops the pictures that follow a large one, by their number and not by the time
// between them: on the Mac, of a still screen sent once a second nothing arrived for many
// seconds. Ten a second for a while after each new picture get it past that.
constexpr Clock::duration catchUpTime = std::chrono::seconds(3);
constexpr Clock::duration catchUpInterval = std::chrono::milliseconds(100);
constexpr int longestSide = 1920;

}  // namespace

webrtc::scoped_refptr<webrtc::I420Buffer> sendable(const KannuCallPicture& picture) {
    const int width = int(picture.width) / 2 * 2;
    const int height = int(picture.height) / 2 * 2;
    if (width < 2 || height < 2 || !picture.pixels) return nullptr;
    auto full = webrtc::I420Buffer::Create(width, height);
    libyuv::ARGBToI420(picture.pixels, int(picture.stride), full->MutableDataY(), full->StrideY(),
                       full->MutableDataU(), full->StrideU(), full->MutableDataV(),
                       full->StrideV(), width, height);
    const double shrink = std::min(1.0, double(longestSide) / std::max(width, height));
    if (shrink == 1.0) return full;
    auto even = [shrink](int side) { return std::max(2, int(side * shrink) / 2 * 2); };
    auto scaled = webrtc::I420Buffer::Create(even(width), even(height));
    scaled->ScaleFrom(*full);
    return scaled;
}

void ScreenTrackSource::send(const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer) {
    const int64_t now = webrtc::TimeMicros();
    int width = 0, height = 0, cropWidth = 0, cropHeight = 0, cropX = 0, cropY = 0;
    if (!AdaptFrame(buffer->width(), buffer->height(), now, &width, &height, &cropWidth,
                    &cropHeight, &cropX, &cropY))
        return;
    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> sent = buffer;
    if (width != buffer->width() || height != buffer->height()) {
        auto adapted = webrtc::I420Buffer::Create(width, height);
        adapted->CropAndScaleFrom(*buffer, cropX, cropY, cropWidth, cropHeight);
        sent = adapted;
    }
    OnFrame(webrtc::VideoFrame::Builder()
                .set_video_frame_buffer(sent)
                .set_rotation(webrtc::kVideoRotation_0)
                .set_timestamp_us(now)
                .build());
}

void ScreenFeed::send(webrtc::scoped_refptr<webrtc::I420Buffer> buffer) {
    std::lock_guard lock(mutex_);
    const auto now = Clock::now();
    last_ = std::move(buffer);
    lastNewAt_ = now;
    push(last_, now);
}

Clock::time_point ScreenFeed::refresh(Clock::time_point now, Clock::duration interval) {
    std::lock_guard lock(mutex_);
    const Clock::duration due =
        now - lastNewAt_ < catchUpTime ? std::min(interval, catchUpInterval) : interval;
    if (now - lastSentAt_ < due) return lastSentAt_ + due;
    if (last_) push(last_, now);
    return now + due;
}

void ScreenFeed::push(const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer,
                      Clock::time_point now) {
    lastSentAt_ = now;
    source_->send(buffer);
}

void ScreenRenderer::OnFrame(const webrtc::VideoFrame& frame) {
    std::lock_guard lock(mutex_);
    if (isClosed_) return;
    newest_ = frame;
    newestAt_ = Clock::now();
    if (!isOn_) {
        isOn_ = true;
        report(true);
        turnedOn_();
    }
    if (isWatched_) deliver(frame);
}

void ScreenRenderer::watch(bool watching) {
    std::lock_guard lock(mutex_);
    if (isClosed_) return;
    isWatched_ = watching;
    if (watching && newest_) deliver(*newest_);
}

std::optional<Clock::time_point> ScreenRenderer::untilOff(Clock::time_point now) {
    std::lock_guard lock(mutex_);
    if (!isOn_ || isClosed_) return std::nullopt;
    if (now - newestAt_ < timeout_) return newestAt_ + timeout_;
    isOn_ = false;
    newest_.reset();
    report(false);
    return std::nullopt;
}

void ScreenRenderer::close() {
    std::lock_guard lock(mutex_);
    if (isClosed_) return;
    isClosed_ = true;
    newest_.reset();
    if (isOn_) report(false);
    isOn_ = false;
}

void ScreenRenderer::report(bool on) {
    if (callbacks_.on_screen) callbacks_.on_screen(context_, link_.c_str(), on ? 1 : 0);
}

void ScreenRenderer::deliver(const webrtc::VideoFrame& frame) {
    if (!callbacks_.on_picture) return;
    const auto planes = frame.video_frame_buffer()->ToI420();
    if (!planes) return;
    const int width = planes->width();
    const int height = planes->height();
    pixels_.resize(std::size_t(width) * std::size_t(height) * 4);
    libyuv::I420ToARGB(planes->DataY(), planes->StrideY(), planes->DataU(), planes->StrideU(),
                       planes->DataV(), planes->StrideV(), pixels_.data(), width * 4, width,
                       height);
    const KannuCallPicture picture{uint32_t(width), uint32_t(height), uint32_t(width) * 4,
                                   pixels_.data()};
    callbacks_.on_picture(context_, link_.c_str(), &picture);
}

}  // namespace kannu_webrtc
