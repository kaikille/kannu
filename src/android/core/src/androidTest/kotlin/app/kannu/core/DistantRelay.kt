package app.kannu.core

import java.io.Closeable
import java.io.IOException
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.net.URI
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.concurrent.thread

/**
 * Stands in front of the test relay and hands everything on as if that were far away. MarmotKit mostly
 * does not list a group whose relay answers within a millisecond or two, so its answer would not count,
 * see "Proof that a relay answered" in src/docs/map.md.
 */
class DistantRelay(relay: String) : Closeable {
    private val behind = URI(relay)
    private val here = InetAddress.getByName("127.0.0.1")
    private val listening = ServerSocket(0, 16, here)
    private val open = CopyOnWriteArrayList<Socket>()

    val url = "ws://127.0.0.1:${listening.localPort}"

    init {
        thread(isDaemon = true) {
            untilClosed {
                while (true) {
                    val client = listening.accept().also(open::add)
                    val server = Socket(here, behind.port).also(open::add)
                    thread(isDaemon = true) { carry(client, server) }
                    thread(isDaemon = true) { carry(server, client) }
                }
            }
        }
    }

    private fun carry(from: Socket, to: Socket) {
        untilClosed {
            val buffer = ByteArray(16_384)
            while (true) {
                val count = from.getInputStream().read(buffer)
                if (count < 0) break
                Thread.sleep(DISTANCE)
                to.getOutputStream().write(buffer, 0, count)
            }
        }
        from.close()
        to.close()
    }

    private fun untilClosed(body: () -> Unit) = try {
        body()
    } catch (_: IOException) {
    }

    override fun close() {
        listening.close()
        open.forEach(Socket::close)
    }

    private companion object {
        /** How long everything takes in each direction, in milliseconds. */
        const val DISTANCE = 20L
    }
}
