#pragma once

#include "kannu/win/session_model.h"
#include "screen-window.h"
#include "talk-key-source.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

// The app's one window: it shows the screen of the session's phase, as Main.qml on Linux.
class MainWindow {
public:
    explicit MainWindow(kannu::win::Dispatcher& dispatcher);

    // Brings the window of a Kannu that already runs to the front. False when there is none, or
    // only one whose window was closed.
    static bool showRunning();
    void activate();

private:
    static LRESULT CALLBACK onMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR id, DWORD_PTR self);
    static LRESULT CALLBACK onKey(int code, WPARAM key, LPARAM flags);
    bool takesKey(int virtualKey, WORD flags);
    void leaveBeforeWindowsEnds(HWND hwnd);
    void updateSight(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    void render();
    void followScreen();
    void renderScreenWindow();
    void showWaiting();
    void showUnavailable();
    void show(xaml::UIElement content);
    void close();

    kannu::win::Dispatcher& dispatcher_;
    xaml::Window window_;
    HWND hwnd_ = nullptr;
    controls::Grid root_;
    controls::Border host_;
    controls::InfoBar error_{nullptr};
    const std::shared_ptr<RawTalkKeySource> talkKeys_ = std::make_shared<RawTalkKeySource>();
    std::shared_ptr<kannu::win::SessionModel> session_;
    Connection changed_;
    // What is on screen: the phase, and which of its screens.
    struct Shown {
        kannu::win::Phase phase;
        bool isWaitingForStorage;
        bool isSignOutUnfinished;
        std::optional<kannu::SignOutResult> notice;
        bool isClosing;
        bool isSignOutSlow;
        std::shared_ptr<kannu::win::SignInModel> signIn;
        // None where nothing on screen says it.
        kannu::win::CopiedKey copiedKey;
        bool isKeyOnlyCopied;

        bool operator==(const Shown&) const = default;
    };
    std::optional<Shown> shown_;
    std::shared_ptr<View> view_;
    // The voice room, whose watched screen may be shown outside this window.
    std::shared_ptr<kannu::win::VoiceRoomModel> voice_;
    Connection screenChanged_;
    std::shared_ptr<ScreenWindow> screenWindow_;
    std::shared_ptr<WindowSight> sight_ = std::make_shared<WindowSight>();
    HPOWERNOTIFY display_ = nullptr;
    HHOOK keys_ = nullptr;
    // The one there is, for a hook, which is told of none.
    static inline MainWindow* shownWindow_ = nullptr;
    // Set once the closed window waits for what the session has to finish.
    bool isLeaving_ = false;
    bool isClosed_ = false;
};

}  // namespace kannu::app
