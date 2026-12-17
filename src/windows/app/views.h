#pragma once

#include "kannu/win/session_model.h"

namespace kannu::app {

// A screen built in code over its view model, as the QML views are on Linux. It follows the
// model until it goes away.
class View {
public:
    virtual ~View() = default;
    virtual winrt::Microsoft::UI::Xaml::UIElement element() const = 0;
};

std::shared_ptr<View> welcomeView(std::shared_ptr<kannu::win::SessionModel> session);
std::shared_ptr<View> signInView(std::shared_ptr<kannu::win::SignInModel> model);
std::shared_ptr<View> chatsView(std::shared_ptr<kannu::win::SessionModel> session);
std::shared_ptr<View> conversationView(std::shared_ptr<kannu::win::SessionModel> session,
                                       std::shared_ptr<kannu::win::ConversationModel> model);
// The group's voice room, above its messages, as VoiceRoomBar.qml on Linux.
std::shared_ptr<View> voiceRoomBar(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                   std::string groupId);
// Mute and leave, wherever the room the device is in is shown, as VoiceRoomControls.qml on
// Linux.
std::shared_ptr<View> voiceRoomControls(std::shared_ptr<kannu::win::VoiceRoomModel> voice);

// Dialogs over the window, each over a model of its own. A window shows one dialog at a time,
// so each returns false when another one is open.
bool showNewGroup(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                  std::shared_ptr<kannu::win::NewGroupModel> model,
                  std::function<void(const std::string& groupId)> opened);
bool showInvite(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                std::shared_ptr<kannu::win::InviteModel> model);
bool showProfile(const winrt::Microsoft::UI::Xaml::XamlRoot& root,
                 std::shared_ptr<kannu::win::SessionModel> session);

}  // namespace kannu::app
