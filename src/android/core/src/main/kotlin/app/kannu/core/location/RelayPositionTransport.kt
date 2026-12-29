package app.kannu.core.location

import app.kannu.core.calls.CallLog
import app.kannu.core.location.PositionTransport.Reach
import java.util.concurrent.TimeUnit
import kotlin.math.min
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener

/**
 * The positions over Nostr relays: one connection to each relay, open only while someone's position is
 * asked for or an event waits to be taken, and never signed in. [log] gets each drop, and whether an
 * event was taken, without its id or key.
 */
class RelayPositionTransport(
    relays: List<String>, private val timing: Timing = Timing(),
    private val log: (String) -> Unit = { CallLog.note { it } },
) : PositionTransport {
    /** The times it waits, apart so that a test can shorten them. */
    data class Timing(
        val sendLimit: Duration = PositionTransport.SEND_LIMIT.milliseconds,
        /** Doubled after each connection that brought nothing, up to [longestRetryDelay]. */
        val retryDelay: Duration = 2.seconds,
        val longestRetryDelay: Duration = 30.seconds,
        /** A connection that has not answered one ping by the next is dropped. */
        val pingInterval: Duration = 30.seconds,
    )

    private class Connection(val relay: String) {
        var socket: WebSocket? = null
        var isOpen = false

        /** Whether a new one waits for its time. */
        var isDelayed = false

        /** Connections in a row that brought nothing. */
        var failures = 0
    }

    private class Pending(val id: String, val frame: String, val reach: Reach) {
        val takenBy = mutableSetOf<Connection>()
        val refusedBy = mutableSetOf<Connection>()
        var isClockWrong = false
        val answer = CompletableDeferred<Boolean>()
    }

    // One thing at a time, in the order it came. Everything below is touched there alone.
    private val context = Dispatchers.IO.limitedParallelism(1)
    private val scope = CoroutineScope(SupervisorJob() + context)
    private val client = OkHttpClient.Builder()
        .connectTimeout(timing.sendLimit.inWholeMilliseconds, TimeUnit.MILLISECONDS)
        .pingInterval(timing.pingInterval.inWholeMilliseconds, TimeUnit.MILLISECONDS).build()
    private val connections = relays.map(::Connection)
    private val pending = mutableListOf<Pending>()
    private var authors = emptySet<String>()
    private var onEvent: (PositionEvent) -> Unit = {}
    private var isClosed = false

    private val isNeeded get() = authors.isNotEmpty() || pending.isNotEmpty()

    override suspend fun send(event: PositionEvent, reach: Reach) = withContext(context) {
        val sent = Pending(event.id, event.frame(), reach)
        val isTaken = !isClosed && connections.isNotEmpty() && try {
            pending += sent
            for (connection in connections) if (connection.isOpen) connection.socket?.send(sent.frame)
            connectWhereNeeded()
            withTimeoutOrNull(timing.sendLimit) { sent.answer.await() } ?: false
        } finally {
            pending -= sent
            dropIfIdle()
        }
        log("position relays: an event was taken: ${if (isTaken) "yes" else "no"}")
        if (!isTaken) {
            val who = if (reach == Reach.All) "not every relay" else "no relay"
            throw PositionNotTaken("$who took the position", sent.isClockWrong)
        }
    }

    override fun subscribe(authors: Set<String>, onEvent: (PositionEvent) -> Unit) {
        scope.launch {
            if (isClosed) return@launch
            val wasAsked = this@RelayPositionTransport.authors.isNotEmpty()
            this@RelayPositionTransport.authors = authors
            this@RelayPositionTransport.onEvent = onEvent
            if (wasAsked || authors.isNotEmpty()) {
                for (connection in connections) if (connection.isOpen) connection.socket?.send(question())
            }
            connectWhereNeeded()
            dropIfIdle()
        }
    }

    override fun close() {
        scope.launch {
            isClosed = true
            authors = emptySet()
            pending.forEach { it.answer.complete(false) }
            pending.clear()
            dropIfIdle()
            client.dispatcher.executorService.shutdown()
        }
    }

    /** Asks for the authors in place of those asked for before, or for nothing any more. */
    private fun question(): String =
        if (authors.isEmpty()) """["CLOSE","$QUESTION"]""" else PositionEvent.request(QUESTION, authors.toList())

    private fun connectWhereNeeded() {
        if (isNeeded) connections.filter { it.socket == null && !it.isDelayed }.forEach(::connect)
    }

    private fun dropIfIdle() {
        if (isNeeded) return
        for (connection in connections) {
            connection.socket?.close(NORMAL_CLOSURE, null)
            forget(connection)
        }
    }

    private fun forget(connection: Connection) {
        connection.socket = null
        connection.isOpen = false
    }

    private fun connect(connection: Connection) {
        val request = Request.Builder().url(connection.relay).build()
        connection.socket = client.newWebSocket(request, object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) = heed(webSocket) { begin(connection) }

            override fun onMessage(webSocket: WebSocket, text: String) = heed(webSocket) { take(connection, text) }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) =
                heed(webSocket) { drop(connection, "the relay ended it") }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) =
                heed(webSocket) { drop(connection, t.toString()) }

            /** What an earlier connection still says is passed over. */
            private fun heed(webSocket: WebSocket, body: () -> Unit) {
                scope.launch { if (connection.socket === webSocket) body() }
            }
        })
    }

    private fun begin(connection: Connection) {
        connection.isOpen = true
        if (authors.isNotEmpty()) connection.socket?.send(question())
        for (each in pending) {
            if (connection !in each.takenBy && connection !in each.refusedBy) connection.socket?.send(each.frame)
        }
    }

    private fun take(connection: Connection, text: String) {
        // OkHttp has no limit of its own.
        if (text.length > MAX_MESSAGE_LENGTH) return drop(connection, "a message too long")
        val message = try {
            Json.parseToJsonElement(text) as? JsonArray
        } catch (_: SerializationException) {
            null
        } ?: return
        when (message.text(0)) {
            "EVENT" -> {
                connection.failures = 0
                val event = (message.getOrNull(2) as? JsonObject)?.let(PositionEvent::of)
                if (event != null && authors.isNotEmpty() && message.text(1) == QUESTION) onEvent(event)
            }
            "OK" -> {
                connection.failures = 0
                val isTaken = (message.getOrNull(2) as? JsonPrimitive)?.booleanOrNull == true
                heedAnswer(connection, message.text(1), isTaken, message.text(3).orEmpty())
            }
            "EOSE" -> connection.failures = 0
            // Also what a relay may say to the end of a question.
            "CLOSED" -> if (authors.isNotEmpty()) drop(connection, "the relay ended the question")
        }
    }

    private fun JsonArray.text(index: Int): String? =
        (getOrNull(index) as? JsonPrimitive)?.takeIf { it.isString }?.content

    private fun heedAnswer(connection: Connection, id: String?, isTaken: Boolean, reason: String) {
        // A relay that has the event or a later one of the same key.
        val hasIt = isTaken || reason.startsWith("duplicate:") || reason.startsWith("replaced:")
        if (!hasIt) log("position relays: ${connection.relay} refused an event: ${prefix(reason)}")
        for (each in pending.filter { it.id == id }) {
            (if (hasIt) each.takenBy else each.refusedBy) += connection
            if (!hasIt && "created_at" in reason) each.isClockWrong = true
            val wanted = if (each.reach == Reach.All) connections.size else 1
            if (each.takenBy.size >= wanted) each.answer.complete(true)
            else if (each.refusedBy.size > connections.size - wanted) each.answer.complete(false)
        }
    }

    private fun drop(connection: Connection, why: String) {
        log("position relays: ${connection.relay} dropped: $why")
        connection.socket?.cancel()
        forget(connection)
        connection.isDelayed = true
        val wait = minOf(timing.retryDelay * (1 shl min(connection.failures++, 10)), timing.longestRetryDelay)
        // An event that waits goes again over the next connection while its time lasts.
        scope.launch {
            delay(wait)
            connection.isDelayed = false
            connectWhereNeeded()
        }
    }

    private companion object {
        const val QUESTION = "kannu"
        const val NORMAL_CLOSURE = 1000

        /** A position's event has less than 1 KB. */
        const val MAX_MESSAGE_LENGTH = 1 shl 16
        val PREFIX = Regex("[a-z-]{1,20}")

        /** The word before a refusal's colon. What follows can repeat the event. */
        fun prefix(reason: String): String =
            reason.substringBefore(':', "").takeIf(PREFIX::matches) ?: "no reason"
    }
}
