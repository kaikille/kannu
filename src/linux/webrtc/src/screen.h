#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "api/scoped_refptr.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "api/video/video_sink_interface.h"
#include "kannu_webrtc.h"
#include "media/base/adapted_video_track_source.h"
#include "media/base/video_adapter.h"

namespace kannu_webrtc {

using Clock = std::chrono::steady_clock;

// A picture of 32-bit pixels as the encoder takes it: its sides even, as a picture with half as
// many colour samples needs. Null for a picture under 2 by 2.
webrtc::scoped_refptr<webrtc::I420Buffer> sendable(const KannuCallPicture& picture);

// The video source of a share. The track's content hint says whether WebRTC encodes it for
// sharpness or for smoothness. Each link's encoder gets the picture at the size it asks for
// itself, where WebRTC's own source gives them all the smallest.
class ScreenTrackSource : public webrtc::AdaptedVideoTrackSource {
public:
    // A screen that stands still goes out whole, whatever size the encoders ask for.
    void send(const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer, bool isStill);

    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_screencast() const override { return true; }
    std::optional<bool> needs_denoising() const override { return false; }

private:
    using Encoder = webrtc::VideoSinkInterface<webrtc::VideoFrame>;

    void AddOrUpdateSink(Encoder* encoder, const webrtc::VideoSinkWants& wants) override;
    void RemoveSink(Encoder* encoder) override;

    std::mutex mutex_;
    std::map<Encoder*, webrtc::VideoAdapter> encoders_;
};

// Puts a share's pictures into its source, no larger than its longest side allows, and the last
// one again while nothing new comes.
class ScreenFeed {
public:
    ScreenFeed(webrtc::scoped_refptr<ScreenTrackSource> source, int longestSide)
        : source_(std::move(source)), longestSide_(longestSide) {}

    void send(webrtc::scoped_refptr<webrtc::I420Buffer> buffer, Clock::time_point now);
    // Sends the last picture again at its new size, so a screen that stands still changes too.
    void setLongestSide(int longestSide);
    // Sends the last picture again if none went out for the interval, or for the shorter one
    // that holds right after a new picture. Returns when the next look is due.
    Clock::time_point refresh(Clock::time_point now, Clock::duration interval);

private:
    void push(const webrtc::scoped_refptr<webrtc::I420Buffer>& buffer, Clock::time_point now);
    bool isStill(Clock::time_point now);

    const webrtc::scoped_refptr<ScreenTrackSource> source_;
    std::mutex mutex_;
    int longestSide_;
    // The last picture as it came, and as it went out.
    webrtc::scoped_refptr<webrtc::I420Buffer> newest_;
    webrtc::scoped_refptr<webrtc::I420Buffer> last_;
    Clock::time_point lastSentAt_ = Clock::now();
    Clock::time_point lastNewAt_ = Clock::now();
    // The pictures in a row that changed much of the screen.
    int moves_ = 0;
    Clock::time_point lastMoveAt_;
};

// Takes a link's decoded pictures on WebRTC's decoding thread, hands them to the caller while it
// watches, and says when they begin and when they stopped coming.
class ScreenRenderer : public webrtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    ScreenRenderer(std::string link, const KannuCallCallbacks& callbacks, void* context,
                   Clock::duration timeout, std::function<void()> turnedOn)
        : link_(std::move(link)),
          callbacks_(callbacks),
          context_(context),
          timeout_(timeout),
          turnedOn_(std::move(turnedOn)) {}

    void OnFrame(const webrtc::VideoFrame& frame) override;

    // Watching, the newest picture goes out at once.
    void watch(bool watching);
    // Reports the screen off once its newest picture is too old. Returns when to look again,
    // nothing while the screen is off.
    std::optional<Clock::time_point> untilOff(Clock::time_point now);
    // After this the renderer reports nothing more, and the screen off if it was on.
    void close();

private:
    void report(bool on);
    void deliver(const webrtc::VideoFrame& frame);

    const std::string link_;
    const KannuCallCallbacks callbacks_;
    void* const context_;
    const Clock::duration timeout_;
    const std::function<void()> turnedOn_;
    std::mutex mutex_;
    std::optional<webrtc::VideoFrame> newest_;
    Clock::time_point newestAt_;
    bool isOn_ = false;
    bool isWatched_ = false;
    bool isClosed_ = false;
    std::vector<uint8_t> pixels_;
};

}  // namespace kannu_webrtc
