package app.kannu.core.client

import app.kannu.core.models.ChatMessage
import app.kannu.core.models.Conversation
import app.kannu.testing.testAccount
import app.kannu.testing.testConversation
import dev.ipf.marmotkit.ChatListUpdateTriggerFfi
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.TimelineMessageChangeFfi
import dev.ipf.marmotkit.TimelineProjectionUpdateFfi
import dev.ipf.marmotkit.TimelineRemoveReasonFfi
import dev.ipf.marmotkit.TimelineUpdateTriggerFfi
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class OpenChatsTests {
    private val me = testAccount("me")

    /** The rows of every chat, of which a window holds the newest 4 and a page 3. */
    private var stored = (0..9).toList()
    private val edits = mutableMapOf<Int, String>()
    private var fails = false
    private var reads = 0

    private val chats = OpenChats(name = { "Name of $it" }) { _, _, span ->
        reads += 1
        if (fails) throw MarmotKitException.RuntimeBusy()
        fun index(position: MessageHistory.Position) = stored.indexOf(position.timelineAt.toInt())
        when (span) {
            is MessageHistory.Span.Before -> stored.take(index(span.position)).let {
                page(it.takeLast(if (span.isNearest) 1 else 3), hasOlder = it.size > 3)
            }
            is MessageHistory.Span.After ->
                page(stored.drop(index(span.position) + 1).take(if (span.isNearest) 1 else 3), hasOlder = true)
            MessageHistory.Span.Last -> page(stored.takeLast(1), hasOlder = true)
        }
    }

    private fun page(ids: List<Int>, hasOlder: Boolean) =
        MessageHistory.Page(ids.map { Mapping.row(stored(it), mapOf("alice" to "Alice")) }, hasOlder)

    private fun stored(id: Int) = record(id = "m$id", timelineAt = id.toULong(), text = edits[id] ?: "$id")

    private fun tell(
        change: TimelineMessageChangeFfi, groupId: String = "g1", accountId: String = me.id,
    ) = chats.follow(accountId, TimelineProjectionUpdateFfi(
        groupId, emptyList(), listOf(change), chatListRow = null, ChatListUpdateTriggerFfi.SNAPSHOT_REFRESH))

    private fun changed(id: Int) =
        TimelineMessageChangeFfi.Upsert(TimelineUpdateTriggerFfi.MESSAGE_EDITED_OR_REPROJECTED, stored(id))

    private class Ended(val error: Exception?)

    /** A reader of a chat whose window the test moves and ends. */
    private inner class Reader(scope: CoroutineScope) {
        private val moves = Channel<Ended?>(Channel.UNLIMITED)
        private val shown = MutableStateFlow<Conversation?>(null)
        private val job: Job = scope.launch(Dispatchers.IO) {
            try {
                chats.conversation("g1", me) { windowMoved ->
                    for (move in moves) {
                        if (move != null) return@conversation move.error?.let { throw it } ?: Unit
                        val window = page(stored.takeLast(4), hasOlder = stored.size > 4)
                        windowMoved(testConversation(hasOlder = window.hasOlder), window.rows)
                    }
                }.collect { shown.value = it }
            } catch (_: KannuError) {
            }
        }

        init {
            windowMoves()
        }

        fun windowMoves() {
            moves.trySend(null)
        }

        suspend fun windowEnds(error: Exception? = null) {
            moves.send(Ended(error))
            job.join()
        }

        suspend fun leaves() = job.cancelAndJoin()

        /** Waits for a conversation with these messages. */
        suspend fun shows(ids: List<Int>): Conversation = withTimeout(5_000) {
            shown.first { shown -> shown?.messages?.map { it.id } == ids.map { "m$it" } }!!
        }
    }

    private fun reading(test: suspend CoroutineScope.() -> Unit) = runBlocking { test() }

    private suspend fun CoroutineScope.readerWithOlderMessages() = Reader(this).also {
        assertTrue(it.shows((6..9).toList()).hasOlder)
        assertEquals(3, chats.loadOlder("g1", me))
        it.shows((3..9).toList())
    }

    @Test fun olderMessagesAndWhatChangesInThemReachTheReader() = reading {
        val reader = readerWithOlderMessages()
        edits[4] = "edited"
        tell(changed(4))
        tell(TimelineMessageChangeFfi.Remove("m5", TimelineRemoveReasonFfi.CLEARED))
        val message = reader.shows((3..9) - 5).messages[1]
        assertEquals(ChatMessage.Content.Text("edited"), message.content)
        assertEquals("Name of alice", message.senderName)
        stored = stored - 5 + 10
        reader.windowMoves()
        reader.shows((3..10) - 5)
        reader.leaves()
    }

    @Test fun aChangeInAnotherChatOrOfAnotherAccountReadsNothing() = reading {
        val reader = readerWithOlderMessages()
        val before = reads
        tell(changed(4), groupId = "g2")
        tell(changed(4), accountId = "other")
        assertEquals(before, reads)
        assertNull(chats.loadOlder("g2", me))
        assertNull(chats.loadOlder("g1", testAccount("other")))
        reader.leaves()
    }

    @Test fun rowsThatCannotBeReadAreAFailureOfTheConversation() = reading {
        val reader = readerWithOlderMessages()
        stored += 10..15
        fails = true
        reader.windowMoves()
        assertEquals(KannuError.StorageBusy, reader.shows((3..9) + (12..15)).failure)
        fails = false
        reader.windowMoves()
        assertNull(reader.shows((3..15).toList()).failure)
        reader.leaves()
    }

    @Test fun aWindowThatEndsByItselfLeavesItsOlderMessagesToTheNext() = reading {
        for (error in listOf(null, MarmotKitException.RuntimeBusy())) {
            readerWithOlderMessages().windowEnds(error)
            chats.leave("g2", me)
            chats.leave("g1", testAccount("other"))
            val next = Reader(this)
            next.shows((3..9).toList())
            next.leaves()
        }
    }

    @Test fun nothingIsKeptOnceTheReaderIsGone() = reading {
        readerWithOlderMessages().leaves()
        assertNull(chats.loadOlder("g1", me))
        val ended = readerWithOlderMessages()
        ended.windowEnds()
        chats.leave("g1", me)
        assertNull(chats.loadOlder("g1", me))
        val next = Reader(this)
        next.shows((6..9).toList())
        next.leaves()
    }
}
