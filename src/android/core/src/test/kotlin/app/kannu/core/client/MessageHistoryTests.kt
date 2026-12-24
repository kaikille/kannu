package app.kannu.core.client

import app.kannu.core.models.ChatMessage
import app.kannu.testing.testMessage
import kotlin.random.Random
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

/** A chat's stored rows and the window on the newest of them, as MarmotKit keeps them. */
private class Timeline(
    ids: Iterable<Int>, texts: Iterable<Int> = ids, private val windowSize: Int = 4, private val pageSize: Int = 3,
) {
    class Gone : Exception()

    class Window(val ids: List<Int>, val hasOlder: Boolean)

    var ids = ids.toList()

    /** The rows a chat view draws. Every other one is a voice room's event. */
    val texts = texts.toMutableSet()

    /** What an edit changed the text of a row to. */
    val edits = mutableMapOf<Int, String>()
    var reads = 0
        private set
    var rowsRead = 0
        private set
    var fails = false

    /** The first read that fails, counted by [reads]. */
    var failsFrom: Int? = null

    /** A row that goes right before a read, by that read's number. */
    var goes: Pair<Int, Int>? = null

    /** A page that holds a row from before this one cannot be read. */
    var damagedBefore: Int? = null

    fun row(id: Int): MessageHistory.Row {
        val message = testMessage("$id", ChatMessage.Content.Text(edits[id] ?: "hello"))
        return MessageHistory.Row(MessageHistory.Position("$id", id.toULong()), message.takeIf { id in texts })
    }

    private fun read(span: MessageHistory.Span): MessageHistory.Page {
        reads += 1
        goes?.let { (id, read) -> if (reads == read) ids -= id }
        if (fails || reads >= (failsFrom ?: Int.MAX_VALUE)) throw Gone()
        return page(span).also { rowsRead += it.rows.size }
    }

    private fun page(span: MessageHistory.Span): MessageHistory.Page = when (span) {
        is MessageHistory.Span.Before -> {
            val index = indexOf(span.position)
            val rows = ids.take(index).takeLast(if (span.isNearest) 1 else pageSize)
            if (rows.any { it < (damagedBefore ?: 0) }) throw Gone()
            MessageHistory.Page(rows.map(::row), hasOlder = rows.size < index)
        }
        is MessageHistory.Span.After -> {
            val rows = ids.drop(indexOf(span.position) + 1).take(if (span.isNearest) 1 else pageSize)
            MessageHistory.Page(rows.map(::row), hasOlder = true)
        }
        MessageHistory.Span.Last -> MessageHistory.Page(ids.takeLast(1).map(::row), hasOlder = ids.size > 1)
    }

    private fun indexOf(position: MessageHistory.Position): Int =
        ids.indexOf(position.id.toInt()).also { if (it < 0) throw Gone() }

    /** Stores new rows right after another one, or before all when there is none. */
    fun insert(new: Iterable<Int>, after: Int?) = insertAt(if (after == null) 0 else ids.indexOf(after) + 1, new)

    fun insertAt(index: Int, new: Iterable<Int>) {
        ids = ids.take(index) + new + ids.drop(index)
        texts += new
    }

    /** Gives a row another place. */
    fun move(id: Int, after: Int?) {
        ids -= id
        insert(listOf(id), after)
    }

    /** Tells the history that a row is new or has changed. */
    fun tell(id: Int, history: MessageHistory): Boolean = history.update(row(id))

    /** What MarmotKit's window holds now. */
    val newest: Window get() = Window(ids.takeLast(windowSize), windowSize < ids.size)

    fun move(history: MessageHistory, window: Window = newest) =
        history.windowMoved(window.ids.map(::row), window.hasOlder)

    fun history() = MessageHistory(::read)

    /** A history that holds the window alone. */
    fun started(): MessageHistory = history().also(::move)

    /** A history that holds one page of older rows beside the window. */
    fun opened(): MessageHistory = started().also {
        it.loadOlder()
        reads = 0
    }
}

/** Every message the chat shows: the history's and then the window's. */
private val MessageHistory.shown: List<Int> get() = all.mapNotNull { it.message?.id?.toInt() }

private val MessageHistory.messages: List<ChatMessage> get() = older.mapNotNull { it.message }

private val MessageHistory.olderIds: List<Int> get() = messages.map { it.id.toInt() }

private fun MessageHistory.textsOf(text: String): List<String> =
    messages.filter { it.content == ChatMessage.Content.Text(text) }.map { it.id }

class MessageHistoryTests {
    @Test fun olderRowsAreReadPageByPageToTheFirst() {
        val timeline = Timeline(0..9)
        val history = timeline.started()
        assertTrue(history.hasOlder)
        assertEquals((6..9).toList(), history.shown)
        assertEquals(3, history.loadOlder())
        assertEquals((3..9).toList(), history.shown)
        assertEquals(3, history.loadOlder())
        assertEquals((0..9).toList(), history.shown)
        assertFalse(history.hasOlder)
        assertNull(history.loadOlder())
        assertEquals(2, timeline.reads)
    }

    @Test fun aPageOfVoiceRoomEventsHoldsNoMessageButGoesOn() {
        val history = Timeline(0..9, texts = 0..1).started()
        assertEquals(0, history.loadOlder())
        assertTrue(history.hasOlder)
        assertEquals(2, history.loadOlder())
        assertEquals(listOf(0, 1), history.shown)
    }

    @Test fun rowsNewMessagesPushOutOfTheWindowStayInTheChat() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        // More than a page and more than a window at once.
        timeline.insert(10..17, after = 9)
        timeline.move(history)
        assertEquals((3..17).toList(), history.shown)
        assertTrue(history.hasOlder)
    }

    @Test fun aWindowThatMovesBackRepeatsNoMessage() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        // A failed message is discarded, and the window takes an older row in for it.
        timeline.ids -= 9
        timeline.move(history)
        assertEquals((3..8).toList(), history.shown)
    }

    @Test fun aMessageTheWindowHoldsIsNotShownAmongTheOlderOnesToo() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.move(history, Timeline.Window(listOf(6, 7, 8, 9, 4), hasOlder = true))
        assertEquals(listOf(3, 5, 6, 7, 8, 9, 4), history.shown)
    }

    @Test fun nothingIsReadWhileTheWindowStays() {
        val timeline = Timeline(0..9)
        val history = timeline.started()
        timeline.move(history)
        assertEquals(0, timeline.reads)
        history.loadOlder()
        timeline.move(history)
        assertEquals(1, timeline.reads)
    }

    /** The rows the window held are what a person further up looks at. */
    @Test fun rowsStayWithNoOlderOnesHeldToo() {
        for (last in listOf(10, 17)) {
            val timeline = Timeline(0..9)
            val history = timeline.started()
            timeline.insert(10..last, after = 9)
            timeline.move(history)
            assertEquals((6..last).toList(), history.shown)
            assertTrue(history.hasOlder)
        }
    }

    @Test fun aGapThatCannotBeReadKeepsTheRowsAndIsReadLater() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(10..17, after = 9)
        timeline.fails = true
        timeline.move(history)
        assertEquals((3..9) + (14..17), history.shown)
        assertTrue(history.failure is Timeline.Gone)
        timeline.insert(listOf(18), after = 17)
        timeline.move(history)
        assertEquals((3..9) + (14..18), history.shown)
        timeline.fails = false
        timeline.move(history)
        assertEquals((3..18).toList(), history.shown)
        assertNull(history.failure)
        assertTrue(history.hasOlder)
    }

    @Test fun aRowThatMovedToTheEndStaysUntilTheWindowHasIt() {
        val timeline = Timeline(0..9)
        val history = timeline.started()
        timeline.insert(listOf(10), after = 9)
        timeline.move(6, after = 10)
        timeline.move(history, Timeline.Window((7..10).toList(), hasOlder = true))
        assertEquals((6..10).toList(), history.shown)
        timeline.move(history)
        assertEquals(listOf(7, 8, 9, 10, 6), history.shown.takeLast(5))
    }

    @Test fun aFirstRowThatIsGoneIsTheOnlyOneDropped() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.ids -= 3
        assertEquals(3, history.loadOlder())
        assertEquals((0..9) - 3, history.shown)
    }

    @Test fun aPageThatCannotBeReadEndsTheReadingAndKeepsTheRows() {
        val timeline = Timeline(0..19, texts = 0..8)
        timeline.damagedBefore = 9
        val history = timeline.started()
        assertThrows(Timeline.Gone::class.java) {
            while (history.loadOlder() != null) check(timeline.reads < 50)
        }
        assertEquals((10..15).map(Int::toString), history.older.map { it.id })
        assertTrue(history.hasOlder)
    }

    @Test fun aPageWithNoRowsEndsTheReading() {
        val history = MessageHistory { MessageHistory.Page(emptyList(), hasOlder = true) }
        Timeline(0..9).move(history)
        assertEquals(0, history.loadOlder())
        assertFalse(history.hasOlder)
    }

    @Test fun aFailureAtTheWindowItselfIsPassedOn() {
        val timeline = Timeline(0..9)
        val history = timeline.started()
        timeline.fails = true
        assertThrows(Timeline.Gone::class.java) { history.loadOlder() }
        assertTrue(history.hasOlder)
    }

    @Test fun aDiscardedMessageLeavesTheOlderRowsToo() {
        val history = Timeline(0..9).opened()
        assertTrue(history.remove("4"))
        assertEquals((3..9) - 4, history.shown)
    }

    // Rows that change in the store

    @Test fun aMessageThatComesLateStandsAmongTheOlderOnes() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(listOf(40), after = 4)
        timeline.move(history)
        assertTrue(timeline.tell(40, history))
        assertEquals(listOf(3, 4, 40, 5, 6, 7, 8, 9), history.shown)
    }

    @Test fun oneRightBeforeTheWindowIsShownToo() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(listOf(50), after = 5)
        assertTrue(timeline.tell(50, history))
        assertEquals(listOf(3, 4, 5, 50, 6, 7, 8, 9), history.shown)
    }

    @Test fun severalThatComeLateTogetherAreAllShownOnce() {
        for (told in listOf(listOf(40, 41, 42), listOf(42, 41, 40))) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.insert(40..42, after = 4)
            for (id in told) timeline.tell(id, history)
            assertEquals(listOf(3, 4, 40, 41, 42, 5, 6, 7, 8, 9), history.shown)
        }
    }

    @Test fun anOwnMessageARelayTookLateMovesToItsPlace() {
        for (isWindowFirst in listOf(false, true)) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.move(9, after = 4)
            if (isWindowFirst) timeline.move(history)
            assertTrue(timeline.tell(9, history))
            if (!isWindowFirst) timeline.move(history)
            assertEquals(listOf(3, 4, 9, 5, 6, 7, 8), history.shown)
        }
    }

    @Test fun aRowThatMovesAmongTheOlderOnesStandsThereOnce() {
        for ((id, other, shown) in listOf(
            Triple(5, 3, listOf(3, 5, 4, 6, 7, 8, 9)), Triple(4, 7, listOf(3, 5, 6, 7, 4, 8, 9)),
        )) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.move(id, after = other)
            assertTrue(timeline.tell(id, history))
            timeline.move(history)
            assertEquals(shown, history.shown)
        }
    }

    @Test fun aChangedMessageIsReplacedWhereItStands() {
        for (id in 3..5) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.edits[id] = "edited"
            assertTrue(timeline.tell(id, history))
            assertEquals((3..9).toList(), history.shown)
            assertEquals(listOf("$id"), history.textsOf("edited"))
            // A look at the row before it, and after the first one too.
            assertEquals(if (id == 3) 2 else 1, timeline.reads)
            // A store that cannot be read changes no place.
            timeline.edits[id] = "again"
            timeline.fails = true
            assertTrue(timeline.tell(id, history))
            assertEquals((3..9).toList(), history.shown)
            assertEquals(listOf("$id"), history.textsOf("again"))
        }
    }

    @Test fun aRowOfTheWindowIsNoneOfTheOlderOnes() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        for (id in 6..9) assertFalse(timeline.tell(id, history))
        // A new message costs one look, and the window shows it.
        timeline.insert(listOf(10), after = 9)
        val reads = timeline.reads
        assertFalse(timeline.tell(10, history))
        assertEquals(reads + 1, timeline.reads)
        assertEquals(listOf(3, 4, 5), history.olderIds)
    }

    @Test fun aMessageOlderThanAllIsReadWithTheNextPageOrIsTheFirst() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(90..91, after = null)
        assertFalse(timeline.tell(90, history))
        assertFalse(timeline.tell(91, history))
        assertEquals(3, history.loadOlder())
        assertEquals(2, history.loadOlder())
        assertFalse(history.hasOlder)
        assertEquals(listOf(90, 91) + (0..9), history.shown)
        timeline.insert(80..81, after = null)
        assertFalse(timeline.tell(81, history))
        assertTrue(timeline.tell(80, history))
        assertEquals(listOf(80, 81, 90, 91) + (0..9), history.shown)
    }

    @Test fun aRowThatMovedAndWasNotToldOfYetIsShownOnce() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.move(4, after = 7)
        timeline.insert(10..12, after = 9)
        timeline.move(history)
        assertEquals(listOf(3, 5, 6, 7, 4, 8, 9, 10, 11, 12), history.shown)

        val other = Timeline(0..9)
        val older = other.opened()
        other.move(5, after = 1)
        older.loadOlder()
        assertEquals(listOf(1, 5, 2, 3, 4, 6, 7, 8, 9), older.shown)
    }

    @Test fun theOtherOlderRowsStayWhenTheFirstIsGone() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.ids -= 3
        timeline.insert(listOf(40), after = 4)
        assertTrue(timeline.tell(40, history))
        assertEquals(listOf(4, 40, 5, 6, 7, 8, 9), history.shown)
        assertTrue(history.hasOlder)
    }

    @Test fun nothingIsReadForAChangeWhileNoOlderRowsAreHeld() {
        val timeline = Timeline(0..9)
        val history = timeline.started()
        assertFalse(timeline.tell(4, history))
        assertFalse(history.remove("4"))
        assertEquals(0, timeline.reads)
    }

    @Test fun theFirstRowOfTheWindowMovesAmongTheOlderOnes() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        assertFalse(timeline.tell(6, history))
        timeline.move(6, after = 3)
        assertTrue(timeline.tell(6, history))
        // The window still begins with it, and the ones after it are in neither if not here.
        assertEquals(listOf(3, 6, 4, 5), history.olderIds)
        timeline.move(history)
        assertEquals(listOf(3, 6, 4, 5, 7, 8, 9), history.shown)
    }

    @Test fun theFirstRowOfTheWindowMovesMoreThanAPageBack() {
        val timeline = Timeline(0..11)
        val history = timeline.opened()
        history.loadOlder()
        timeline.move(8, after = 2)
        assertTrue(timeline.tell(8, history))
        assertEquals(listOf(2, 8, 3, 4, 5, 6, 7), history.olderIds)
    }

    @Test fun theLastOlderRowMovesTogetherWithTheFirstOfTheWindow() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.move(7, after = 4)
        assertTrue(timeline.tell(5, history))
        assertFalse(timeline.tell(6, history))
        timeline.move(history)
        assertEquals(listOf(3, 4, 7, 5, 6, 8, 9), history.shown)
    }

    @Test fun aRowBeforeTheFirstOneIsThereToRead() {
        val timeline = Timeline(0..4)
        val history = timeline.opened()
        assertFalse(history.hasOlder)
        timeline.move(2, after = null)
        assertTrue(timeline.tell(0, history))
        assertTrue(history.hasOlder)
    }

    @Test fun rowsBehindAFirstOneThatMovedBackAreReadOnceItIsToldOf() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.move(3, after = 0)
        assertEquals(1, history.loadOlder())
        assertFalse(history.hasOlder)
        assertTrue(timeline.tell(3, history))
        assertEquals(listOf(0, 3, 1, 2, 4, 5, 6, 7, 8, 9), history.shown)
    }

    @Test fun aRowToldOfBeforeTheOneInFrontOfItIsShownWhereverThatOneGoes() {
        for (isRemoved in listOf(false, true)) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.insert(20..21, after = 4)
            assertFalse(timeline.tell(21, history))
            timeline.ids -= 20
            if (!isRemoved) timeline.insert(listOf(20), after = 9)
            assertTrue(if (isRemoved) history.remove("20") else timeline.tell(20, history))
            assertEquals(listOf(3, 4, 21, 5), history.olderIds)
        }
    }

    @Test fun rowsPlacedByOneThatGoesBetweenTwoReadsAreStillRead() {
        for (read in 1..4) {
            val timeline = Timeline(0..9)
            val history = timeline.opened()
            timeline.insert(20..21, after = 4)
            assertFalse(timeline.tell(21, history))
            timeline.goes = 20 to timeline.reads + read
            timeline.tell(20, history)
            assertFalse(20 in timeline.ids)
            history.remove("20")
            assertEquals("read $read", listOf(3, 4, 21, 5), history.olderIds)
            assertNull(history.failure)
        }
    }

    @Test fun moreIsThereToReadOnceTheOnlyOlderRowIsGone() {
        val timeline = Timeline(0..4)
        val history = timeline.opened()
        assertFalse(history.hasOlder)
        timeline.insert(listOf(20), after = null)
        timeline.ids -= 0
        assertTrue(history.remove("0"))
        assertTrue(history.hasOlder)
        assertEquals(1, history.loadOlder())
        assertEquals(listOf(20, 1, 2, 3, 4), history.shown)
    }

    @Test fun aRowKeptWhileTheStoreFailedIsShownOnceWhenAPageHoldsItToo() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(listOf(10), after = 9)
        timeline.fails = true
        timeline.move(history)
        timeline.fails = false
        timeline.move(6, after = 1)
        history.loadOlder()
        assertEquals(listOf(1, 6, 2, 3, 4, 5, 7, 8, 9, 10), history.shown)
    }

    @Test fun aRowToldOfOnceItIsGoneAlreadyIsNoFailure() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(listOf(20), after = 4)
        val row = timeline.row(20)
        timeline.ids -= 20
        assertFalse(history.update(row))
        assertNull(history.failure)
        assertFalse(history.remove("20"))
        assertEquals((3..9).toList(), history.shown)
    }

    @Test fun aRowThatWasUnsureIsReadAgainAlsoWhenItIsGoneAsItIsToldOf() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(20..21, after = 4)
        timeline.tell(21, history)
        val row = timeline.row(20)
        timeline.ids -= 20
        assertFalse(history.update(row))
        assertTrue(history.remove("20"))
        assertEquals(listOf(3, 4, 21, 5), history.olderIds)
    }

    @Test fun rowsAreReadThatTheLastOneHadMovedPastAndBackBeforeItIsToldOf() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(10..13, after = 9)
        timeline.move(5, after = 7)
        timeline.move(history)
        timeline.move(5, after = 4)
        assertTrue(timeline.tell(5, history))
        assertEquals((3..13).toList(), history.shown)
    }

    @Test fun theOthersStayWhenARowGoesWhileTheStoreCannotBeRead() {
        val timeline = Timeline(0..9)
        val history = timeline.opened()
        timeline.insert(20..21, after = 4)
        timeline.tell(21, history)
        timeline.ids -= 20
        timeline.fails = true
        assertTrue(history.remove("20"))
        assertEquals((3..9).toList(), history.shown)
        assertTrue(history.failure != null)
        timeline.fails = false
        timeline.move(history)
        assertEquals(listOf(3, 4, 21, 5, 6, 7, 8, 9), history.shown)
        assertNull(history.failure)
    }

    /**
     * The store changes in every way, and what tells of it comes late: each row in its order, and the
     * window in its own. No row is ever there twice, which the list on the screen would crash on, and once
     * all is told the chat shows the store's newest rows with none missing.
     */
    @Test fun whateverChangesInTheStoreTheChatShowsItInTheEnd() {
        for (seed in 0 until 2000) whateverChanges(seed)
    }

    @Test fun whateverChangesWhileTheStoreFailsNowAndThenTheChatShowsItInTheEnd() {
        for (seed in 0 until 2000) whateverChanges(seed, canFail = true)
    }

    private fun whateverChanges(seed: Int, canFail: Boolean = false) {
        val random = Random(seed)
        val timeline = Timeline(0 until random.nextInt(13))
        val history = timeline.history()
        val changes = ArrayDeque<MessageHistory.Row>()
        val windows = ArrayDeque(listOf(timeline.newest))
        var window = timeline.newest
        var next = 100

        fun add(index: Int) {
            timeline.insertAt(index, listOf(next))
            changes += timeline.row(next++)
        }

        fun tellOne() {
            if (windows.isNotEmpty() && (changes.isEmpty() || random.nextBoolean())) {
                window = windows.removeFirst()
                timeline.move(history, window)
            } else if (changes.isNotEmpty()) {
                val row = changes.removeFirst()
                val isGone = row.id.toInt() !in timeline.ids
                // MarmotKit may have told of it before it went.
                if (!isGone || canFail) history.update(row)
                if (isGone) history.remove(row.id)
            }
        }

        repeat(40) {
            timeline.failsFrom = if (canFail && random.nextInt(3) == 0) timeline.reads + 1 + random.nextInt(5) else null
            val id = timeline.ids.randomOrNull(random)
            when (random.nextInt(10)) {
                0, 1 -> add(timeline.ids.size)
                2 -> add(random.nextInt(timeline.ids.size + 1))
                3, 4 -> if (id != null) {
                    timeline.ids -= id
                    timeline.insertAt(random.nextInt(timeline.ids.size + 1), listOf(id))
                    changes += timeline.row(id)
                }
                5 -> if (id != null) {
                    timeline.ids -= id
                    changes += timeline.row(id)
                }
                6 -> try {
                    history.loadOlder()
                } catch (_: Timeline.Gone) {
                    // The store failed, or the window begins with a row that is gone.
                }
                else -> tellOne()
            }
            if (random.nextBoolean()) windows += timeline.newest
            assertEquals("seed $seed", history.all.distinctBy { it.id }, history.all)
        }
        timeline.failsFrom = null
        windows += timeline.newest
        while (changes.isNotEmpty() || windows.isNotEmpty()) tellOne()
        val shown = history.shown
        assertEquals("seed $seed", timeline.ids.takeLast(shown.size), shown)
        assertEquals("seed $seed", window.ids, shown.takeLast(window.ids.size))
        assertTrue("seed $seed", history.hasOlder || shown.size == timeline.ids.size)
    }

    // A window that fills up

    @Test fun theFirstMessagesStayWhenTheWindowThatHeldThemAllMovesOn() {
        val timeline = Timeline(0..3)
        val history = timeline.started()
        assertFalse(history.hasOlder)
        for (id in 4..8) {
            timeline.insert(listOf(id), after = id - 1)
            timeline.move(history)
            assertEquals((0..id).toList(), history.shown)
            assertFalse(history.hasOlder)
        }
    }

    @Test fun aNewMessageAtTheEndCostsAReadOfOneRow() {
        val timeline = Timeline(0..499, windowSize = 200, pageSize = 200)
        val history = timeline.started()
        for (id in 500..999) {
            timeline.insert(listOf(id), after = id - 1)
            val (reads, rows) = timeline.reads to timeline.rowsRead
            timeline.tell(id, history)
            timeline.move(history)
            // The first one finds nothing held yet, and reads a page.
            assertTrue("$id", timeline.reads - reads <= if (id == 500) 2 else 1)
            assertTrue("$id", timeline.rowsRead - rows <= if (id == 500) 201 else 1)
        }
        assertEquals((300..999).toList(), history.shown)
    }

    @Test fun aWindowThatMovesOnByMoreThanAPageLeavesNoMessageOut() {
        val timeline = Timeline(0..3)
        val history = timeline.started()
        timeline.insert(4..9, after = 3)
        timeline.move(history)
        assertEquals((0..9).toList(), history.shown)
        assertFalse(history.hasOlder)
    }
}
