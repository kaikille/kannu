package app.kannu.core.client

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
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.SharedFlow

/**
 * Everything the view models ask of the chat backend. [KannuClient] is the one that talks to
 * MarmotKit; tests use a fake. A call that fails throws a [KannuError].
 */
interface ChatService {
    suspend fun start()
    suspend fun close()

    /** Tells MarmotKit the network is usable again, so sends waiting on a retry go out now. */
    suspend fun connectivityRestored()

    /** Whether any relay is connected now. */
    suspend fun isConnected(): Boolean

    /**
     * The groups among these whose relays answered in this call, with everything they had to say taken
     * in, so that the rosters are as the relays have them. Takes 3 to 11 seconds, and some 12 more for
     * each message that the account is sending to a silent relay.
     */
    suspend fun catchUp(groupIds: Set<String>, account: Account): Set<String>

    suspend fun accounts(): List<Account>
    suspend fun createAccount(): Account
    suspend fun setupState(account: Account): AccountSetupState

    /** The account's key as an nsec, for the person to keep. Never logged. */
    suspend fun secretKey(account: Account): String

    /** The chats with other members whose only admin is the account. It cannot leave them. */
    suspend fun onlyAdminChats(account: Account): OnlyAdminChats

    /**
     * Leaves the account's chats and removes its key and its messages from this device. The next
     * service opened on the storage erases what is left of it. [leaveRooms] and [endShares] run before
     * that, side by side, once a restart of the app would ask whether to finish. [endShares] ends the
     * account's location shares and says whether every group was told.
     */
    suspend fun signOut(
        account: Account, leaveRooms: suspend () -> Unit = {}, endShares: suspend () -> Boolean = { true },
    ): SignOutResult

    /** What the last sign-out left behind, kept over a restart of the app until it was read. */
    suspend fun unreadSignOut(): SignOutResult?
    suspend fun signOutWasRead()

    suspend fun beginSignIn(secretKey: String): SignInProgress

    /** The unfinished sign-in of an account, or null when it has none. */
    suspend fun pendingSignIn(accountId: String): SignInProgress?
    fun signInUpdates(accountId: String): Flow<SignInProgress>

    /** Runs the checks until they finish or need the user. */
    suspend fun continueSignIn(accountId: String): SignInProgress
    suspend fun performSignIn(command: SignInCommand, progress: SignInProgress): SignInProgress
    suspend fun cancelSignIn(accountId: String)

    /** Reads an npub, a hex key, an nprofile or a `nostr:` link. */
    suspend fun resolveMember(reference: String): Member
    suspend fun createGroup(name: String, members: List<Member>, account: Account): GroupCreation
    suspend fun invite(members: List<Member>, groupId: String, account: Account): List<MemberOutcome>
    suspend fun acceptInvitation(groupId: String, account: Account)
    suspend fun declineInvitation(groupId: String, account: Account)

    /** The accounts in the group now, each once however many devices it has there. */
    suspend fun members(groupId: String, account: Account): List<GroupMember>
    suspend fun roster(groupId: String, account: Account): GroupRoster

    fun chats(account: Account): Flow<List<Chat>>

    /** When the flow ends by itself, the next one of the same chat still has the older messages read for it. */
    fun conversation(groupId: String, account: Account): Flow<Conversation>

    /** Call when the chat is no longer read, so nothing is kept for a next flow. */
    suspend fun leaveConversation(groupId: String, account: Account)

    /**
     * Reads one page of rows from before those of the open chat, whose flow then carries them too.
     * Answers how many of them are messages, which can be none, or null when no row is older.
     */
    suspend fun loadOlder(groupId: String, account: Account): Int?
    suspend fun sendText(text: String, groupId: String, account: Account)

    /**
     * Takes a message that did not go out from the chat, on this device alone. False when no such
     * message is there, as when it went out after all. Throws [KannuError.NotReady] while MarmotKit may
     * still publish it.
     */
    suspend fun discardFailedSend(messageId: String, groupId: String, account: Account): Boolean

    /** What was written in the chat and not sent, or an empty text. */
    suspend fun draft(groupId: String, account: Account): String
    suspend fun saveDraft(text: String, groupId: String, account: Account)
    suspend fun markRead(messageId: String, groupId: String, account: Account)

    /**
     * Sends an app-defined event to the group, encrypted like any message. The voice room's
     * events and those of a location share go through here. False while MarmotKit holds it back, which
     * can end in dropping it: [storedGroupEvents] tells.
     */
    suspend fun sendGroupEvent(
        kind: Int, content: String, tags: List<List<String>>, groupId: String, account: Account,
    ): Boolean

    /**
     * The group's events of these kinds that this device has stored, the newest last. One the group
     * went on without is not among them. One of this device's own that was dropped stays, as not
     * published.
     */
    suspend fun storedGroupEvents(groupId: String, kinds: List<Int>, account: Account): List<StoredGroupEvent>

    /** Every group event of every account on this device, from the moment of collecting. */
    val groupEvents: SharedFlow<GroupEvent>
}

sealed class KannuError(message: String? = null) : Exception(message, null, false, false) {
    /** Another process holds the storage root. */
    data object StorageBusy : KannuError()

    /** The storage holds an account that MarmotKit does not list. Nothing of it is deleted. */
    data object AccountUnreadable : KannuError()

    /** A file could not be written, as on a full disk, so what was asked did not begin. */
    data object StorageNotWritable : KannuError()
    data object InvalidMemberReference : KannuError()
    data object InvalidSecretKey : KannuError()
    data object AccountAlreadyOnDevice : KannuError()
    data object NotReady : KannuError()

    /** So who is in the group is not known, and nothing that only its members may have goes there. */
    data object NoRelayAnswered : KannuError()

    /** The person or the system refused Kannu the microphone. */
    data object MicrophoneDenied : KannuError()

    /** MarmotKit's own description, for errors the app has no wording for. */
    data class Other(val description: String) : KannuError(description)

    companion object {
        fun of(error: Throwable): KannuError = error as? KannuError
            ?: Other(listOfNotNull(error::class.simpleName, error.message).joinToString(": "))
    }
}
