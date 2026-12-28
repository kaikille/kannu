package app.kannu.core.location

import app.kannu.core.location.PositionTransport.Reach
import app.kannu.core.location.RelayPositionTransport.Timing
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeoutOrNull
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The transport against relays on 127.0.0.1 inside this process. */
class RelayPositionTransportTests {
    private val fast = Timing(
        sendLimit = 2.seconds, retryDelay = 20.milliseconds, longestRetryDelay = 100.milliseconds,
        pingInterval = 200.milliseconds)
    private val author = numberedKey(3)
    private val other = numberedKey(4)
    private val relay = PositionRelay()
    private val second = PositionRelay()
    private val lines = CopyOnWriteArrayList<String>()
    private val heard = CopyOnWriteArrayList<String>()
    private val transports = mutableListOf<RelayPositionTransport>()

    @After fun close() {
        transports.forEach { it.close() }
        relay.close()
        second.close()
    }

    private fun transport(vararg relays: PositionRelay = arrayOf(relay), timing: Timing = fast) =
        RelayPositionTransport(relays.map { it.url }, timing) { lines += it }.also { transports += it }

    private fun event(by: PositionKey = author, at: Long = START) =
        PositionEvent.make(Position(60.17, 24.94, 20, at), by, "a".repeat(64), at)!!

    private suspend fun RelayPositionTransport.refusal(
        event: PositionEvent = event(), reach: Reach = Reach.One,
    ): PositionNotTaken? = try {
        send(event, reach)
        null
    } catch (error: PositionNotTaken) {
        error
    }

    private suspend fun eventually(what: String, isTrue: () -> Boolean) =
        assertNotNull(what, withTimeoutOrNull(10.seconds) { while (!isTrue()) delay(5) })

    private fun test(body: suspend () -> Unit) = runBlocking { body() }

    @Test fun handsAnEventToEveryRelayAndOpensNothingWithoutNeed() = test {
        val transport = transport(relay, second)
        delay(100)
        assertEquals(0, relay.connections)
        val event = event()
        transport.send(event, Reach.All)
        assertEquals(listOf(event.id), relay.taken)
        assertEquals(listOf(event.id), second.taken)
        eventually("both connections end") { relay.open == 0 && second.open == 0 }
    }

    @Test fun oneRelayIsEnoughForAPositionAndNotForAnEnd() = test {
        second.close()
        val transport = transport(relay, second, timing = fast.copy(sendLimit = 400.milliseconds))
        transport.send(event(), Reach.One)
        assertNotNull(transport.refusal(reach = Reach.All))
    }

    @Test fun anEventWaitsForARelayThatComesBackInTime() = test {
        relay.close()
        val transport = transport()
        coroutineScope {
            val refusal = async { transport.refusal(reach = Reach.All) }
            delay(150)
            relay.startAgain()
            assertEquals(null, refusal.await())
        }
    }

    @Test fun aRefusalFailsAtOnceAndSaysWhenTheClockIsWrong() = test {
        val transport = transport(timing = fast.copy(sendLimit = 1.minutes))
        relay.answer = "blocked: not here"
        assertEquals(false, transport.refusal()?.isClockWrong)
        relay.answer = "invalid: created_at too late"
        assertEquals(true, transport.refusal()?.isClockWrong)
    }

    @Test fun aRelayThatHasTheEventOrALaterOneTookIt() = test {
        val transport = transport()
        for (reason in listOf("duplicate: have it", "replaced: have newer event")) {
            relay.answer = reason
            transport.send(event(), Reach.All)
        }
    }

    @Test fun aSilentRelayFailsTheEventWhenItsTimeIsUp() = test {
        relay.answer = null
        assertNotNull(transport(timing = fast.copy(sendLimit = 200.milliseconds)).refusal())
    }

    @Test fun hearsTheNewestOfEachAuthorAndTheNextOnes() = test {
        val sender = transport()
        val (first, next) = listOf(event(), event(at = START + 60))
        sender.send(first, Reach.One)
        sender.send(event(other), Reach.One)
        val transport = transport()
        transport.subscribe(setOf(author.publicKey)) { heard += it.id }
        eventually("the newest one comes") { heard.size == 1 }
        sender.send(next, Reach.One)
        sender.send(event(other, START + 60), Reach.One)
        eventually("the next one comes") { heard.size == 2 }
        assertEquals(listOf(first.id, next.id), heard)
        transport.subscribe(setOf(other.publicKey)) { heard += it.id }
        eventually("the other's comes") { heard.size == 3 }
        assertEquals(listOf(listOf(other.publicKey)), relay.asked)
        // One for each send, and one for both questions.
        assertEquals(5, relay.connections)
    }

    @Test fun askingForNobodyEndsTheConnection() = test {
        val transport = transport()
        transport.subscribe(setOf(author.publicKey)) {}
        eventually("the relay is asked") { relay.asked.size == 1 }
        transport.subscribe(emptySet()) {}
        eventually("the connection ends") { relay.open == 0 }
        delay(150)
        assertEquals(1, relay.connections)
    }

    @Test fun asksAgainAfterADropAndAfterAnEndedQuestion() = test {
        transport().subscribe(setOf(author.publicKey)) {}
        eventually("the relay is asked") { relay.asked.size == 1 }
        relay.dropAll()
        eventually("it is asked again") { relay.connections == 2 && relay.asked.size == 1 }
        relay.say("""["CLOSED","kannu","error: shutting down"]""")
        eventually("and once more") { relay.connections == 3 && relay.asked.size == 1 }
    }

    @Test fun leavesAConnectionThatIsOpenAndSilent() = test {
        val transport = transport()
        transport.subscribe(setOf(author.publicKey)) {}
        eventually("the relay is asked") { relay.asked.size == 1 }
        delay(500)
        assertEquals(1, relay.connections)
        val frozen = CountDownLatch(1)
        relay.frozen = frozen
        transport.subscribe(setOf(other.publicKey)) {}
        eventually("the connection is dropped") { lines.any { "dropped" in it } }
        relay.frozen = null
        frozen.countDown()
        eventually("the relay is asked again") {
            relay.connections > 1 && listOf(other.publicKey) in relay.asked
        }
    }

    @Test fun passesOverWhatIsNoEvent() = test {
        val transport = transport()
        transport.subscribe(setOf(author.publicKey)) { heard += it.id }
        eventually("the relay is asked") { relay.asked.size == 1 }
        for (text in listOf("", "[]", "{", "7", """["EVENT","kannu",{}]""", """["OK"]""", """["NOTICE","hello"]""")) {
            relay.say(text)
        }
        transport.send(event(), Reach.One)
        eventually("the event comes") { heard.size == 1 }
        assertEquals(1, relay.connections)
        relay.say("[\"${"a".repeat(1 shl 16)}\"]")
        eventually("a message too long ends the connection") { relay.connections == 2 }
    }

    @Test fun closingFailsWhatWaitsAndWhatComesAfter() = test {
        relay.answer = null
        val transport = transport(timing = fast.copy(sendLimit = 1.minutes))
        transport.subscribe(setOf(author.publicKey)) {}
        coroutineScope {
            val refusal = async { transport.refusal() }
            eventually("the relay is asked") { relay.asked.size == 1 }
            transport.close()
            assertNotNull(refusal.await())
        }
        assertNotNull(transport.refusal())
        transport.subscribe(setOf(author.publicKey)) {}
        eventually("the connection ends") { relay.open == 0 }
    }

    @Test fun itsLogNamesNoEvent() = test {
        val transport = transport()
        val event = event()
        transport.send(event, Reach.One)
        relay.answer = "blocked: ${event.id} of ${event.pubkey}"
        assertNotNull(transport.refusal(event))
        relay.answer = event.pubkey
        assertNotNull(transport.refusal(event))
        val text = lines.joinToString("\n")
        for (part in listOf("was taken: yes", "refused an event: blocked", "refused an event: no reason")) {
            assertTrue(part, part in text)
        }
        assertFalse(event.id in text || event.pubkey in text)
    }
}
