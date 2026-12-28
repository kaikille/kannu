#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

// The typed values the views turn into text. QML wants enum values in upper case, so these
// mirror kannu_core's enums value for value, with a None first where the core has an empty
// optional.
namespace KannuEnums {
Q_NAMESPACE
QML_NAMED_ELEMENT(Kannu)
Q_CLASSINFO("RegisterEnumClassesUnscoped", "false")

enum class Phase { Loading, Unavailable, Welcome, SigningIn, Ready, SigningOut };
Q_ENUM_NS(Phase)

enum class ErrorCode {
    None,
    StorageBusy,
    InvalidMemberReference,
    InvalidSecretKey,
    AccountAlreadyOnDevice,
    NotReady,
    MicrophoneUnavailable,
    ScreenNotPicked,
    ScreenUnavailable,
    GuestRelaysUnreachable,
    Other,
};
Q_ENUM_NS(ErrorCode)

enum class SetupState { None, Initializing, LocalReady, Publishing, NetworkReady, RecoveryRequired };
Q_ENUM_NS(SetupState)

enum class TitleKind { Named, UnnamedGroup, Unavailable };
Q_ENUM_NS(TitleKind)

enum class ContentKind { Text, System, Deleted };
Q_ENUM_NS(ContentKind)

enum class SystemEventKind { MemberAdded, MemberRemoved, MemberLeft, GroupRenamed, Other };
Q_ENUM_NS(SystemEventKind)

enum class Delivery { None, Pending, Sent, Failed, Lost };
Q_ENUM_NS(Delivery)

enum class OutcomeStatus { Added, NotReachable, NeedsAppUpdate, NoInboxRelay, LookupIncomplete };
Q_ENUM_NS(OutcomeStatus)

enum class MemberProblem { None, NotAKey, IsYourself, AlreadyListed };
Q_ENUM_NS(MemberProblem)

enum class SignInStep { Profile, Follows, Relays, InboxRelays, DeviceNotice, KeyPackage };
Q_ENUM_NS(SignInStep)

enum class SignInStatus { Pending, Checking, Passed, NeedsInput, Failed, Skipped };
Q_ENUM_NS(SignInStatus)

enum class SignInAction { Retry, ContinueWithout, UseRecommendedRelays, ContinueAnyway };
Q_ENUM_NS(SignInAction)

enum class SignInProblem { Missing, Unreachable, Refused, Invalid, Other };
Q_ENUM_NS(SignInProblem)

enum class OtherDevices { None, NoneFound, Possible, Unknown };
Q_ENUM_NS(OtherDevices)

enum class LinkState { None, Connecting, Connected, Failed };
Q_ENUM_NS(LinkState)

enum class ShareQuality { Lighter, Normal, Higher };
Q_ENUM_NS(ShareQuality)

enum class SharePriority { Movement, Sharpness };
Q_ENUM_NS(SharePriority)

// Where the watched screen is shown.
enum class ScreenPlace { Room, OwnWindow, FullScreen };
Q_ENUM_NS(ScreenPlace)

// Whether the others in a room hear this device: whatever the microphone records, as long as the
// push-to-talk key is held, or not at all.
enum class Talking { Open, Held, Closed };
Q_ENUM_NS(Talking)

// How a call is, over all the other devices in its room. Incomplete is when one of them could not be
// reached.
enum class RoomConnection { Alone, Connecting, Connected, ConnectingAgain, Incomplete };
Q_ENUM_NS(RoomConnection)

// A key of the desktop's, such as the push-to-talk key: nobody listens for it, the desktop is asked
// for it, it works, the person picked none, or the desktop has none to give.
enum class TalkKey { Off, Asking, Ready, None, Unavailable };
Q_ENUM_NS(TalkKey)

// The test of the microphone: it does not run, the microphone is being opened, the person has not
// spoken yet, what they say is kept, or they hear it.
enum class MicrophoneTest { Off, Starting, Waiting, Keeping, Playing };
Q_ENUM_NS(MicrophoneTest)

// Whose secret key the clipboard holds: of the account that is signed in or was signed out last,
// or of one signed out of earlier.
enum class CopiedKey { None, ThisAccount, EarlierAccount };
Q_ENUM_NS(CopiedKey)

// What became of the end of a location share: the group knows and no position is left, the group or
// a relay is still to be told, or this device could not even write that down.
enum class StoppedShare { None, Told, Waiting, NotKept };
Q_ENUM_NS(StoppedShare)

enum class SignInCommand {
    Retry,
    ContinueWithout,
    UseRecommendedRelays,
    ApproveProposal,
    DiscardProposal,
    AcknowledgeDeviceNotice,
};
Q_ENUM_NS(SignInCommand)

}  // namespace KannuEnums
