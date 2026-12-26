#pragma once

#include <functional>
#include <memory>

#include "kannu/call_engine.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// The pictures of the screen the person watches, for a view to draw, as ScreenFeed on Linux. They
// are read from the engine only while a view watches.
class ScreenFeed {
public:
    using Reader = std::function<std::unique_ptr<Subscription>(
        std::function<void(const ScreenFrame&)> onFrame)>;
    // Hands work to the app's thread, which runs it only while the feed is there.
    using Post = std::function<void(std::function<void()>)>;

    explicit ScreenFeed(Post post);
    ~ScreenFeed();
    ScreenFeed(const ScreenFeed&) = delete;
    ScreenFeed& operator=(const ScreenFeed&) = delete;

    // The newest picture, without pixels while none of the watched screen has come.
    const ScreenFrame& picture() const { return picture_; }
    void watch();
    void unwatch();
    // Where the pictures of the watched screen come from; null while none come.
    void show(Reader reader);

    Signal<> pictureChanged;

private:
    struct Inbox;

    void read();
    void take();

    const Post post_;
    Reader reader_;
    std::unique_ptr<Subscription> reading_;
    std::shared_ptr<Inbox> inbox_;
    int watchers_ = 0;
    ScreenFrame picture_;
};

}  // namespace kannu::win
