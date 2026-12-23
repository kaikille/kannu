#include "screen.h"

#include <algorithm>
#include <cstring>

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

// The screen moves from so many pictures in a row on that changed much of it, and stands still
// once none came for the time. WebRTC makes a moving picture smaller to keep it smooth, and with
// the few pictures of a still screen it takes a minute or more to make it larger again.
constexpr int movesFrom = 5;
constexpr Clock::duration restTime = std::chrono::seconds(1);

// Whether more than a twentieth of the picture changed, as when a page is scrolled. A pointer,
// a cursor or typed text changes less.
bool changedMuch(const webrtc::I420Buffer& before, const webrtc::I420Buffer& now) {
    if (before.width() != now.width() || before.height() != now.height()) return true;
    constexpr int piece = 64;
    int seen = 0, changed = 0;
    for (int row = 0; row < now.height(); row += 16)
        for (int column = 0; column + piece <= now.width(); column += piece, ++seen)
            if (std::memcmp(before.DataY() + row * before.StrideY() + column,
                            now.DataY() + row * now.StrideY() + column, piece) != 0)
                ++changed;
    return changed * 20 > seen;
}

webrtc::scoped_refptr<webrtc::I420Buffer> shrunk(
    const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer, int longestSide) {
    const double shrink = double(longestSide) / std::max(buffer->width(), buffer->height());
    if (shrink >= 1.0) return buffer;
    auto even = [shrink](int side) { return std::max(2, int(side * shrink) / 2 * 2); };
    auto scaled = webrtc::I420Buffer::Create(even(buffer->width()), even(buffer->height()));
    scaled->ScaleFrom(*buffer);
    return scaled;
}

}  // namespace

webrtc::scoped_refptr<webrtc::I420Buffer> sendable(const KannuCallPicture& picture) {
    const int width = int(picture.width) / 2 * 2;
    const int height = int(picture.height) / 2 * 2;
    if (width < 2 || height < 2 || !picture.pixels) return nullptr;
    auto full = webrtc::I420Buffer::Create(width, height);
    libyuv::ARGBToI420(picture.pixels, int(picture.stride), full->MutableDataY(), full->StrideY(),
                       full->MutableDataU(), full->StrideU(), full->MutableDataV(),
                       full->StrideV(), width, height);
    return full;
}

void ScreenTrackSource::send(const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer,
                             bool isStill) {
    const int64_t now = webrtc::TimeMicros();
    std::lock_guard lock(mutex_);
    auto sent = buffer;
    for (auto& [encoder, adapter] : encoders_) {
        int width = 0, height = 0, cropWidth = 0, cropHeight = 0;
        if (!adapter.AdaptFrameResolution(buffer->width(), buffer->height(), now * 1000,
                                          &cropWidth, &cropHeight, &width, &height)) {
            encoder->OnDiscardedFrame();
            continue;
        }
        if (isStill || (width == buffer->width() && height == buffer->height())) {
            sent = buffer;
        } else if (width != sent->width() || height != sent->height()) {
            sent = webrtc::I420Buffer::Create(width, height);
            sent->CropAndScaleFrom(*buffer, (buffer->width() - cropWidth) / 2,
                                   (buffer->height() - cropHeight) / 2, cropWidth, cropHeight);
        }
        encoder->OnFrame(webrtc::VideoFrame::Builder()
                             .set_video_frame_buffer(sent)
                             .set_rotation(webrtc::kVideoRotation_0)
                             .set_timestamp_us(now)
                             .build());
    }
}

void ScreenTrackSource::AddOrUpdateSink(Encoder* encoder, const webrtc::VideoSinkWants& wants) {
    std::lock_guard lock(mutex_);
    encoders_[encoder].OnSinkWants(wants);
}

void ScreenTrackSource::RemoveSink(Encoder* encoder) {
    std::lock_guard lock(mutex_);
    encoders_.erase(encoder);
}

void ScreenFeed::send(webrtc::scoped_refptr<webrtc::I420Buffer> buffer, Clock::time_point now) {
    std::lock_guard lock(mutex_);
    if (newest_ && changedMuch(*newest_, *buffer)) {
        moves_ = now - lastMoveAt_ > restTime ? 1 : moves_ + 1;
        lastMoveAt_ = now;
    }
    newest_ = std::move(buffer);
    last_ = shrunk(newest_, longestSide_);
    lastNewAt_ = now;
    push(last_, now);
}

void ScreenFeed::setLongestSide(int longestSide) {
    std::lock_guard lock(mutex_);
    if (longestSide == longestSide_) return;
    longestSide_ = longestSide;
    if (!newest_) return;
    const auto now = Clock::now();
    last_ = shrunk(newest_, longestSide_);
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
    source_->send(buffer, isStill(now));
}

bool ScreenFeed::isStill(Clock::time_point now) {
    return moves_ < movesFrom || now - lastMoveAt_ > restTime;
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
