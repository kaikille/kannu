package app.kannu.core.client

import app.kannu.core.models.ChatMessage
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupRoster
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import dev.ipf.marmotkit.AppMessageRecordFfi
import dev.ipf.marmotkit.ChatListDraftPreviewFfi
import dev.ipf.marmotkit.DeletionSourceFfi
import dev.ipf.marmotkit.GroupEventKindFfi
import dev.ipf.marmotkit.GroupLeaveFailureFfi
import dev.ipf.marmotkit.GroupLifecycleStateFfi
import dev.ipf.marmotkit.GroupMemberDetailsFfi
import dev.ipf.marmotkit.GroupRosterFfi
import dev.ipf.marmotkit.GroupSystemEventFfi
import dev.ipf.marmotkit.GroupSystemEventProvenanceFfi
import dev.ipf.marmotkit.LocalCleanupReportFfi
import dev.ipf.marmotkit.MarkdownDocumentFfi
import dev.ipf.marmotkit.MarmotEventFfi
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.MemberResolutionOutcomeFfi
import dev.ipf.marmotkit.MemberResolutionStatusFfi
import dev.ipf.marmotkit.MessageTagFfi
import dev.ipf.marmotkit.OnboardingActionFfi
import dev.ipf.marmotkit.OnboardingCheckOutcomeFfi
import dev.ipf.marmotkit.OnboardingCheckPurposeFfi
import dev.ipf.marmotkit.OnboardingFindingContextFfi
import dev.ipf.marmotkit.OnboardingFindingFfi
import dev.ipf.marmotkit.OnboardingIssueFfi
import dev.ipf.marmotkit.OnboardingRelayCapabilityFfi
import dev.ipf.marmotkit.OnboardingRepairProposalFfi
import dev.ipf.marmotkit.OnboardingSnapshotFfi
import dev.ipf.marmotkit.OnboardingStatusFfi
import dev.ipf.marmotkit.OnboardingStepFfi
import dev.ipf.marmotkit.OnboardingStepStateFfi
import dev.ipf.marmotkit.ReceivedMessageFfi
import dev.ipf.marmotkit.RelayFailureFfi
import dev.ipf.marmotkit.RuntimeMessageReceivedFfi
import dev.ipf.marmotkit.SelectedChatPreviewFfi
import dev.ipf.marmotkit.SelfMembershipFfi
import dev.ipf.marmotkit.TimelineMessageRecordFfi
import dev.ipf.marmotkit.TimelineReactionSummaryFfi
import dev.ipf.marmotkit.WipeOutcomeFfi
import java.time.Instant
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

private val noMarkdown = MarkdownDocumentFfi(emptyList(), truncated = false, blankLinesBefore = ByteArray(0))

internal fun record(
    kind: ULong = 9u, direction: String = "received", text: String = "hi", source: String? = null,
    system: GroupSystemEventFfi? = null, deleted: Boolean = false, invalidation: String? = null,
    confirmed: Boolean = false, id: String = "m1", timelineAt: ULong = 1_800_000_000u,
) = TimelineMessageRecordFfi(
    clientToken = null, hasReports = false, poll = null, messageIdHex = id, sourceMessageIdHex = source,
    sourceEpoch = null, retentionSeconds = null, retentionExpiresAt = null, direction = direction,
    groupIdHex = "g1", sender = "alice", plaintext = text, contentTokens = noMarkdown, kind = kind,
    tags = emptyList(), sticker = null, timelineAt = timelineAt, receivedAt = 1_800_000_001u,
    replyToMessageIdHex = null, replyPreview = null, thread = null, mediaJson = null, media = emptyList(),
    groupSystem = system, agentItem = null, agentItemFirstEventMissing = false,
    reactions = TimelineReactionSummaryFfi(emptyList(), emptyList()), edit = null, deleted = deleted,
    deletionSource = DeletionSourceFfi.UNKNOWN, deletedByMessageIdHex = null, invalidationStatus = invalidation,
    recipientConfirmed = confirmed, importedFrom = null, historyImportProvenance = null,
)

private fun system(
    type: String, provenance: GroupSystemEventProvenanceFfi = GroupSystemEventProvenanceFfi.AUTHENTICATED_GROUP_STATE,
) = GroupSystemEventFfi(
    provenance = provenance, actorDisplayName = "Alice",
    subjectDisplayName = "Bob", systemType = type, text = "ignored", actorAccountIdHex = null,
    subjectAccountIdHex = null, name = "Sauna", oldName = null, oldRetentionSeconds = null,
    newRetentionSeconds = null,
)

private fun step(
    step: OnboardingStepFfi, status: OnboardingStatusFfi, actions: List<OnboardingActionFfi> = emptyList(),
    issues: List<OnboardingIssueFfi> = emptyList(),
) = OnboardingStepStateFfi(
    step, status,
    issues.map {
        OnboardingFindingFfi(
            it, endpoint = null, context = OnboardingFindingContextFfi.UNKNOWN,
            purpose = OnboardingCheckPurposeFfi.UNKNOWN, outcome = OnboardingCheckOutcomeFfi.UNKNOWN,
            declaredCapability = OnboardingRelayCapabilityFfi.NONE, actions = emptyList(),
            observedRevision = null)
    },
    actions, checkedAt = null,
)

private fun snapshot(
    ready: Boolean = false, steps: List<OnboardingStepStateFfi> = emptyList(),
    proposal: OnboardingRepairProposalFfi? = null, cancelling: Boolean = false,
) = OnboardingSnapshotFfi(
    accountIdHex = "a", recoveryEpoch = null, revision = 7u, ready = ready, steps = steps,
    proposal = proposal, singleDeviceNotice = null, cancellationPending = cancelling,
)

class MappingTests {
    @Test fun aReceivedTextMessageKeepsItsSenderNameAndHasNoDeliveryState() {
        val message = Mapping.message(record(), mapOf("alice" to "Alice"))!!
        assertEquals(ChatMessage.Content.Text("hi"), message.content)
        assertEquals("Alice", message.senderName)
        assertFalse(message.isOwn)
        assertNull(message.delivery)
        assertEquals(Instant.ofEpochSecond(1_800_000_000), message.sentAt)
    }

    /** The sender picks the time, and Java has no date for the largest number. */
    @Test fun aTimePastTheYear9999BecomesItsLastSecond() {
        assertEquals(Instant.parse("9999-12-31T23:59:59Z"), Mapping.date(ULong.MAX_VALUE))
    }

    @Test fun aRowTheChatDoesNotDrawKeepsItsPlace() {
        val row = Mapping.row(record(kind = 1210u), emptyMap())
        assertEquals(MessageHistory.Position("m1", 1_800_000_000u), row.position)
        assertNull(row.message)
    }

    @Test fun olderRowsAreAskedForFromAPositionAndTheLastOneWithout() {
        fun asked(span: MessageHistory.Span) = Mapping.query("g1", span, pageSize = 200u).run {
            listOf(groupIdHex, before, beforeMessageId, after, afterMessageId, limit)
        }
        val position = MessageHistory.Position("m1", 7u)
        assertEquals(listOf("g1", 7uL, "m1", null, null, 200u), asked(MessageHistory.Span.Before(position)))
        assertEquals(listOf("g1", null, null, 7uL, "m1", 200u), asked(MessageHistory.Span.After(position)))
        assertEquals(
            listOf("g1", 7uL, "m1", null, null, 1u), asked(MessageHistory.Span.Before(position, isNearest = true)))
        assertEquals(
            listOf("g1", null, null, 7uL, "m1", 1u), asked(MessageHistory.Span.After(position, isNearest = true)))
        assertEquals(listOf("g1", null, null, null, null, 1u), asked(MessageHistory.Span.Last))
    }

    @Test fun anOwnMessageIsPendingUntilARelayStoredIt() {
        val pending = Mapping.message(record(direction = "sent"), emptyMap())!!
        assertTrue(pending.isOwn)
        assertEquals(ChatMessage.Delivery.Pending, pending.delivery)
        val stored = Mapping.message(record(direction = "sent", source = "e1"), emptyMap())!!
        assertEquals(ChatMessage.Delivery.Sent, stored.delivery)
    }

    @Test fun aFailedSendAPeerReactedToCountsAsSent() {
        assertEquals(
            ChatMessage.Delivery.Failed, Mapping.delivery(record(invalidation = "local_publish_failed")))
        assertEquals(
            ChatMessage.Delivery.Sent,
            Mapping.delivery(record(invalidation = "local_publish_failed", confirmed = true)))
    }

    @Test fun aMessageTheGroupWentOnWithoutIsLostAlsoOnceARelayTookIt() {
        for (source in listOf(null, "e1")) {
            for (status in listOf("LosingBranch", "SupersededByBranchSelection", "something_new")) {
                assertEquals(
                    status, ChatMessage.Delivery.Lost, Mapping.delivery(record(source = source, invalidation = status)))
            }
        }
        assertEquals(
            ChatMessage.Delivery.Lost,
            Mapping.delivery(record(source = "e1", invalidation = "local_publish_failed")))
    }

    @Test fun aChangeOfTheGroupThatAMemberWroteIsNotAChatRow() {
        val claimed = system("member_removed", GroupSystemEventProvenanceFfi.MEMBER_AUTHORED)
        assertNull(Mapping.message(record(system = claimed), emptyMap()))
    }

    @Test fun anAppDefinedEventIsNotAChatRow() {
        assertNull(Mapping.message(record(kind = 30_555u, text = "call key"), emptyMap()))
    }

    @Test fun aDeletedMessageShowsNoText() {
        val message = Mapping.message(record(text = "secret", deleted = true), emptyMap())
        assertEquals(ChatMessage.Content.Deleted, message?.content)
    }

    @Test fun systemRowsCarryTypedEventsNotMarmotKitsEnglishText() {
        val added = Mapping.message(record(kind = 1210u, system = system("member_added")), emptyMap())
        assertEquals(
            ChatMessage.Content.System(
                ChatMessage.SystemEvent(ChatMessage.SystemEvent.Kind.MemberAdded, "Alice", "Bob", "Sauna")),
            added?.content)
        assertEquals(ChatMessage.SystemEvent.Kind.Other, Mapping.systemEvent(system("something_new")).kind)
    }

    @Test fun aChangeOfTheGroupThatMarmotTookBackIsNotAChatRow() {
        for (status in listOf("SupersededByBranchSelection", "Invalidated", "local_publish_failed")) {
            val row = record(
                kind = 1210u, direction = "system", system = system("member_added"), invalidation = status)
            assertNull(status, Mapping.message(row, emptyMap()))
        }
        val failed = Mapping.message(record(direction = "sent", invalidation = "local_publish_failed"), emptyMap())
        assertEquals(ChatMessage.Content.Text("hi"), failed?.content)
        assertEquals(ChatMessage.Delivery.Failed, failed?.delivery)
    }

    @Test fun memberOutcomesFoldMarmotKitsReasons() {
        fun status(status: MemberResolutionStatusFfi) =
            Mapping.outcome(MemberResolutionOutcomeFfi("a", status, 0u)).status
        assertEquals(MemberOutcome.Status.Added, status(MemberResolutionStatusFfi.SELECTED))
        assertEquals(MemberOutcome.Status.NotReachable, status(MemberResolutionStatusFfi.MISSING_KEY_PACKAGE))
        assertEquals(MemberOutcome.Status.NeedsAppUpdate, status(MemberResolutionStatusFfi.OBSOLETE_KEY_PACKAGE))
        assertEquals(
            MemberOutcome.Status.NeedsAppUpdate, status(MemberResolutionStatusFfi.INCOMPATIBLE_KEY_PACKAGE))
        assertEquals(MemberOutcome.Status.NoInboxRelay, status(MemberResolutionStatusFfi.MISSING_INBOX_ROUTE))
        assertEquals(MemberOutcome.Status.LookupIncomplete, status(MemberResolutionStatusFfi.INCOMPLETE))
    }

    @Test fun theChatListShowsADraft() {
        val written = ChatListDraftPreviewFfi("hei", textTruncated = false, attachmentCount = 0u, attachmentKind = null)
        assertEquals("hei", Mapping.draft(SelectedChatPreviewFfi.Draft(written)))
        assertNull(Mapping.draft(SelectedChatPreviewFfi.Message))
    }

    @Test fun incomingEventsOfAnyKindReachTheGroupEventStream() {
        val received = ReceivedMessageFfi(
            messageIdHex = "m9", groupIdHex = "g1", sender = "bob", senderDisplayName = null,
            plaintext = "{\"k\":1}", contentTokens = noMarkdown, kind = 30_555u,
            tags = listOf(MessageTagFfi(listOf("call", "c1"))), sticker = null, sourceEpoch = 3u,
            retentionSeconds = null, retentionExpiresAt = null, recordedAt = 1_800_000_000u,
            receivedAt = 1_800_000_002u)
        val event = Mapping.groupEvent(
            MarmotEventFfi.MessageReceived(RuntimeMessageReceivedFfi("me", "me", received)))!!
        assertEquals("me", event.accountId)
        assertEquals("g1", event.groupId)
        val message = (event.payload as GroupEvent.Payload.Message).message
        assertEquals(30_555, message.kind)
        assertEquals("{\"k\":1}", message.content)
        assertEquals(listOf(listOf("call", "c1")), message.tags)
        assertNull(Mapping.groupEvent(MarmotEventFfi.RelayHealthChanged("me", "me")))
    }

    @Test fun whatAnotherMemberChangedArrivesAndSoDoesTheEndOfTheGroupHere() {
        fun event(kind: GroupEventKindFfi) = Mapping.groupEvent(MarmotEventFfi.GroupEvent("me", "me", "g1", kind))
        for (kind in listOf(
            GroupEventKindFfi.EpochChanged(3u, 4u),
            GroupEventKindFfi.GroupStateChanged(4u, "alice", "member_removed", "c1"),
            GroupEventKindFfi.CommitRolledBack("c1"),
            GroupEventKindFfi.LocalGroupCopyRestored,
        )) assertEquals(GroupEvent("me", "g1", GroupEvent.Payload.StateChanged), event(kind))
        for (kind in listOf(
            GroupEventKindFfi.LocalGroupCopyTerminated(voluntary = false),
            GroupEventKindFfi.GroupStateChanged(4u, "alice", "group_disbanded", "c1"),
        )) assertEquals(GroupEvent("me", "g1", GroupEvent.Payload.Left), event(kind))
        // A message comes as MessageReceived too.
        assertNull(event(GroupEventKindFfi.MessageReceived("bob", 4u)))
    }

    @Test fun signInOffersOnlyTheActionsKannuBuilt() {
        val progress = Mapping.signIn(
            snapshot(
                steps = listOf(
                    step(OnboardingStepFfi.PROFILE, OnboardingStatusFfi.PASSED),
                    step(
                        OnboardingStepFfi.RELAYS, OnboardingStatusFfi.NEEDS_INPUT,
                        listOf(
                            OnboardingActionFfi.USE_RECOMMENDED_RELAYS, OnboardingActionFfi.EDIT_RELAYS,
                            OnboardingActionFfi.RETRY),
                        listOf(
                            OnboardingIssueFfi.MISSING, OnboardingIssueFfi.MISSING,
                            OnboardingIssueFfi.INSPECTION_COMPLETED)),
                    step(
                        OnboardingStepFfi.SINGLE_DEVICE, OnboardingStatusFfi.NEEDS_INPUT,
                        listOf(OnboardingActionFfi.CONTINUE_ANYWAY, OnboardingActionFfi.CANCEL_ONBOARDING)),
                    step(
                        OnboardingStepFfi.KEY_PACKAGE, OnboardingStatusFfi.RETRYABLE_FAILURE,
                        listOf(OnboardingActionFfi.RETRY),
                        listOf(OnboardingIssueFfi.TIMED_OUT, OnboardingIssueFfi.RATE_LIMITED)))))
        assertEquals(7uL, progress.revision)
        assertTrue(progress.needsUser)
        assertEquals(
            listOf(
                SignInProgress.StepKind.Profile, SignInProgress.StepKind.Relays,
                SignInProgress.StepKind.DeviceNotice, SignInProgress.StepKind.KeyPackage),
            progress.steps.map { it.kind })
        assertEquals(
            listOf(SignInProgress.Action.UseRecommendedRelays, SignInProgress.Action.Retry),
            progress.steps[1].actions)
        assertEquals(listOf(SignInProgress.Problem.Missing), progress.steps[1].problems)
        assertEquals(listOf(SignInProgress.Action.ContinueAnyway), progress.steps[2].actions)
        assertEquals(SignInProgress.Status.Failed, progress.steps[3].status)
        assertEquals(
            listOf(SignInProgress.Problem.Unreachable, SignInProgress.Problem.Refused),
            progress.steps[3].problems)
    }

    @Test fun aSignInBeingCancelledIsNotReady() {
        assertFalse(Mapping.signIn(snapshot(ready = true, cancelling = true)).isReady)
        assertTrue(Mapping.signIn(snapshot(ready = true)).isReady)
    }

    @Test fun aRelayProposalListsEachRelayOnce() {
        val proposal = OnboardingRepairProposalFfi(
            step = OnboardingStepFfi.RELAYS, revision = 2u, previousEventId = null,
            readRelays = listOf("wss://a", "wss://b"), writeRelays = listOf("wss://b", "wss://c"),
            profile = null, follows = null, relayRepair = null, inconclusive = true)
        val mapped = Mapping.signIn(snapshot(proposal = proposal)).proposal
        assertEquals(listOf("wss://a", "wss://b", "wss://c"), mapped?.relays)
        assertEquals(true, mapped?.isInconclusive)
    }

    @Test fun aSignOutReportsWhatItLeftBehind() {
        val outcome = WipeOutcomeFfi(
            groupsLeft = 1u, groupLeaveFailures = listOf(GroupLeaveFailureFfi("g2", "offline")),
            keyPackagesDeleted = 1u, keyPackageFailures = emptyList(),
            localCleanup = LocalCleanupReportFfi(completed = true, reason = null), groupsLeftToSiblings = 0u,
            siblingsNotReached = false)
        assertEquals(SignOutResult(groupsNotLeft = 1), Mapping.signOut(outcome, emptyMap()))
        val refused = outcome.copy(keyPackageFailures = listOf(RelayFailureFfi("e1", "refused")))
        assertTrue(Mapping.signOut(refused, emptyMap()).isKeyPackageLeft)
        assertTrue(Mapping.signOut(outcome.copy(siblingsNotReached = true), emptyMap()).areDevicesNotReached)
        val kept = outcome.copy(localCleanup = LocalCleanupReportFfi(completed = false, reason = "busy"))
        assertFalse(Mapping.signOut(kept, emptyMap()).isRemoved)
    }

    @Test fun chatsMarmotKitCannotVouchForAreUnsure() {
        val outcome = WipeOutcomeFfi(
            groupsLeft = 2u, groupLeaveFailures = emptyList(), keyPackagesDeleted = 1u,
            keyPackageFailures = emptyList(),
            localCleanup = LocalCleanupReportFfi(completed = true, reason = null), groupsLeftToSiblings = 0u,
            siblingsNotReached = false)
        assertEquals(SignOutResult(), Mapping.signOut(outcome, emptyMap()))
        val offline = outcome.copy(
            keyPackagesDeleted = 0u, keyPackageFailures = listOf(RelayFailureFfi("e1", "no relay")))
        assertEquals(
            SignOutResult(isKeyPackageLeft = true, areGroupsUnsure = true), Mapping.signOut(offline, emptyMap()))
        assertEquals(
            SignOutResult(isKeyPackageLeft = true), Mapping.signOut(offline.copy(groupsLeft = 0u), emptyMap()))
        val unread = outcome.copy(
            groupsLeft = 0u, groupLeaveFailures = listOf(GroupLeaveFailureFfi("", "group discovery failed")))
        assertEquals(SignOutResult(areGroupsUnsure = true), Mapping.signOut(unread, emptyMap()))
    }

    @Test fun aChatNotLeftCountsByWhoIsInIt() {
        val outcome = WipeOutcomeFfi(
            groupsLeft = 0u, groupLeaveFailures = listOf("alone", "others", "both").map { GroupLeaveFailureFfi(it, "no") },
            keyPackagesDeleted = 1u, keyPackageFailures = emptyList(),
            localCleanup = LocalCleanupReportFfi(completed = true, reason = null), groupsLeftToSiblings = 0u,
            siblingsNotReached = false)
        val me = member("me", isAdmin = true, isSelf = true)
        val sam = member("sam", isAdmin = false)
        val members = mapOf(
            "alone" to listOf(me), "others" to listOf(me, sam), "both" to listOf(me.copy(deviceCount = 2u), sam))
        assertEquals(SignOutResult(groupsNotLeft = 1, groupsOfOtherDevice = 1), Mapping.signOut(outcome, members))
        assertEquals(
            SignOutResult(), Mapping.signOut(outcome.copy(groupLeaveFailures = emptyList()), members))
    }

    private fun member(id: String, isAdmin: Boolean, isSelf: Boolean = false) = GroupMemberDetailsFfi(
        memberIdHex = id, account = null, local = isSelf, isAdmin = isAdmin, isSelf = isSelf, npub = "npub$id",
        displayName = null)

    private fun roster(
        membership: SelfMembershipFfi = SelfMembershipFfi.MEMBER,
        state: GroupLifecycleStateFfi = GroupLifecycleStateFfi.STABLE, isInvitation: Boolean = false,
    ) = Mapping.roster(
        GroupRosterFfi(
            groupIdHex = "g1", members = listOf(member("me", isAdmin = true).copy(deviceCount = 2u), member("sam", false)),
            epoch = 7u, rosterRevision = 3u, selfMembership = membership, memberCount = 2u, lifecycleState = state),
        isInvitation)

    @Test fun aRosterCountsTheDevicesOfEachMember() {
        assertEquals(GroupRoster(isThisDeviceIn = true, epoch = 7u, devices = mapOf("me" to 2, "sam" to 1)), roster())
    }

    @Test fun thisDeviceIsInAGroupOnlyOnceItAcceptedAndUntilItIsOut() {
        assertFalse(roster(isInvitation = true).isThisDeviceIn)
        for (gone in listOf(SelfMembershipFfi.LEFT, SelfMembershipFfi.REMOVED, SelfMembershipFfi.DEVICE_REMOVED))
            assertFalse("$gone", roster(gone).isThisDeviceIn)
        val disbanded = roster(state = GroupLifecycleStateFfi.DISBANDED)
        assertFalse(disbanded.isThisDeviceIn)
        assertTrue(disbanded.isDisbanded)
    }

    private fun stored(id: String, direction: String, epoch: ULong?, isInvalid: Boolean = false) = AppMessageRecordFfi(
        messageIdHex = id, direction = direction, groupIdHex = "g1", sender = "sam", plaintext = "{}",
        contentTokens = noMarkdown, kind = 4840u, tags = listOf(MessageTagFfi(listOf("a", "b"))), sticker = null,
        sourceEpoch = epoch, retentionSeconds = null, retentionExpiresAt = null, recordedAt = 1_800_000_000u,
        receivedAt = 1_800_000_002u, invalidated = isInvalid)

    @Test fun aStoredEventSaysWhetherItWentOut() {
        val events = Mapping.storedGroupEvents(listOf(
            stored("theirs", "received", null), stored("published", "sent", 4u), stored("held", "sent", null),
            stored("lost", "sent", 4u, isInvalid = true)))
        assertEquals(
            listOf("theirs" to true, "published" to true, "held" to false), events.map { it.message.id to it.isPublished })
        val message = events[0].message
        assertEquals("sam", message.senderId)
        assertEquals(4840, message.kind)
        assertEquals(listOf(listOf("a", "b")), message.tags)
        assertEquals(Instant.ofEpochSecond(1_800_000_000), message.sentAt)
    }

    @Test fun theOnlyAdminAmongOtherMembersCannotLeave() {
        val me = member("me", isAdmin = true, isSelf = true)
        assertTrue(Mapping.isOnlyAdmin(listOf(me, member("sam", isAdmin = false))))
        assertFalse(Mapping.isOnlyAdmin(listOf(me, member("sam", isAdmin = true))))
        assertFalse(Mapping.isOnlyAdmin(listOf(member("me", false, isSelf = true), member("sam", isAdmin = true))))
        assertFalse(Mapping.isOnlyAdmin(listOf(me)))
    }

    @Test fun marmotKitErrorsBecomeErrorsTheAppHasWordsFor() {
        assertEquals(KannuError.StorageBusy, Mapping.error(MarmotKitException.RuntimeBusy()))
        assertEquals(KannuError.NotReady, Mapping.error(MarmotKitException.ChatPresentationNotReady()))
        assertEquals(KannuError.AccountAlreadyOnDevice, Mapping.error(MarmotKitException.DuplicateIdentity("a")))
        assertTrue(Mapping.error(MarmotKitException.SecretNotFound("a")) is KannuError.Other)
    }
}
