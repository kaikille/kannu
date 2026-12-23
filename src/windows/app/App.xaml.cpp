#include "pch.h"

#include "App.xaml.h"
#include "dispatcher.h"
#include "window.h"

namespace winrt::Kannu::implementation {

// XAML objects must not call InitializeComponent while they are constructed:
// https://github.com/microsoft/cppwinrt/tree/master/nuget#initializecomponent
App::App() = default;

App::~App() = default;

void App::OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&) {
    if (::kannu::app::MainWindow::showRunning()) return Exit();
    // A job still running when the app quits posts to the dispatcher, so it is never deleted.
    auto* dispatcher = new ::kannu::app::AppDispatcher(
        Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread());
    window_ = std::make_unique<::kannu::app::MainWindow>(*dispatcher);
    window_->activate();
}

}  // namespace winrt::Kannu::implementation
