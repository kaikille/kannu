#include <gtest/gtest.h>

#include "mapping.h"

namespace kannu {
namespace {

char* c(const char* text) {
    return const_cast<char*>(text);
}

MarmotTimelineMessageRecord record(const char* direction = "received", std::uint64_t kind = 9) {
    MarmotTimelineMessageRecord record{};
    record.message_id_hex = c("m1");
    record.direction = c(direction);
    record.group_id_hex = c("g1");
    record.sender = c("alice");
    record.plaintext = c("hi");
    record.kind = kind;
    record.timeline_at = 1'800'000'000;
    return record;
}

MarmotGroupSystemEvent system(const char* type) {
    MarmotGroupSystemEvent event{};
    event.actor_display_name = c("Alice");
    event.subject_display_name = c("Bob");
    event.system_type = c(type);
    event.text = c("ignored");
    event.name = c("Sauna");
    return event;
}

TEST(Mapping, aReceivedTextKeepsItsSenderNameAndHasNoDeliveryState) {
    auto message = mapping::message(record(), {{"alice", "Alice"}});
    ASSERT_TRUE(message);
    EXPECT_EQ(message->content, MessageContent{std::string("hi")});
    EXPECT_EQ(message->senderName, "Alice");
    EXPECT_FALSE(message->isOwn);
    EXPECT_FALSE(message->delivery);
    EXPECT_EQ(message->sentAt, 1'800'000'000u);
}

TEST(Mapping, anOwnMessageIsPendingUntilARelayStoredIt) {
    auto pending = record("sent");
    EXPECT_EQ(mapping::message(pending, {})->delivery, Delivery::pending);

    auto stored = record("sent");
    stored.source_message_id_hex = c("e1");
    EXPECT_EQ(mapping::message(stored, {})->delivery, Delivery::sent);

    auto confirmed = record("sent");
    confirmed.recipient_confirmed = true;
    EXPECT_EQ(mapping::message(confirmed, {})->delivery, Delivery::sent);

    auto failed = record("sent");
    failed.invalidation_status = c("local_publish_failed");
    EXPECT_EQ(mapping::message(failed, {})->delivery, Delivery::failed);
}

TEST(Mapping, aMessageTheGroupWentOnWithoutIsLostAlsoOnceARelayTookIt) {
    for (const char* source : {static_cast<const char*>(nullptr), "e1"}) {
        for (const char* status : {"LosingBranch", "SupersededByBranchSelection", "something_new"}) {
            auto lost = record("sent");
            lost.source_message_id_hex = c(source);
            lost.invalidation_status = c(status);
            EXPECT_EQ(mapping::message(lost, {})->delivery, Delivery::lost) << status;
        }
    }
    auto stored = record("sent");
    stored.source_message_id_hex = c("e1");
    stored.invalidation_status = c("local_publish_failed");
    EXPECT_EQ(mapping::message(stored, {})->delivery, Delivery::lost);
    stored.recipient_confirmed = true;
    EXPECT_EQ(mapping::message(stored, {})->delivery, Delivery::sent);
}

TEST(Mapping, anAppDefinedEventIsNoChatMessage) {
    EXPECT_FALSE(mapping::message(record("received", 4810), {}));
}

TEST(Mapping, aDeletedTextShowsAsDeleted) {
    auto deleted = record();
    deleted.deleted = true;
    EXPECT_EQ(mapping::message(deleted, {})->content, MessageContent{DeletedMessage{}});
}

TEST(Mapping, aGroupNoticeIsShownWhateverItsKind) {
    auto added = system("member_added");
    auto notice = record("received", 4810);
    notice.group_system = &added;
    auto message = mapping::message(notice, {});
    ASSERT_TRUE(message);
    const auto* event = std::get_if<SystemEvent>(&message->content);
    ASSERT_NE(event, nullptr);
    EXPECT_EQ(*event, (SystemEvent{SystemEvent::Kind::memberAdded, "Alice", "Bob", "Sauna"}));

    for (auto [type, kind] : {std::pair{"member_removed", SystemEvent::Kind::memberRemoved},
                              std::pair{"member_left", SystemEvent::Kind::memberLeft},
                              std::pair{"group_renamed", SystemEvent::Kind::groupRenamed},
                              std::pair{"something_new", SystemEvent::Kind::other}}) {
        EXPECT_EQ(mapping::systemEvent(system(type)).kind, kind) << type;
    }
}

TEST(Mapping, aGroupChangeThatAMemberWroteIsNotShown) {
    auto claimed = system("member_removed");
    claimed.provenance = MARMOT_GROUP_SYSTEM_EVENT_PROVENANCE_MEMBER_AUTHORED;
    auto notice = record();
    notice.group_system = &claimed;
    EXPECT_FALSE(mapping::message(notice, {}));
    EXPECT_FALSE(mapping::content(9, "hi", false, &claimed));
}

TEST(Mapping, aGroupChangeThatWasTakenBackIsNotShown) {
    auto added = system("member_added");
    auto notice = record("received", 4810);
    notice.group_system = &added;
    ASSERT_TRUE(mapping::message(notice, {}));
    for (const char* status : {"LosingBranch", "SupersededByBranchSelection", "BeyondAnchor",
                               "local_publish_failed", "something_new"}) {
        notice.invalidation_status = c(status);
        EXPECT_FALSE(mapping::message(notice, {})) << status;
    }
    auto failed = record("sent");
    failed.invalidation_status = c("local_publish_failed");
    EXPECT_TRUE(mapping::message(failed, {}));
}

TEST(Mapping, aConversationNamesSendersAndSkipsAppDefinedEvents) {
    MarmotTimelineMessageRecord records[] = {record(), record("received", 4811), record("sent")};
    records[2].sender = c("bob");
    MarmotConversationMessage messages[3]{};
    for (int i = 0; i < 3; ++i) messages[i].timeline = records[i];
    MarmotConversationIdentity identities[2]{};
    identities[0].account_id_hex = c("alice");
    identities[0].display_name = c("Alice");
    identities[1].account_id_hex = c("bob");
    identities[1].display_name = c("Bob");

    MarmotConversationWindowSnapshot snapshot{};
    snapshot.messages = messages;
    snapshot.messages_len = 3;
    snapshot.identities = identities;
    snapshot.identities_len = 2;
    snapshot.header.selected.title.tag = MARMOT_PRESENTATION_TEXT_LITERAL;
    snapshot.header.selected.title.LITERAL.text = c("Sauna");
    snapshot.header.has_member_count = true;
    snapshot.header.member_count = 2;
    snapshot.header.capabilities.can_send = true;

    const MessageHistory::Rows rows = mapping::rows(snapshot);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows[0].position, (MessageHistory::Position{"m1", 1'800'000'000}));
    ASSERT_TRUE(rows[0].message && rows[2].message);
    EXPECT_FALSE(rows[1].message);
    EXPECT_EQ(rows[0].message->senderName, "Alice");
    EXPECT_EQ(rows[2].message->senderName, "Bob");
    EXPECT_TRUE(rows[2].message->isOwn);
    const Conversation conversation = mapping::conversation(snapshot);
    EXPECT_EQ(conversation.title, (ChatTitle{ChatTitle::Kind::named, "Sauna", std::nullopt}));
    EXPECT_EQ(conversation.memberCount, 2);
    EXPECT_TRUE(conversation.canSend);
    EXPECT_FALSE(conversation.canInvite);
    EXPECT_FALSE(conversation.isInvitation);
}

TEST(Mapping, titles) {
    MarmotPresentationText unnamed{};
    unnamed.tag = MARMOT_PRESENTATION_TEXT_UNNAMED_GROUP;
    EXPECT_EQ(mapping::title(unnamed),
              (ChatTitle{ChatTitle::Kind::unnamedGroup, "", std::nullopt}));
    unnamed.UNNAMED_GROUP.has_member_count = true;
    unnamed.UNNAMED_GROUP.member_count = 3;
    EXPECT_EQ(mapping::title(unnamed), (ChatTitle{ChatTitle::Kind::unnamedGroup, "", 3}));

    MarmotPresentationText unavailable{};
    unavailable.tag = MARMOT_PRESENTATION_TEXT_UNAVAILABLE_CONVERSATION;
    EXPECT_EQ(mapping::title(unavailable).kind, ChatTitle::Kind::unavailable);
}

TEST(Mapping, aChatRowPreviewsOnlyAMessageItDraws) {
    MarmotChatListMessagePreview last{};
    last.sender = c("me");
    last.sender_display_name = c("Me");
    last.plaintext = c("moi");
    last.kind = 9;
    last.timeline_at = 1'800'000'100;

    MarmotPresentedChatRow presented{};
    presented.row.group_id_hex = c("g1");
    presented.row.pending_confirmation = true;
    presented.row.unread_count = 4;
    presented.row.activity_sort_at = 1'800'000'200;
    presented.row.last_message = &last;
    presented.presentation.title.tag = MARMOT_PRESENTATION_TEXT_LITERAL;
    presented.presentation.title.LITERAL.text = c("Sauna");
    presented.preview.tag = MARMOT_SELECTED_CHAT_PREVIEW_MESSAGE;

    const Chat chat = mapping::chat(presented, "me");
    EXPECT_EQ(chat.id, "g1");
    EXPECT_TRUE(chat.isInvitation);
    EXPECT_EQ(chat.unreadCount, 4);
    EXPECT_EQ(chat.lastActivity, 1'800'000'200u);
    ASSERT_TRUE(chat.preview);
    EXPECT_TRUE(chat.preview->isOwn);
    EXPECT_EQ(chat.preview->content, MessageContent{std::string("moi")});
    EXPECT_EQ(chat.preview->senderName, "Me");
    EXPECT_FALSE(chat.draft);

    presented.preview.tag = MARMOT_SELECTED_CHAT_PREVIEW_DRAFT;
    presented.preview.DRAFT.draft.text = c("hei");
    EXPECT_EQ(mapping::chat(presented, "me").draft, "hei");
    EXPECT_EQ(mapping::chat(presented, "me").preview, chat.preview);
    presented.preview.tag = MARMOT_SELECTED_CHAT_PREVIEW_EMPTY;
    EXPECT_FALSE(mapping::chat(presented, "me").preview);
    presented.preview.tag = MARMOT_SELECTED_CHAT_PREVIEW_MESSAGE;
    last.kind = 4810;
    EXPECT_FALSE(mapping::chat(presented, "me").preview);
}

TEST(Mapping, aReceivedEventKeepsItsKindContentAndTags) {
    char* values[] = {c("t"), c("kannu-test")};
    MarmotMessageTag tag{values, 2};
    MarmotEvent event{};
    event.tag = MARMOT_EVENT_MESSAGE_RECEIVED;
    auto& received = event.MESSAGE_RECEIVED.received;
    received.account_id_hex = c("bob");
    received.message.message_id_hex = c("e1");
    received.message.group_id_hex = c("g1");
    received.message.sender = c("alice");
    received.message.plaintext = c("{\"v\":1}");
    received.message.kind = 4810;
    received.message.tags = &tag;
    received.message.tags_len = 1;
    received.message.recorded_at = 1'800'000'300;

    auto mapped = mapping::groupEvent(event);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(mapped->accountId, "bob");
    EXPECT_EQ(mapped->groupId, "g1");
    const auto* message = std::get_if<GroupMessage>(&mapped->payload);
    ASSERT_NE(message, nullptr);
    EXPECT_EQ(*message, (GroupMessage{"e1", "alice", 4810, "{\"v\":1}", {{"t", "kannu-test"}},
                                      1'800'000'300}));
}

TEST(Mapping, theRosterCountsTheDevicesOfEachAccount) {
    MarmotGroupMemberDetails members[2]{};
    members[0].member_id_hex = c("alice");
    members[0].device_count = 1;
    members[1].member_id_hex = c("bob");
    members[1].device_count = 3;
    MarmotGroupRoster roster{};
    roster.members = members;
    roster.members_len = 2;
    roster.epoch = 7;
    roster.self_membership = MARMOT_SELF_MEMBERSHIP_MEMBER;
    MarmotAppGroupRecord group{};
    EXPECT_EQ(mapping::roster(roster, group), (GroupRoster{true, 7, {{"alice", 1}, {"bob", 3}}}));
    // Invited, perhaps after a removal, and not accepted yet.
    group.pending_confirmation = true;
    EXPECT_FALSE(mapping::roster(roster, group).isThisDeviceIn);
    group.pending_confirmation = false;
    roster.self_membership = MARMOT_SELF_MEMBERSHIP_REMOVED;
    EXPECT_FALSE(mapping::roster(roster, group).isThisDeviceIn);
    // Marmot goes on counting the account as a member of a group that was disbanded.
    roster.self_membership = MARMOT_SELF_MEMBERSHIP_MEMBER;
    EXPECT_FALSE(mapping::roster(roster, group).isDisbanded);
    roster.lifecycle_state = MARMOT_GROUP_LIFECYCLE_STATE_DISBANDED;
    EXPECT_TRUE(mapping::roster(roster, group).isDisbanded);
    EXPECT_FALSE(mapping::roster(roster, group).isThisDeviceIn);
}

TEST(Mapping, storedGroupEventsKeepTheirOrderWithoutInvalidatedOnes) {
    char* values[] = {c("t"), c("kannu-test")};
    MarmotMessageTag tag{values, 2};
    MarmotAppMessageRecord rows[4]{};
    rows[0].direction = c("received");
    rows[0].message_id_hex = c("e1");
    rows[0].sender = c("alice");
    rows[0].plaintext = c("{\"v\":1}");
    rows[0].kind = 4840;
    rows[0].tags = &tag;
    rows[0].tags_len = 1;
    rows[0].recorded_at = 1'800'000'300;
    rows[1].message_id_hex = c("e2");
    rows[1].kind = 4840;
    rows[1].direction = c("sent");
    rows[1].has_source_epoch = true;
    rows[1].invalidated = true;
    rows[2].direction = c("sent");
    rows[2].has_source_epoch = true;
    rows[2].message_id_hex = c("e3");
    rows[2].sender = c("bob");
    rows[2].plaintext = c("{}");
    rows[2].kind = 4841;
    // Marmot still holds it back.
    rows[3] = rows[2];
    rows[3].message_id_hex = c("e4");
    rows[3].has_source_epoch = false;

    const MarmotAppMessageRecordList list{rows, 4};
    EXPECT_EQ(mapping::storedGroupEvents(list),
              (std::vector<StoredGroupEvent>{
                  {{"e1", "alice", 4840, "{\"v\":1}", {{"t", "kannu-test"}}, 1'800'000'300}, true},
                  {{"e3", "bob", 4841, "{}", {}, 0}, true},
                  {{"e4", "bob", 4841, "{}", {}, 0}, false}}));
}

TEST(Mapping, joinsAndStateChangesArriveAndOtherEventsDoNot) {
    MarmotEvent joined{};
    joined.tag = MARMOT_EVENT_GROUP_JOINED;
    joined.GROUP_JOINED.account_id_hex = c("bob");
    joined.GROUP_JOINED.group_id_hex = c("g1");
    EXPECT_EQ(mapping::groupEvent(joined), (GroupEvent{"bob", "g1", GroupJoined{}}));

    MarmotEvent changed{};
    changed.tag = MARMOT_EVENT_GROUP_STATE_UPDATED;
    changed.GROUP_STATE_UPDATED.account_id_hex = c("bob");
    changed.GROUP_STATE_UPDATED.group_id_hex = c("g1");
    EXPECT_EQ(mapping::groupEvent(changed), (GroupEvent{"bob", "g1", GroupStateChanged{}}));

    MarmotEvent other{};
    other.tag = MARMOT_EVENT_RELAY_HEALTH_CHANGED;
    EXPECT_FALSE(mapping::groupEvent(other));
}

TEST(Mapping, whatAnotherMemberChangedArrivesAndSoDoesTheEndOfTheGroupHere) {
    MarmotEvent event{};
    event.tag = MARMOT_EVENT_GROUP_EVENT;
    event.GROUP_EVENT.account_id_hex = c("bob");
    event.GROUP_EVENT.group_id_hex = c("g1");
    for (const auto kind :
         {MARMOT_GROUP_EVENT_KIND_EPOCH_CHANGED, MARMOT_GROUP_EVENT_KIND_GROUP_STATE_CHANGED,
          MARMOT_GROUP_EVENT_KIND_COMMIT_ROLLED_BACK,
          MARMOT_GROUP_EVENT_KIND_LOCAL_GROUP_COPY_RESTORED,
          MARMOT_GROUP_EVENT_KIND_APP_MESSAGE_INVALIDATED}) {
        event.GROUP_EVENT.event.tag = kind;
        EXPECT_EQ(mapping::groupEvent(event), (GroupEvent{"bob", "g1", GroupStateChanged{}}))
            << kind;
    }

    event.GROUP_EVENT.event.tag = MARMOT_GROUP_EVENT_KIND_LOCAL_GROUP_COPY_TERMINATED;
    EXPECT_EQ(mapping::groupEvent(event), (GroupEvent{"bob", "g1", GroupLeft{}}));

    event.GROUP_EVENT.event.tag = MARMOT_GROUP_EVENT_KIND_GROUP_STATE_CHANGED;
    event.GROUP_EVENT.event.GROUP_STATE_CHANGED.change = c("group_disbanded");
    EXPECT_EQ(mapping::groupEvent(event), (GroupEvent{"bob", "g1", GroupLeft{}}));
    event.GROUP_EVENT.event.GROUP_STATE_CHANGED.change = c("group_renamed");
    EXPECT_EQ(mapping::groupEvent(event), (GroupEvent{"bob", "g1", GroupStateChanged{}}));

    // A message comes as MESSAGE_RECEIVED too.
    event.GROUP_EVENT.event.tag = MARMOT_GROUP_EVENT_KIND_MESSAGE_RECEIVED;
    EXPECT_FALSE(mapping::groupEvent(event));
}

TEST(Mapping, theLogKeepsFaultsAndNeverAMessage) {
    MarmotEvent fault{};
    fault.tag = MARMOT_EVENT_ACCOUNT_ERROR;
    fault.ACCOUNT_ERROR.message = c("publish failed: send event timed out");
    EXPECT_EQ(mapping::logLine(fault), "account error: publish failed: send event timed out");

    MarmotEvent joined{};
    joined.tag = MARMOT_EVENT_GROUP_JOINED;
    joined.GROUP_JOINED.group_id_hex = c("0123456789abcdef");
    EXPECT_EQ(mapping::logLine(joined), "group 01234567: joined");

    MarmotEvent received{};
    received.tag = MARMOT_EVENT_MESSAGE_RECEIVED;
    received.MESSAGE_RECEIVED.received.message.plaintext = c("secret words");
    EXPECT_FALSE(mapping::logLine(received));
}

TEST(Mapping, memberOutcomes) {
    using Status = MemberOutcome::Status;
    const std::pair<MarmotMemberResolutionStatus, Status> cases[] = {
        {MARMOT_MEMBER_RESOLUTION_STATUS_SELECTED, Status::added},
        {MARMOT_MEMBER_RESOLUTION_STATUS_MISSING_KEY_PACKAGE, Status::notReachable},
        {MARMOT_MEMBER_RESOLUTION_STATUS_INVALID_KEY_PACKAGE, Status::notReachable},
        {MARMOT_MEMBER_RESOLUTION_STATUS_OBSOLETE_KEY_PACKAGE, Status::needsAppUpdate},
        {MARMOT_MEMBER_RESOLUTION_STATUS_INCOMPATIBLE_KEY_PACKAGE, Status::needsAppUpdate},
        {MARMOT_MEMBER_RESOLUTION_STATUS_MISSING_INBOX_ROUTE, Status::noInboxRelay},
        {MARMOT_MEMBER_RESOLUTION_STATUS_INCOMPLETE, Status::lookupIncomplete},
    };
    for (auto [status, expected] : cases) {
        MarmotMemberResolutionOutcome outcome{c("bob"), status, 1};
        EXPECT_EQ(mapping::outcome(outcome), (MemberOutcome{"bob", expected}));
    }
}

TEST(Mapping, setupStates) {
    EXPECT_EQ(mapping::setupState(MARMOT_ACCOUNT_SETUP_READINESS_NETWORK_READY),
              AccountSetupState::networkReady);
    EXPECT_EQ(mapping::setupState(MARMOT_ACCOUNT_SETUP_READINESS_PUBLISHING),
              AccountSetupState::publishing);
    EXPECT_EQ(mapping::setupState(MARMOT_ACCOUNT_SETUP_READINESS_RECOVERY_REQUIRED),
              AccountSetupState::recoveryRequired);
}

TEST(Mapping, errorsTheAppHasWordsFor) {
    EXPECT_EQ(mapping::error(MARMOT_STATUS_RUNTIME_BUSY, "").code(), Error::Code::storageBusy);
    EXPECT_EQ(mapping::error(MARMOT_STATUS_INVALID_HEX, "").code(),
              Error::Code::invalidMemberReference);
    EXPECT_EQ(mapping::error(MARMOT_STATUS_DUPLICATE_IDENTITY, "").code(),
              Error::Code::accountAlreadyOnDevice);
    EXPECT_EQ(mapping::error(MARMOT_STATUS_CONVERSATION_WINDOW_NOT_READY, "").code(),
              Error::Code::notReady);
    const Error other = mapping::error(MARMOT_STATUS_PUBLISH, "send event timed out");
    EXPECT_EQ(other.code(), Error::Code::other);
    EXPECT_STREQ(other.what(), "Marmot C status 16: send event timed out");
}

MarmotOnboardingStepState onboardingStep(MarmotOnboardingStep step, MarmotOnboardingStatus status,
                                         std::vector<MarmotOnboardingAction>& actions,
                                         std::vector<MarmotOnboardingFinding>& findings) {
    MarmotOnboardingStepState state{};
    state.step = step;
    state.status = status;
    state.actions = actions.data();
    state.actions_len = actions.size();
    state.findings = findings.data();
    state.findings_len = findings.size();
    return state;
}

std::vector<MarmotOnboardingFinding> findings(std::vector<MarmotOnboardingIssue> issues) {
    std::vector<MarmotOnboardingFinding> result;
    for (auto issue : issues) {
        MarmotOnboardingFinding finding{};
        finding.issue = issue;
        result.push_back(finding);
    }
    return result;
}

TEST(Mapping, signInOffersOnlyTheActionsKannuBuilt) {
    using Progress = SignInProgress;
    std::vector<MarmotOnboardingAction> none;
    std::vector<MarmotOnboardingAction> relayActions{MARMOT_ONBOARDING_ACTION_USE_RECOMMENDED_RELAYS,
                                                     MARMOT_ONBOARDING_ACTION_EDIT_RELAYS,
                                                     MARMOT_ONBOARDING_ACTION_RETRY};
    std::vector<MarmotOnboardingAction> noticeActions{MARMOT_ONBOARDING_ACTION_CONTINUE_ANYWAY,
                                                      MARMOT_ONBOARDING_ACTION_CANCEL_ONBOARDING};
    std::vector<MarmotOnboardingAction> retry{MARMOT_ONBOARDING_ACTION_RETRY};
    auto noFindings = findings({});
    auto relayFindings =
        findings({MARMOT_ONBOARDING_ISSUE_MISSING, MARMOT_ONBOARDING_ISSUE_MISSING,
                  MARMOT_ONBOARDING_ISSUE_INSPECTION_COMPLETED});
    auto keyFindings =
        findings({MARMOT_ONBOARDING_ISSUE_TIMED_OUT, MARMOT_ONBOARDING_ISSUE_RATE_LIMITED});
    MarmotOnboardingStepState steps[] = {
        onboardingStep(MARMOT_ONBOARDING_STEP_PROFILE, MARMOT_ONBOARDING_STATUS_PASSED, none,
                       noFindings),
        onboardingStep(MARMOT_ONBOARDING_STEP_RELAYS, MARMOT_ONBOARDING_STATUS_NEEDS_INPUT,
                       relayActions, relayFindings),
        onboardingStep(MARMOT_ONBOARDING_STEP_SINGLE_DEVICE, MARMOT_ONBOARDING_STATUS_NEEDS_INPUT,
                       noticeActions, noFindings),
        onboardingStep(MARMOT_ONBOARDING_STEP_KEY_PACKAGE,
                       MARMOT_ONBOARDING_STATUS_RETRYABLE_FAILURE, retry, keyFindings),
    };
    MarmotOnboardingSnapshot snapshot{};
    snapshot.account_id_hex = c("a");
    snapshot.revision = 7;
    snapshot.steps = steps;
    snapshot.steps_len = 4;

    const Progress progress = mapping::signIn(snapshot);
    EXPECT_EQ(progress.revision, 7u);
    EXPECT_TRUE(progress.needsUser());
    ASSERT_EQ(progress.steps.size(), 4u);
    EXPECT_EQ(progress.steps[0].kind, Progress::StepKind::profile);
    EXPECT_EQ(progress.steps[1].kind, Progress::StepKind::relays);
    EXPECT_EQ(progress.steps[2].kind, Progress::StepKind::deviceNotice);
    EXPECT_EQ(progress.steps[3].kind, Progress::StepKind::keyPackage);
    EXPECT_EQ(progress.steps[1].actions,
              (std::vector{Progress::Action::useRecommendedRelays, Progress::Action::retry}));
    EXPECT_EQ(progress.steps[1].problems, std::vector{Progress::Problem::missing});
    EXPECT_EQ(progress.steps[2].actions, std::vector{Progress::Action::continueAnyway});
    EXPECT_EQ(progress.steps[3].status, Progress::Status::failed);
    EXPECT_EQ(progress.steps[3].problems,
              (std::vector{Progress::Problem::unreachable, Progress::Problem::refused}));
}

TEST(Mapping, aSignInBeingCancelledIsNotReady) {
    MarmotOnboardingSnapshot snapshot{};
    snapshot.account_id_hex = c("a");
    snapshot.revision = 1;
    snapshot.ready = true;
    snapshot.cancellation_pending = true;
    EXPECT_FALSE(mapping::signIn(snapshot).isReady);
    snapshot.cancellation_pending = false;
    EXPECT_TRUE(mapping::signIn(snapshot).isReady);
}

TEST(Mapping, aRelayProposalListsEachRelayOnce) {
    char* read[] = {c("wss://a"), c("wss://b")};
    char* write[] = {c("wss://b"), c("wss://c")};
    MarmotOnboardingRepairProposal proposal{};
    proposal.step = MARMOT_ONBOARDING_STEP_RELAYS;
    proposal.revision = 2;
    proposal.read_relays = read;
    proposal.read_relays_len = 2;
    proposal.write_relays = write;
    proposal.write_relays_len = 2;
    proposal.inconclusive = true;
    MarmotOnboardingSnapshot snapshot{};
    snapshot.account_id_hex = c("a");
    snapshot.revision = 2;
    snapshot.proposal = &proposal;

    const auto mapped = mapping::signIn(snapshot).proposal;
    ASSERT_TRUE(mapped);
    EXPECT_EQ(mapped->relays, (std::vector<std::string>{"wss://a", "wss://b", "wss://c"}));
    EXPECT_TRUE(mapped->isInconclusive);
}

TEST(Mapping, theDeviceNoticeSaysWhatTheSearchFound) {
    MarmotOnboardingSingleDeviceNotice notice{};
    notice.discovery = MARMOT_ONBOARDING_DEVICE_DISCOVERY_OTHER_INSTALLATION_POSSIBLE;
    MarmotOnboardingSnapshot snapshot{};
    snapshot.account_id_hex = c("a");
    snapshot.single_device_notice = &notice;
    EXPECT_EQ(mapping::signIn(snapshot).otherDevices, SignInProgress::OtherDevices::possible);
    snapshot.single_device_notice = nullptr;
    EXPECT_FALSE(mapping::signIn(snapshot).otherDevices);
}

MarmotGroupMemberDetails member(bool isSelf, bool isAdmin, std::uint32_t devices = 1) {
    MarmotGroupMemberDetails member{};
    member.is_self = isSelf;
    member.is_admin = isAdmin;
    member.device_count = devices;
    return member;
}

mapping::GroupPlace placeAmong(std::vector<MarmotGroupMemberDetails> members) {
    MarmotGroupDetails details{};
    details.members = members.data();
    details.members_len = members.size();
    return mapping::place(details);
}

TEST(Mapping, theOnlyAdminIsTheOneWhoLeavesOthersWithoutOne) {
    EXPECT_TRUE(placeAmong({member(true, true), member(false, false)}).isOnlyAdmin);
    EXPECT_FALSE(placeAmong({member(true, true), member(false, true)}).isOnlyAdmin);
    EXPECT_FALSE(placeAmong({member(true, false), member(false, true)}).isOnlyAdmin);
    // Another device of the account goes on as the admin, but the person may have lost it.
    EXPECT_TRUE(placeAmong({member(true, true, 2), member(false, false)}).isOnlyAdmin);
    // Nobody is left behind in a group of one.
    EXPECT_FALSE(placeAmong({member(true, true)}).isOnlyAdmin);
}

TEST(Mapping, aSignOutCountsTheGroupsThatOthersStillSee) {
    std::vector<MarmotGroupLeaveFailure> failures;
    for (const char* id : {"alone", "others", "unread", "second device"})
        failures.push_back({c(id), c("queued")});
    MarmotWipeOutcome outcome{};
    outcome.group_leave_failures = failures.data();
    outcome.group_leave_failures_len = failures.size();
    outcome.local_cleanup.completed = true;
    const std::map<std::string, mapping::GroupPlace> places{
        {"alone", {false, false, false}},
        {"others", {true, true, false}},
        {"second device", {true, false, true}},
        {"left", {true, false, false}}};
    EXPECT_EQ(mapping::signOut(outcome, places), (SignOutResult{2, 1, false, false, true, false}));

    MarmotRelayFailure keyPackage{};
    outcome.group_leave_failures_len = 0;
    outcome.key_package_failures = &keyPackage;
    outcome.key_package_failures_len = 1;
    EXPECT_EQ(mapping::signOut(outcome, places), (SignOutResult{0, 0, true, false, true, false}));
    outcome.key_package_failures_len = 0;
    outcome.siblings_not_reached = true;
    EXPECT_EQ(mapping::signOut(outcome, places), (SignOutResult{0, 0, false, true, true, false}));
    outcome.siblings_not_reached = false;
    outcome.local_cleanup.completed = false;
    EXPECT_EQ(mapping::signOut(outcome, places), (SignOutResult{0, 0, false, false, false, false}));
    outcome.local_cleanup.completed = true;
    EXPECT_TRUE(mapping::signOut(outcome, places).isComplete());
}

TEST(Mapping, aSignOutThatNoRelayHeardLeavesTheGroupsUnsure) {
    MarmotWipeOutcome outcome{};
    outcome.local_cleanup.completed = true;
    SignOutResult unsure;
    unsure.areGroupsUnsure = true;
    outcome.groups_left = 3;
    EXPECT_EQ(mapping::signOut(outcome, {}), unsure);
    outcome.key_packages_deleted = 1;
    EXPECT_TRUE(mapping::signOut(outcome, {}).isComplete());
    // With no group there is nothing to be unsure of.
    outcome.groups_left = 0;
    outcome.key_packages_deleted = 0;
    EXPECT_TRUE(mapping::signOut(outcome, {}).isComplete());

    MarmotGroupLeaveFailure unread{c(""), c("group discovery failed")};
    outcome.group_leave_failures = &unread;
    outcome.group_leave_failures_len = 1;
    EXPECT_EQ(mapping::signOut(outcome, {}), unsure);
}

TEST(Mapping, everyActionStandsForACommandOnItsStep) {
    using Progress = SignInProgress;
    using Kind = SignInCommand::Kind;
    const auto relays = Progress::StepKind::relays;
    EXPECT_EQ(SignInCommand::forAction(Progress::Action::retry, relays),
              (SignInCommand{Kind::retry, relays}));
    EXPECT_EQ(SignInCommand::forAction(Progress::Action::continueWithout, relays),
              (SignInCommand{Kind::continueWithout, relays}));
    EXPECT_EQ(SignInCommand::forAction(Progress::Action::useRecommendedRelays, relays),
              (SignInCommand{Kind::useRecommendedRelays, relays}));
    EXPECT_EQ(SignInCommand::forAction(Progress::Action::continueAnyway, relays).kind,
              Kind::acknowledgeDeviceNotice);
    for (int kind = 0; kind <= int(Progress::StepKind::keyPackage); ++kind) {
        const auto step = static_cast<Progress::StepKind>(kind);
        EXPECT_EQ(mapping::stepKind(mapping::marmotStep(step)), step);
    }
}

}  // namespace
}  // namespace kannu
