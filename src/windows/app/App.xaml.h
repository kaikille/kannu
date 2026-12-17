#pragma once

#include "App.xaml.g.h"

namespace kannu::app {
class MainWindow;
}

namespace winrt::Kannu::implementation {

struct App : AppT<App> {
    App();
    ~App();

    void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

private:
    std::unique_ptr<::kannu::app::MainWindow> window_;
};

}  // namespace winrt::Kannu::implementation
