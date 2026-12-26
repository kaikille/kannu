#include "kannu/win/screen_feed.h"

#include <mutex>
#include <optional>

namespace kannu::win {

// Pictures arrive on the engine's threads, up to 30 a second. Only the newest waits for the app's
// thread, and at most one hand-over is queued.
struct ScreenFeed::Inbox {
    std::mutex mutex;
    std::optional<ScreenFrame> newest;
    bool isPosted = false;
};

ScreenFeed::ScreenFeed(Post post) : post_(std::move(post)), inbox_(std::make_shared<Inbox>()) {}

ScreenFeed::~ScreenFeed() {
    reading_.reset();
}

void ScreenFeed::watch() {
    if (++watchers_ == 1) read();
}

void ScreenFeed::unwatch() {
    if (watchers_ > 0 && --watchers_ == 0) read();
}

void ScreenFeed::show(Reader reader) {
    reader_ = std::move(reader);
    read();
}

void ScreenFeed::read() {
    reading_.reset();
    {
        std::lock_guard lock(inbox_->mutex);
        inbox_->newest.reset();
    }
    if (std::exchange(picture_, {}).pixels) pictureChanged();
    if (!reader_ || watchers_ == 0) return;
    reading_ = reader_([this, post = post_, inbox = inbox_](const ScreenFrame& frame) {
        std::lock_guard lock(inbox->mutex);
        inbox->newest = frame;
        if (std::exchange(inbox->isPosted, true)) return;
        post([this] { take(); });
    });
}

void ScreenFeed::take() {
    std::optional<ScreenFrame> frame;
    {
        std::lock_guard lock(inbox_->mutex);
        frame = std::exchange(inbox_->newest, std::nullopt);
        inbox_->isPosted = false;
    }
    if (!frame || !frame->pixels || frame->width <= 0 || frame->height <= 0) return;
    picture_ = std::move(*frame);
    pictureChanged();
}

}  // namespace kannu::win
