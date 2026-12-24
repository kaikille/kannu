package app.kannu.core.client

import app.kannu.core.models.Account
import app.kannu.core.models.Conversation
import dev.ipf.marmotkit.TimelineMessageChangeFfi
import dev.ipf.marmotkit.TimelineMessageRecordFfi
import dev.ipf.marmotkit.TimelineProjectionUpdateFfi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.isActive

/**
 * The chats that are open: MarmotKit's window on the newest rows of each, and the older ones read since.
 * The window, MarmotKit's events and a person who scrolls up each reach them on a thread of their own.
 */
internal class OpenChats(
    private val name: (accountId: String) -> String,
    private val read: (groupId: String, account: Account, span: MessageHistory.Span) -> MessageHistory.Page,
) {
    private class OpenChat(
        val groupId: String, val account: Account, val history: MessageHistory,
        private val send: (Conversation) -> Unit,
    ) {
        /** What the window last said of the chat, without its messages. */
        var state: Conversation? = null

        /** The window ended by itself. The next one of the same chat takes the older rows over. */
        var hasEnded = false

        fun shows(groupId: String, accountId: String) = this.groupId == groupId && account.id == accountId

        fun show() {
            state?.let { send(Mapping.conversation(it, history)) }
        }
    }

    private val chats = mutableListOf<OpenChat>()

    /** [openWindow] hands over what MarmotKit's window says until that ends. */
    fun conversation(
        groupId: String, account: Account,
        openWindow: suspend (windowMoved: (Conversation, List<MessageHistory.Row>) -> Unit) -> Unit,
    ): Flow<Conversation> = mappedChannelFlow {
        val chat = open(groupId, account) { trySend(it) }
        try {
            openWindow { state, rows -> windowMoved(chat, state, rows) }
        } finally {
            close(chat, isLeft = !isActive)
        }
    }

    @Synchronized
    private fun open(groupId: String, account: Account, send: (Conversation) -> Unit): OpenChat {
        val ended = chats.find { it.hasEnded && it.shows(groupId, account.id) }
        val history = ended?.history ?: MessageHistory { read(groupId, account, it) }
        chats -= listOfNotNull(ended)
        return OpenChat(groupId, account, history, send).also { chats += it }
    }

    @Synchronized
    private fun close(chat: OpenChat, isLeft: Boolean) {
        if (isLeft) chats -= chat else chat.hasEnded = true
    }

    @Synchronized
    private fun windowMoved(chat: OpenChat, state: Conversation, rows: List<MessageHistory.Row>) {
        chat.state = state
        chat.history.windowMoved(rows, state.hasOlder)
        chat.show()
    }

    /** Forgets the older rows kept for a next window. */
    @Synchronized
    fun leave(groupId: String, account: Account) {
        chats.removeAll { it.hasEnded && it.shows(groupId, account.id) }
    }

    /** Brings the older rows up to date. MarmotKit has stored the change by now. */
    @Synchronized
    fun follow(accountId: String, update: TimelineProjectionUpdateFfi) {
        for (chat in chats.filter { it.shows(update.groupIdHex, accountId) }) {
            var hasChanged = false
            for (change in update.changes) {
                val isOlder = when (change) {
                    is TimelineMessageChangeFfi.Upsert -> chat.history.update(row(change.message))
                    is TimelineMessageChangeFfi.Remove -> chat.history.remove(change.messageIdHex)
                }
                hasChanged = isOlder || hasChanged
            }
            if (hasChanged) chat.show()
        }
    }

    private fun row(record: TimelineMessageRecordFfi) =
        Mapping.row(record, mapOf(record.sender to name(record.sender)))

    @Synchronized
    fun loadOlder(groupId: String, account: Account): Int? {
        var found: Int? = null
        for (chat in chats.filter { it.shows(groupId, account.id) }) {
            found = chat.history.loadOlder()
            chat.show()
        }
        return found
    }
}
