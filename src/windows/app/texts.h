#pragma once

#include "kannu/map_people.h"
#include "kannu/models.h"
#include "kannu/win/audio_devices_model.h"
#include "kannu/win/call_choices_model.h"
#include "kannu/win/group_models.h"
#include "kannu/win/guest_rooms_model.h"
#include "kannu/win/session_model.h"
#include "kannu/win/voice_room_model.h"

// Every text a person reads for a typed value of the view models, as Texts.qml has them on
// Linux. The models give values; only here do they become words.
namespace kannu::app::texts {

winrt::hstring error(Error::Code code, const std::string& detail);
winrt::hstring title(const ChatTitle& title);
winrt::hstring content(const MessageContent& content);
winrt::hstring systemEvent(const SystemEvent& event);
winrt::hstring preview(const ChatPreview& preview);
// What the chat list shows under the title: a draft before the last message.
winrt::hstring lastLine(const Chat& chat);
winrt::hstring outcome(MemberOutcome::Status status);
winrt::hstring memberProblem(kannu::win::MemberProblem problem);
winrt::hstring setup(AccountSetupState state);
// Said in the chat list and in the open chat while no relay can be reached.
winrt::hstring noConnection();
winrt::hstring step(SignInProgress::StepKind kind);
winrt::hstring status(SignInProgress::Status status);
winrt::hstring signInProblem(SignInProgress::Problem problem);
winrt::hstring action(SignInProgress::Action action);
winrt::hstring otherDevices(const std::optional<SignInProgress::OtherDevices>& found);
winrt::hstring delivery(Delivery delivery);
winrt::hstring link(CallLinkState state);
// The same of a device in the voice room, whose lost link may come back and which may be muted or
// deafened.
winrt::hstring link(const VoiceRoom::Participant& participant);
winrt::hstring participant(const VoiceRoom::Participant& participant);
winrt::hstring participant(const kannu::win::VoiceRoomModel::Watched& watched);
// The name of the watched screen, and of the view while none is.
winrt::hstring screenOf(const std::optional<kannu::win::VoiceRoomModel::Watched>& watched);
// That a person's screen is shown outside the room.
winrt::hstring shownElsewhere(ScreenPlace::Place place, const winrt::hstring& person);
winrt::hstring shareQuality(ShareSettings::Quality quality);
winrt::hstring sharePriority(ShareSettings::Priority priority);
// A device in a guest room, by the name it gave.
winrt::hstring guest(const GuestRoomCall::Participant& participant);
// Who a device saw in a room it is not in.
winrt::hstring inTheRoom(const std::vector<VoiceRoom::Participant>& seen);
// The same of the room it is in.
winrt::hstring inTheRoomWithYou(const std::vector<VoiceRoom::Participant>& others);
// How the call is, after the kind of its room.
winrt::hstring call(const winrt::hstring& kind, RoomConnection connection);
// A microphone or a speaker in the lists to pick from.
winrt::hstring audioDevice(const kannu::win::AudioDevicesModel::Option& device);
// Which device the system's default stands in for and which kind there is none of, a line each.
// Empty while the picks are in use.
winrt::hstring replacedDevices(const kannu::win::AudioDevicesModel& devices);
// How loud somebody is played.
winrt::hstring percent(int percent);
// A key that is held to talk, mutes or deafens, as Windows names it on this keyboard.
winrt::hstring talkKey(const kannu::win::TalkKey& key);
// The same on the button that picks another one, which asks for it while it is being picked.
winrt::hstring talkKeyChoice(const kannu::win::CallChoicesModel& choices,
                             kannu::win::CallChoicesModel::Use use);
// When the others hear the person without push to talk, and what the sliders for it stand at.
winrt::hstring whatIsSent(const kannu::win::CallChoicesModel& choices);
winrt::hstring decibels(int decibels);
// In whole tenths of a second.
winrt::hstring seconds(std::chrono::milliseconds time);
// How far the test of the microphone is, under the button that starts it.
winrt::hstring microphoneTest(kannu::win::MicrophoneModel::Phase phase, bool isSilent,
                              const std::optional<Error::Code>& problem,
                              const std::string& detail);
// Whether the others hear the person at this device while push to talk is on.
winrt::hstring pushToTalk(Talking talking, bool isMuted, bool isDeafened,
                          const kannu::win::CallChoicesModel& choices);
// Before Kannu closes with a secret key it copied on the clipboard. Empty without one.
std::vector<winrt::hstring> keyOnClipboard(kannu::win::CopiedKey copied);
// While signing out runs: whether Kannu closes after it, and whether it can be closed already.
std::vector<winrt::hstring> signingOut(bool closesAfter, bool canClose,
                                       kannu::win::CopiedKey copied);
// A member on the map and in the list beside it.
winrt::hstring onTheMap(const MapPerson& person);
// What that list says of the member's location.
winrt::hstring sharedLocation(const MapPerson& person);
// How far a stop came. Here it ends a share that the person's phone runs. Empty once all heard.
winrt::hstring stoppedShare(const std::optional<LocationShares::Stopped>& stopped);
// The button that opens a chat's map, by how many share there, and its name for a screen reader.
winrt::hstring mapButton(int sharing);
winrt::hstring mapButtonName(int sharing);
winrt::hstring distance(int metres);
// What signing out could not do, a sentence each.
std::vector<winrt::hstring> signOut(const SignOutResult& result);
// The locale's short time.
winrt::hstring time(Timestamp at);
// The locale's long date, for the line above a day's first message.
winrt::hstring date(Timestamp at);
// A time today, Yesterday, or else the locale's short date, for the chat list.
winrt::hstring day(Timestamp at);
// What a chat's badge counts, for a screen reader.
winrt::hstring unread(int count);

}  // namespace kannu::app::texts
