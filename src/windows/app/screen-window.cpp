#include "pch.h"

#include "screen-window.h"

#include "texts.h"

namespace kannu::app {

namespace windowing = winrt::Microsoft::UI::Windowing;

std::shared_ptr<ScreenWindow> ScreenWindow::open(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                                 HWND beside) {
    std::shared_ptr<ScreenWindow> made(new ScreenWindow(std::move(voice)));
    made->build(beside);
    return made;
}

ScreenWindow::~ScreenWindow() {
    window_.AppWindow().Closing(closing_);
    window_.AppWindow().Hide();
    // Often from a handler of a button in the window, which has to return first.
    window_.DispatcherQueue().TryEnqueue([window = window_] { window.Close(); });
}

void ScreenWindow::build(HWND beside) {
    hwnd_ = prepareWindow(window_, {960, 540}, {320, 180}, beside);
    presenter_ = window_.AppWindow().Presenter().as<windowing::OverlappedPresenter>();
    screen_ = sharedScreen(
        voice_, [presenter = presenter_](bool stays) { presenter.IsAlwaysOnTop(stays); });
    controls::Grid root;
    root.Style(style(L"KannuScreenStyle"));
    root.Children().Append(screen_->element());
    escape_.Key(winrt::Windows::System::VirtualKey::Escape);
    escape_.Invoked([weak = weak_from_this()](
                        auto&&, xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args) {
        args.Handled(true);
        if (const auto self = weak.lock()) self->voice_->switchFullScreen();
    });
    root.KeyboardAccelerators().Append(escape_);
    root.KeyboardAcceleratorPlacementMode(
        xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
    window_.Content(root);
    closing_ = window_.AppWindow().Closing(
        [weak = weak_from_this()](auto&&, windowing::AppWindowClosingEventArgs const& args) {
            // It closes as the screen moves to the room.
            args.Cancel(true);
            if (const auto self = weak.lock()) self->voice_->showScreenInRoom();
        });
    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](ScreenWindow& self) { self.render(); }));
    render();
    window_.Activate();
    screen_->element().Focus(xaml::FocusState::Programmatic);
}

void ScreenWindow::render() {
    const auto place = voice_->screenPlace();
    // On its way to be closed.
    if (!voice_->watched() || place == ScreenPlace::Place::room) return;
    window_.Title(texts::screenOf(voice_->watched()));
    const bool isFull = place == ScreenPlace::Place::fullScreen;
    escape_.IsEnabled(isFull);
    if (std::exchange(isFull_, isFull) == isFull) return;
    if (isFull)
        window_.AppWindow().SetPresenter(windowing::AppWindowPresenterKind::FullScreen);
    else
        window_.AppWindow().SetPresenter(presenter_);
}

}  // namespace kannu::app
