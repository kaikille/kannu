package app.kannu.core.client

import android.content.Context
import android.os.SystemClock
import app.kannu.core.calls.CallLog
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupCreation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupRoster
import app.kannu.core.models.Member
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.core.models.StoredGroupEvent
import dev.ipf.marmotkit.AccountSummaryFfi
import dev.ipf.marmotkit.AttachmentAcquisitionModeFfi
import dev.ipf.marmotkit.ChatListViewFfi
import dev.ipf.marmotkit.ConversationOpenModeFfi
import dev.ipf.marmotkit.DiscardFailedSendOutcomeFfi
import dev.ipf.marmotkit.EventsSubscription
import dev.ipf.marmotkit.GroupLifecycleStateFfi
import dev.ipf.marmotkit.GroupMemberDetailsFfi
import dev.ipf.marmotkit.Marmot
import dev.ipf.marmotkit.MarmotAndroid
import dev.ipf.marmotkit.MarmotEventFfi
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.MarmotOptions
import dev.ipf.marmotkit.OnboardingOptionsFfi
import dev.ipf.marmotkit.PresentedChatRowFfi
import dev.ipf.marmotkit.RelayPolicyFfi
import dev.ipf.marmotkit.RelayStatusFfi
import dev.ipf.marmotkit.SecretStore
import dev.ipf.marmotkit.SelfMembershipFfi
import dev.ipf.marmotkit.SendAcceptDispositionFfi
import dev.ipf.marmotkit.marmotDeploymentNeutral
import dev.ipf.marmotkit.use
import java.util.UUID
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * The one object that talks to MarmotKit: accounts, groups, sending, and the single stream of
 * incoming group events. Every call runs on [Dispatchers.IO], so MarmotKit's synchronous database
 * reads never run on the main thread, and a call that changes something runs to its end also when
 * the view that asked for it goes away.
 */
class KannuClient private constructor(
    private val marmot: Marmot,
    private val configuration: KannuConfiguration,
) : ChatService {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var eventLoop: Job? = null
    private val signOutMark = SignOutMark(configuration.rootPath)
    private val files = StorageFiles(configuration.rootPath)
    private val openChats = OpenChats(::name, ::rows)

    // Never full, so a slow listener loses no event of the voice room.
    private val events = MutableSharedFlow<GroupEvent>(extraBufferCapacity = Int.MAX_VALUE)
    override val groupEvents: SharedFlow<GroupEvent> get() = events

    override suspend fun start() = command {
        marmot.start()
        if (eventLoop != null) return@command
        val subscription = marmot.subscribeEvents()
        eventLoop = scope.launch { followEvents(subscription) }
    }

    private suspend fun followEvents(first: EventsSubscription) {
        var subscription: EventsSubscription? = first
        while (true) {
            try {
                (subscription ?: marmot.subscribeEvents()).use {
                    while (true) {
                        val event = it.next() ?: return
                        Mapping.logLine(event)?.let { line -> CallLog.note { line } }
                        if (event is MarmotEventFfi.ProjectionUpdated) {
                            openChats.follow(event.update.accountIdHex, event.update.update)
                        }
                        Mapping.groupEvent(event)?.let(events::tryEmit)
                    }
                }
            } catch (error: CancellationException) {
                throw error
            } catch (error: Exception) {
                CallLog.note { "MarmotKit's events broke off: $error" }
            }
            subscription = null
            delay(1.seconds)
        }
    }

    override suspend fun close() {
        eventLoop?.cancelAndJoin()
        eventLoop = null
        command { closeStorage(marmot) }
    }

    override suspend fun connectivityRestored() {
        try {
            command { marmot.notifyConnectivityRestored() }
        } catch (error: KannuError) {
            CallLog.note { "MarmotKit did not take the network's return: $error" }
        }
    }

    override suspend fun isConnected(): Boolean = mapped { marmot.relayHealth().connected > 0u }

    // MarmotKit calls a connection that went silent connected. On a new connection, once it is made,
    // it asks for what it missed, and lists a group as catching up until its relays answered.
    override suspend fun catchUp(groupIds: Set<String>, account: Account): Set<String> = command {
        val relaysOf = groupIds.mapNotNull { groupId ->
            try {
                groupId to marmot.groupDetails(account.reference, groupId).group.relays.toSet()
            } catch (error: MarmotKitException) {
                CallLog.note { "a group could not be read: $error" }
                null
            }
        }.toMap()
        waitToConnect()
        val listedBefore = catchingUp(account)
        val urlOf = relaysOf.values.flatten().toSet().associateWith { connect(it, account) }
        val urlsOf = relaysOf.filterValues { relays -> relays.isNotEmpty() && relays.all { urlOf[it] != null } }
            .mapValues { (_, relays) -> relays.mapNotNull(urlOf::get).toSet() }
        if (urlsOf.isEmpty()) return@command emptySet()

        val proof = RelayProof(urlsOf.keys, listedBefore, uptime())
        var isSentAgain = false
        while (true) {
            proof.add(lookAt(account, urlsOf))
            if (proof.isOver) break
            // Between two tries at a change of this device's own MarmotKit waits up to an hour.
            if (proof.isHeldBack && !isSentAgain) {
                isSentAgain = true
                marmot.notifyConnectivityRestored()
                proof.startAgain(uptime())
            }
            val unlisted = proof.unlisted
            if (unlisted.isNotEmpty()) {
                waitToConnect()
                for (relay in unlisted.flatMap(urlsOf::getValue).toSet()) connect(relay, account)
                proof.connectedAgain(uptime())
            }
            val next = uptime() + ANSWER_POLL
            while (proof.isWaitingForListing && uptime() < next) {
                delay(LISTING_POLL)
                proof.list(catchingUp(account))
            }
            delay(next - uptime())
        }
        proof.proven
    }

    private suspend fun waitToConnect() = delay(RelayProof.untilConnecting(System.currentTimeMillis()))

    /** The address MarmotKit calls the relay by, or null when it makes no new connection to it. */
    private suspend fun connect(relay: String, account: Account): String? = try {
        marmot.reconnectRelay(account.reference, relay).url
    } catch (error: MarmotKitException) {
        CallLog.note { "a group's relay was not connected again: $error" }
        null
    }

    /** The groups MarmotKit lists as catching up: a relay of theirs has not answered yet. */
    private suspend fun catchingUp(account: Account): Set<String> =
        marmot.accountRecoveryStatus(account.reference).catchingUpGroupIdsHex.toSet()

    /** What MarmotKit says now of groups and the relays each has. */
    private suspend fun lookAt(account: Account, relaysOf: Map<String, Set<String>>): RelayProof.Look {
        val from = uptime()
        val isRenewed = answersAtOnce(account)
        val listed = catchingUp(account)
        val connected = marmot.accountRelayLiveness(account.reference)
            .filter { it.status == RelayStatusFfi.CONNECTED }.map { it.url }.toSet()
        val groups = relaysOf.mapValues { (groupId, relays) ->
            val group = RelayProof.Group(groupId in listed, connected.containsAll(relays))
            try {
                val state = marmot.groupMlsState(account.reference, groupId)
                // It keeps back what others change while a change of this device's own waits for a
                // relay, and the roster stays the one from before.
                val isStable = state.lifecycleState == GroupLifecycleStateFfi.STABLE
                group.copy(takesChangesIn = !state.convergenceParked && isStable, epoch = state.epoch)
            } catch (_: MarmotKitException) {
                group
            }
        }
        return RelayProof.Look(from, uptime(), isRenewed, groups)
    }

    /**
     * Whether the account's worker answered at once. What MarmotKit says of the groups is a copy that
     * the worker renews before it answers, and never while it waits for a relay with a message.
     */
    private suspend fun answersAtOnce(account: Account): Boolean {
        val asked = uptime()
        return try {
            marmot.linkedDevices(account.reference)
            uptime() - asked < WORKER_DELAY
        } catch (_: MarmotKitException) {
            false
        }
    }

    /** Milliseconds of a clock that nobody sets and that counts a sleep too. */
    private fun uptime(): Long = SystemClock.elapsedRealtime()

    // Accounts

    override suspend fun accounts(): List<Account> = mapped {
        marmot.listAccounts().filter(::isSignedIn).map(::account).ifEmpty {
            refuseUnlistedAccount()
            emptyList()
        }
    }

    /** An empty list is no word that nobody is signed in: it leaves out a record it cannot read. */
    private fun refuseUnlistedAccount() {
        if (files.holdsAccountBeside(marmot.listAccounts().map { it.label })) throw KannuError.AccountUnreadable
    }

    override suspend fun createAccount(): Account = command {
        refuseUnlistedAccount()
        val existing = marmot.listAccounts().map { it.accountIdHex }.toSet()
        val created = marmot.createIdentityWithProfile(
            defaultRelays = configuration.relays, bootstrapRelays = configuration.relays,
            inboxRelays = configuration.inboxRelays,
        )
        // MarmotKit joins a second call to one still publishing and answers with that account.
        if (created.account.accountIdHex in existing) throw KannuError.AccountAlreadyOnDevice
        account(created.account)
    }

    override suspend fun setupState(account: Account): AccountSetupState = mapped {
        Mapping.setupState(marmot.accountSetupReadiness(account.reference))
    }

    override suspend fun secretKey(account: Account): String = mapped {
        marmot.revealNsec(account.reference)
    }

    override suspend fun onlyAdminChats(account: Account): OnlyAdminChats = mapped {
        val chats = chatsWithMembers(account)
        OnlyAdminChats(
            titles = chats.filter { (_, members) -> members != null && Mapping.isOnlyAdmin(members) }
                .map { (chat, _) -> Mapping.title(chat.presentation.title) },
            isComplete = chats.none { (_, members) -> members == null })
    }

    /** Every chat the account is in, with null for members that could not be read. */
    private suspend fun chatsWithMembers(
        account: Account,
    ): List<Pair<PresentedChatRowFfi, List<GroupMemberDetailsFfi>?>> =
        marmot.presentedChatList(account.reference, includeArchived = true).rows
            .filter { it.row.selfMembership == SelfMembershipFfi.MEMBER }
            .map { chat ->
                chat to try {
                    marmot.groupDetails(account.reference, chat.row.groupIdHex).members
                } catch (error: MarmotKitException) {
                    CallLog.note { "a chat's members could not be read: $error" }
                    null
                }
            }

    override suspend fun signOut(
        account: Account, leaveRooms: suspend () -> Unit, endShares: suspend () -> Boolean,
    ): SignOutResult = command {
        signOutMark.begin()
        val isSharingUntold = coroutineScope {
            val ending = async {
                try {
                    !endShares()
                } catch (error: Exception) {
                    CallLog.note { "the location shares were not ended before signing out: $error" }
                    true
                }
            }
            try {
                leaveRooms()
            } catch (error: Exception) {
                CallLog.note { "a room was not left before signing out: $error" }
            }
            ending.await()
        }
        val members = try {
            chatsWithMembers(account).mapNotNull { (chat, members) -> members?.let { chat.row.groupIdHex to it } }.toMap()
        } catch (error: MarmotKitException) {
            CallLog.note { "the chats could not be read before signing out: $error" }
            emptyMap()
        }
        val outcome = try {
            marmot.signOutAndWipe(account.reference)
        } catch (error: MarmotKitException) {
            // The person sees the error with their chats still there, so nothing is left to tell.
            if (runCatching { accounts() }.getOrNull().orEmpty().any { it.id == account.id }) signOutMark.clear()
            throw error
        }
        Mapping.signOut(outcome, members).copy(isSharingUntold = isSharingUntold).also(signOutMark::write)
    }

    override suspend fun unreadSignOut(): SignOutResult? = mapped { signOutMark.read() }

    override suspend fun signOutWasRead() = command { signOutMark.clear() }

    // Signing in with an existing key

    override suspend fun beginSignIn(secretKey: String): SignInProgress {
        val key = secretKey.trim()
        // MarmotKit would take an npub too and open a read-only account.
        if (!key.startsWith("nsec1")) throw KannuError.InvalidSecretKey
        val options = OnboardingOptionsFfi(
            defaultRelays = configuration.relays, discoveryRelays = configuration.discoveryRelays,
            inboxRelays = configuration.inboxRelays, createMissingInboxList = false,
            passDeviceNoticeWhenNoneFound = false,
        )
        return command {
            refuseUnlistedAccount()
            try {
                Mapping.signIn(marmot.beginOnboarding(key, options))
            } catch (_: MarmotKitException.InvalidIdentity) {
                throw KannuError.InvalidSecretKey
            }
        }
    }

    override suspend fun pendingSignIn(accountId: String): SignInProgress? = mapped {
        marmot.onboardingSnapshot(accountId)?.takeIf { !it.ready }?.let(Mapping::signIn)
    }

    override fun signInUpdates(accountId: String): Flow<SignInProgress> = mappedFlow {
        marmot.subscribeOnboarding(accountId).use { subscription ->
            emit(Mapping.signIn(subscription.snapshot()))
            while (true) emit(Mapping.signIn(subscription.next() ?: break))
        }
    }

    override suspend fun continueSignIn(accountId: String): SignInProgress = command {
        Mapping.signIn(marmot.runOnboarding(accountId))
    }

    override suspend fun performSignIn(
        command: SignInCommand, progress: SignInProgress,
    ): SignInProgress = command {
        val account = progress.accountId
        // An attempt MarmotKit recovered accepts approvals only with its epoch.
        val epoch = progress.recoveryEpoch
        val snapshot = when (command) {
            is SignInCommand.Retry ->
                marmot.retryOnboardingStep(account, Mapping.ffiStep(command.step))
            is SignInCommand.ContinueWithout ->
                marmot.continueOnboardingWithout(account, Mapping.ffiStep(command.step))
            is SignInCommand.UseRecommendedRelays ->
                marmot.proposeOnboardingRecommendedRelays(account, Mapping.ffiStep(command.step))
            SignInCommand.DiscardProposal -> marmot.cancelOnboardingRepair(account)
            SignInCommand.ApproveProposal ->
                if (epoch == null) marmot.approveOnboardingRepair(account, progress.revision)
                else marmot.approveOnboardingRepairInEpoch(account, progress.revision, epoch)
            SignInCommand.AcknowledgeDeviceNotice ->
                if (epoch == null) marmot.acknowledgeOnboardingSingleDevice(account, progress.revision)
                else marmot.acknowledgeOnboardingSingleDeviceInEpoch(account, progress.revision, epoch)
        }
        Mapping.signIn(snapshot)
    }

    override suspend fun cancelSignIn(accountId: String) = command {
        marmot.cancelOnboarding(accountId)
        // Cancelling only signs the key out. Nothing of a key the user backed out of should stay
        // on the device. What the checks left in the cache goes when the storage is next opened.
        marmot.removeAccount(accountId)
    }

    // Groups

    override suspend fun resolveMember(reference: String): Member = mapped {
        val trimmed = reference.trim()
        if (trimmed.isEmpty()) throw KannuError.InvalidMemberReference
        try {
            marmot.normalizeMemberRef(trimmed).let { Member(it.accountIdHex, it.npub) }
        } catch (_: MarmotKitException) {
            throw KannuError.InvalidMemberReference
        }
    }

    override suspend fun createGroup(
        name: String, members: List<Member>, account: Account,
    ): GroupCreation = command {
        val result = marmot.createGroup(account.reference, name, members.map { it.id }, null)
        result.groupIdHex?.let { countUnread(it, account) }
        GroupCreation(result.groupIdHex, result.memberOutcomes.map(Mapping::outcome))
    }

    override suspend fun invite(
        members: List<Member>, groupId: String, account: Account,
    ): List<MemberOutcome> = command {
        marmot.inviteMembers(account.reference, groupId, members.map { it.id })
            .memberOutcomes.map(Mapping::outcome)
    }

    override suspend fun acceptInvitation(groupId: String, account: Account) {
        command {
            marmot.acceptGroupInvite(account.reference, groupId)
            countUnread(groupId, account)
        }
    }

    override suspend fun declineInvitation(groupId: String, account: Account) {
        command { marmot.declineGroupInvite(account.reference, groupId) }
    }

    override suspend fun members(groupId: String, account: Account): List<GroupMember> = mapped {
        marmot.groupMembers(account.reference, groupId).map {
            GroupMember(it.memberIdHex, name(it.memberIdHex))
        }
    }

    override suspend fun roster(groupId: String, account: Account): GroupRoster = mapped {
        val roster = marmot.groupRoster(account.reference, groupId)
        // Read after the roster, so that it is never the older of the two.
        Mapping.roster(
            roster, isInvitation = marmot.groupDetails(account.reference, groupId).group.pendingConfirmation)
    }

    // Chat list and chat

    override fun chats(account: Account): Flow<List<Chat>> = mappedFlow {
        marmot.openChatListWindow(account.reference, ChatListViewFfi.CHATS, CHAT_LIST_ROWS).use { window ->
            window.snapshot()?.use { emit(Mapping.chats(it, account.id)) }
            while (true) {
                val next = window.next() ?: break
                next.use { emit(Mapping.chats(it, account.id)) }
            }
        }
    }

    override fun conversation(groupId: String, account: Account): Flow<Conversation> =
        openChats.conversation(groupId, account) { windowMoved ->
            marmot.openConversationWindow(
                account.reference, groupId, ConversationOpenModeFfi.LATEST, messageIdHex = null,
                initialRows = CONVERSATION_ROWS, timeoutMs = 0u,
            ).use { window ->
                try {
                    window.snapshot()?.use { windowMoved(Mapping.conversation(it), Mapping.rows(it)) }
                    while (true) {
                        val next = window.next() ?: break
                        next.use { windowMoved(Mapping.conversation(it), Mapping.rows(it)) }
                    }
                } finally {
                    withContext(NonCancellable) { window.cancel() }
                }
            }
        }

    override suspend fun leaveConversation(groupId: String, account: Account) = mapped {
        openChats.leave(groupId, account)
    }

    override suspend fun loadOlder(groupId: String, account: Account): Int? = mapped {
        openChats.loadOlder(groupId, account)
    }

    /**
     * A page of the chat's stored rows. MarmotKit's window cannot give them: it holds 200 rows at most,
     * so paging it back takes the newest ones away.
     */
    private fun rows(groupId: String, account: Account, span: MessageHistory.Span): MessageHistory.Page {
        val page = marmot.timelineMessages(account.reference, Mapping.query(groupId, span, CONVERSATION_ROWS))
        val names = page.messages.map { it.sender }.distinct().associateWith(::name)
        return MessageHistory.Page(page.messages.map { Mapping.row(it, names) }, page.hasMoreBefore)
    }

    override suspend fun sendText(text: String, groupId: String, account: Account) {
        // MarmotKit records the message before any relay answers and shows it in the open
        // conversation as pending, so the chat view needs no copy of its own.
        command {
            marmot.sendTextWithClientToken(
                account.reference, groupId, text, clientToken = UUID.randomUUID().toString())
        }
    }

    override suspend fun discardFailedSend(messageId: String, groupId: String, account: Account): Boolean {
        val result = command { marmot.discardFailedSend(account.reference, groupId, messageId) }
        if (result.outcome == DiscardFailedSendOutcomeFfi.STILL_SENDING) throw KannuError.NotReady
        return result.outcome == DiscardFailedSendOutcomeFfi.DISCARDED
    }

    override suspend fun draft(groupId: String, account: Account): String = mapped {
        marmot.selectedMessageDraft(account.reference, groupId).use { it.draft?.content.orEmpty() }
    }

    override suspend fun saveDraft(text: String, groupId: String, account: Account) = command {
        marmot.selectedMessageDraft(account.reference, groupId).use { stored ->
            if (text.isBlank()) {
                if (stored.draft != null) {
                    marmot.clearMessageDraftIfRevision(account.reference, stored.revision).destroy()
                }
            } else if (text != stored.draft?.content) {
                marmot.saveMessageDraftIfRevision(
                    account.reference, stored.revision, text, replyToMessageIdHex = null,
                    mediaAttachments = emptyList()).destroy()
            }
        }
    }

    override suspend fun markRead(messageId: String, groupId: String, account: Account) {
        command { marmot.markTimelineMessageRead(account.reference, groupId, messageId) }
    }

    // Group events

    override suspend fun sendGroupEvent(
        kind: Int, content: String, tags: List<List<String>>, groupId: String, account: Account,
    ): Boolean {
        val summary = command {
            marmot.sendCustomEvent(account.reference, groupId, kind.toULong(), tags, content)
        }
        CallLog.note {
            "MarmotKit took $kind: ${summary.acceptDisposition}, published ${summary.published}"
        }
        return summary.acceptDisposition == SendAcceptDispositionFfi.PUBLISHED
    }

    override suspend fun storedGroupEvents(
        groupId: String, kinds: List<Int>, account: Account,
    ): List<StoredGroupEvent> = mapped {
        Mapping.storedGroupEvents(
            marmot.messages(account.reference, groupId, limit = null, kinds = kinds.map { it.toULong() }))
    }

    // Helpers

    /** For every call that changes something. A call that only reads takes [mapped]. */
    private suspend fun <T> command(body: suspend () -> T): T = scope.toTheEnd(body)

    /** MarmotKit counts no message of a chat as unread before this, or before one was marked read. */
    private fun countUnread(groupId: String, account: Account) {
        try {
            marmot.initializeChatReadState(account.reference, groupId)
        } catch (error: MarmotKitException) {
            CallLog.note { "a chat's unread messages are not counted yet: $error" }
        }
    }

    private fun account(summary: AccountSummaryFfi): Account {
        val id = summary.accountIdHex
        return Account(id, summary.label, marmot.npub(id) ?: id, name(id))
    }

    private fun name(accountId: String): String =
        marmot.displayName(accountId) ?: marmot.defaultProfilePseudonym(accountId)

    companion object {
        // MarmotKit's limits: a chat list window opens with at most 100 rows, a conversation
        // window with at most 200.
        private const val CHAT_LIST_ROWS = 100u
        private const val CONVERSATION_ROWS = 200u

        // In milliseconds: how often the relays' answer and a listing are looked for, and within what
        // time the account's worker answers when it waits for no relay.
        private const val ANSWER_POLL = 100L
        private const val LISTING_POLL = 5L
        private const val WORKER_DELAY = 500L

        /**
         * Hands MarmotKit the app's context, which its key store needs. Once per process, before
         * the first [open].
         */
        fun initialize(context: Context) = MarmotAndroid.initialize(context)

        /**
         * Opens the storage, which holds its lock until [close]. [secretStore] replaces the store
         * MarmotKit keeps in the app's preferences, encrypted by a key in the Android Keystore.
         * Only tests pass one.
         */
        suspend fun open(
            configuration: KannuConfiguration, secretStore: SecretStore? = null,
        ): KannuClient = mapped {
            val files = StorageFiles(configuration.rootPath)
            val isNew = files.isEmpty
            var marmot = marmot(configuration, secretStore)
            try {
                files.recordHalfMadeAccounts()
                for (account in marmot.listAccounts()) if (!isSignedIn(account)) remove(account, marmot)
                val accounts = marmot.listAccounts()
                if (accounts.none(::isSignedIn)) {
                    if (files.holdsAccountBeside(accounts.map { it.label })) throw KannuError.AccountUnreadable
                    // MarmotKit leaves the ids, npubs and names it met in its cache of profiles, which
                    // is not encrypted and which no call of MarmotKit's clears.
                    val isErasable = !isNew && accounts.isEmpty() && !files.hasKeyToDelete
                    if (isErasable) closeStorage(marmot)
                    val isErased = isNew || isErasable && files.erase()
                    if (!isErased) CallLog.note { "a storage without an account could not be erased" }
                    SignOutMark(configuration.rootPath).run { read()?.let { write(it.copy(isRemoved = isErased)) } }
                    if (isErasable) marmot = marmot(configuration, secretStore)
                }
            } catch (error: Exception) {
                // An open storage holds its lock, and the next try would find it busy.
                withContext(NonCancellable) { runCatching { closeStorage(marmot) } }
                throw error
            }
            KannuClient(marmot, configuration)
        }

        private fun isSignedIn(account: AccountSummaryFfi) = !account.signedOut && !account.unlinked

        /** Kannu keeps no account that is signed out, such as one whose sign-in was cancelled. */
        private suspend fun remove(account: AccountSummaryFfi, marmot: Marmot) {
            try {
                marmot.removeAccount(account.label)
            } catch (error: MarmotKitException) {
                CallLog.note { "an account that is signed out was not removed: $error" }
            }
        }

        /** MarmotKit's databases are closed also after a close that failed. */
        private suspend fun closeStorage(marmot: Marmot) {
            if (marmot.storageIsClosed()) return
            try {
                marmot.shutdownAndClose()
            } catch (error: MarmotKitException) {
                if (!marmot.storageIsClosed()) throw error
                CallLog.note { "the storage closed with an error: $error" }
            }
        }

        private fun marmot(configuration: KannuConfiguration, secretStore: SecretStore?): Marmot {
            // Kannu draws no avatars or attachments yet, so MarmotKit fetches none: each fetch
            // would show the device's address to a server a group member chose.
            val options = MarmotOptions(
                relayPolicy = if (configuration.allowsLoopbackRelays) RelayPolicyFfi.ALLOW_LOOPBACK else null,
                secretStore = secretStore,
                attachmentAcquisitionMode = AttachmentAcquisitionModeFfi.HOST_MANAGED,
                disablePublicAvatarAcquisition = true,
                deployment = marmotDeploymentNeutral().copy(keychainService = configuration.keychainService),
            )
            return Marmot.newWithConfiguration(configuration.rootPath, configuration.relays, options)
        }
    }
}
