#include "mapping.h"

#include <algorithm>

namespace kannu::mapping {

std::string text(const char* value) {
    return value ? std::string(value) : std::string();
}

std::optional<std::string> optionalText(const char* value) {
    if (!value) return std::nullopt;
    return std::string(value);
}

ChatTitle title(const MarmotPresentationText& text) {
    switch (text.tag) {
    case MARMOT_PRESENTATION_TEXT_LITERAL:
        return {ChatTitle::Kind::named, mapping::text(text.LITERAL.text), std::nullopt};
    case MARMOT_PRESENTATION_TEXT_UNNAMED_GROUP: {
        std::optional<int> count;
        if (text.UNNAMED_GROUP.has_member_count)
            count = static_cast<int>(text.UNNAMED_GROUP.member_count);
        return {ChatTitle::Kind::unnamedGroup, {}, count};
    }
    case MARMOT_PRESENTATION_TEXT_UNAVAILABLE_CONVERSATION:
        break;
    }
    return {ChatTitle::Kind::unavailable, {}, std::nullopt};
}

AccountSetupState setupState(MarmotAccountSetupReadiness readiness) {
    switch (readiness) {
    case MARMOT_ACCOUNT_SETUP_READINESS_INITIALIZING:
        return AccountSetupState::initializing;
    case MARMOT_ACCOUNT_SETUP_READINESS_LOCAL_READY:
        return AccountSetupState::localReady;
    case MARMOT_ACCOUNT_SETUP_READINESS_PUBLISHING:
        return AccountSetupState::publishing;
    case MARMOT_ACCOUNT_SETUP_READINESS_NETWORK_READY:
        return AccountSetupState::networkReady;
    case MARMOT_ACCOUNT_SETUP_READINESS_RECOVERY_REQUIRED:
        return AccountSetupState::recoveryRequired;
    }
    return AccountSetupState::initializing;
}

GroupPlace place(const MarmotGroupDetails& details) {
    GroupPlace place;
    bool isAdmin = false;
    bool hasOtherAdmin = false;
    for (std::size_t i = 0; i < details.members_len; ++i) {
        const auto& member = details.members[i];
        if (member.is_self) {
            isAdmin = member.is_admin;
            place.hasOtherDevice = member.device_count > 1;
        } else {
            place.hasOthers = true;
            hasOtherAdmin = hasOtherAdmin || member.is_admin;
        }
    }
    place.isOnlyAdmin = isAdmin && place.hasOthers && !hasOtherAdmin;
    return place;
}

SignOutResult signOut(const MarmotWipeOutcome& outcome,
                      const std::map<std::string, GroupPlace>& places) {
    SignOutResult result;
    for (std::size_t i = 0; i < outcome.group_leave_failures_len; ++i) {
        const std::string group = text(outcome.group_leave_failures[i].group_id_hex);
        const auto found = places.find(group);
        if (group.empty())
            result.areGroupsUnsure = true;
        else if (found == places.end())
            ++result.groupsNotLeft;
        else if (found->second.hasOtherDevice)
            ++result.groupsOfOtherDevice;
        else if (found->second.hasOthers)
            ++result.groupsNotLeft;
    }
    // Marmot counts a chat as left also when no relay took its message, and then none took the
    // deletion of the KeyPackage either.
    if (outcome.groups_left > 0 && outcome.key_packages_deleted == 0)
        result.areGroupsUnsure = true;
    result.isKeyPackageLeft = outcome.key_package_failures_len > 0;
    result.areDevicesNotReached = outcome.siblings_not_reached;
    result.isRemoved = outcome.local_cleanup.completed;
    return result;
}

MemberOutcome outcome(const MarmotMemberResolutionOutcome& outcome) {
    using Status = MemberOutcome::Status;
    Status status = Status::lookupIncomplete;
    switch (outcome.status) {
    case MARMOT_MEMBER_RESOLUTION_STATUS_SELECTED:
        status = Status::added;
        break;
    case MARMOT_MEMBER_RESOLUTION_STATUS_MISSING_KEY_PACKAGE:
    case MARMOT_MEMBER_RESOLUTION_STATUS_INVALID_KEY_PACKAGE:
        status = Status::notReachable;
        break;
    case MARMOT_MEMBER_RESOLUTION_STATUS_OBSOLETE_KEY_PACKAGE:
    case MARMOT_MEMBER_RESOLUTION_STATUS_INCOMPATIBLE_KEY_PACKAGE:
        status = Status::needsAppUpdate;
        break;
    case MARMOT_MEMBER_RESOLUTION_STATUS_MISSING_INBOX_ROUTE:
        status = Status::noInboxRelay;
        break;
    case MARMOT_MEMBER_RESOLUTION_STATUS_INCOMPLETE:
        status = Status::lookupIncomplete;
        break;
    }
    return {text(outcome.account_id_hex), status};
}

SignInProgress signIn(const MarmotOnboardingSnapshot& snapshot) {
    SignInProgress progress;
    progress.accountId = text(snapshot.account_id_hex);
    progress.revision = snapshot.revision;
    progress.recoveryEpoch = optionalText(snapshot.recovery_epoch);
    progress.isReady = snapshot.ready && !snapshot.cancellation_pending;
    for (std::size_t i = 0; i < snapshot.steps_len; ++i)
        progress.steps.push_back(step(snapshot.steps[i]));
    if (const MarmotOnboardingRepairProposal* proposal = snapshot.proposal) {
        SignInProgress::Proposal mapped{stepKind(proposal->step), {}, proposal->inconclusive};
        auto add = [&](char** relays, std::size_t count) {
            for (std::size_t i = 0; i < count; ++i) {
                const std::string relay = text(relays[i]);
                if (std::find(mapped.relays.begin(), mapped.relays.end(), relay) ==
                    mapped.relays.end())
                    mapped.relays.push_back(relay);
            }
        };
        add(proposal->read_relays, proposal->read_relays_len);
        add(proposal->write_relays, proposal->write_relays_len);
        progress.proposal = std::move(mapped);
    }
    if (const MarmotOnboardingSingleDeviceNotice* notice = snapshot.single_device_notice) {
        switch (notice->discovery) {
        case MARMOT_ONBOARDING_DEVICE_DISCOVERY_NONE_FOUND:
            progress.otherDevices = SignInProgress::OtherDevices::noneFound;
            break;
        case MARMOT_ONBOARDING_DEVICE_DISCOVERY_OTHER_INSTALLATION_POSSIBLE:
            progress.otherDevices = SignInProgress::OtherDevices::possible;
            break;
        default:
            progress.otherDevices = SignInProgress::OtherDevices::unknown;
            break;
        }
    }
    return progress;
}

SignInProgress::Step step(const MarmotOnboardingStepState& state) {
    using Status = SignInProgress::Status;
    using Action = SignInProgress::Action;
    SignInProgress::Step result;
    result.kind = stepKind(state.step);
    switch (state.status) {
    case MARMOT_ONBOARDING_STATUS_PENDING:
        result.status = Status::pending;
        break;
    case MARMOT_ONBOARDING_STATUS_CHECKING:
    case MARMOT_ONBOARDING_STATUS_WAITING_FOR_SIGNER:
        result.status = Status::checking;
        break;
    case MARMOT_ONBOARDING_STATUS_PASSED:
        result.status = Status::passed;
        break;
    case MARMOT_ONBOARDING_STATUS_NEEDS_INPUT:
        result.status = Status::needsInput;
        break;
    case MARMOT_ONBOARDING_STATUS_RETRYABLE_FAILURE:
        result.status = Status::failed;
        break;
    case MARMOT_ONBOARDING_STATUS_SKIPPED:
        result.status = Status::skipped;
        break;
    }
    for (std::size_t i = 0; i < state.actions_len; ++i) {
        switch (state.actions[i]) {
        case MARMOT_ONBOARDING_ACTION_RETRY:
            result.actions.push_back(Action::retry);
            break;
        case MARMOT_ONBOARDING_ACTION_CONTINUE_WITHOUT:
            result.actions.push_back(Action::continueWithout);
            break;
        case MARMOT_ONBOARDING_ACTION_USE_RECOMMENDED_RELAYS:
            result.actions.push_back(Action::useRecommendedRelays);
            break;
        case MARMOT_ONBOARDING_ACTION_CONTINUE_ANYWAY:
            result.actions.push_back(Action::continueAnyway);
            break;
        default:
            break;
        }
    }
    for (std::size_t i = 0; i < state.findings_len; ++i) {
        const auto found = problem(state.findings[i].issue);
        if (found && std::find(result.problems.begin(), result.problems.end(), *found) ==
                         result.problems.end())
            result.problems.push_back(*found);
    }
    return result;
}

SignInProgress::StepKind stepKind(MarmotOnboardingStep step) {
    using Kind = SignInProgress::StepKind;
    switch (step) {
    case MARMOT_ONBOARDING_STEP_PROFILE:
        return Kind::profile;
    case MARMOT_ONBOARDING_STEP_FOLLOWS:
        return Kind::follows;
    case MARMOT_ONBOARDING_STEP_RELAYS:
        return Kind::relays;
    case MARMOT_ONBOARDING_STEP_INBOX_RELAYS:
        return Kind::inboxRelays;
    case MARMOT_ONBOARDING_STEP_SINGLE_DEVICE:
        return Kind::deviceNotice;
    case MARMOT_ONBOARDING_STEP_KEY_PACKAGE:
        return Kind::keyPackage;
    }
    return Kind::profile;
}

MarmotOnboardingStep marmotStep(SignInProgress::StepKind kind) {
    using Kind = SignInProgress::StepKind;
    switch (kind) {
    case Kind::profile:
        return MARMOT_ONBOARDING_STEP_PROFILE;
    case Kind::follows:
        return MARMOT_ONBOARDING_STEP_FOLLOWS;
    case Kind::relays:
        return MARMOT_ONBOARDING_STEP_RELAYS;
    case Kind::inboxRelays:
        return MARMOT_ONBOARDING_STEP_INBOX_RELAYS;
    case Kind::deviceNotice:
        return MARMOT_ONBOARDING_STEP_SINGLE_DEVICE;
    case Kind::keyPackage:
        return MARMOT_ONBOARDING_STEP_KEY_PACKAGE;
    }
    return MARMOT_ONBOARDING_STEP_PROFILE;
}

std::optional<SignInProgress::Problem> problem(MarmotOnboardingIssue issue) {
    using Problem = SignInProgress::Problem;
    switch (issue) {
    case MARMOT_ONBOARDING_ISSUE_INSPECTION_COMPLETED:
    case MARMOT_ONBOARDING_ISSUE_OTHER_INSTALLATION_POSSIBLE:
    case MARMOT_ONBOARDING_ISSUE_MULTI_DEVICE_UNSUPPORTED:
        return std::nullopt;
    case MARMOT_ONBOARDING_ISSUE_MISSING:
        return Problem::missing;
    case MARMOT_ONBOARDING_ISSUE_UNREACHABLE:
    case MARMOT_ONBOARDING_ISSUE_TIMED_OUT:
    case MARMOT_ONBOARDING_ISSUE_NO_USABLE_ROUTE:
    case MARMOT_ONBOARDING_ISSUE_DISCOVERY_INCOMPLETE:
    case MARMOT_ONBOARDING_ISSUE_INTERRUPTED:
        return Problem::unreachable;
    case MARMOT_ONBOARDING_ISSUE_AUTHENTICATION_REQUIRED:
    case MARMOT_ONBOARDING_ISSUE_PAYMENT_REQUIRED:
    case MARMOT_ONBOARDING_ISSUE_ACCESS_RESTRICTED:
    case MARMOT_ONBOARDING_ISSUE_RATE_LIMITED:
    case MARMOT_ONBOARDING_ISSUE_PUBLICATION_FAILED:
        return Problem::refused;
    case MARMOT_ONBOARDING_ISSUE_MALFORMED:
    case MARMOT_ONBOARDING_ISSUE_FUTURE_DATED:
    case MARMOT_ONBOARDING_ISSUE_INVALID_RELAY:
    case MARMOT_ONBOARDING_ISSUE_RETIRED_RELAY:
    case MARMOT_ONBOARDING_ISSUE_UNSAFE_RELAY:
    case MARMOT_ONBOARDING_ISSUE_TOO_MANY_RELAYS:
        return Problem::invalid;
    case MARMOT_ONBOARDING_ISSUE_SIGNER_UNAVAILABLE:
    case MARMOT_ONBOARDING_ISSUE_SIGNER_REJECTED:
    case MARMOT_ONBOARDING_ISSUE_RECORD_CHANGED:
        return Problem::other;
    }
    return Problem::other;
}

std::vector<Chat> chats(const MarmotChatListWindowSnapshot& snapshot, const std::string& ownId) {
    std::vector<Chat> result;
    result.reserve(snapshot.rows_len);
    for (std::size_t i = 0; i < snapshot.rows_len; ++i)
        result.push_back(chat(snapshot.rows[i], ownId));
    return result;
}

Chat chat(const MarmotPresentedChatRow& presented, const std::string& ownId) {
    const MarmotChatListRow& row = presented.row;
    Chat chat;
    chat.id = text(row.group_id_hex);
    chat.title = title(presented.presentation.title);
    chat.isInvitation = row.pending_confirmation;
    chat.unreadCount = static_cast<int>(row.unread_count);
    chat.lastActivity = row.activity_sort_at;
    // Marmot shows a draft in place of the last message, which it still hands over.
    const bool isDraft = presented.preview.tag == MARMOT_SELECTED_CHAT_PREVIEW_DRAFT;
    if (isDraft) chat.draft = text(presented.preview.DRAFT.draft.text);
    const MarmotChatListMessagePreview* last = row.last_message;
    if ((isDraft || presented.preview.tag == MARMOT_SELECTED_CHAT_PREVIEW_MESSAGE) && last) {
        if (auto shown = content(last->kind, last->plaintext, last->deleted, last->group_system)) {
            chat.preview = ChatPreview{optionalText(last->sender_display_name),
                                       text(last->sender) == ownId, *shown, last->timeline_at};
        }
    }
    return chat;
}

Conversation conversation(const MarmotConversationWindowSnapshot& snapshot) {
    Conversation result;
    result.title = title(snapshot.header.selected.title);
    if (snapshot.header.has_member_count)
        result.memberCount = static_cast<int>(snapshot.header.member_count);
    result.isInvitation = snapshot.pending_confirmation;
    result.canSend = snapshot.header.capabilities.can_send;
    result.canInvite = snapshot.header.capabilities.can_invite;
    return result;
}

MessageHistory::Rows rows(const MarmotConversationWindowSnapshot& snapshot) {
    std::map<std::string, std::string> names;
    for (std::size_t i = 0; i < snapshot.identities_len; ++i) {
        const auto& identity = snapshot.identities[i];
        names.emplace(text(identity.account_id_hex), text(identity.display_name));
    }
    MessageHistory::Rows result;
    result.reserve(snapshot.messages_len);
    for (std::size_t i = 0; i < snapshot.messages_len; ++i)
        result.push_back(row(snapshot.messages[i].timeline, names));
    return result;
}

MessageHistory::Row row(const MarmotTimelineMessageRecord& record,
                        const std::map<std::string, std::string>& names) {
    return {{text(record.message_id_hex), record.timeline_at}, message(record, names)};
}

std::optional<ChatMessage> message(const MarmotTimelineMessageRecord& record,
                                   const std::map<std::string, std::string>& names) {
    // A change of the group that Marmot took back.
    if (record.group_system && record.invalidation_status) return std::nullopt;
    auto shown = content(record.kind, record.plaintext, record.deleted, record.group_system);
    if (!shown) return std::nullopt;
    ChatMessage result;
    result.id = text(record.message_id_hex);
    result.senderId = text(record.sender);
    if (auto name = names.find(result.senderId); name != names.end())
        result.senderName = name->second;
    result.isOwn = text(record.direction) == "sent";
    result.content = std::move(*shown);
    result.sentAt = record.timeline_at;
    if (result.isOwn) result.delivery = delivery(record);
    return result;
}

Delivery delivery(const MarmotTimelineMessageRecord& record) {
    if (record.recipient_confirmed) return Delivery::sent;
    const bool reachedARelay = record.source_message_id_hex;
    if (!record.invalidation_status) return reachedARelay ? Delivery::sent : Delivery::pending;
    // The one kind marmot_discard_failed_send takes away.
    return text(record.invalidation_status) == "local_publish_failed" && !reachedARelay
        ? Delivery::failed
        : Delivery::lost;
}

std::optional<MessageContent> content(std::uint64_t kind, const char* plaintext, bool deleted,
                                      const MarmotGroupSystemEvent* system) {
    if (system) {
        // A member can write such an event too, with a claim about the group in it.
        if (system->provenance != MARMOT_GROUP_SYSTEM_EVENT_PROVENANCE_AUTHENTICATED_GROUP_STATE)
            return std::nullopt;
        return MessageContent{systemEvent(*system)};
    }
    if (kind != GroupMessage::chatKind) return std::nullopt;
    if (deleted) return MessageContent{DeletedMessage{}};
    return MessageContent{text(plaintext)};
}

SystemEvent systemEvent(const MarmotGroupSystemEvent& event) {
    const std::string type = text(event.system_type);
    SystemEvent::Kind kind = SystemEvent::Kind::other;
    if (type == "member_added") kind = SystemEvent::Kind::memberAdded;
    else if (type == "member_removed") kind = SystemEvent::Kind::memberRemoved;
    else if (type == "member_left") kind = SystemEvent::Kind::memberLeft;
    else if (type == "group_renamed") kind = SystemEvent::Kind::groupRenamed;
    return {kind, optionalText(event.actor_display_name), optionalText(event.subject_display_name),
            optionalText(event.name)};
}

namespace {

// Of a MarmotReceivedMessage or a MarmotAppMessageRecord, which name their fields alike.
template <typename Record>
GroupMessage groupMessage(const Record& message) {
    GroupMessage payload;
    payload.id = text(message.message_id_hex);
    payload.senderId = text(message.sender);
    payload.kind = message.kind;
    payload.content = text(message.plaintext);
    payload.sentAt = message.recorded_at;
    for (std::size_t i = 0; i < message.tags_len; ++i) {
        const MarmotMessageTag& tag = message.tags[i];
        std::vector<std::string> values;
        for (std::size_t j = 0; j < tag.values_len; ++j) values.push_back(text(tag.values[j]));
        payload.tags.push_back(std::move(values));
    }
    return payload;
}

}  // namespace

GroupRoster roster(const MarmotGroupRoster& roster, const MarmotAppGroupRecord& group) {
    // Marmot counts an account as a member from the invitation on.
    const bool isIn =
        roster.self_membership == MARMOT_SELF_MEMBERSHIP_MEMBER && !group.pending_confirmation;
    // And in a disbanded group for good.
    const bool isDisbanded = roster.lifecycle_state == MARMOT_GROUP_LIFECYCLE_STATE_DISBANDED;
    GroupRoster result{isIn && !isDisbanded, roster.epoch, {}, isDisbanded};
    for (std::size_t i = 0; i < roster.members_len; ++i)
        result.devices[text(roster.members[i].member_id_hex)] =
            static_cast<int>(roster.members[i].device_count);
    return result;
}

std::vector<StoredGroupEvent> storedGroupEvents(const MarmotAppMessageRecordList& records) {
    std::vector<StoredGroupEvent> result;
    for (std::size_t i = 0; i < records.len; ++i) {
        const MarmotAppMessageRecord& record = records.items[i];
        if (record.invalidated) continue;
        // Marmot gives an own event its epoch once it is published.
        result.push_back({groupMessage(record),
                          text(record.direction) != "sent" || record.has_source_epoch});
    }
    return result;
}

std::optional<GroupEvent> groupEvent(const MarmotEvent& event) {
    switch (event.tag) {
    case MARMOT_EVENT_MESSAGE_RECEIVED: {
        const MarmotRuntimeMessageReceived& received = event.MESSAGE_RECEIVED.received;
        return GroupEvent{text(received.account_id_hex), text(received.message.group_id_hex),
                          groupMessage(received.message)};
    }
    case MARMOT_EVENT_GROUP_JOINED:
        return GroupEvent{text(event.GROUP_JOINED.account_id_hex),
                          text(event.GROUP_JOINED.group_id_hex), GroupJoined{}};
    case MARMOT_EVENT_GROUP_STATE_UPDATED:
        return GroupEvent{text(event.GROUP_STATE_UPDATED.account_id_hex),
                          text(event.GROUP_STATE_UPDATED.group_id_hex), GroupStateChanged{}};
    case MARMOT_EVENT_GROUP_EVENT: {
        const std::string accountId = text(event.GROUP_EVENT.account_id_hex);
        const std::string groupId = text(event.GROUP_EVENT.group_id_hex);
        switch (event.GROUP_EVENT.event.tag) {
        // What another member changed comes as these alone, never as GROUP_STATE_UPDATED.
        case MARMOT_GROUP_EVENT_KIND_GROUP_STATE_CHANGED:
            // Its members stay listed, and no LOCAL_GROUP_COPY_TERMINATED follows.
            if (text(event.GROUP_EVENT.event.GROUP_STATE_CHANGED.change) == "group_disbanded")
                return GroupEvent{accountId, groupId, GroupLeft{}};
            [[fallthrough]];
        case MARMOT_GROUP_EVENT_KIND_EPOCH_CHANGED:
        case MARMOT_GROUP_EVENT_KIND_COMMIT_ROLLED_BACK:
        case MARMOT_GROUP_EVENT_KIND_LOCAL_GROUP_COPY_RESTORED:
        // A stored event the group went on without, such as a location share's.
        case MARMOT_GROUP_EVENT_KIND_APP_MESSAGE_INVALIDATED:
            return GroupEvent{accountId, groupId, GroupStateChanged{}};
        case MARMOT_GROUP_EVENT_KIND_LOCAL_GROUP_COPY_TERMINATED:
            return GroupEvent{accountId, groupId, GroupLeft{}};
        default:
            return std::nullopt;
        }
    }
    default:
        return std::nullopt;
    }
}

std::optional<std::string> logLine(const MarmotEvent& event) {
    auto group = [](const char* id) { return "group " + text(id).substr(0, 8) + ": "; };
    switch (event.tag) {
    case MARMOT_EVENT_GROUP_JOINED:
        return group(event.GROUP_JOINED.group_id_hex) + "joined";
    case MARMOT_EVENT_GROUP_STATE_UPDATED:
        return group(event.GROUP_STATE_UPDATED.group_id_hex) + "state updated";
    case MARMOT_EVENT_ACCOUNT_ERROR:
        return "account error: " + text(event.ACCOUNT_ERROR.message);
    case MARMOT_EVENT_EPOCH_STALL_ESCALATED: {
        const auto& stall = event.EPOCH_STALL_ESCALATED;
        return group(stall.group_id_hex) + "stuck at epoch " + std::to_string(stall.stalled_epoch) +
               " after " + std::to_string(stall.arms) + " backfills";
    }
    case MARMOT_EVENT_GROUP_CHANGE_SUPERSEDED: {
        const auto& lost = event.GROUP_CHANGE_SUPERSEDED;
        return group(lost.group_id_hex) + "its " + text(lost.kind) + " lost a race, " +
               text(lost.outcome) + ", " + text(lost.reason);
    }
    default:
        return std::nullopt;
    }
}

Error error(MarmotStatus status, const std::string& detail) {
    const std::string described = "Marmot C status " + std::to_string(static_cast<int>(status)) +
                                  (detail.empty() ? std::string() : ": " + detail);
    switch (status) {
    case MARMOT_STATUS_RUNTIME_BUSY:
        return Error(Error::Code::storageBusy, described);
    case MARMOT_STATUS_INVALID_IDENTITY:
    case MARMOT_STATUS_INVALID_HEX:
        return Error(Error::Code::invalidMemberReference, described);
    case MARMOT_STATUS_DUPLICATE_IDENTITY:
        return Error(Error::Code::accountAlreadyOnDevice, described);
    case MARMOT_STATUS_CHAT_PRESENTATION_NOT_READY:
    case MARMOT_STATUS_CONVERSATION_WINDOW_NOT_READY:
        return Error(Error::Code::notReady, described);
    default:
        return Error(Error::Code::other, described);
    }
}

}  // namespace kannu::mapping
