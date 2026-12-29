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
import app.kannu.core.models.GroupRoster
import app.kannu.core.models.Member
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.core.models.StoredGroupEvent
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

    /** Runs before the group has an event. */
    var beforeSendingEvent: suspend (SentEvent) -> Unit = {}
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

    /** Fails [catchUp] alone, and [roster] alone for one group. */
    var catchUpFailure: KannuError? = null
    val rosterFailures = mutableMapOf<String, KannuError>()

    /** Runs inside [catchUp], for what the relays held back, and inside [roster] once it has the answer. */
    var duringCatchUp: suspend () -> Unit = {}
    var duringRoster: suspend () -> Unit = {}

    /** The groups each [catchUp] was asked for. */
    val catchUps = mutableListOf<Set<String>>()

    /** The groups whose relays never answer in [catchUp]. */
    val silentGroups = mutableSetOf<String>()
    private val rosters = mutableMapOf<String, GroupRoster>()

    /**
     * Keeps what [sendGroupEvent] is given from the group until [publishHeld], [dropHeld] or [refuseHeld],
     * which leaves it among the stored events for good, as MarmotKit does with one it refused.
     */
    var holdsBack = false
    private val storedEvents = mutableListOf<GroupEvent>()
    private val heldEvents = mutableListOf<GroupEvent>()
    private val refusedEvents = mutableListOf<GroupEvent>()

    /** Dates what is held back. */
    var clock: () -> Instant = Instant::now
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
        changeRoster(groupId) { copy(devices = ids.associateWith { 1 }) }
    }

    /** This device is in every group until told otherwise. */
    fun changeRoster(groupId: String, change: GroupRoster.() -> GroupRoster) {
        rosters[groupId] = rosterOf(groupId).change()
    }

    private fun rosterOf(groupId: String) = rosters[groupId] ?: GroupRoster(isThisDeviceIn = true)

    fun setDeviceCount(groupId: String, memberId: String, count: Int) =
        changeRoster(groupId) { copy(devices = devices + (memberId to count)) }

    /** Without an event, as MarmotKit may leave it. Nothing can be sent to the group from then on. */
    fun disband(groupId: String) = changeRoster(groupId) { copy(isThisDeviceIn = false, isDisbanded = true) }

    /** Tells of the event, and stores a message too. */
    fun pushEvent(event: GroupEvent) {
        if (event.payload is GroupEvent.Payload.Message) storedEvents += event
        check(groupEvents.tryEmit(event))
    }

    /** Takes a stored message away, as MarmotKit does once the group went on without it. */
    fun invalidate(content: String) {
        storedEvents.removeAll { (it.payload as GroupEvent.Payload.Message).message.content == content }
    }

    fun publishHeld() {
        val held = heldEvents.toList()
        heldEvents.clear()
        for ((_, groupId, payload) in held) {
            val message = (payload as GroupEvent.Payload.Message).message
            hub?.carry(message.kind, message.content, groupId, message.senderId)
        }
    }

    fun dropHeld() = heldEvents.clear()

    fun refuseHeld() {
        refusedEvents += heldEvents
        heldEvents.clear()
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

    override suspend fun signOut(
        account: Account, leaveRooms: suspend () -> Unit, endShares: suspend () -> Boolean,
    ): SignOutResult {
        answer()
        unreadSignOut = SignOutResult.interrupted
        leaveRooms()
        if (!endShares()) signOutResult = signOutResult.copy(isSharingUntold = true)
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

    override suspend fun catchUp(groupIds: Set<String>, account: Account): Set<String> {
        catchUps += groupIds
        answer()
        catchUpFailure?.let { throw it }
        duringCatchUp()
        return groupIds.filterTo(mutableSetOf()) { it !in silentGroups && !rosterOf(it).isDisbanded }
    }

    override suspend fun roster(groupId: String, account: Account): GroupRoster {
        answer()
        rosterFailures[groupId]?.let { throw it }
        return rosterOf(groupId).also { duringRoster() }
    }

    override suspend fun sendGroupEvent(
        kind: Int, content: String, tags: List<List<String>>, groupId: String, account: Account,
    ): Boolean {
        val event = SentEvent(kind, content, groupId)
        beforeSending()
        beforeSendingEvent(event)
        answer()
        sendFailure?.let { throw it }
        if (rosterOf(groupId).isDisbanded) throw KannuError.Other("disbanded")
        sentEvents += event
        if (holdsBack) {
            val message = GroupMessage("held-${sentEvents.size}", account.id, kind, content, emptyList(), clock())
            heldEvents += GroupEvent(account.id, groupId, GroupEvent.Payload.Message(message))
            return false
        }
        hub?.carry(kind, content, groupId, account.id)
        return true
    }

    override suspend fun storedGroupEvents(
        groupId: String, kinds: List<Int>, account: Account,
    ): List<StoredGroupEvent> {
        answer()
        fun from(events: List<GroupEvent>, arePublished: Boolean) =
            events.filter { it.groupId == groupId && it.accountId == account.id }
                .map { (it.payload as GroupEvent.Payload.Message).message }
                .filter { it.kind in kinds }.map { StoredGroupEvent(it, arePublished) }
        return from(storedEvents, true) + from(heldEvents, false) + from(refusedEvents, false)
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
            service.pushEvent(GroupEvent(accountId, groupId, GroupEvent.Payload.Message(message)))
        }
    }
}
