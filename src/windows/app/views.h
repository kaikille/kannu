#pragma once

#include "kannu/win/session_model.h"

namespace kannu::app {

// A screen built in code over its view model, as the QML views are on Linux. It follows the
// model until it goes away.
class View {
public:
    virtual ~View() = default;
    virtual winrt::Microsoft::UI::Xaml::UIElement element() const = 0;
    // Whether it has buttons for mute and deafen, whose shortcuts then work.
    virtual bool showsMute() const { return false; }
};

// Whether the window can be seen, as Windows tells MainWindow. Another program's window over it
// does not count.
struct WindowSight {
    bool isMinimised = false;
    bool isScreenOff = false;
    bool isLocked = false;
    kannu::win::Signal<> changed;

    bool isShown() const { return !isMinimised && !isScreenOff && !isLocked; }
};

// A room's bar in a group. No room can be begun where the account cannot write.
class RoomBar : public View {
public:
    virtual void setCanJoinRoom(bool canJoinRoom) = 0;
};

// An open chat, whose map the view around it shows.
class ChatView : public View {
public:
    // Whether the map is open, and whether it has taken the chat's place.
    virtual void setMap(bool isOpen, bool isAlone) = 0;
};

// The map with the people on it.
class PeopleMap : public View {
public:
    // Shows how accurate that person's position is.
    virtual void setPicked(const std::string& accountId) = 0;
    // False while there is no map that could take the keyboard.
    virtual bool focus() = 0;
};

class MapPanel : public View {
public:
    // Whether it has the chat's place, which closing leads back to.
    virtual void setAlone(bool isAlone) = 0;
};

// A part of a menu, which follows what it shows while the menu is open.
class MenuPart : public View {
public:
    virtual void setOpen(bool isOpen) = 0;
};

std::shared_ptr<View> welcomeView(std::shared_ptr<kannu::win::SessionModel> session);
std::shared_ptr<View> signInView(std::shared_ptr<kannu::win::SignInModel> model);
// What signing out could not do, and that the clipboard alone holds the secret key, until it is
// read.
std::shared_ptr<View> signOutNoticeView(std::shared_ptr<kannu::win::SessionModel> session);
// Whether to finish a sign-out that stopped halfway, before anything of the account is shown.
std::shared_ptr<View> unfinishedSignOutView(std::shared_ptr<kannu::win::SessionModel> session);
// Only that signing out runs, as the session says it stands.
std::shared_ptr<View> signingOutView(const kannu::win::SessionModel& session);
std::shared_ptr<View> chatsView(std::shared_ptr<kannu::win::SessionModel> session,
                                std::shared_ptr<WindowSight> window);
std::shared_ptr<ChatView> conversationView(std::shared_ptr<kannu::win::SessionModel> session,
                                           std::shared_ptr<kannu::win::ConversationModel> model,
                                           std::shared_ptr<WindowSight> window,
                                           std::function<void()> switchMap);
// Who shares their location with a chat, on the map and in a list, as MapPanel.qml on Linux. The
// map is closed when it goes.
std::shared_ptr<MapPanel> mapPanel(std::shared_ptr<kannu::win::LocationMapModel> model,
                                   bool isAlone, std::function<void()> close);
// The map itself, as PeopleMap.qml on Linux.
std::shared_ptr<PeopleMap> peopleMap(std::shared_ptr<kannu::win::LocationMapModel> model,
                                     std::function<void(const std::string& accountId)> pick);
// The group's voice room, above its messages, as VoiceRoomBar.qml on Linux. Without guest
// rooms, guests is empty, and devices where they cannot be picked.
std::shared_ptr<RoomBar> voiceRoomBar(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                      std::shared_ptr<kannu::win::GuestRoomsModel> guests,
                                      std::shared_ptr<kannu::win::AudioDevicesModel> devices,
                                      std::shared_ptr<kannu::win::CallChoicesModel> choices,
                                      std::string groupId);
// Mute, deafen, the devices unless they are empty, and leave, wherever the room the device is in is
// shown, as VoiceRoomControls.qml on Linux.
std::shared_ptr<View> voiceRoomControls(
    std::shared_ptr<kannu::win::VoiceRoomModel> voice,
    std::shared_ptr<kannu::win::AudioDevicesModel> devices = {},
    std::shared_ptr<kannu::win::CallChoicesModel> choices = {});
// How this device's screen is sent, for the controls while it shares.
std::shared_ptr<View> shareSettingsButton(std::shared_ptr<kannu::win::VoiceRoomModel> voice);
// The screen the person watches, as SharedScreen.qml on Linux. In a window of its own stayOnTop
// keeps that window over all others, or no longer.
std::shared_ptr<View> sharedScreen(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                   std::function<void(bool)> stayOnTop = {});
// The group's guest room, under its voice room, as GuestRoomBar.qml on Linux.
std::shared_ptr<RoomBar> guestRoomBar(std::shared_ptr<kannu::win::GuestRoomsModel> guests,
                                      std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                      std::shared_ptr<kannu::win::AudioDevicesModel> devices,
                                      std::shared_ptr<kannu::win::CallChoicesModel> choices,
                                      std::string groupId);
// Mute, deafen, the devices unless they are empty, leave and end, wherever the guest room the device is
// in is shown, as GuestRoomControls.qml on Linux.
std::shared_ptr<View> guestRoomControls(
    std::shared_ptr<kannu::win::GuestRoomsModel> guests,
    std::shared_ptr<kannu::win::AudioDevicesModel> devices = {},
    std::shared_ptr<kannu::win::CallChoicesModel> choices = {});
// The microphones and the speakers to pick from, the choices for the microphone and the chimes, for
// the controls of a room or, before a join, beside Join.
std::shared_ptr<View> audioDevicesButton(std::shared_ptr<kannu::win::AudioDevicesModel> devices,
                                         std::shared_ptr<kannu::win::CallChoicesModel> choices,
                                         bool isBeforeJoin = false);
// When the others hear this person, noise suppression, the test of the microphone, and the keys for
// mute and deafen, for the menu of that button.
std::shared_ptr<MenuPart> microphoneChoices(std::shared_ptr<kannu::win::CallChoicesModel> choices);
// Says in the bar of a room which device the system's default stands in for, and has a screen
// reader read it as that changes.
void showReplacedDevices(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& line,
                         const std::shared_ptr<kannu::win::AudioDevicesModel>& devices,
                         bool isHere);

// Dialogs over the window, each over a model of its own. A window shows one dialog at a time,
// so each returns false when another one is open.
bool showNewGroup(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                  std::shared_ptr<kannu::win::NewGroupModel> model,
                  std::function<void(const std::string& groupId)> opened);
bool showInvite(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                std::shared_ptr<kannu::win::InviteModel> model);
// Does what leaves the guest room the device is in, and asks first where that ends the room for
// everyone in it: ending names on the button what follows. Outside a guest room, or without
// guests, it is done at once.
void leavingGuestRoom(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                      std::shared_ptr<kannu::win::GuestRoomsModel> guests, const wchar_t* ending,
                      std::function<void()> act);
// The account's keys, and the way to signing out.
bool showProfile(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                 std::shared_ptr<kannu::win::SessionModel> session, bool showsSecretKey = false);

}  // namespace kannu::app
