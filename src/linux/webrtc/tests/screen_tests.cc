// What each encoder of a share gets from ScreenFeed and ScreenTrackSource. A program without
// GoogleTest, whose build uses another C++ library.
#include "screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "api/make_ref_counted.h"

using namespace kannu_webrtc;
using namespace std::chrono_literals;

namespace {

int failures = 0;

void expect(bool holds, const char* what, int line) {
    if (holds) return;
    ++failures;
    std::printf("line %d: %s\n", line, what);
}
#define EXPECT(holds) expect(holds, #holds, __LINE__)

using Buffer = webrtc::scoped_refptr<webrtc::I420Buffer>;

constexpr int width = 1920;
constexpr int height = 1080;

struct Encoder : webrtc::VideoSinkInterface<webrtc::VideoFrame> {
    void OnFrame(const webrtc::VideoFrame& frame) override {
        ++pictures;
        newest = frame.video_frame_buffer()->ToI420();
    }
    bool isSized(int width, int height) const {
        return newest && newest->width() == width && newest->height() == height;
    }
    bool shows(const Buffer& screen) const {
        return isSized(screen->width(), screen->height()) &&
               std::memcmp(newest->DataY(), screen->DataY(),
                           std::size_t(screen->StrideY()) * screen->height()) == 0;
    }

    int pictures = 0;
    webrtc::scoped_refptr<webrtc::I420BufferInterface> newest;
};

// A share with two encoders that ask for a half and a quarter of each side, as a computer that is
// too slow and a poor connection make them.
struct Share {
    Share() {
        ask(half, 960 * 540);
        ask(quarter, 480 * 270);
    }

    void ask(Encoder& encoder, int pixels) {
        webrtc::VideoSinkWants wants;
        wants.max_pixel_count = pixels;
        encoders().AddOrUpdateSink(&encoder, wants);
    }
    webrtc::VideoSourceInterface<webrtc::VideoFrame>& encoders() { return *source; }

    // The next picture, 50 milliseconds after the last one.
    Buffer show(Buffer screen) {
        now += 50ms;
        feed.send(screen, now);
        return screen;
    }
    // A page of grey bands that has moved up by one more.
    Buffer scroll() {
        auto page = webrtc::I420Buffer::Create(width, height);
        webrtc::I420Buffer::SetBlack(page.get());
        ++scrolled;
        for (int row = 0; row < height; ++row)
            std::memset(page->MutableDataY() + row * page->StrideY(),
                        16 + (row + scrolled * 20) / 20 * 40 % 200, width);
        return show(page);
    }
    Buffer scrollFor(int pictures) {
        Buffer page;
        for (int count = 0; count < pictures; ++count) page = scroll();
        return page;
    }

    webrtc::scoped_refptr<ScreenTrackSource> source =
        webrtc::make_ref_counted<ScreenTrackSource>();
    ScreenFeed feed{source, width};
    Clock::time_point now = Clock::now();
    int scrolled = 0;
    Encoder half;
    Encoder quarter;
};

void movementGoesOutAtTheSizeEachEncoderAsksFor() {
    Share share;
    Encoder whole;
    share.encoders().AddOrUpdateSink(&whole, {});
    share.scrollFor(20);
    EXPECT(share.half.isSized(960, 540));
    EXPECT(share.quarter.isSized(480, 270));
    EXPECT(whole.isSized(width, height));

    share.ask(share.quarter, 960 * 540);
    share.scroll();
    EXPECT(share.quarter.isSized(960, 540));
    EXPECT(share.half.pictures == 21 && share.quarter.pictures == 21 && whole.pictures == 21);
}

void aScreenAtRestGoesOutWholeToEveryEncoder() {
    Share share;
    const auto page = share.scrollFor(20);
    share.feed.refresh(share.now + 500ms, 1s);
    EXPECT(share.half.isSized(960, 540));

    share.feed.refresh(share.now + 1100ms, 1s);
    EXPECT(share.half.shows(page));
    EXPECT(share.quarter.shows(page));

    share.now += 2s;
    share.scroll();
    EXPECT(share.quarter.isSized(width, height));
    share.scrollFor(10);
    EXPECT(share.quarter.isSized(480, 270));
}

// A page that is scrolled at a few pictures a second, as on a busy computer, moves too.
void slowMovementIsNoScreenAtRest() {
    Share share;
    for (int count = 0; count < 10; ++count) {
        share.now += 700ms;
        share.scroll();
    }
    EXPECT(share.half.isSized(960, 540));
    EXPECT(share.quarter.isSized(480, 270));
}

void aPointerOrTypedTextIsNoMovement() {
    Share share;
    auto screen = webrtc::I420Buffer::Create(width, height);
    webrtc::I420Buffer::SetBlack(screen.get());
    for (int count = 0; count < 60; ++count) {
        screen = webrtc::I420Buffer::Copy(*screen);
        // A line of text grows by a letter, and the pointer is somewhere else.
        for (int row = 0; row < 24; ++row) {
            std::memset(screen->MutableDataY() + (320 + row) * screen->StrideY() + count * 12, 200,
                        10);
            std::memset(screen->MutableDataY() + (count * 15 + row) * screen->StrideY() + 1200, 90,
                        24);
        }
        share.show(screen);
        EXPECT(share.half.shows(screen));
        EXPECT(share.quarter.shows(screen));
    }

    // Nor does a pointer that goes on moving keep a scrolled page from its rest.
    const auto page = share.scrollFor(10);
    EXPECT(share.half.isSized(960, 540));
    for (int count = 0; count < 30; ++count) {
        screen = webrtc::I420Buffer::Copy(*page);
        for (int row = 0; row < 24; ++row)
            std::memset(screen->MutableDataY() + (count * 15 + row) * screen->StrideY() + 1200, 90,
                        24);
        share.show(screen);
    }
    EXPECT(share.half.shows(screen));
    EXPECT(share.quarter.shows(screen));
}

void anEncoderThatWasRemovedGetsNothingMore() {
    Share share;
    share.scrollFor(3);
    share.encoders().RemoveSink(&share.half);
    share.scrollFor(10);
    share.feed.refresh(share.now + 1100ms, 1s);
    EXPECT(share.half.pictures == 3);
    EXPECT(share.quarter.pictures == 14);
}

}  // namespace

int main() {
    movementGoesOutAtTheSizeEachEncoderAsksFor();
    aScreenAtRestGoesOutWholeToEveryEncoder();
    slowMovementIsNoScreenAtRest();
    aPointerOrTypedTextIsNoMovement();
    anEncoderThatWasRemovedGetsNothingMore();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
