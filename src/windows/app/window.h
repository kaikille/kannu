#pragma once

#include "kannu/win/session_model.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

// The app's one window: it shows the screen of the session's phase, as Main.qml on Linux.
class MainWindow {
public:
    explicit MainWindow(kannu::win::Dispatcher& dispatcher);

    void activate();

private:
    void render();
    void show(xaml::UIElement content);

    xaml::Window window_;
    controls::Grid root_;
    controls::Border host_;
    controls::InfoBar error_{nullptr};
    std::shared_ptr<kannu::win::SessionModel> session_;
    Connection changed_;
    std::optional<kannu::win::Phase> shownPhase_;
    std::shared_ptr<kannu::win::SignInModel> shownSignIn_;
    std::shared_ptr<View> view_;
};

}  // namespace kannu::app
