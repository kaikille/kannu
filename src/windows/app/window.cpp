#include "pch.h"

#include "window.h"

#include "kannu/configuration.h"
#include "kannu/kannu_client.h"
#include "kannu/webrtc_call_engine.h"
#include "texts.h"

namespace kannu::app {

namespace {

// The window's size in pixels at the scale of the screen it opens on.
int scaled(HWND window, int size) { return MulDiv(size, GetDpiForWindow(window), 96); }

}  // namespace

MainWindow::MainWindow(kannu::win::Dispatcher& dispatcher)
    : session_(std::make_shared<kannu::win::SessionModel>(
          dispatcher,
          [] { return std::make_shared<kannu::KannuClient>(kannu::Configuration::standard()); },
          std::chrono::seconds(1), [] { return std::make_shared<kannu::WebRTCCallEngine>(); })) {
    window_.Title(L"Kannu");
    window_.SystemBackdrop(xaml::Media::MicaBackdrop());

    HWND hwnd = nullptr;
    winrt::check_hresult(window_.as<::IWindowNative>()->get_WindowHandle(&hwnd));
    const auto icon = [&](int size) {
        return reinterpret_cast<LPARAM>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                                   IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    };
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, icon(GetSystemMetrics(SM_CXICON)));
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, icon(GetSystemMetrics(SM_CXSMICON)));
    window_.AppWindow().Resize({scaled(hwnd, 960), scaled(hwnd, 640)});
    if (const auto presenter =
            window_.AppWindow().Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>()) {
        presenter.PreferredMinimumWidth(scaled(hwnd, 560));
        presenter.PreferredMinimumHeight(scaled(hwnd, 400));
    }

    controls::RowDefinition errorRow;
    errorRow.Height(xaml::GridLengthHelper::Auto());
    root_.RowDefinitions().Append(errorRow);
    root_.RowDefinitions().Append(controls::RowDefinition());
    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(session_));
    root_.Children().Append(error_);
    controls::Grid::SetRow(host_, 1);
    root_.Children().Append(host_);
    window_.Content(root_);

    window_.Activated([this](auto&&, xaml::WindowActivatedEventArgs const& args) {
        if (args.WindowActivationState() != xaml::WindowActivationState::Deactivated)
            session_->becameActive();
    });
    changed_ = Connection(session_, session_->changed, [this] { render(); });
    render();
    session_->load();
}

void MainWindow::activate() { window_.Activate(); }

void MainWindow::show(xaml::UIElement content) { host_.Child(std::move(content)); }

void MainWindow::render() {
    showError(error_, *session_);
    const auto phase = session_->phase();
    if (phase == shownPhase_ && session_->signIn() == shownSignIn_) return;
    shownPhase_ = phase;
    shownSignIn_ = session_->signIn();
    view_.reset();

    switch (phase) {
    case kannu::win::Phase::loading: {
        auto progress = ring(48);
        progress.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        progress.VerticalAlignment(xaml::VerticalAlignment::Center);
        show(progress);
        return;
    }
    case kannu::win::Phase::unavailable: {
        controls::StackPanel panel;
        panel.Spacing(12);
        panel.MaxWidth(420);
        panel.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        panel.VerticalAlignment(xaml::VerticalAlignment::Center);
        auto title = label(L"Kannu could not open its storage", L"SubtitleTextBlockStyle");
        title.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        panel.Children().Append(title);
        if (const auto& code = session_->unavailableError()) {
            auto detail = note(texts::error(*code, session_->unavailableDetail()));
            detail.TextAlignment(xaml::TextAlignment::Center);
            panel.Children().Append(detail);
        }
        show(panel);
        return;
    }
    case kannu::win::Phase::welcome:
        view_ = welcomeView(session_);
        break;
    case kannu::win::Phase::signingIn:
        if (!shownSignIn_) return show(nullptr);
        view_ = signInView(shownSignIn_);
        break;
    case kannu::win::Phase::ready:
        view_ = chatsView(session_);
        break;
    }
    show(view_->element());
}

}  // namespace kannu::app
