#pragma once

#include "ui.h"
#include "views.h"

namespace kannu::app {

// The watched screen in a window of its own or on the full screen, while the room goes on in the
// main window, as ScreenWindow.qml on Linux.
class ScreenWindow : public std::enable_shared_from_this<ScreenWindow> {
public:
    // Opens it on the display that another window is on.
    static std::shared_ptr<ScreenWindow> open(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                              HWND beside);
    ~ScreenWindow();

    bool isInFront() const { return GetForegroundWindow() == hwnd_; }

private:
    explicit ScreenWindow(std::shared_ptr<kannu::win::VoiceRoomModel> voice)
        : voice_(std::move(voice)) {}
    void build(HWND beside);
    void render();

    std::shared_ptr<kannu::win::VoiceRoomModel> voice_;
    xaml::Window window_;
    HWND hwnd_ = nullptr;
    // Kept, so that the window comes back from the full screen as it was.
    winrt::Microsoft::UI::Windowing::OverlappedPresenter presenter_{nullptr};
    xaml::Input::KeyboardAccelerator escape_;
    std::shared_ptr<View> screen_;
    bool isFull_ = false;
    // An AppWindow takes no weak reference, which a revoker would need.
    winrt::event_token closing_;
    Connection changed_;
};

}  // namespace kannu::app
