#pragma once

#include <cstdint>
#include <functional>
#include <memory>

struct KannuCallPortal;

namespace kannu {

// One picture as a source hands it over, valid only while the handler that receives it runs: 4
// bytes a pixel, blue, green, red and one unused.
struct ScreenPicture {
    int width = 0;
    int height = 0;
    // Bytes from the start of one row to the start of the next.
    int stride = 0;
    const std::uint8_t* pixels = nullptr;
};

// Where the pictures of a share come from. PortalScreenSource is the desktop's; tests generate
// theirs, so no test captures the screen or brings up the picker.
class ScreenSource {
public:
    virtual ~ScreenSource() = default;

    // Lets the person pick what to share and starts capturing it. False when they picked
    // nothing or a stop came first. Throws Error::Code::screenUnavailable. Pictures come on threads of the source's
    // own, and onEnded once when the capture ends by itself.
    virtual bool start(std::function<void(const ScreenPicture&)> onPicture,
                       std::function<void()> onEnded) = 0;
    // Ends the capture, and takes down the picker of a start that waits for the person. No handler
    // runs after it returns; never called from one.
    virtual void stop() = 0;
    // The most pictures a second to capture, 30 until set, for the capture that runs and for
    // later ones. From any thread, also while the person picks.
    virtual void setRate(int picturesPerSecond) = 0;
};

// The desktop's own picker and capture: xdg-desktop-portal's ScreenCast, a screen or a window,
// with the pointer, through libkannu_webrtc.so. Making one reaches nothing; start does.
class PortalScreenSource final : public ScreenSource {
public:
    PortalScreenSource();
    ~PortalScreenSource() override;

    PortalScreenSource(const PortalScreenSource&) = delete;
    PortalScreenSource& operator=(const PortalScreenSource&) = delete;

    bool start(std::function<void(const ScreenPicture&)> onPicture,
               std::function<void()> onEnded) override;
    void stop() override;
    void setRate(int picturesPerSecond) override;

    struct Handlers;

private:
    std::unique_ptr<Handlers> handlers_;
    KannuCallPortal* portal_ = nullptr;
};

}  // namespace kannu
