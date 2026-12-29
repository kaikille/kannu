package app.kannu.core.location

import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.add
import kotlinx.serialization.json.buildJsonArray
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest

/** A relay on 127.0.0.1 that keeps the newest event of each key. */
internal class PositionRelay : AutoCloseable {
    private val sockets = CopyOnWriteArrayList<WebSocket>()
    private val questions = LinkedHashMap<WebSocket, List<String>>()
    private val newest = mutableMapOf<String, JsonObject>()
    private var server = serve(0)
    private val port = server.port

    /** The ids of the events it took. */
    val taken = CopyOnWriteArrayList<String>()

    /** How it answers an event: takes it for an empty reason, refuses it for another, says nothing for null. */
    @Volatile
    var answer: String? = ""

    /** While it is there, nothing more is read from a connection, which stays open. */
    @Volatile
    var frozen: CountDownLatch? = null

    @Volatile
    var connections = 0
        private set
    val open: Int get() = sockets.size

    /** The authors that each open connection asks for. */
    val asked: List<List<String>> get() = synchronized(this) { questions.values.toList() }
    val url get() = "ws://127.0.0.1:$port"

    private fun serve(port: Int) = MockWebServer().apply {
        dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest) = MockResponse().withWebSocketUpgrade(Listener())
        }
        start(java.net.InetAddress.getByName("127.0.0.1"), port)
    }

    fun startAgain() {
        server = serve(port)
    }

    fun dropAll() {
        for (socket in sockets) {
            forget(socket)
            // The server side of MockWebServer cannot cut a connection off.
            socket.close(1001, null)
        }
    }

    fun say(text: String) = sockets.forEach { it.send(text) }

    override fun close() {
        dropAll()
        server.shutdown()
    }

    private fun forget(socket: WebSocket): Unit = synchronized(this) {
        sockets -= socket
        questions -= socket
    }

    private inner class Listener : WebSocketListener() {
        override fun onOpen(webSocket: WebSocket, response: Response): Unit = synchronized(this@PositionRelay) {
            connections += 1
            sockets += webSocket
        }

        override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
            forget(webSocket)
            webSocket.close(code, null)
        }

        override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) = forget(webSocket)

        override fun onMessage(webSocket: WebSocket, text: String) {
            heed(webSocket, Json.parseToJsonElement(text).jsonArray)
            frozen?.await()
        }

        private fun heed(socket: WebSocket, message: JsonArray): Unit = synchronized(this@PositionRelay) {
            when (message[0].jsonPrimitive.content) {
                "REQ" -> {
                    val authors = message[2].jsonObject.getValue("authors").jsonArray.map { it.jsonPrimitive.content }
                    questions[socket] = authors
                    authors.mapNotNull(newest::get).forEach { socket.send(eventMessage(it)) }
                    socket.send("""["EOSE","kannu"]""")
                }
                "CLOSE" -> questions -= socket
                "EVENT" -> take(socket, message[1].jsonObject)
            }
        }

        private fun take(socket: WebSocket, event: JsonObject) {
            val reason = answer ?: return
            val id = event.getValue("id").jsonPrimitive.content
            socket.send(buildJsonArray { add("OK"); add(id); add(reason.isEmpty()); add(reason) }.toString())
            if (reason.isNotEmpty()) return
            taken += id
            val author = event.getValue("pubkey").jsonPrimitive.content
            newest[author] = event
            for ((other, authors) in questions) if (author in authors) other.send(eventMessage(event))
        }

        private fun eventMessage(event: JsonElement) =
            buildJsonArray { add("EVENT"); add("kannu"); add(event) }.toString()
    }
}
