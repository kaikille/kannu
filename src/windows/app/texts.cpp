#include "pch.h"

#include "texts.h"

namespace kannu::app::texts {

using winrt::hstring;

namespace {

hstring text(const std::string& utf8) { return winrt::to_hstring(utf8); }

// Texts.qml takes an empty name as no name, as JavaScript does.
bool present(const std::optional<std::string>& name) { return name && !name->empty(); }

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

hstring participant(const VoiceRoom::Participant& participant) {
    if (participant.isOwnAccount) return L"You, on another device";
    return present(participant.name) ? text(*participant.name) : hstring(L"A member");
}

hstring inTheRoom(const std::vector<VoiceRoom::Participant>& seen) {
    std::wstring listed;
    for (std::size_t i = 0; i < seen.size(); ++i) {
        if (i > 0) listed += i + 1 == seen.size() ? L" and " : L", ";
        listed += participant(seen[i]);
    }
    return hstring(L"In the room: " + listed);
}

hstring time(Timestamp at) { return shortTime(localTime(at)); }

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
