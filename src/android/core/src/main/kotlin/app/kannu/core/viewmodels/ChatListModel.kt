package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.Chat
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.delay

class ChatListModel(
    val account: Account,
    private val service: ChatService,
    private val retryInterval: Duration = 1.seconds,
    /** Runs before an invitation is accepted, with its group. */
    private val beforeAccepting: suspend (String) -> Unit = {},
) {
    var chats: List<Chat> by mutableStateOf(emptyList())
        private set
    var invitations: List<Chat> by mutableStateOf(emptyList())
        private set
    var isLoaded by mutableStateOf(false)
        private set

    /** The invitation being accepted or declined. */
    var answering: String? by mutableStateOf(null)
        private set
    /** Why an invitation could not be answered. */
    var error: KannuError? by mutableStateOf(null)

    /** Why the list cannot be followed, until it can again. */
    var listError: KannuError? by mutableStateOf(null)
        private set

    /** Follows the account's chat list until the view goes away. */
    suspend fun observe() {
        while (true) {
            try {
                service.chats(account).collect { rows ->
                    val (invitations, chats) = rows.partition { it.isInvitation }
                    this.invitations = invitations
                    this.chats = chats
                    isLoaded = true
                    listError = null
                }
                return
            } catch (_: KannuError.NotReady) {
                // MarmotKit is still preparing the list after a first start.
                delay(retryInterval)
            } catch (error: KannuError) {
                listError = error
                delay(retryInterval)
            }
        }
    }

    suspend fun accept(invitation: Chat) = answer(invitation) {
        beforeAccepting(invitation.id)
        service.acceptInvitation(invitation.id, account)
    }

    suspend fun decline(invitation: Chat) =
        answer(invitation) { service.declineInvitation(invitation.id, account) }

    private suspend fun answer(invitation: Chat, body: suspend () -> Unit) {
        if (answering != null) return
        answering = invitation.id
        try {
            body()
        } catch (error: KannuError) {
            this.error = error
        } finally {
            answering = null
        }
    }
}
