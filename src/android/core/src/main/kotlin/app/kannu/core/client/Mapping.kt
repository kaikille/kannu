package app.kannu.core.client

import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.GroupRoster
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.core.models.StoredGroupEvent
import dev.ipf.marmotkit.AccountSetupReadinessFfi
import dev.ipf.marmotkit.AppMessageRecordFfi
import dev.ipf.marmotkit.ChatListWindowSnapshotFfi
import dev.ipf.marmotkit.ConversationWindowSnapshotFfi
import dev.ipf.marmotkit.GroupEventKindFfi
import dev.ipf.marmotkit.GroupLifecycleStateFfi
import dev.ipf.marmotkit.GroupMemberDetailsFfi
import dev.ipf.marmotkit.GroupRosterFfi
import dev.ipf.marmotkit.GroupSystemEventFfi
import dev.ipf.marmotkit.GroupSystemEventProvenanceFfi
import dev.ipf.marmotkit.MarmotEventFfi
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.MemberResolutionOutcomeFfi
import dev.ipf.marmotkit.MemberResolutionStatusFfi
import dev.ipf.marmotkit.MessageTagFfi
import dev.ipf.marmotkit.OnboardingActionFfi
import dev.ipf.marmotkit.OnboardingDeviceDiscoveryFfi
import dev.ipf.marmotkit.OnboardingIssueFfi
import dev.ipf.marmotkit.OnboardingSnapshotFfi
import dev.ipf.marmotkit.OnboardingStatusFfi
import dev.ipf.marmotkit.OnboardingStepFfi
import dev.ipf.marmotkit.OnboardingStepStateFfi
import dev.ipf.marmotkit.PresentationTextFfi
import dev.ipf.marmotkit.PresentedChatRowFfi
import dev.ipf.marmotkit.SelectedChatPreviewFfi
import dev.ipf.marmotkit.SelfMembershipFfi
import dev.ipf.marmotkit.TimelineMessageQueryFfi
import dev.ipf.marmotkit.TimelineMessageRecordFfi
import dev.ipf.marmotkit.WipeOutcomeFfi
import java.time.Instant

/** MarmotKit's records turned into Kannu's models. No call here touches MarmotKit's runtime. */
internal object Mapping {
    /** The last second of the year 9999. The time is the sender's word, and Java's dates end. */
    private const val LATEST_SECOND = 253_402_300_799uL

    fun date(unixSeconds: ULong): Instant = Instant.ofEpochSecond(minOf(unixSeconds, LATEST_SECOND).toLong())

    fun title(text: PresentationTextFfi): ChatTitle = when (text) {
        is PresentationTextFfi.Literal -> ChatTitle.Named(text.text)
        is PresentationTextFfi.UnnamedGroup -> ChatTitle.UnnamedGroup(text.memberCount?.toInt())
        PresentationTextFfi.UnavailableConversation -> ChatTitle.Unavailable
    }

    fun setupState(readiness: AccountSetupReadinessFfi): AccountSetupState = when (readiness) {
        AccountSetupReadinessFfi.INITIALIZING -> AccountSetupState.Initializing
        AccountSetupReadinessFfi.LOCAL_READY -> AccountSetupState.LocalReady
        AccountSetupReadinessFfi.PUBLISHING -> AccountSetupState.Publishing
        AccountSetupReadinessFfi.NETWORK_READY -> AccountSetupState.NetworkReady
        AccountSetupReadinessFfi.RECOVERY_REQUIRED -> AccountSetupState.RecoveryRequired
    }

    /**
     * Whether the account is the only admin among other members and so cannot leave. MarmotKit's own
     * `isLastAdmin` is not asked, since a group of one member leaves nobody behind.
     */
    fun isOnlyAdmin(members: List<GroupMemberDetailsFfi>): Boolean =
        members.size > 1 && members.any { it.isSelf && it.isAdmin } && members.none { !it.isSelf && it.isAdmin }

    /**
     * [members] are those of each chat before the sign-out, by its id. A chat that nobody else is in
     * is no failure, and one whose members could not be read counts as not left. MarmotKit names no
     * chat when it could not read them, and counts one as left also when no relay heard of it, which
     * then took no deletion of the KeyPackage either.
     */
    fun signOut(outcome: WipeOutcomeFfi, members: Map<String, List<GroupMemberDetailsFfi>>): SignOutResult {
        val (named, unnamed) = outcome.groupLeaveFailures.partition { it.groupIdHex.isNotEmpty() }
        val (withOtherDevice, notLeft) = named.map { members[it.groupIdHex] }
            .filter { it == null || it.any { member -> !member.isSelf } }
            .partition { it != null && it.any { member -> member.isSelf && member.deviceCount > 1u } }
        return SignOutResult(
            groupsNotLeft = notLeft.size, groupsOfOtherDevice = withOtherDevice.size,
            isKeyPackageLeft = outcome.keyPackageFailures.isNotEmpty(),
            areDevicesNotReached = outcome.siblingsNotReached, isRemoved = outcome.localCleanup.completed,
            areGroupsUnsure = unnamed.isNotEmpty() || outcome.groupsLeft > 0u && outcome.keyPackagesDeleted == 0u,
        )
    }

    fun outcome(outcome: MemberResolutionOutcomeFfi): MemberOutcome {
        val status = when (outcome.status) {
            MemberResolutionStatusFfi.SELECTED -> MemberOutcome.Status.Added
            MemberResolutionStatusFfi.MISSING_KEY_PACKAGE,
            MemberResolutionStatusFfi.INVALID_KEY_PACKAGE -> MemberOutcome.Status.NotReachable
            MemberResolutionStatusFfi.OBSOLETE_KEY_PACKAGE,
            MemberResolutionStatusFfi.INCOMPATIBLE_KEY_PACKAGE -> MemberOutcome.Status.NeedsAppUpdate
            MemberResolutionStatusFfi.MISSING_INBOX_ROUTE -> MemberOutcome.Status.NoInboxRelay
            MemberResolutionStatusFfi.INCOMPLETE -> MemberOutcome.Status.LookupIncomplete
        }
        return MemberOutcome(outcome.accountIdHex, status)
    }

    fun chats(snapshot: ChatListWindowSnapshotFfi, ownId: String): List<Chat> =
        snapshot.rows.map { chat(it, ownId) }

    fun chat(presented: PresentedChatRowFfi, ownId: String): Chat {
        val row = presented.row
        val draft = draft(presented.preview)
        // MarmotKit shows a draft in place of the last message, which it still hands over.
        val last = row.lastMessage.takeIf { draft != null || presented.preview is SelectedChatPreviewFfi.Message }
        val preview = last?.let {
            val content = content(it.kind, it.plaintext, it.deleted, it.groupSystem) ?: return@let null
            Chat.Preview(it.senderDisplayName, it.sender == ownId, content, date(it.timelineAt))
        }
        return Chat(
            id = row.groupIdHex, title = title(presented.presentation.title),
            isInvitation = row.pendingConfirmation, preview = preview,
            unreadCount = row.unreadCount.toInt(), lastActivity = date(row.activitySortAt),
            draft = draft,
        )
    }

    fun draft(preview: SelectedChatPreviewFfi): String? = (preview as? SelectedChatPreviewFfi.Draft)?.draft?.text

    /** What the window says of the chat. Its messages are [rows], and [MessageHistory] has the older ones. */
    fun conversation(snapshot: ConversationWindowSnapshotFfi): Conversation {
        val capabilities = snapshot.header.capabilities
        return Conversation(
            title = title(snapshot.header.selected.title),
            memberCount = snapshot.header.memberCount?.toInt(),
            messages = emptyList(),
            isInvitation = snapshot.pendingConfirmation,
            canSend = capabilities.canSend, canInvite = capabilities.canInvite,
            hasOlder = snapshot.hasMoreBefore,
        )
    }

    fun conversation(state: Conversation, history: MessageHistory): Conversation = state.copy(
        messages = history.all.mapNotNull { it.message }, hasOlder = history.hasOlder,
        failure = history.failure?.let(::error))

    fun rows(snapshot: ConversationWindowSnapshotFfi): List<MessageHistory.Row> {
        val names = snapshot.identities.associate { it.accountIdHex to it.displayName }
        return snapshot.messages.map { row(it.timeline, names) }
    }

    fun row(record: TimelineMessageRecordFfi, names: Map<String, String>) = MessageHistory.Row(
        MessageHistory.Position(record.messageIdHex, record.timelineAt), message(record, names))

    /** Asks for at most [pageSize] rows. */
    fun query(groupId: String, span: MessageHistory.Span, pageSize: UInt): TimelineMessageQueryFfi {
        val before = span as? MessageHistory.Span.Before
        val after = span as? MessageHistory.Span.After
        val isPage = before?.isNearest == false || after?.isNearest == false
        return TimelineMessageQueryFfi(
            groupIdHex = groupId, search = null, sender = null, since = null, until = null, cursorGroupId = null,
            before = before?.position?.timelineAt, beforeMessageId = before?.position?.id,
            after = after?.position?.timelineAt, afterMessageId = after?.position?.id,
            limit = if (isPage) pageSize else 1u)
    }

    /**
     * Null for a row the chat view does not draw: an app-defined event such as a voice room's join, and a
     * change of the group that Marmot took back, which it keeps as a row and leaves out of the chat list.
     */
    fun message(record: TimelineMessageRecordFfi, names: Map<String, String>): ChatMessage? {
        if (record.groupSystem != null && record.invalidationStatus != null) return null
        val content = content(record.kind, record.plaintext, record.deleted, record.groupSystem)
            ?: return null
        val isOwn = record.direction == "sent"
        return ChatMessage(
            id = record.messageIdHex, senderId = record.sender,
            senderName = names[record.sender].orEmpty(), isOwn = isOwn, content = content,
            sentAt = date(record.timelineAt), delivery = if (isOwn) delivery(record) else null,
        )
    }

    fun delivery(record: TimelineMessageRecordFfi): ChatMessage.Delivery = when {
        record.recipientConfirmed -> ChatMessage.Delivery.Sent
        record.invalidationStatus == null ->
            if (record.sourceMessageIdHex != null) ChatMessage.Delivery.Sent else ChatMessage.Delivery.Pending
        // The one kind MarmotKit's discardFailedSend takes away.
        record.invalidationStatus == "local_publish_failed" && record.sourceMessageIdHex == null ->
            ChatMessage.Delivery.Failed
        else -> ChatMessage.Delivery.Lost
    }

    fun content(
        kind: ULong, plaintext: String, deleted: Boolean, system: GroupSystemEventFfi?,
    ): ChatMessage.Content? = when {
        // A member can write such an event too, with a claim about the group in it.
        system != null ->
            if (system.provenance == GroupSystemEventProvenanceFfi.AUTHENTICATED_GROUP_STATE)
                ChatMessage.Content.System(systemEvent(system))
            else null
        kind != GroupMessage.CHAT_KIND.toULong() -> null
        deleted -> ChatMessage.Content.Deleted
        else -> ChatMessage.Content.Text(plaintext)
    }

    fun systemEvent(event: GroupSystemEventFfi): ChatMessage.SystemEvent {
        val kind = when (event.systemType) {
            "member_added" -> ChatMessage.SystemEvent.Kind.MemberAdded
            "member_removed" -> ChatMessage.SystemEvent.Kind.MemberRemoved
            "member_left" -> ChatMessage.SystemEvent.Kind.MemberLeft
            "group_renamed" -> ChatMessage.SystemEvent.Kind.GroupRenamed
            else -> ChatMessage.SystemEvent.Kind.Other
        }
        return ChatMessage.SystemEvent(
            kind, event.actorDisplayName, event.subjectDisplayName, event.name)
    }

    fun roster(roster: GroupRosterFfi, isInvitation: Boolean): GroupRoster {
        // MarmotKit counts an account as a member from the invitation on, and in a disbanded group for good.
        val isIn = roster.selfMembership == SelfMembershipFfi.MEMBER && !isInvitation
        val isDisbanded = roster.lifecycleState == GroupLifecycleStateFfi.DISBANDED
        return GroupRoster(
            isThisDeviceIn = isIn && !isDisbanded, epoch = roster.epoch,
            devices = roster.members.associate { it.memberIdHex to it.deviceCount.toInt() }, isDisbanded = isDisbanded)
    }

    /** MarmotKit gives an own event its epoch once it is published. */
    fun storedGroupEvents(records: List<AppMessageRecordFfi>): List<StoredGroupEvent> =
        records.filter { !it.invalidated }.map {
            StoredGroupEvent(
                groupMessage(it.messageIdHex, it.sender, it.kind, it.plaintext, it.tags, it.recordedAt),
                isPublished = it.direction != "sent" || it.sourceEpoch != null)
        }

    private fun groupMessage(
        id: String, sender: String, kind: ULong, text: String, tags: List<MessageTagFfi>, recordedAt: ULong,
    ) = GroupMessage(
        id, sender,
        // An event's kind is a 16-bit number in Nostr.
        kind = kind.coerceAtMost(Int.MAX_VALUE.toULong()).toInt(),
        content = text, tags = tags.map { it.values }, sentAt = date(recordedAt))

    fun groupEvent(event: MarmotEventFfi): GroupEvent? = when (event) {
        is MarmotEventFfi.MessageReceived -> {
            val message = event.received.message
            GroupEvent(
                event.received.accountIdHex, message.groupIdHex,
                GroupEvent.Payload.Message(
                    groupMessage(
                        message.messageIdHex, message.sender, message.kind, message.plaintext, message.tags,
                        message.recordedAt)))
        }
        is MarmotEventFfi.GroupJoined ->
            GroupEvent(event.accountIdHex, event.groupIdHex, GroupEvent.Payload.Joined)
        is MarmotEventFfi.GroupStateUpdated ->
            GroupEvent(event.accountIdHex, event.groupIdHex, GroupEvent.Payload.StateChanged)
        is MarmotEventFfi.GroupEvent ->
            groupChange(event.event)?.let { GroupEvent(event.accountIdHex, event.groupIdHex, it) }
        else -> null
    }

    private fun groupChange(kind: GroupEventKindFfi): GroupEvent.Payload? = when (kind) {
        // What another member changed comes as these alone, never as GroupStateUpdated.
        is GroupEventKindFfi.EpochChanged,
        is GroupEventKindFfi.CommitRolledBack,
        GroupEventKindFfi.LocalGroupCopyRestored -> GroupEvent.Payload.StateChanged
        // An admin of another Marmot app can disband a group. No LocalGroupCopyTerminated comes then,
        // and the group keeps its members, but nothing can be sent to it any more.
        is GroupEventKindFfi.GroupStateChanged ->
            if (kind.change == "group_disbanded") GroupEvent.Payload.Left else GroupEvent.Payload.StateChanged
        is GroupEventKindFfi.LocalGroupCopyTerminated -> GroupEvent.Payload.Left
        else -> null
    }

    /**
     * What the debug log keeps of an event: the group's state and MarmotKit's own faults, never a
     * message.
     */
    fun logLine(event: MarmotEventFfi): String? = when (event) {
        is MarmotEventFfi.GroupJoined -> "group ${event.groupIdHex.take(8)}: joined"
        is MarmotEventFfi.GroupStateUpdated -> "group ${event.groupIdHex.take(8)}: state updated"
        is MarmotEventFfi.GroupEvent -> "group ${event.groupIdHex.take(8)}: ${event.event}"
        is MarmotEventFfi.AccountError -> "account error: ${event.message}"
        is MarmotEventFfi.EpochStallEscalated -> "group ${event.groupIdHex.take(8)}: stuck at epoch " +
            "${event.stalledEpoch} after ${event.arms} backfills"
        is MarmotEventFfi.GroupChangeSuperseded -> "group ${event.groupIdHex.take(8)}: its " +
            "${event.kind} lost a race, ${event.outcome}, ${event.reason}"
        else -> null
    }

    fun signIn(snapshot: OnboardingSnapshotFfi) = SignInProgress(
        accountId = snapshot.accountIdHex, revision = snapshot.revision,
        recoveryEpoch = snapshot.recoveryEpoch,
        isReady = snapshot.ready && !snapshot.cancellationPending,
        steps = snapshot.steps.map(::step),
        proposal = snapshot.proposal?.let {
            SignInProgress.Proposal(
                stepKind(it.step), (it.readRelays + it.writeRelays).distinct(), it.inconclusive)
        },
        otherDevices = when (snapshot.singleDeviceNotice?.discovery) {
            null -> null
            OnboardingDeviceDiscoveryFfi.NONE_FOUND -> SignInProgress.OtherDevices.NoneFound
            OnboardingDeviceDiscoveryFfi.OTHER_INSTALLATION_POSSIBLE -> SignInProgress.OtherDevices.Possible
            OnboardingDeviceDiscoveryFfi.UNKNOWN -> SignInProgress.OtherDevices.Unknown
        },
    )

    fun step(state: OnboardingStepStateFfi) = SignInProgress.Step(
        kind = stepKind(state.step),
        status = when (state.status) {
            OnboardingStatusFfi.PENDING -> SignInProgress.Status.Pending
            OnboardingStatusFfi.CHECKING,
            OnboardingStatusFfi.WAITING_FOR_SIGNER -> SignInProgress.Status.Checking
            OnboardingStatusFfi.PASSED -> SignInProgress.Status.Passed
            OnboardingStatusFfi.NEEDS_INPUT -> SignInProgress.Status.NeedsInput
            OnboardingStatusFfi.RETRYABLE_FAILURE -> SignInProgress.Status.Failed
            OnboardingStatusFfi.SKIPPED -> SignInProgress.Status.Skipped
        },
        actions = state.actions.mapNotNull {
            when (it) {
                OnboardingActionFfi.RETRY -> SignInProgress.Action.Retry
                OnboardingActionFfi.CONTINUE_WITHOUT -> SignInProgress.Action.ContinueWithout
                OnboardingActionFfi.USE_RECOMMENDED_RELAYS -> SignInProgress.Action.UseRecommendedRelays
                OnboardingActionFfi.CONTINUE_ANYWAY -> SignInProgress.Action.ContinueAnyway
                else -> null
            }
        },
        problems = state.findings.mapNotNull { problem(it.issue) }.distinct(),
    )

    fun stepKind(step: OnboardingStepFfi): SignInProgress.StepKind = when (step) {
        OnboardingStepFfi.PROFILE -> SignInProgress.StepKind.Profile
        OnboardingStepFfi.FOLLOWS -> SignInProgress.StepKind.Follows
        OnboardingStepFfi.RELAYS -> SignInProgress.StepKind.Relays
        OnboardingStepFfi.INBOX_RELAYS -> SignInProgress.StepKind.InboxRelays
        OnboardingStepFfi.SINGLE_DEVICE -> SignInProgress.StepKind.DeviceNotice
        OnboardingStepFfi.KEY_PACKAGE -> SignInProgress.StepKind.KeyPackage
    }

    fun ffiStep(kind: SignInProgress.StepKind): OnboardingStepFfi = when (kind) {
        SignInProgress.StepKind.Profile -> OnboardingStepFfi.PROFILE
        SignInProgress.StepKind.Follows -> OnboardingStepFfi.FOLLOWS
        SignInProgress.StepKind.Relays -> OnboardingStepFfi.RELAYS
        SignInProgress.StepKind.InboxRelays -> OnboardingStepFfi.INBOX_RELAYS
        SignInProgress.StepKind.DeviceNotice -> OnboardingStepFfi.SINGLE_DEVICE
        SignInProgress.StepKind.KeyPackage -> OnboardingStepFfi.KEY_PACKAGE
    }

    /** Null for a finding that reports no problem. */
    fun problem(issue: OnboardingIssueFfi): SignInProgress.Problem? = when (issue) {
        OnboardingIssueFfi.INSPECTION_COMPLETED,
        OnboardingIssueFfi.OTHER_INSTALLATION_POSSIBLE,
        OnboardingIssueFfi.MULTI_DEVICE_UNSUPPORTED -> null
        OnboardingIssueFfi.MISSING -> SignInProgress.Problem.Missing
        OnboardingIssueFfi.UNREACHABLE,
        OnboardingIssueFfi.TIMED_OUT,
        OnboardingIssueFfi.NO_USABLE_ROUTE,
        OnboardingIssueFfi.DISCOVERY_INCOMPLETE,
        OnboardingIssueFfi.INTERRUPTED -> SignInProgress.Problem.Unreachable
        OnboardingIssueFfi.AUTHENTICATION_REQUIRED,
        OnboardingIssueFfi.PAYMENT_REQUIRED,
        OnboardingIssueFfi.ACCESS_RESTRICTED,
        OnboardingIssueFfi.RATE_LIMITED,
        OnboardingIssueFfi.PUBLICATION_FAILED -> SignInProgress.Problem.Refused
        OnboardingIssueFfi.MALFORMED,
        OnboardingIssueFfi.FUTURE_DATED,
        OnboardingIssueFfi.INVALID_RELAY,
        OnboardingIssueFfi.RETIRED_RELAY,
        OnboardingIssueFfi.UNSAFE_RELAY,
        OnboardingIssueFfi.TOO_MANY_RELAYS -> SignInProgress.Problem.Invalid
        OnboardingIssueFfi.SIGNER_UNAVAILABLE,
        OnboardingIssueFfi.SIGNER_REJECTED,
        OnboardingIssueFfi.RECORD_CHANGED -> SignInProgress.Problem.Other
    }

    fun error(error: Exception): KannuError = when (error) {
        is MarmotKitException.RuntimeBusy -> KannuError.StorageBusy
        is MarmotKitException.InvalidIdentity,
        is MarmotKitException.InvalidHex -> KannuError.InvalidMemberReference
        is MarmotKitException.DuplicateIdentity -> KannuError.AccountAlreadyOnDevice
        is MarmotKitException.ChatPresentationNotReady,
        is MarmotKitException.ConversationWindowNotReady -> KannuError.NotReady
        else -> KannuError.of(error)
    }
}
