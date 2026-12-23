package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.Conversation
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.delay

class ConversationModel(
    val account: Account,
    val groupId: String,
    private val service: ChatService,
    private val retryInterval: Duration = 1.seconds,
) {
    var conversation: Conversation? by mutableStateOf(null)
        private set
    var draft by mutableStateOf("")
    var error: KannuError? by mutableStateOf(null)

    private var lastMarkedRead: String? = null

    val canSend: Boolean get() = conversation?.canSend == true && draft.isNotBlank()
    val canJoinRoom: Boolean get() = conversation?.canSend == true

    /** Follows the chat until the view goes away. */
    suspend fun observe() {
        while (true) {
            try {
                service.conversation(groupId, account).collect { conversation = it }
                return
            } catch (_: KannuError.NotReady) {
                delay(retryInterval)
            } catch (error: KannuError) {
                this.error = error
                untilRead(retryInterval) { this.error }
            }
        }
    }

    suspend fun send() {
        if (!canSend) return
        val text = draft.trim()
        draft = ""
        try {
            service.sendText(text, groupId, account)
        } catch (error: KannuError) {
            draft = if (draft.isBlank()) text else "$text\n$draft"
            this.error = error
        }
    }

    /**
     * Call when a message scrolls into view. Only the newest message moves the read marker, so
     * reading old history marks nothing.
     */
    suspend fun appeared(message: ChatMessage) {
        if (message.content !is ChatMessage.Content.Text) return
        if (message.id != conversation?.messages?.lastOrNull()?.id || message.id == lastMarkedRead) return
        lastMarkedRead = message.id
        try {
            service.markRead(message.id, groupId, account)
        } catch (_: KannuError) {
            // The next message to appear moves the marker past this one.
        }
    }
}
