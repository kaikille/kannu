#include "pch.h"

#include "texts.h"

#include <appmodel.h>

#include <ctime>

namespace kannu::app::texts {

using kannu::win::AudioDevicesModel;
using kannu::win::CallChoicesModel;
using kannu::win::CopiedKey;
using kannu::win::TalkKey;
using winrt::hstring;
using winrt::to_hstring;

namespace {

hstring text(const std::string& utf8) { return winrt::to_hstring(utf8); }

// Texts.qml takes an empty name as no name, as JavaScript does.
bool present(const std::optional<std::string>& name) { return name && !name->empty(); }

hstring listed(const std::vector<hstring>& names) {
    std::wstring all;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) all += i + 1 == names.size() ? L" and " : L", ";
        all += names[i];
    }
    return hstring(all);
}

// Whether Kannu came as an MSIX package, whose data goes with it when Windows removes it.
bool isPackaged() {
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
}

SYSTEMTIME localTime(Timestamp at) {
    // FILETIME counts 100 ns from 1601, Unix time seconds from 1970.
    const ULONGLONG ticks = (static_cast<ULONGLONG>(at) + 11644473600ULL) * 10000000ULL;
    FILETIME file{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME utc{};
    SYSTEMTIME local{};
    FileTimeToSystemTime(&file, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
    return local;
}

ULONGLONG ticksOf(SYSTEMTIME time) {
    FILETIME file{};
    SystemTimeToFileTime(&time, &file);
    return (static_cast<ULONGLONG>(file.dwHighDateTime) << 32) | file.dwLowDateTime;
}

SYSTEMTIME midnight(SYSTEMTIME time) {
    time.wHour = time.wMinute = time.wSecond = time.wMilliseconds = 0;
    return time;
}

hstring shortTime(const SYSTEMTIME& time) {
    wchar_t buffer[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &time, nullptr, buffer, 64);
    return buffer;
}

hstring shortDate(const SYSTEMTIME& time) {
    wchar_t buffer[64]{};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &time, nullptr, buffer, 64,
                    nullptr);
    return buffer;
}

}  // namespace

hstring error(Error::Code code, const std::string& detail) {
    switch (code) {
    case Error::Code::storageBusy:
        return L"Another copy of Kannu is using the same storage. Close it and try again.";
    case Error::Code::invalidMemberReference:
        return L"That is not a public key. Paste an npub.";
    case Error::Code::invalidSecretKey:
        return L"That is not a secret key. It starts with nsec1.";
    case Error::Code::accountAlreadyOnDevice:
        return L"This key is already on this device.";
    case Error::Code::notReady:
        return L"Kannu is still catching up. Try again in a moment.";
    case Error::Code::microphoneUnavailable:
        return L"Kannu found no microphone. Connect one, then join again.";
    case Error::Code::screenNotPicked:
        return L"Nothing is shared: no screen or window was chosen.";
    case Error::Code::screenUnavailable:
        return L"This computer does not let Kannu share a screen.";
    case Error::Code::guestRelaysUnreachable:
        return L"No relay took the guest room's events. Check the connection and try again.";
    case Error::Code::other:
        break;
    }
    return L"Something went wrong: " + text(detail);
}

hstring title(const ChatTitle& title) {
    switch (title.kind) {
    case ChatTitle::Kind::named:
        return text(title.name);
    case ChatTitle::Kind::unnamedGroup:
        if (title.memberCount) return L"Group of " + winrt::to_hstring(*title.memberCount);
        return L"Unnamed group";
    case ChatTitle::Kind::unavailable:
        break;
    }
    return L"Chat unavailable";
}

hstring content(const MessageContent& content) {
    if (const auto* body = std::get_if<std::string>(&content)) return text(*body);
    if (const auto* event = std::get_if<SystemEvent>(&content)) return systemEvent(*event);
    return L"This message was deleted.";
}

hstring systemEvent(const SystemEvent& event) {
    const bool actor = present(event.actorName);
    const bool subject = present(event.subjectName);
    switch (event.kind) {
    case SystemEvent::Kind::memberAdded:
        if (actor && subject)
            return text(*event.actorName) + L" added " + text(*event.subjectName) + L".";
        if (subject) return text(*event.subjectName) + L" joined.";
        break;
    case SystemEvent::Kind::memberRemoved:
        if (actor && subject)
            return text(*event.actorName) + L" removed " + text(*event.subjectName) + L".";
        if (subject) return text(*event.subjectName) + L" was removed.";
        break;
    case SystemEvent::Kind::memberLeft:
        if (actor || subject)
            return text(actor ? *event.actorName : *event.subjectName) + L" left.";
        break;
    case SystemEvent::Kind::groupRenamed:
        if (present(event.groupName))
            return L"The group is now called " + text(*event.groupName) + L".";
        return L"The group was renamed.";
    case SystemEvent::Kind::other:
        break;
    }
    return L"The group changed.";
}

hstring preview(const ChatPreview& preview) {
    const hstring shown = content(preview.content);
    if (!std::holds_alternative<std::string>(preview.content)) return shown;
    if (preview.isOwn) return L"You: " + shown;
    if (present(preview.senderName)) return text(*preview.senderName) + L": " + shown;
    return shown;
}

hstring lastLine(const Chat& chat) {
    if (chat.draft) return L"Draft: " + text(*chat.draft);
    return chat.preview ? preview(*chat.preview) : hstring();
}

hstring outcome(MemberOutcome::Status status) {
    switch (status) {
    case MemberOutcome::Status::added:
        return L"Added.";
    case MemberOutcome::Status::notReachable:
        return L"Has not set up Kannu or another Marmot app yet.";
    case MemberOutcome::Status::needsAppUpdate:
        return L"Needs to update their app first.";
    case MemberOutcome::Status::noInboxRelay:
        return L"Has no relay that takes invitations.";
    case MemberOutcome::Status::lookupIncomplete:
        break;
    }
    return L"Could not be looked up right now. Try again.";
}

hstring memberProblem(kannu::win::MemberProblem problem) {
    switch (problem) {
    case kannu::win::MemberProblem::notAKey:
        return L"That is not a public key. Paste an npub.";
    case kannu::win::MemberProblem::isYourself:
        return L"That is your own key.";
    case kannu::win::MemberProblem::alreadyListed:
        return L"That key is already on the list.";
    case kannu::win::MemberProblem::none:
        break;
    }
    return L"";
}

hstring setup(AccountSetupState state) {
    if (state == AccountSetupState::recoveryRequired)
        return L"Kannu could not publish your account to the relays. Check the connection and "
               L"restart Kannu.";
    return L"Publishing your account to the relays. Others can invite you once this is done.";
}

hstring noConnection() {
    return L"No connection to a relay. Messages do not go out or come in.";
}

hstring step(SignInProgress::StepKind kind) {
    switch (kind) {
    case SignInProgress::StepKind::profile:
        return L"Profile";
    case SignInProgress::StepKind::follows:
        return L"Follow list";
    case SignInProgress::StepKind::relays:
        return L"Relays";
    case SignInProgress::StepKind::inboxRelays:
        return L"Inbox relays";
    case SignInProgress::StepKind::deviceNotice:
        return L"Chats on this device";
    case SignInProgress::StepKind::keyPackage:
        break;
    }
    return L"Key for invitations";
}

hstring status(SignInProgress::Status status) {
    switch (status) {
    case SignInProgress::Status::pending:
        return L"Waiting";
    case SignInProgress::Status::checking:
        return L"Checking";
    case SignInProgress::Status::passed:
        return L"Done";
    case SignInProgress::Status::needsInput:
        return L"Needs your answer";
    case SignInProgress::Status::failed:
        return L"Failed";
    case SignInProgress::Status::skipped:
        break;
    }
    return L"Skipped";
}

hstring signInProblem(SignInProgress::Problem problem) {
    switch (problem) {
    case SignInProgress::Problem::missing:
        return L"Nothing was found on the relays.";
    case SignInProgress::Problem::unreachable:
        return L"A relay did not answer.";
    case SignInProgress::Problem::refused:
        return L"A relay refused.";
    case SignInProgress::Problem::invalid:
        return L"What was found cannot be used.";
    case SignInProgress::Problem::other:
        break;
    }
    return L"The check did not finish.";
}

hstring action(SignInProgress::Action action) {
    switch (action) {
    case SignInProgress::Action::retry:
        return L"Try again";
    case SignInProgress::Action::continueWithout:
        return L"Continue without";
    case SignInProgress::Action::useRecommendedRelays:
        return L"Use Kannu's relays";
    case SignInProgress::Action::continueAnyway:
        break;
    }
    return L"Continue";
}

hstring otherDevices(const std::optional<SignInProgress::OtherDevices>& found) {
    if (found == SignInProgress::OtherDevices::possible)
        return L"Other sign-in records were found. They may belong to another installation or "
               L"an earlier one.";
    if (found == SignInProgress::OtherDevices::unknown)
        return L"Other sign-ins could not be checked.";
    return L"No other sign-in records were found on the relays that answered.";
}

hstring delivery(Delivery delivery) {
    switch (delivery) {
    case Delivery::pending:
        return L"Sending";
    case Delivery::sent:
        return L"Sent";
    case Delivery::failed:
    case Delivery::lost:
        break;
    }
    return L"Not sent";
}

hstring link(CallLinkState state) {
    switch (state) {
    case CallLinkState::connecting:
        return L"Connecting";
    case CallLinkState::connected:
        return L"Connected";
    case CallLinkState::failed:
        break;
    }
    return L"Could not connect";
}

hstring link(const VoiceRoom::Participant& participant) {
    if (!participant.link) return {};
    if (participant.isConnectingAgain) return L"Connecting again";
    if (participant.isDeafened) return L"Deafened";
    if (participant.isMuted) return L"Muted";
    return link(*participant.link);
}

namespace {

hstring person(const std::optional<std::string>& name, bool isOwnAccount) {
    if (isOwnAccount) return L"You, on another device";
    return present(name) ? text(*name) : hstring(L"A member");
}

}  // namespace

hstring participant(const VoiceRoom::Participant& participant) {
    return person(participant.name, participant.isOwnAccount);
}

hstring participant(const kannu::win::VoiceRoomModel::Watched& watched) {
    return person(watched.name, watched.isOwnAccount);
}

hstring screenOf(const std::optional<kannu::win::VoiceRoomModel::Watched>& watched) {
    return watched ? L"Screen of " + participant(*watched) : hstring(L"Shared screen");
}

hstring shownElsewhere(ScreenPlace::Place place, const hstring& person) {
    return L"The screen of " + person +
           (place == ScreenPlace::Place::fullScreen ? L" is shown on the full screen."
                                                    : L" is shown in its own window.");
}

hstring shareQuality(ShareSettings::Quality quality) {
    switch (quality) {
    case ShareSettings::Quality::lighter:
        return L"Lighter: a smaller picture, for a game or a slow computer";
    case ShareSettings::Quality::normal:
        return L"Normal";
    case ShareSettings::Quality::higher:
        break;
    }
    return L"Higher: smoother, and heavier for this computer";
}

hstring sharePriority(ShareSettings::Priority priority) {
    return priority == ShareSettings::Priority::movement
               ? L"Smooth movement, for a game or a video"
               : L"Sharp text, for a page or code";
}

hstring guest(const GuestRoomCall::Participant& participant) {
    if (present(participant.name)) return text(*participant.name);
    return participant.isHost ? L"A member" : L"A guest";
}

hstring inTheRoom(const std::vector<VoiceRoom::Participant>& seen) {
    std::vector<hstring> names;
    for (const auto& each : seen) names.push_back(participant(each));
    return L"In the room: " + listed(names);
}

hstring inTheRoomWithYou(const std::vector<VoiceRoom::Participant>& others) {
    std::vector<hstring> names{L"You"};
    for (const auto& each : others) names.push_back(participant(each));
    return L"In the room: " + listed(names);
}

hstring call(const hstring& kind, RoomConnection connection) {
    const auto state = [&] {
        switch (connection) {
        case RoomConnection::alone:
            return L"nobody else is here yet";
        case RoomConnection::connecting:
            return L"connecting";
        case RoomConnection::connected:
            return L"connected";
        case RoomConnection::connectingAgain:
            return L"connecting again";
        case RoomConnection::incomplete:
            break;
        }
        return L"not connected to everyone";
    }();
    return kind + L": " + state;
}

hstring audioDevice(const AudioDevicesModel::Option& device) {
    if (device.id.empty()) return L"System default";
    return device.isMissing ? text(device.name) + L" (not connected)" : text(device.name);
}

hstring replacedDevices(const AudioDevicesModel& devices) {
    std::wstring lines;
    const auto add = [&](const hstring& line) {
        if (!lines.empty()) lines += L'\n';
        lines += line;
    };
    const auto addKind = [&](AudioDevicesModel::Kind kind, const wchar_t* none,
                             const hstring& standsIn) {
        if (devices.hasNone(kind))
            add(none);
        else if (const auto missing = devices.missing(kind); !missing.empty())
            add(text(missing) + L" is not connected. " + standsIn + L" is used until it is back.");
        if (const auto refused = devices.refused(kind); !refused.empty())
            add(text(refused) + L" does not open. " + standsIn + L" is used instead.");
    };
    addKind(AudioDevicesModel::Kind::microphone,
            L"No microphone is connected, so nobody in a call hears you.",
            L"The system's default microphone");
    addKind(AudioDevicesModel::Kind::speaker,
            L"No speaker is connected, so you hear nobody in a call.",
            L"The system's default speaker");
    return hstring(lines);
}

hstring percent(int percent) { return to_hstring(percent) + L" %"; }

hstring talkKey(const TalkKey& key) {
    if (key.device == TalkKey::Device::mouse)
        return key.code == 3 ? hstring(L"Middle mouse button")
                             : L"Mouse button " + to_hstring(key.code);
    constexpr int numLock = 0x45;
    const int scanCode = key.code & 0xFF;
    // Without the mark for a prefix, which Num Lock has not, Windows names it Pause.
    const bool isExtended = key.code != scanCode || scanCode == numLock;
    wchar_t name[64];
    const int length =
        GetKeyNameTextW(scanCode << 16 | int(isExtended) << 24, name, ARRAYSIZE(name));
    return length > 0 ? hstring(name, static_cast<uint32_t>(length))
                      : L"Key " + to_hstring(key.code);
}

hstring talkKeyChoice(const CallChoicesModel& choices, CallChoicesModel::Use use) {
    using Use = CallChoicesModel::Use;
    const auto& key = choices.key(use);
    if (use == Use::talk) {
        if (choices.pickingKey() == use) return L"Press the key or mouse button to hold, or Escape";
        return key ? L"Key: " + talkKey(*key) : hstring(L"Pick a key");
    }
    const hstring what = use == Use::mute ? L"mute" : L"deafen";
    if (choices.pickingKey() == use)
        return L"Press the key or mouse button for " + what + L", or Escape";
    return key ? L"Key for " + what + L": " + talkKey(*key) : L"Pick a key for " + what;
}

hstring whatIsSent(const CallChoicesModel& choices) {
    if (choices.findsSpeech()) return L"The others hear you while you speak.";
    return choices.quietest() >= CallChoices::everything
               ? L"The others hear all that your microphone picks up."
               : L"The others hear what is louder than this.";
}

hstring decibels(int decibels) { return to_hstring(decibels) + L" dB"; }

hstring seconds(std::chrono::milliseconds time) {
    wchar_t point[4]{};
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, point, 4);
    const int tenths = static_cast<int>(time.count() / 100);
    return to_hstring(tenths / 10) + point + to_hstring(tenths % 10) + L" s";
}

hstring microphoneTest(kannu::win::MicrophoneModel::Phase phase, bool isSilent,
                       const std::optional<Error::Code>& problem, const std::string& detail) {
    using Phase = kannu::win::MicrophoneModel::Phase;
    switch (phase) {
    case Phase::starting:
        return L"The microphone is being opened.";
    case Phase::waiting:
        return isSilent ? L"Your microphone gives no sound at all. It may be switched off, or it "
                          L"is another one that you want."
                        : L"Say something, then pause to hear it.";
    case Phase::keeping:
        return L"Kannu listens until you pause.";
    case Phase::playing:
        return L"This is how the others hear you.";
    case Phase::off:
        break;
    }
    if (problem == Error::Code::microphoneUnavailable)
        return L"Kannu found no microphone. Connect one, then try again.";
    if (problem) return error(*problem, detail);
    return L"Hear yourself as the others would. In a room, nobody hears you meanwhile, and you "
           L"hear nobody.";
}

hstring pushToTalk(Talking talking, bool isMuted, bool isDeafened,
                   const CallChoicesModel& choices) {
    if (talking == Talking::held) return L"The others hear you";
    if (isDeafened) return L"Deafened: you hear nobody, and nobody hears you.";
    if (!choices.key())
        return isMuted ? L"Muted" : L"Nobody hears you until you pick a key. The microphone is on.";
    const auto key = talkKey(*choices.key());
    return isMuted ? L"Muted. " + key + L" does nothing until you unmute."
                   : L"Nobody hears you until you hold " + key + L". The microphone is on.";
}

hstring onTheMap(const MapPerson& person) {
    if (person.isOwn) return L"You";
    return person.name.empty() ? hstring(L"A member") : text(person.name);
}

namespace {

hstring positionAge(std::int64_t seconds) {
    if (seconds < 60) return L"Just now";
    if (seconds < 3600) return to_hstring(seconds / 60) + L" min ago";
    return to_hstring(seconds / 3600) + L" h ago";
}

// The time alone for an end within a day.
hstring end(std::int64_t until) {
    const auto local = localTime(static_cast<Timestamp>(until));
    const bool isSoon = until - static_cast<std::int64_t>(std::time(nullptr)) < 24 * 3600;
    return isSoon ? shortTime(local) : shortDate(local) + L" " + shortTime(local);
}

}  // namespace

hstring sharedLocation(const MapPerson& person) {
    if (!person.isSharing) return L"Does not share";
    const hstring last = person.position   ? positionAge(person.age)
                         : person.isSilent ? hstring(L"No position for a day")
                                           : hstring(L"No position yet");
    return person.until ? last + L", until " + end(*person.until) : last;
}

hstring stoppedShare(const std::optional<LocationShares::Stopped>& stopped) {
    if (stopped == LocationShares::Stopped::waiting)
        return L"Your phone may not have heard of the stop yet, and may go on sharing until it "
               L"does. Kannu goes on trying. Your last position can stay readable to the group for "
               L"up to a day.";
    if (stopped == LocationShares::Stopped::notKept)
        return L"Your phone may not have heard of the stop yet, and this PC could not save it. "
               L"Leave Kannu open, or stop sharing on your phone.";
    return {};
}

hstring mapButton(int sharing) {
    return sharing > 0 ? L"Map (" + to_hstring(sharing) + L")" : hstring(L"Map");
}

hstring mapButtonName(int sharing) {
    return sharing > 0 ? L"Map, " + to_hstring(sharing) + L" sharing their location"
                       : hstring(L"Map");
}

hstring distance(int metres) {
    return metres < 1000 ? to_hstring(metres) + L" m" : to_hstring(metres / 1000) + L" km";
}

std::vector<hstring> keyOnClipboard(CopiedKey copied) {
    switch (copied) {
    case CopiedKey::thisAccount:
        return {L"The secret key you copied stays on the clipboard only until something else is "
                L"copied or this PC is turned off. Paste it somewhere safe now, then copy "
                L"something else."};
    case CopiedKey::earlierAccount:
        return {L"The secret key you copied is of an account you signed out of earlier. It stays "
                L"on the clipboard only until something else is copied or this PC is turned off. "
                L"Paste it somewhere safe now, then copy something else."};
    case CopiedKey::none:
        break;
    }
    return {};
}

std::vector<hstring> signingOut(bool closesAfter, bool canClose, CopiedKey copied) {
    std::vector<hstring> said{
        closesAfter && copied == CopiedKey::none
            ? L"This can take a few minutes. Kannu closes by itself once it is done."
            : L"This can take a few minutes. Keep Kannu open until it is done."};
    if (closesAfter || canClose)
        for (const auto& sentence : keyOnClipboard(copied)) said.push_back(sentence);
    if (canClose)
        said.push_back(L"If you close Kannu now, your key and your messages may still be on this "
                       L"device. The next time Kannu starts, it asks to finish signing out.");
    return said;
}

std::vector<hstring> signOut(const SignOutResult& result) {
    std::vector<hstring> said;
    if (const int count = result.groupsNotLeft; count > 0)
        said.push_back(
            winrt::to_hstring(count) +
            (count == 1 ? L" chat still lists you as a member. You are its only admin, or Kannu "
                          L"could not reach it in time. Without an admin nobody can invite or "
                          L"remove people there."
                        : L" chats still list you as a member. You are their only admin, or Kannu "
                          L"could not reach them in time. Without an admin nobody can invite or "
                          L"remove people there."));
    if (const int count = result.groupsOfOtherDevice; count > 0)
        said.push_back(
            winrt::to_hstring(count) +
            (count == 1 ? L" chat still lists you as a member, because another device of yours is "
                          L"in it."
                        : L" chats still list you as a member, because another device of yours is "
                          L"in them."));
    if (result.isInterrupted)
        said.push_back(L"Signing out was cut short, so Kannu does not know whether you left every "
                       L"chat. Some may still list you as a member.");
    else if (result.areGroupsUnsure)
        said.push_back(L"Kannu does not know whether every chat heard that you left. Some may "
                       L"still list you as a member.");
    if (result.isSharingUntold)
        said.push_back(L"Not every chat may know yet that you no longer share your location. Your "
                       L"last position can stay readable to the group for up to a day.");
    if (result.isKeyPackageLeft)
        said.push_back(L"A relay may still offer your key for invitations to this device. People "
                       L"can go on inviting you, but this device no longer receives it.");
    if (result.areDevicesNotReached)
        said.push_back(L"Kannu could not reach your other devices in time. They may go on listing "
                       L"this one.");
    if (!result.isRemoved)
        said.push_back(
            hstring(L"Some of your data may still be on this PC. Kannu tries to delete it each "
                    L"time it starts, so start it once more first. To delete the rest yourself, ") +
            (isPackaged() ? L"remove Kannu."
                          : L"close Kannu and delete the folder %LOCALAPPDATA%\\kannu.") +
            L" Your key may still be in Windows' Credential Manager, under a name that ends in "
            L"app.kannu.");
    return said;
}

hstring time(Timestamp at) { return shortTime(localTime(at)); }

hstring date(Timestamp at) {
    const SYSTEMTIME local = localTime(at);
    wchar_t buffer[128]{};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &local, nullptr, buffer, 128,
                    nullptr);
    return buffer;
}

hstring day(Timestamp at) {
    const SYSTEMTIME local = localTime(at);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const ULONGLONG today = ticksOf(midnight(now));
    const ULONGLONG when = ticksOf(local);
    if (when >= today) return shortTime(local);
    if (when >= today - 864000000000ULL) return L"Yesterday";
    return shortDate(local);
}

hstring unread(int count) {
    return winrt::to_hstring(count) + (count == 1 ? L" unread message" : L" unread messages");
}

}  // namespace kannu::app::texts
