package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.Conversation
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/**
 * One chat, with what is written in it and what of that is on its way out. It outlives the chat's view,
 * since a chat can be left and opened again before a send has ended. [scope] outlives the view too.
 */
class ConversationModel(
    val account: Account,
    val groupId: String,
    private val service: ChatService,
    private val scope: CoroutineScope,
    private val retryInterval: Duration = 1.seconds,
) {
    private class Sending(val text: String) {
        var hasFailed = false
    }

    var conversation: Conversation? by mutableStateOf(null)
        private set

    /** What the message field holds. It is stored once nothing was typed for a pause. */
    var draft: String
        get() = written
        set(value) {
            if (value == written) return
            written = value
            typing?.cancel()
            typing = scope.launch {
                delay(pause)
                withContext(NonCancellable) { keep() }
            }
        }

    /** What the person has still to be told, one error after the other in the order they came. */
    val error: KannuError? get() = errors.firstOrNull()

    val canSend: Boolean get() = conversation?.canSend == true && draft.isNotBlank()
    val canJoinRoom: Boolean get() = conversation?.canSend == true

    private var written by mutableStateOf("")
    private val errors = mutableStateListOf<KannuError>()

    /** The messages whose text is on its way again, and the lost ones it was sent for already. */
    private var sendingAgain by mutableStateOf(emptySet<String>())
    private var sentAgain by mutableStateOf(emptySet<String>())

    /**
     * The texts on their way that no row holds for certain, the oldest first. One that did not go out
     * waits here for the ones after it, so they come back in the order they were written.
     */
    private val underWay = mutableListOf<Sending>()
    private var typing: Job? = null
    private var isLoaded = false
    private val loading = Mutex()
    private val storing = Mutex()
    private var lastMarkedRead: String? = null
    private var reading: Job? = null
    private var hasFailedToLoad = false

    /** Whether the person has been told already that messages could not be read. */
    private val hasFailedToRead: Boolean get() = hasFailedToLoad || conversation?.failure != null

    /** Follows the chat until the view goes away. From then on a lost message can be sent again once more. */
    suspend fun observe() {
        sentAgain = emptySet()
        hasFailedToLoad = false
        conversation = conversation?.copy(failure = null)
        scope.launch { ifPossible { load() } }
        try {
            while (true) {
                try {
                    service.conversation(groupId, account).collect(::show)
                    return
                } catch (_: KannuError.NotReady) {
                    delay(retryInterval)
                } catch (error: KannuError) {
                    tell(error)
                    untilRead(retryInterval) { errors.find { it == error } }
                }
            }
        } finally {
            reading?.cancel()
            withContext(NonCancellable) { service.leaveConversation(groupId, account) }
        }
    }

    private fun show(next: Conversation) {
        next.failure?.let { if (!hasFailedToRead) tell(it) }
        conversation = next
        // Voice room events are rows too, and can fill the whole window the chat opens with.
        if (next.messages.size < SCREENFUL) loadOlder()
    }

    /** Reads on until a screenful more messages are there, or none are left. */
    fun loadOlder() {
        if (reading?.isActive == true || conversation?.hasOlder != true) return
        reading = scope.launch {
            var found = 0
            try {
                while (found < SCREENFUL) found += service.loadOlder(groupId, account) ?: break
                hasFailedToLoad = false
            } catch (error: KannuError) {
                if (!hasFailedToRead) tell(error)
                hasFailedToLoad = true
            }
        }
    }

    /** Stores what is written, as the chat or the app leaves the screen. */
    suspend fun leave() = ifPossible {
        load()
        store()
    }

    fun closeError() {
        errors.removeFirstOrNull()
    }

    suspend fun send() {
        if (!canSend) return
        val sending = begin(draft.trim())
        draft = ""
        deliver(sending)
    }

    /** Whether a message did not go out and its text can be sent once more. */
    fun canSendAgain(message: ChatMessage): Boolean =
        conversation?.canSend == true && message.content is ChatMessage.Content.Text &&
            (message.delivery == ChatMessage.Delivery.Failed || message.delivery == ChatMessage.Delivery.Lost) &&
            message.id !in sendingAgain && message.id !in sentAgain

    /** Sends the text of such a message as a new one, in place of the old one where Marmot lets that go. */
    suspend fun sendAgain(message: ChatMessage) {
        if (!canSendAgain(message)) return
        val text = (message.content as ChatMessage.Content.Text).text
        sendingAgain += message.id
        try {
            if (message.delivery == ChatMessage.Delivery.Failed) return sendInPlaceOf(message.id, text)
            service.sendText(text, groupId, account)
            sentAgain += message.id
        } catch (error: KannuError) {
            tell(error)
        } finally {
            sendingAgain -= message.id
        }
    }

    fun canDiscard(message: ChatMessage): Boolean =
        message.delivery == ChatMessage.Delivery.Failed && message.id !in sendingAgain

    /** Takes a message that did not go out from the chat, on this device alone. */
    suspend fun discard(message: ChatMessage) {
        if (!canDiscard(message)) return
        try {
            service.discardFailedSend(message.id, groupId, account)
        } catch (error: KannuError) {
            tell(error)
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

    private fun tell(error: KannuError) {
        if (error !in errors) errors += error
    }

    private suspend fun sendInPlaceOf(messageId: String, text: String) {
        val sending = begin(text)
        // The row holds the only copy of the text, so the stored draft holds it meanwhile.
        try {
            load()
            store()
        } catch (error: KannuError) {
            return end(sending, error)
        }
        val isDiscarded = try {
            service.discardFailedSend(messageId, groupId, account)
        } catch (error: KannuError) {
            // Marmot can answer too late and discard it all the same.
            return end(sending, error, isTextLoose = error != KannuError.NotReady)
        }
        if (isDiscarded) deliver(sending) else end(sending)
    }

    private fun begin(text: String) = Sending(text).also { underWay += it }

    private suspend fun deliver(sending: Sending) {
        try {
            service.sendText(sending.text, groupId, account)
        } catch (error: KannuError) {
            return end(sending, error, isTextLoose = true)
        }
        end(sending)
    }

    /** [isTextLoose]: whether no row holds the text of a send that failed. */
    private suspend fun end(sending: Sending, error: KannuError? = null, isTextLoose: Boolean = false) {
        if (isTextLoose) sending.hasFailed = true else underWay -= sending
        while (underWay.lastOrNull()?.hasFailed == true) {
            written = joined(underWay.removeAt(underWay.lastIndex).text, written)
        }
        error?.let(::tell)
        keep()
    }

    private suspend fun load(): Unit = loading.withLock {
        if (isLoaded) return
        val stored = service.draft(groupId, account)
        isLoaded = true
        if (stored.isNotEmpty()) written = joined(stored, written)
        // What was typed until now could not be stored.
        if (kept() != stored) keep()
    }

    /** One after the other, so that an older text never takes the place of a newer one. */
    private suspend fun store() {
        if (isLoaded) storing.withLock { service.saveDraft(kept(), groupId, account) }
    }

    private suspend fun keep() = ifPossible { store() }

    /** What the stored draft is to hold. A text on its way may come back, so it is in there too. */
    private fun kept(): String = underWay.foldRight(written) { each, rest -> joined(each.text, rest) }

    private suspend fun ifPossible(work: suspend () -> Unit) {
        try {
            work()
        } catch (_: KannuError) {
            // The next change of the draft, or the next time the chat is opened or left, tries again.
        }
    }

    internal companion object {
        const val SCREENFUL = 40
        private val pause = 500.milliseconds

        private fun joined(text: String, rest: String) = if (rest.isEmpty()) text else "$text\n$rest"
    }
}
