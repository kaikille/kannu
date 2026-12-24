package app.kannu.core.client

import app.kannu.core.models.ChatMessage

/**
 * The rows of an open chat from before MarmotKit's window, which holds 200 at most. They are read page
 * by page and always end where the window begins, also after it has moved on.
 */
internal class MessageHistory(private val read: (Span) -> Page) {
    data class Position(val id: String, val timelineAt: ULong)

    /** [message] is null for a row the chat view does not draw, such as a voice room's event. */
    data class Row(val position: Position, val message: ChatMessage?) {
        val id: String get() = position.id
    }

    data class Page(val rows: List<Row>, val hasOlder: Boolean)

    /** The rows next to a position, a page of them or the nearest one alone, or the chat's last row. */
    sealed interface Span {
        data class Before(val position: Position, val isNearest: Boolean = false) : Span
        data class After(val position: Position, val isNearest: Boolean = false) : Span
        data object Last : Span
    }

    private class WindowIsBehind : Exception()

    /** Whether the chat has rows older than the ones here and in the window. */
    var hasOlder = false
        private set

    /** Why some of the rows between the first one here and the window may be missing. */
    var failure: Exception? = null
        private set

    private var rows = emptyList<Row>()

    /**
     * The rows from the window's first one on, as the store had them, so that the window can move on
     * with no read. Empty once a change made their order unsure.
     */
    private var ahead = emptyList<Row>()

    /** Rows shown after the others while the store cannot be read, as they were when it last could. */
    private var loose = emptyList<Row>()

    /** Whether nothing is missing between [rows] and the window, as far as the store has told. */
    private var isJoined = true

    /**
     * Rows that others were placed by before the store told where these stand. One can have moved, so all are
     * read again once the store tells of it, also when it has moved back or is gone by then.
     */
    private val unsure = mutableSetOf<String>()

    /** The window as MarmotKit last gave it. */
    private var window = emptyList<Row>()

    private val windowStart: Position? get() = window.firstOrNull()?.position

    /** The rows from before the window. */
    val older: List<Row> get() = rows + loose

    /**
     * Every row held, the window's too. An own message a relay took late leaves the window's end for its
     * place among the older rows, and the window may say so later.
     */
    val all: List<Row> get() = older.without(window) + window

    /**
     * Keeps the rows that new messages push out of the window. When the store cannot be read they stay
     * as the window had them, and the next call reads them.
     */
    fun windowMoved(newest: List<Row>, windowHasOlder: Boolean) {
        val left = window
        window = newest
        val start = windowStart
        if (!windowHasOlder || start == null || left.isEmpty()) {
            rows = emptyList()
            loose = emptyList()
            isJoined = true
            failure = null
        } else {
            join(start, left)
        }
        if (ahead.zip(window).any { (stored, shown) -> stored.id != shown.id }) ahead = emptyList()
        if (rows.isEmpty()) {
            ahead = emptyList()
            unsure.clear()
            hasOlder = windowHasOlder
        }
    }

    private fun join(start: Position, left: List<Row>) {
        val gone = left.without(window)
        if (isJoined && gone.isEmpty()) return
        try {
            val known = rowsUntil(start, loose + gone)
            val index = maxOf(known.indexOf(start.id), 0)
            rows = known.take(index)
            ahead = known.drop(index)
            loose = emptyList()
            isJoined = true
            failure = null
        } catch (error: Exception) {
            loose = (loose.without(left) + left).without(rows)
            ahead = emptyList()
            isJoined = false
            failure = error.takeIf { it !is WindowIsBehind }
        }
    }

    /** The rows held and the ones after them until the window, and some of its own. */
    private fun rowsUntil(start: Position, gone: List<Row>): List<Row> {
        val known = rows + ahead
        if (isJoined && known.indexOf(start.id) >= 0) return known
        // A row can have moved past the window's first one, or be gone.
        for (end in rows.indices.reversed()) {
            val next = path(rows[end].position, start) ?: continue
            unsure += rows[end].id
            return rows.take(end + 1).without(next) + next
        }
        for (row in gone) {
            val next = path(row.position, start) ?: continue
            val page = read(Span.Before(next.first().position, isNearest = true))
            hasOlder = page.hasOlder
            return page.rows + next
        }
        if ((rows + gone).without(window).any { !isGone(it.position) }) throw WindowIsBehind()
        return emptyList()
    }

    /**
     * The rows after a position, page by page until the window's first one is among them, or null when
     * that one does not come after it.
     */
    private fun path(from: Position, start: Position): List<Row>? {
        var path = emptyList<Row>()
        var last = from
        while (true) {
            try {
                val page = read(Span.After(last)).rows
                path = path.without(page) + page
            } catch (error: Exception) {
                if (isGone(last)) return null
                throw error
            }
            if (path.indexOf(start.id) >= 0) return path
            val next = path.lastOrNull()?.position
            if (next == null || next == last) {
                if (isGone(start)) throw WindowIsBehind()
                return null
            }
            last = next
        }
    }

    /**
     * MarmotKit refuses a position whose row is gone, with no error of its own for that. A store that
     * gives its last row, which takes no position, can be read.
     */
    private fun isGone(position: Position): Boolean =
        !canRead(Span.After(position, isNearest = true)) && canRead(Span.Last)

    private fun canRead(span: Span): Boolean = runCatching { read(span) }.isSuccess

    /**
     * Reads one page further back and answers how many of its rows the chat view draws, or null when
     * there is nothing older.
     */
    fun loadOlder(): Int? {
        while (hasOlder) {
            val start = older.firstOrNull()?.position ?: windowStart ?: return null
            val page = try {
                read(Span.Before(start))
            } catch (error: Exception) {
                if (older.isEmpty() || !isGone(start)) throw error
                remove(start.id)
                continue
            }
            unsure += start.id
            rows = page.rows + rows.without(page.rows)
            ahead = ahead.without(page.rows)
            loose = loose.without(page.rows)
            hasOlder = page.hasOlder && page.rows.isNotEmpty()
            return page.rows.count { it.message != null }
        }
        return null
    }

    /**
     * Takes over a row that is new in the store or has changed there, and answers whether that changed
     * the older ones. MarmotKit orders rows by the group's epoch and the time in the message, so one that
     * comes late can stand among them, and one can move. Only the store knows where, and it may be ahead
     * of what it has told so far, so all are read again then.
     */
    fun update(row: Row): Boolean {
        val shown = older
        val hadOlder = hasOlder
        window = window.replacing(row)
        loose = loose.replacing(row)
        val last = rows.lastOrNull() ?: return loose.indexOf(row.id) >= 0
        val held = rows.indexOf(row.id)
        rows = rows.replacing(row)
        try {
            val before = read(Span.Before(row.position, isNearest = true)).rows.firstOrNull()?.id
            val isUnsure = unsure.remove(row.id)
            val isFirst = before == null && !hasOlder
            if (isUnsure) {
                // Its neighbours do not show what else has moved.
            } else if (held > 0) {
                if (rows[held - 1].id == before) return true
            } else if (held == 0) {
                if (hasOlder || isFirst) {
                    // It may have moved back, past rows that are not here.
                    val next = if (rows.size > 1) rows[1].position else windowStart
                    val after = read(Span.After(row.position, isNearest = true)).rows.firstOrNull()?.id
                    if (after == next?.id) return true
                }
            } else {
                keepAhead(row, before, last)
                if (row.id == windowStart?.id) {
                    if (before == last.id) return false
                } else if (!isFirst && rows.none { it.id == before }) {
                    if (before != null) unsure += before
                    return false
                }
            }
            if (isFirst) rows = listOf(row) + rows
            readAgain(last)
        } catch (error: Exception) {
            // The store tells next that it is gone.
            if (isGone(row.position)) return loose.indexOf(row.id) >= 0
            loosen(error)
            return true
        }
        return older != shown || hasOlder != hadOlder
    }

    /** Reads the rows here again, [last] and what the store has before the window among them. */
    private fun readAgain(last: Row?) {
        while (rows.isNotEmpty() && last != null) {
            val span = span(rows.first(), last)
            if (span != null) {
                rows = span
                break
            }
            rows = rows.drop(1)
        }
        ahead = emptyList()
        unsure.clear()
        loose = loose.without(rows)
        hasOlder = rows.isEmpty() || read(Span.Before(rows.first().position, isNearest = true)).rows.isNotEmpty()
    }

    private fun loosen(error: Exception) {
        loose = older.distinctBy { it.id }
        rows = emptyList()
        ahead = emptyList()
        isJoined = false
        failure = error
    }

    /**
     * Takes over a row that changed in its place or came after the last one. Any other change is left to
     * the next read.
     */
    private fun keepAhead(row: Row, before: String?, last: Row) {
        val index = ahead.indexOf(row.id)
        ahead = when {
            index >= 0 && before == (if (index > 0) ahead[index - 1] else last).id -> ahead.replacing(row)
            index < 0 && ahead.isNotEmpty() && before == ahead.last().id -> ahead + row
            else -> emptyList()
        }
    }

    /**
     * The rows from the first one here to the window, as the store has them now, or null when the store
     * has the first one no longer. The window may not have said yet that it begins after [last].
     */
    private fun span(first: Row, last: Row): List<Row>? {
        val span = mutableListOf(first)
        while (true) {
            val page = try {
                read(Span.After(span.last().position)).rows
            } catch (error: Exception) {
                if (isGone(first.position)) return null
                throw error
            }
            span += page
            val start = windowStart?.let { span.indexOf(it.id) } ?: -1
            val end = span.indexOf(last.id)
            if (page.isEmpty() || (start >= 0 && end >= 0)) return span.take(maxOf(start, end + 1))
        }
    }

    /** Drops a row that is gone from the store, and answers whether that changed the older ones. */
    fun remove(id: String): Boolean {
        val shown = older
        val hadOlder = hasOlder
        val wasLast = rows.singleOrNull()?.id == id
        rows = rows.filter { it.id != id }
        ahead = ahead.filter { it.id != id }
        loose = loose.filter { it.id != id }
        if (unsure.remove(id) || wasLast) {
            try {
                readAgain(rows.lastOrNull())
            } catch (error: Exception) {
                loosen(error)
                return true
            }
        }
        return older != shown || hasOlder != hadOlder
    }
}

private fun List<MessageHistory.Row>.indexOf(id: String): Int = indexOfFirst { it.id == id }

private fun List<MessageHistory.Row>.replacing(row: MessageHistory.Row) = map { if (it.id == row.id) row else it }

/** The rows that do not stand among the others too. */
private fun List<MessageHistory.Row>.without(others: List<MessageHistory.Row>): List<MessageHistory.Row> {
    val ids = others.mapTo(mutableSetOf()) { it.id }
    return filter { it.id !in ids }
}
