package app.kannu.core.client

import android.content.Context
import app.kannu.core.calls.CallLog
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupCreation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.Member
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import dev.ipf.marmotkit.AccountSummaryFfi
import dev.ipf.marmotkit.AttachmentAcquisitionModeFfi
import dev.ipf.marmotkit.ChatListViewFfi
import dev.ipf.marmotkit.ConversationOpenModeFfi
import dev.ipf.marmotkit.EventsSubscription
import dev.ipf.marmotkit.Marmot
import dev.ipf.marmotkit.MarmotAndroid
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.MarmotOptions
import dev.ipf.marmotkit.OnboardingOptionsFfi
import dev.ipf.marmotkit.RelayPolicyFfi
import dev.ipf.marmotkit.SecretStore
import dev.ipf.marmotkit.SelfMembershipFfi
import dev.ipf.marmotkit.marmotDeploymentNeutral
import dev.ipf.marmotkit.use
import java.io.File
import java.util.UUID
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancelAndJoin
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
        command { if (!marmot.storageIsClosed()) marmot.shutdownAndClose() }
    }

    override suspend fun connectivityRestored() {
        try {
            command { marmot.notifyConnectivityRestored() }
        } catch (error: KannuError) {
            CallLog.note { "MarmotKit did not take the network's return: $error" }
        }
    }

    // Accounts

    override suspend fun accounts(): List<Account> = mapped {
        marmot.listAccounts().filter { !it.signedOut && !it.unlinked }.map(::account)
    }

    override suspend fun createAccount(): Account = command {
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
        val chats = marmot.presentedChatList(account.reference, includeArchived = true).rows
            .filter { it.row.selfMembership == SelfMembershipFfi.MEMBER }
        val titles = mutableListOf<ChatTitle>()
        var isComplete = true
        for (chat in chats) {
            try {
                val members = marmot.groupDetails(account.reference, chat.row.groupIdHex).members
                if (Mapping.isOnlyAdmin(members)) titles += Mapping.title(chat.presentation.title)
            } catch (error: MarmotKitException) {
                CallLog.note { "a chat's admins could not be read: $error" }
                isComplete = false
            }
        }
        OnlyAdminChats(titles, isComplete)
    }

    override suspend fun signOut(account: Account): SignOutResult = command {
        val result = Mapping.signOut(marmot.signOutAndWipe(account.reference))
        if (!result.isRemoved || marmot.listAccounts().isNotEmpty()) return@command result
        // MarmotKit leaves the account's id, npub and name in its cache of profiles, which is not
        // encrypted and which no call of MarmotKit's clears.
        close()
        val isErased = File(configuration.rootPath).deleteRecursively()
        result.copy(isRemoved = isErased, isStorageClosed = true)
    }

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
        // on the device.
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
        GroupCreation(result.groupIdHex, result.memberOutcomes.map(Mapping::outcome))
    }

    override suspend fun invite(
        members: List<Member>, groupId: String, account: Account,
    ): List<MemberOutcome> = command {
        marmot.inviteMembers(account.reference, groupId, members.map { it.id })
            .memberOutcomes.map(Mapping::outcome)
    }

    override suspend fun acceptInvitation(groupId: String, account: Account) {
        command { marmot.acceptGroupInvite(account.reference, groupId) }
    }

    override suspend fun declineInvitation(groupId: String, account: Account) {
        command { marmot.declineGroupInvite(account.reference, groupId) }
    }

    override suspend fun members(groupId: String, account: Account): List<GroupMember> = mapped {
        marmot.groupMembers(account.reference, groupId).map {
            GroupMember(it.memberIdHex, name(it.memberIdHex))
        }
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

    override fun conversation(groupId: String, account: Account): Flow<Conversation> = mappedFlow {
        marmot.openConversationWindow(
            account.reference, groupId, ConversationOpenModeFfi.LATEST, messageIdHex = null,
            initialRows = CONVERSATION_ROWS, timeoutMs = 0u,
        ).use { window ->
            try {
                window.snapshot()?.use { emit(Mapping.conversation(it)) }
                while (true) {
                    val next = window.next() ?: break
                    next.use { emit(Mapping.conversation(it)) }
                }
            } finally {
                withContext(NonCancellable) { window.cancel() }
            }
        }
    }

    override suspend fun sendText(text: String, groupId: String, account: Account) {
        // MarmotKit records the message before any relay answers and shows it in the open
        // conversation as pending, so the chat view needs no copy of its own.
        command {
            marmot.sendTextWithClientToken(
                account.reference, groupId, text, clientToken = UUID.randomUUID().toString())
        }
    }

    override suspend fun markRead(messageId: String, groupId: String, account: Account) {
        command { marmot.markTimelineMessageRead(account.reference, groupId, messageId) }
    }

    // Group events

    override suspend fun sendGroupEvent(
        kind: Int, content: String, tags: List<List<String>>, groupId: String, account: Account,
    ) {
        val summary = command {
            marmot.sendCustomEvent(account.reference, groupId, kind.toULong(), tags, content)
        }
        CallLog.note {
            "MarmotKit took $kind: ${summary.acceptDisposition}, published ${summary.published}"
        }
    }

    // Helpers

    /** For every call that changes something. A call that only reads takes [mapped]. */
    private suspend fun <T> command(body: suspend () -> T): T = scope.toTheEnd(body)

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
            // Kannu draws no avatars or attachments yet, so MarmotKit fetches none: each fetch
            // would show the device's address to a server a group member chose.
            val options = MarmotOptions(
                relayPolicy = if (configuration.allowsLoopbackRelays) RelayPolicyFfi.ALLOW_LOOPBACK else null,
                secretStore = secretStore,
                attachmentAcquisitionMode = AttachmentAcquisitionModeFfi.HOST_MANAGED,
                disablePublicAvatarAcquisition = true,
                deployment = marmotDeploymentNeutral().copy(keychainService = configuration.keychainService),
            )
            KannuClient(
                Marmot.newWithConfiguration(configuration.rootPath, configuration.relays, options),
                configuration,
            )
        }
    }
}
