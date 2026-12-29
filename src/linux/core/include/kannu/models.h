#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace kannu {

// Unix seconds, as Marmot records them.
using Timestamp = std::uint64_t;

struct Account {
    // The Nostr public key in hex.
    std::string id;
    // What Marmot C calls the account in every account-scoped call.
    std::string reference;
    std::string npub;
    std::string displayName;

    bool operator==(const Account&) const = default;
};

// How far a new account's relay lists and first KeyPackage have been published. Nobody can
// invite the account before networkReady.
enum class AccountSetupState {
    initializing,
    localReady,
    publishing,
    networkReady,
    recoveryRequired,
};

// Marmot's checks on an existing key before it may chat, as one complete state. Every update
// replaces the previous one.
struct SignInProgress {
    enum class StepKind { profile, follows, relays, inboxRelays, deviceNotice, keyPackage };
    enum class Status { pending, checking, passed, needsInput, failed, skipped };
    // What the user may do about a step. Marmot offers more (editing relays, profile and follows
    // by hand); those are not built yet and are left out here.
    enum class Action { retry, continueWithout, useRecommendedRelays, continueAnyway };
    enum class Problem { missing, unreachable, refused, invalid, other };
    // What the search for the account's other installations found. None of the three proves
    // that there is or is not another device.
    enum class OtherDevices { noneFound, possible, unknown };

    struct Step {
        StepKind kind = StepKind::profile;
        Status status = Status::pending;
        std::vector<Action> actions;
        std::vector<Problem> problems;

        bool operator==(const Step&) const = default;
    };

    // A change to the account's published relay list that Marmot prepared and signs only after
    // the user approves it.
    struct Proposal {
        StepKind step = StepKind::relays;
        std::vector<std::string> relays;
        // True when a relay that could hold a newer list did not answer.
        bool isInconclusive = false;

        bool operator==(const Proposal&) const = default;
    };

    std::string accountId;
    std::uint64_t revision = 0;
    std::optional<std::string> recoveryEpoch;
    bool isReady = false;
    std::vector<Step> steps;
    std::optional<Proposal> proposal;
    std::optional<OtherDevices> otherDevices;

    // True when the checks stopped and wait for the user.
    bool needsUser() const {
        if (proposal) return true;
        for (const auto& step : steps)
            if (step.status == Status::needsInput || step.status == Status::failed) return true;
        return false;
    }

    bool operator==(const SignInProgress&) const = default;
};

struct SignInCommand {
    enum class Kind {
        retry,
        continueWithout,
        useRecommendedRelays,
        approveProposal,
        discardProposal,
        acknowledgeDeviceNotice,
    };

    Kind kind = Kind::retry;
    // The step the first three act on; the others ignore it.
    SignInProgress::StepKind step = SignInProgress::StepKind::profile;

    // The command an action offered at a step stands for.
    static SignInCommand forAction(SignInProgress::Action action, SignInProgress::StepKind step) {
        switch (action) {
        case SignInProgress::Action::retry:
            return {Kind::retry, step};
        case SignInProgress::Action::continueWithout:
            return {Kind::continueWithout, step};
        case SignInProgress::Action::useRecommendedRelays:
            return {Kind::useRecommendedRelays, step};
        case SignInProgress::Action::continueAnyway:
            break;
        }
        return {Kind::acknowledgeDeviceNotice, step};
    }

    bool operator==(const SignInCommand&) const = default;
};

struct Member {
    std::string id;
    std::string npub;

    bool operator==(const Member&) const = default;
};

// An account in a group, with the name its profile gives it.
struct GroupMember {
    std::string id;
    std::string displayName;

    bool operator==(const GroupMember&) const = default;
};

// Who is in a group, as one look at what is stored here has it.
struct GroupRoster {
    // The account can be there without this device, on another one. False too until the person
    // accepts the invitation, a new one after a removal as well.
    bool isThisDeviceIn = false;
    // Rises with every device that comes or goes, and at other changes of the group's keys.
    std::uint64_t epoch = 0;
    // The accounts with the number of devices of each.
    std::map<std::string, int> devices;
    // An admin ended the group for everyone, which other Marmot apps can. This device is not in it
    // then, and nothing can be sent to it.
    bool isDisbanded = false;

    bool operator==(const GroupRoster&) const = default;
};

// Whether an account named in a new group or an invitation could be added.
struct MemberOutcome {
    enum class Status {
        added,
        // The account has published no usable KeyPackage.
        notReachable,
        needsAppUpdate,
        noInboxRelay,
        // The lookup ran out of time or relays, so nothing is known to be missing.
        lookupIncomplete,
    };

    std::string id;
    Status status;

    bool operator==(const MemberOutcome&) const = default;
};

struct GroupCreation {
    // Empty when members were named and none of them could be added: no group was created.
    std::optional<std::string> groupId;
    std::vector<MemberOutcome> outcomes;

    bool operator==(const GroupCreation&) const = default;
};

struct ChatTitle {
    enum class Kind { named, unnamedGroup, unavailable };

    Kind kind = Kind::unavailable;
    std::string name;
    std::optional<int> memberCount;

    bool operator==(const ChatTitle&) const = default;
};

// What signing out left behind.
struct SignOutResult {
    // The chats whose other members still see the account in them: Marmot could not reach them in
    // time, or the account is their only admin, who cannot leave.
    int groupsNotLeft = 0;
    // The chats that this device could not leave and that another device of the account is in.
    int groupsOfOtherDevice = 0;
    // True when a relay may still offer this device's KeyPackage to whoever invites the account.
    bool isKeyPackageLeft = false;
    // True when the account's other devices could not be told, so they may still list this one.
    bool areDevicesNotReached = false;
    // False when something of the account may still be on the device.
    bool isRemoved = true;
    // True when Marmot's answer never came, as when the app was ended, so the chats left are not
    // known.
    bool isInterrupted = false;
    // True when some chat may not have heard that the account left it: no relay answered, or
    // Marmot could not read which chats there are.
    bool areGroupsUnsure = false;
    // True when some chat may not have heard that the account's location share ended, so that the
    // last position can stay readable there for up to a day.
    bool isSharingUntold = false;

    bool operator==(const SignOutResult&) const = default;
    bool isComplete() const { return *this == SignOutResult(); }

    // What is known while Marmot signs out.
    static SignOutResult interrupted() {
        SignOutResult result;
        result.isRemoved = false;
        result.isInterrupted = true;
        return result;
    }
};

// The chats that signing out would leave with an admin nobody may be able to act as.
struct OnlyAdminChats {
    std::vector<ChatTitle> titles;
    // False when some chat could not be read, so the list may lack one.
    bool isComplete = true;

    bool operator==(const OnlyAdminChats&) const = default;
};

struct SystemEvent {
    enum class Kind { memberAdded, memberRemoved, memberLeft, groupRenamed, other };

    Kind kind = Kind::other;
    std::optional<std::string> actorName;
    std::optional<std::string> subjectName;
    std::optional<std::string> groupName;

    bool operator==(const SystemEvent&) const = default;
};

struct DeletedMessage {
    bool operator==(const DeletedMessage&) const = default;
};

// Text, a notice of the group's own, or a message its sender deleted.
using MessageContent = std::variant<std::string, SystemEvent, DeletedMessage>;

enum class Delivery {
    // Accepted on this device, not yet stored by a relay.
    pending,
    // A relay stored it. Says nothing about who has read it.
    sent,
    // No relay is known to have taken it.
    failed,
    // The group went on without it, so the others cannot read it.
    lost,
};

struct ChatMessage {
    std::string id;
    std::string senderId;
    std::string senderName;
    bool isOwn = false;
    MessageContent content;
    Timestamp sentAt = 0;
    // Empty for messages other people sent.
    std::optional<Delivery> delivery;

    bool operator==(const ChatMessage&) const = default;
};

struct ChatPreview {
    std::optional<std::string> senderName;
    bool isOwn = false;
    MessageContent content;
    Timestamp sentAt = 0;

    bool operator==(const ChatPreview&) const = default;
};

struct Chat {
    // The MLS group id in hex.
    std::string id;
    ChatTitle title;
    // True until the invited account accepts or declines.
    bool isInvitation = false;
    std::optional<ChatPreview> preview;
    int unreadCount = 0;
    Timestamp lastActivity = 0;
    // What was written in the chat and not sent.
    std::optional<std::string> draft;

    bool operator==(const Chat&) const = default;
};

class Error : public std::runtime_error {
public:
    enum class Code {
        // Another process holds the storage root.
        storageBusy,
        invalidMemberReference,
        invalidSecretKey,
        accountAlreadyOnDevice,
        notReady,
        // The voice room found no device to record from.
        microphoneUnavailable,
        // The person closed the desktop's screen picker without choosing what to share.
        screenNotPicked,
        // The desktop offers no screen sharing: no Wayland session, no portal, or it failed.
        screenUnavailable,
        // No relay took a guest room's event.
        guestRelaysUnreachable,
        // Marmot C's own description, for errors the app has no wording for.
        other,
    };

    Error(Code code, const std::string& detail) : std::runtime_error(detail), code_(code) {}

    Code code() const noexcept { return code_; }

    bool operator==(const Error& other) const {
        return code_ == other.code_ && std::strcmp(what(), other.what()) == 0;
    }

private:
    Code code_;
};

// One open chat as Marmot prepared it: every update replaces the whole value.
struct Conversation {
    ChatTitle title;
    std::optional<int> memberCount;
    std::vector<ChatMessage> messages;
    bool isInvitation = false;
    // False until Marmot has caught up with the group, and after leaving it.
    bool canSend = false;
    bool canInvite = false;
    // Whether the chat has messages older than these.
    bool hasOlder = false;
    // Why some of the older messages may be missing.
    std::optional<Error> failure;

    bool operator==(const Conversation&) const = default;
};

// A decrypted event from a group member. Kind 9 is chat text; any other kind is one the app
// defined and sent with ChatService::sendGroupEvent.
struct GroupMessage {
    static constexpr std::uint64_t chatKind = 9;

    std::string id;
    std::string senderId;
    std::uint64_t kind = 0;
    std::string content;
    std::vector<std::vector<std::string>> tags;
    Timestamp sentAt = 0;

    bool operator==(const GroupMessage&) const = default;
};

// A group's event as Marmot keeps it.
struct StoredGroupEvent {
    GroupMessage message;
    // False for one of this device's own that Marmot has not handed to the group yet.
    bool isPublished = true;

    bool operator==(const StoredGroupEvent&) const = default;
};

struct GroupJoined {
    bool operator==(const GroupJoined&) const = default;
};

struct GroupStateChanged {
    bool operator==(const GroupStateChanged&) const = default;
};

// The group is over for this device: a member took it out, its account left, or an admin of
// another Marmot app disbanded the group. That last one can come again at the next start.
struct GroupLeft {
    bool operator==(const GroupLeft&) const = default;
};

// Something that happened in a group. Chat text, the voice room's events and those of a location
// share all arrive as a GroupMessage.
struct GroupEvent {
    std::string accountId;
    std::string groupId;
    std::variant<GroupMessage, GroupJoined, GroupStateChanged, GroupLeft> payload;

    bool operator==(const GroupEvent&) const = default;
};

}  // namespace kannu
