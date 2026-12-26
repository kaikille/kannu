#pragma once

#include <atomic>
#include <memory>
#include <mutex>

#include "kannu/screen_source.h"

namespace kannu::app {

// Windows' own picker and capture, a screen or a window with the pointer in it, through
// Windows.Graphics.Capture. Windows draws its yellow border around what is shared. Making one
// reaches nothing; start does.
class CapturedScreenSource final : public kannu::ScreenSource {
public:
    // The picker comes up on the queue's thread, over the window that owner gives there.
    CapturedScreenSource(winrt::Microsoft::UI::Dispatching::DispatcherQueue queue,
                         std::function<HWND()> owner);
    ~CapturedScreenSource() override;
    CapturedScreenSource(const CapturedScreenSource&) = delete;
    CapturedScreenSource& operator=(const CapturedScreenSource&) = delete;

    bool start(std::function<void(const kannu::ScreenPicture&)> onPicture,
               std::function<void()> onEnded) override;
    void stop() override;
    void setRate(int picturesPerSecond) override { rate_ = picturesPerSecond; }

private:
    class Capture;
    class Pick;

    const winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
    const std::function<HWND()> owner_;
    std::atomic<int> rate_ = 30;
    std::mutex mutex_;
    std::unique_ptr<Capture> capture_;
    // The newest, over or not.
    std::shared_ptr<Pick> pick_;
};

}  // namespace kannu::app
