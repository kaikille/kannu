#pragma once

#include "kannu/models.h"
#include "kannu/win/group_models.h"
#include "kannu/win/voice_room_model.h"

// Every text a person reads for a typed value of the view models, as Texts.qml has them on
// Linux. The models give values; only here do they become words.
namespace kannu::app::texts {

winrt::hstring error(Error::Code code, const std::string& detail);
winrt::hstring title(const ChatTitle& title);
winrt::hstring content(const MessageContent& content);
winrt::hstring systemEvent(const SystemEvent& event);
winrt::hstring preview(const ChatPreview& preview);
winrt::hstring outcome(MemberOutcome::Status status);
winrt::hstring memberProblem(kannu::win::MemberProblem problem);
winrt::hstring setup(AccountSetupState state);
winrt::hstring step(SignInProgress::StepKind kind);
winrt::hstring status(SignInProgress::Status status);
winrt::hstring signInProblem(SignInProgress::Problem problem);
winrt::hstring action(SignInProgress::Action action);
winrt::hstring otherDevices(const std::optional<SignInProgress::OtherDevices>& found);
winrt::hstring delivery(Delivery delivery);
winrt::hstring link(CallLinkState state);
winrt::hstring participant(const VoiceRoom::Participant& participant);
// Who a device saw in a room it is not in.
winrt::hstring inTheRoom(const std::vector<VoiceRoom::Participant>& seen);
// The locale's short time.
winrt::hstring time(Timestamp at);
// A time today, Yesterday, or else the locale's short date, for the chat list.
winrt::hstring day(Timestamp at);
// What a chat's badge counts, for a screen reader.
winrt::hstring unread(int count);

}  // namespace kannu::app::texts
