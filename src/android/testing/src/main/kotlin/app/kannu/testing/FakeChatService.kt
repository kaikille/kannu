package app.kannu.testing

import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupCreation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.Member
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import java.time.Instant
import java.util.UUID
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flow

/** A chat backend that answers from memory and records what it was asked. */
class FakeChatService : ChatService {
    var storedAccounts = listOf<Account>()
    var setupStates = listOf(AccountSetupState.NetworkReady)
    var pending: SignInProgress? = null
    var signInResults = listOf<SignInProgress>()
    var memberOutcomes = listOf<MemberOutcome.Status>()
    var signOutResult = SignOutResult()
    var unreadSignOut: SignOutResult? = null
    var onlyAdminChats = OnlyAdminChats(titles = emptyList(), isComplete = true)
    var groupMembers = mapOf<String, List<GroupMember>>()
    var failure: KannuError? = null
    var accountsFailure: KannuError? = null
    var closeFailure: KannuError? = null
    var hasRelay = true

    /** Breaks the chat list off after its first rows. */
    var chatListFailure: KannuError? = null
    var sendFailure: KannuError? = null
    var draftFailure: KannuError? = null
    var discardFailure: KannuError? = null

    /** How many messages each page of older rows holds, in the order they are read. */
    var olderPages = listOf<Int>()
    var olderFailure: KannuError? = null

    /** What discarding a failed send answers. */
    var isDiscarded = true

    /** Thrown by the first calls that open a chat list or a conversation. */
    var notReadyCount = 0

    /** Carries what this account sends to the other accounts of a test. */
    var hub: FakeGroupHub? = null

    /** The time a call takes, for a picture of the app while it waits. */
    var beforeAnswering: suspend () -> Unit = {}

    var beforeSending: suspend () -> Unit = {}
    var beforeSigningOut: () -> Unit = {}
    var beforeClosing: suspend () -> Unit = {}

    val commands = mutableListOf<SignInCommand>()
    val cancelledSignIns = mutableListOf<String>()
    val signedOut = mutableListOf<String>()
    val sentTexts = mutableListOf<String>()

    /** The stored drafts by group. */
    val drafts = mutableMapOf<String, String>()

    /** What was sent, discarded and stored in the chats, in that order. */
    val writes = mutableListOf<String>()
    val readMarks = mutableListOf<String>()
    var olderReads = 0
        private set

    /** The chats whose reader went away. */
    val left = mutableListOf<String>()
    val accepted = mutableListOf<String>()
    val declined = mutableListOf<String>()
    val createdGroups = mutableListOf<Pair<String, List<Member>>>()
    val invited = mutableListOf<List<Member>>()
    val sentEvents = mutableListOf<SentEvent>()
    var restoredConnectivity = 0
        private set
    var isClosed = false
        private set

    data class SentEvent(val kind: Int, val content: String, val groupId: String)

    // Each keeps its last value, so a test or a picture may push before the model listens.
    val chatFeed = MutableSharedFlow<List<Chat>>(replay = 1)
    val conversationFeed = MutableSharedFlow<Conversation>(replay = 1)
    val signInFeed = MutableSharedFlow<SignInProgress>(replay = 1)
    override val groupEvents = MutableSharedFlow<GroupEvent>(extraBufferCapacity = 1024)

    fun setMembers(groupId: String, vararg ids: String) {
        groupMembers += groupId to ids.map { GroupMember(it, it.replaceFirstChar(Char::uppercase)) }
    }

    private suspend fun answer() {
        beforeAnswering()
        failure?.let { throw it }
    }

    override suspend fun start() = answer()
    override suspend fun close() {
        beforeClosing()
        isClosed = true
        closeFailure?.let { throw it }
    }

    override suspend fun connectivityRestored() {
        restoredConnectivity += 1
    }

    override suspend fun isConnected(): Boolean {
        answer()
        return hasRelay
    }

    override suspend fun accounts(): List<Account> {
        accountsFailure?.let { throw it }
        return storedAccounts
    }

    override suspend fun createAccount(): Account {
        answer()
        return testAccount("created").also { storedAccounts += it }
    }

    override suspend fun setupState(account: Account): AccountSetupState = setupStates.first().also {
        if (setupStates.size > 1) setupStates = setupStates.drop(1)
    }

    override suspend fun secretKey(account: Account): String {
        answer()
        return "nsec1${account.id}"
    }

    override suspend fun onlyAdminChats(account: Account): OnlyAdminChats {
        answer()
        return onlyAdminChats
    }

    override suspend fun signOut(account: Account, leaveRooms: suspend () -> Unit): SignOutResult {
        answer()
        unreadSignOut = SignOutResult.interrupted
        leaveRooms()
        beforeSigningOut()
        signedOut += account.id
        storedAccounts -= account
        unreadSignOut = signOutResult
        return signOutResult
    }

    override suspend fun unreadSignOut(): SignOutResult? = unreadSignOut

    override suspend fun signOutWasRead() {
        unreadSignOut = null
    }

    private fun nextSignIn() = signInResults.first().also { signInResults = signInResults.drop(1) }

    override suspend fun beginSignIn(secretKey: String): SignInProgress {
        answer()
        if (!secretKey.startsWith("nsec1")) throw KannuError.InvalidSecretKey
        return nextSignIn()
    }

    override suspend fun pendingSignIn(accountId: String): SignInProgress? = pending

    override fun signInUpdates(accountId: String): Flow<SignInProgress> = signInFeed

    override suspend fun continueSignIn(accountId: String): SignInProgress {
        answer()
        return nextSignIn()
    }

    override suspend fun performSignIn(command: SignInCommand, progress: SignInProgress): SignInProgress {
        answer()
        commands += command
        return nextSignIn()
    }

    override suspend fun cancelSignIn(accountId: String) {
        cancelledSignIns += accountId
        pending = null
        storedAccounts = storedAccounts.filter { it.id != accountId }
    }

    override suspend fun resolveMember(reference: String): Member {
        val trimmed = reference.trim()
        if (!trimmed.startsWith("npub1")) throw KannuError.InvalidMemberReference
        return Member(trimmed.removePrefix("npub1"), trimmed)
    }

    override suspend fun createGroup(name: String, members: List<Member>, account: Account): GroupCreation {
        answer()
        createdGroups += name to members
        val outcomes = outcomes(members)
        val isCreated = members.isEmpty() || outcomes.any { it.status == MemberOutcome.Status.Added }
        return GroupCreation(if (isCreated) "group-${createdGroups.size}" else null, outcomes)
    }

    override suspend fun invite(members: List<Member>, groupId: String, account: Account): List<MemberOutcome> {
        answer()
        invited += members
        return outcomes(members)
    }

    private fun outcomes(members: List<Member>) = members.mapIndexed { index, member ->
        MemberOutcome(member.id, memberOutcomes.getOrElse(index) { MemberOutcome.Status.Added })
    }

    override suspend fun acceptInvitation(groupId: String, account: Account) {
        answer()
        accepted += groupId
    }

    override suspend fun declineInvitation(groupId: String, account: Account) {
        answer()
        declined += groupId
    }

    override suspend fun members(groupId: String, account: Account): List<GroupMember> {
        answer()
        return groupMembers[groupId].orEmpty()
    }

    override fun chats(account: Account): Flow<List<Chat>> = flow {
        chatListFailure?.let {
            emit(chatFeed.first())
            throw it
        }
        emitAll(feed(chatFeed))
    }

    override fun conversation(groupId: String, account: Account): Flow<Conversation> = feed(conversationFeed)

    override suspend fun leaveConversation(groupId: String, account: Account) {
        left += groupId
    }

    override suspend fun loadOlder(groupId: String, account: Account): Int? {
        olderReads += 1
        beforeAnswering()
        olderFailure?.let { throw it }
        return olderPages.firstOrNull().also { olderPages = olderPages.drop(1) }
    }

    private fun <T> feed(updates: Flow<T>): Flow<T> = flow {
        failure?.let { throw it }
        if (notReadyCount > 0) {
            notReadyCount -= 1
            throw KannuError.NotReady
        }
        emitAll(updates)
    }

    override suspend fun sendText(text: String, groupId: String, account: Account) {
        answer()
        sentTexts += text
        writes += "sent $text"
    }

    override suspend fun discardFailedSend(messageId: String, groupId: String, account: Account): Boolean {
        discardFailure?.let { throw it }
        writes += "discarded $messageId"
        return isDiscarded
    }

    override suspend fun draft(groupId: String, account: Account): String {
        draftFailure?.let { throw it }
        return drafts[groupId].orEmpty()
    }

    override suspend fun saveDraft(text: String, groupId: String, account: Account) {
        draftFailure?.let { throw it }
        drafts[groupId] = text
        writes += "stored $text"
    }

    override suspend fun markRead(messageId: String, groupId: String, account: Account) {
        readMarks += messageId
    }

    override suspend fun sendGroupEvent(
        kind: Int, content: String, tags: List<List<String>>, groupId: String, account: Account,
    ) {
        answer()
        beforeSending()
        sendFailure?.let { throw it }
        sentEvents += SentEvent(kind, content, groupId)
        hub?.carry(kind, content, groupId, account.id)
    }
}

/**
 * A group in memory: what one account's service sends reaches every account's event stream, the
 * sender's own too, as a relay would deliver it.
 */
class FakeGroupHub(private val now: () -> Instant = Instant::now) {
    private val services = mutableListOf<Pair<String, FakeChatService>>()

    fun add(service: FakeChatService, accountId: String) {
        services += accountId to service
        service.hub = this
    }

    fun carry(kind: Int, content: String, groupId: String, senderId: String) {
        val message = GroupMessage(UUID.randomUUID().toString(), senderId, kind, content, emptyList(), now())
        for ((accountId, service) in services) {
            check(service.groupEvents.tryEmit(GroupEvent(accountId, groupId, GroupEvent.Payload.Message(message))))
        }
    }
}
