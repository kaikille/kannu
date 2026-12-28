#include "pch.h"

#include "window.h"

#include <commctrl.h>
#include <wtsapi32.h>

#include <future>

#ifdef KANNU_TEST_RELAY
#include <shellapi.h>
#endif

#include "kannu/call_log.h"
#include "kannu/configuration.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/kannu_client.h"
#include "kannu/webrtc_call_engine.h"
#include "kannu/win/credential_share_store.h"
#include "kannu/win/relay_guest_room_transport.h"
#include "kannu/win/relay_position_transport.h"
#include "kannu/win/wic_picture_decoder.h"
#include "kannu/win/win_http_picture_fetcher.h"
#include "kannu/win/win_http_relay_socket.h"
#include "screen-capture.h"
#include "texts.h"

namespace kannu::app {

namespace {

void bringToFront(HWND window) {
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

// How long a closed window waits for the leave of the room this device is in, the drafts and the
// messages on their way, and Windows as it shuts down for that leave. A sign-out has no such limit.
// The setup waits longer, in installer/kannu.nsi, and so does a Kannu started meanwhile, as
// kannu::win::SessionTiming says.
constexpr auto closeTimeout = std::chrono::seconds(5);

// The property by which one Kannu finds the window of another. A test build keeps its storage
// apart, so the two run side by side.
#ifdef KANNU_TEST_RELAY
constexpr auto windowMark = L"app.kannu.test.window";
#else
constexpr auto windowMark = L"app.kannu.window";
#endif

// A build with -p:KannuTestRelay=true started with --test-relay ws://127.0.0.1:7777 uses that
// relay alone and no STUN server.
std::string testRelay() {
    std::string relay;
#ifdef KANNU_TEST_RELAY
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; arguments && i + 1 < count; ++i)
        if (std::wstring_view(arguments[i]) == L"--test-relay")
            relay = winrt::to_string(arguments[i + 1]);
    LocalFree(arguments);
#endif
    return relay;
}

// Beside the storage, as the rest of what this PC keeps for the account. Empty without a place
// for either, which opening the storage tells of.
std::filesystem::path fileBesideStorage(const char* ending) {
    try {
        const auto storage = kannu::Configuration::standard(testRelay()).rootPath;
        return std::wstring(winrt::to_hstring(storage + ending));
    } catch (const std::exception&) {
        return {};
    }
}

// What the voice room and Marmot did. The package for the Store keeps none.
std::shared_ptr<kannu::CallLog> makeCallLog() {
#ifdef KANNU_PACKAGE
    return {};
#else
    return std::make_shared<kannu::CallLog>(fileBesideStorage(".voice.log"));
#endif
}

// Without a screen, nothing of this computer can be shared in the engine's calls.
std::shared_ptr<kannu::WebRTCCallEngine> makeEngine(
    std::shared_ptr<kannu::AudioDevices> devices,
    std::shared_ptr<kannu::ScreenSource> screen = {}) {
    kannu::WebRTCCallEngine::Options options;
    if (!testRelay().empty()) options.stunServers.clear();
    options.audioDevices = std::move(devices);
    options.screen = std::move(screen);
    return std::make_shared<kannu::WebRTCCallEngine>(options);
}

std::shared_ptr<kannu::GuestRooms> makeGuestRooms(const kannu::Account& account,
                                                  std::shared_ptr<kannu::ChatService> service,
                                                  std::shared_ptr<kannu::VoiceRoom> voice,
                                                  std::shared_ptr<kannu::AudioDevices> devices) {
    const auto relays = kannu::Configuration::standard(testRelay()).guestRelays;
    auto room = std::make_shared<kannu::GuestRoomCall>(makeEngine(std::move(devices)), [relays] {
        return std::make_shared<kannu::win::RelayGuestRoomTransport>(
            relays, kannu::win::winHttpRelaySockets());
    });
    return std::make_shared<kannu::GuestRooms>(account, std::move(service), std::move(room),
                                               std::move(voice));
}

std::unique_ptr<kannu::LocationShares> makeShares(const kannu::Account& account,
                                                  std::shared_ptr<kannu::ChatService> service,
                                                  const std::shared_ptr<kannu::CallLog>& log) {
    const auto configuration = kannu::Configuration::standard(testRelay());
    auto transport = std::make_shared<kannu::win::RelayPositionTransport>(
        configuration.positionRelays, kannu::win::winHttpRelaySockets());
    transport->setLog(kannu::CallLog::lines(log));
    auto shares = std::make_unique<kannu::LocationShares>(
        account, std::move(service), std::move(transport),
        std::make_shared<kannu::win::CredentialShareStore>(configuration.keychainService));
    shares->setLog(kannu::CallLog::lines(log));
    return shares;
}

std::shared_ptr<kannu::win::MapPictures> makePictures(kannu::win::Dispatcher& dispatcher) {
    const auto settings = fileBesideStorage(".map-settings");
    // Without a place for them the pictures are not kept.
    const auto folder = settings.empty()
                            ? settings
                            : settings.parent_path() / (testRelay().empty() ? "map" : "map-test");
    return std::make_shared<kannu::win::MapPictures>(dispatcher, folder, settings,
                                                     kannu::win::winHttpPictureFetcher(),
                                                     kannu::win::wicPictureDecoder());
}

std::shared_ptr<kannu::win::SessionModel> makeSession(
    kannu::win::Dispatcher& dispatcher, std::shared_ptr<kannu::win::TalkKeySource> talkKeys,
    std::function<HWND()> window) {
    auto model = std::make_shared<kannu::win::AudioDevicesModel>(
        dispatcher, std::make_shared<kannu::WebRTCAudioDeviceSource>(),
        fileBesideStorage(".audio-devices"));
    const auto devices = model->devices();
    const auto log = makeCallLog();
    auto session = std::make_shared<kannu::win::SessionModel>(
        dispatcher,
        [log] {
            return std::make_shared<kannu::KannuClient>(
                kannu::Configuration::standard(testRelay()), nullptr, kannu::CallLog::lines(log));
        },
        kannu::win::SessionTiming{},
        [devices, window = std::move(window),
         queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread()] {
            return makeEngine(devices, std::make_shared<CapturedScreenSource>(queue, window));
        },
        [devices](const kannu::Account& account, std::shared_ptr<kannu::ChatService> service,
                  std::shared_ptr<kannu::VoiceRoom> voice) {
            return makeGuestRooms(account, std::move(service), std::move(voice), devices);
        },
        std::move(model),
        std::make_shared<kannu::win::CallChoicesModel>(
            dispatcher, std::move(talkKeys), fileBesideStorage(".call-choices"),
            std::chrono::milliseconds(500), [devices] {
                // For a test of the microphone, whose links stay on this computer.
                kannu::WebRTCCallEngine::Options options;
                options.screen = nullptr;
                options.stunServers.clear();
                options.loopbackOnly = true;
                options.audioDevices = devices;
                return std::make_unique<kannu::WebRTCCallEngine>(options);
            }),
        log);
    session->setMap(
        [log](const kannu::Account& account, std::shared_ptr<kannu::ChatService> service) {
            return makeShares(account, std::move(service), log);
        },
        makePictures(dispatcher));
    return session;
}

}  // namespace

MainWindow::MainWindow(kannu::win::Dispatcher& dispatcher)
    : dispatcher_(dispatcher),
      session_(makeSession(dispatcher, talkKeys_, [this] { return hwnd_; })) {
    window_.Title(L"Kannu");
    window_.SystemBackdrop(xaml::Media::MicaBackdrop());

    hwnd_ = prepareWindow(window_, {960, 640}, {640, 400});
    const HWND hwnd = hwnd_;
    SetPropW(hwnd, windowMark, reinterpret_cast<HANDLE>(1));
    talkKeys_->setWindow(hwnd);
    SetWindowSubclass(hwnd, onMessage, 0, reinterpret_cast<DWORD_PTR>(this));
    shownWindow_ = this;
    keys_ = SetWindowsHookExW(WH_KEYBOARD, onKey, nullptr, GetCurrentThreadId());
    AddClipboardFormatListener(hwnd);
    display_ = RegisterPowerSettingNotification(hwnd, &GUID_SESSION_DISPLAY_STATUS,
                                                DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);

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
    window_.AppWindow().Closing(
        [this, hwnd](auto&&,
                     winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args) {
            if (isLeaving_) return args.Cancel(true);
            // Its window would keep Kannu open without this one.
            if (voice_) voice_->showScreenInRoom();
            if (session_->closeOnceSignedOut()) {
                // It may have been closed from the taskbar, and now says why it stays.
                bringToFront(hwnd);
                return args.Cancel(true);
            }
            isLeaving_ = session_->finish([this] { close(); });
            if (!isLeaving_) return;
            args.Cancel(true);
            window_.AppWindow().Hide();
            dispatcher_.after(closeTimeout, [this] { close(); });
        });
    changed_ = Connection(session_, session_->changed, [this] { render(); });
    render();
    session_->load();
}

bool MainWindow::showRunning() {
    HWND found = nullptr;
    EnumWindows(
        [](HWND hwnd, LPARAM result) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(hwnd, &process);
            if (process == GetCurrentProcessId() || !IsWindowVisible(hwnd) ||
                !GetPropW(hwnd, windowMark))
                return TRUE;
            *reinterpret_cast<HWND*>(result) = hwnd;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&found));
    if (!found) return false;
    bringToFront(found);
    return true;
}

void MainWindow::activate() { window_.Activate(); }

LRESULT CALLBACK MainWindow::onMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                       UINT_PTR id, DWORD_PTR self) {
    if (message == WM_ENDSESSION && wParam)
        reinterpret_cast<MainWindow*>(self)->leaveBeforeWindowsEnds(hwnd);
    if (message == WM_CLIPBOARDUPDATE && !isSecretKeyOnClipboard())
        reinterpret_cast<MainWindow*>(self)->session_->copiedKeyIsGone();
    reinterpret_cast<MainWindow*>(self)->talkKeys_->onMessage(message, wParam, lParam);
    reinterpret_cast<MainWindow*>(self)->updateSight(hwnd, message, wParam, lParam);
    if (message == WM_NCDESTROY) {
        UnhookWindowsHookEx(reinterpret_cast<MainWindow*>(self)->keys_);
        shownWindow_ = nullptr;
        RemoveClipboardFormatListener(hwnd);
        UnregisterPowerSettingNotification(reinterpret_cast<MainWindow*>(self)->display_);
        WTSUnRegisterSessionNotification(hwnd);
        RemovePropW(hwnd, windowMark);
        RemoveWindowSubclass(hwnd, onMessage, id);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK MainWindow::onKey(int code, WPARAM key, LPARAM flags) {
    if (code == HC_ACTION && shownWindow_ &&
        shownWindow_->takesKey(static_cast<int>(key), HIWORD(flags)))
        return 1;
    return CallNextHookEx(nullptr, code, key, flags);
}

// Ctrl+Shift+M mutes and Ctrl+Shift+D deafens. By a hook on the window's own thread, since WinUI's
// shortcuts do nothing under an open dialog or menu, and repeat while the keys are held.
bool MainWindow::takesKey(int virtualKey, WORD flags) {
    if (virtualKey != 'M' && virtualKey != 'D') return false;
    const auto isDown = [](int key) { return GetKeyState(key) < 0; };
    if (!isDown(VK_CONTROL) || !isDown(VK_SHIFT) || isDown(VK_MENU) || isDown(VK_LWIN) ||
        isDown(VK_RWIN))
        return false;
    if (!view_ || !view_->showsMute()) return false;
    const auto& choices = session_->callChoices();
    const kannu::win::TalkKey key{kannu::win::TalkKey::Device::keyboard, LOBYTE(flags)};
    if (choices && (choices->pickingKey() || choices->switchesBy(key))) return false;
    if (!(flags & (KF_UP | KF_REPEAT))) {
        const auto& voice = session_->voiceRoom();
        virtualKey == 'M' ? voice->switchMute() : voice->switchDeafen();
    }
    return true;
}

void MainWindow::updateSight(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    const bool wasShown = sight_->isShown();
    if (message == WM_WINDOWPOSCHANGED) {
        sight_->isMinimised = IsIconic(hwnd) || !IsWindowVisible(hwnd);
    } else if (message == WM_WTSSESSION_CHANGE) {
        if (wParam == WTS_SESSION_LOCK || wParam == WTS_SESSION_UNLOCK)
            sight_->isLocked = wParam == WTS_SESSION_LOCK;
    } else if (message == WM_POWERBROADCAST && wParam == PBT_POWERSETTINGCHANGE) {
        const auto* setting = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
        if (setting->PowerSetting == GUID_SESSION_DISPLAY_STATUS)
            sight_->isScreenOff = setting->Data[0] == PowerMonitorOff;
    }
    if (sight_->isShown() != wasShown) sight_->changed();
}

// Windows ends the process once this returns, and shows the reason to whoever waits.
void MainWindow::leaveBeforeWindowsEnds(HWND hwnd) {
    const bool isSigningOut = session_->phase() == kannu::win::Phase::signingOut;
    const auto left = std::make_shared<std::promise<void>>();
    if (!session_->leaveRoom([left] { left->set_value(); })) return;
    ShutdownBlockReasonCreate(hwnd, isSigningOut
                                        ? L"Kannu is signing out and deleting your key and messages."
                                        : L"Kannu is leaving the room.");
    // Whoever does not want to wait for a sign-out has Windows' own "Shut down anyway".
    if (isSigningOut)
        left->get_future().wait();
    else
        left->get_future().wait_for(closeTimeout);
    ShutdownBlockReasonDestroy(hwnd);
}

void MainWindow::close() {
    if (std::exchange(isClosed_, true)) return;
    screenWindow_.reset();
    window_.Close();
}

void MainWindow::show(xaml::UIElement content) { host_.Child(std::move(content)); }

// While a Kannu whose window was closed is not done yet.
void MainWindow::showWaiting() {
    controls::StackPanel panel;
    panel.Spacing(12);
    panel.MaxWidth(420);
    panel.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    panel.VerticalAlignment(xaml::VerticalAlignment::Center);
    panel.Children().Append(ring(48));
    auto text = note(L"The Kannu you closed is not done yet. This one opens as soon as it is.");
    text.TextAlignment(xaml::TextAlignment::Center);
    announce(text);
    panel.Children().Append(text);
    show(panel);
}

void MainWindow::showUnavailable() {
    controls::StackPanel panel;
    panel.Spacing(12);
    panel.MaxWidth(420);
    panel.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    panel.VerticalAlignment(xaml::VerticalAlignment::Center);
    auto title = label(L"Kannu could not open its storage", L"SubtitleTextBlockStyle");
    title.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    title.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(title);
    if (const auto& code = session_->unavailableError()) {
        auto detail = note(texts::error(*code, session_->unavailableDetail()));
        detail.TextAlignment(xaml::TextAlignment::Center);
        panel.Children().Append(detail);
    }
    auto again = button(L"Try again", true);
    again.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    again.Click([this](auto&&...) { session_->load(); });
    panel.Children().Append(again);
    show(panel);
}

void MainWindow::followScreen() {
    if (session_->voiceRoom() == voice_) return;
    voice_ = session_->voiceRoom();
    screenChanged_ = voice_ ? Connection(voice_, voice_->changed, [this] { renderScreenWindow(); })
                            : Connection();
    renderScreenWindow();
}

void MainWindow::renderScreenWindow() {
    const bool isApart = voice_ && voice_->watched() &&
                         voice_->screenPlace() != ScreenPlace::Place::room && !isClosed_;
    if (isApart) {
        if (!screenWindow_) screenWindow_ = ScreenWindow::open(voice_, hwnd_);
    } else if (screenWindow_) {
        // Windows would bring up whichever window lies under it.
        if (screenWindow_->isInFront() && !IsIconic(hwnd_)) SetForegroundWindow(hwnd_);
        screenWindow_.reset();
    }
}

void MainWindow::render() {
    // A Kannu that is open keeps the storage for as long as it runs, so its window is what
    // whoever started this one is after.
    if (session_->isWaitingForStorage() && showRunning()) return close();
    if (session_->isReadyToClose()) return close();
    showError(error_, *session_);
    followScreen();
    const bool saysCopied = session_->isKeyOnlyCopied() ||
                            (session_->phase() == kannu::win::Phase::signingOut &&
                             (session_->isClosing() || session_->isSignOutSlow()));
    const Shown now{session_->phase(),
                    session_->isWaitingForStorage(),
                    session_->isSignOutUnfinished(),
                    session_->signOutNotice(),
                    session_->isClosing(),
                    session_->isSignOutSlow(),
                    session_->signIn(),
                    saysCopied ? session_->copiedKey() : kannu::win::CopiedKey::none,
                    session_->isKeyOnlyCopied()};
    if (now == shown_) return;
    shown_ = now;
    view_.reset();
    const bool isSignedOut = now.notice || now.isKeyOnlyCopied;

    switch (now.phase) {
    case kannu::win::Phase::loading: {
        if (now.isWaitingForStorage) return showWaiting();
        auto progress = ring(48);
        progress.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        progress.VerticalAlignment(xaml::VerticalAlignment::Center);
        show(progress);
        return;
    }
    case kannu::win::Phase::unavailable:
        if (!isSignedOut) return showUnavailable();
        view_ = signOutNoticeView(session_);
        break;
    case kannu::win::Phase::welcome:
        view_ = isSignedOut ? signOutNoticeView(session_) : welcomeView(session_);
        break;
    case kannu::win::Phase::signingIn:
        if (!now.signIn) return show(nullptr);
        view_ = signInView(now.signIn);
        break;
    case kannu::win::Phase::ready:
        view_ = now.isSignOutUnfinished ? unfinishedSignOutView(session_)
                                        : chatsView(session_, sight_);
        break;
    case kannu::win::Phase::signingOut:
        view_ = signingOutView(*session_);
        break;
    }
    show(view_->element());
}

}  // namespace kannu::app
