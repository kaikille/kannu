package app.kannu.core.location

import app.kannu.core.location.ShareWorld.Device
import kotlinx.coroutines.CompletableDeferred
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** A Stop and signing out in every wait of a start and a send. */
class CrossedSharesTests {
    private enum class Work { FirstStart, PositionedStart, SecondStart, Send }
    private enum class Wait { CatchUp, Roster, Group, Relay }

    /** Lets the [left]th call that comes by wait until it is released. */
    private class Hold(private var left: Int) {
        val released = CompletableDeferred<Unit>()
        var isReached = false
            private set

        suspend fun pass() {
            left -= 1
            if (left != 0) return
            isReached = true
            released.await()
        }
    }

    /** Every key that was in the store at any time. */
    private fun keysOf(device: Device): Set<String> = device.store.saved.flatten()
        .flatMap { it.replaced + listOfNotNull(it.current) }.map { it.key }.toSet()

    private fun PositionEvent.opened(keys: Set<String>): OpenedPosition? = keys.firstNotNullOfOrNull(::open)

    /** False once the work has fewer than [count] waits of that kind. */
    private fun cross(work: Work, wait: Wait, isSignOut: Boolean, count: Int): Boolean {
        var isReached = false
        val name = "$work, ${if (isSignOut) "signed out" else "stopped"} in $wait $count"
        runInWorld {
            val alice = device("alice")
            val bob = device("bob")
            bob.shares.follow(GROUP)
            if (work == Work.SecondStart || work == Work.Send) shareUntilAKeyIsDueUnseen(alice)
            settle()

            val hold = Hold(count)
            when (wait) {
                Wait.CatchUp -> alice.service.duringCatchUp = hold::pass
                Wait.Roster -> alice.service.duringRoster = hold::pass
                Wait.Group -> alice.service.beforeSendingEvent = { hold.pass() }
                Wait.Relay -> relay.onSend = { hold.pass() }
            }
            val running = begin {
                when (work) {
                    Work.Send -> alice.send(2.0)
                    Work.PositionedStart -> alice.shares.start(GROUP, position = alice.here(2.0))
                    else -> alice.shares.start(GROUP)
                }
            }
            isReached = hold.isReached
            if (!isReached) {
                running.await()
                return@runInWorld
            }
            val end = begin {
                if (isSignOut) assertEquals(name, emptySet<String>(), alice.shares.stopAll())
                else assertEquals(name, LocationShares.Stopped.Told, alice.shares.stop(GROUP))
            }
            assertTrue(name, alice.shares.own().isEmpty())
            hold.released.complete(Unit)
            end.await()
            running.await()
            settle()

            assertTrue(name, alice.shares.own().isEmpty())
            assertTrue(name, alice.kept.isEmpty())
            assertNull(name, bob.sharer("alice"))
            val keys = keysOf(alice)
            // What the relay would hand to whoever asks.
            val last = relay.events.groupBy { it.pubkey }.values.map { under -> under.maxBy { it.createdAt } }
            assertTrue(name, last.all { it.opened(keys) == OpenedPosition(null) })
            // Nothing went out twice.
            assertEquals(name, alice.sent().toSet().size, alice.service.sentEvents.size)
            val closed = relay.events.filter { it.opened(keys) == OpenedPosition(null) }.map { it.pubkey }
            assertEquals(name, closed.toSet().size, closed.size)

            pass(60)
            val sent = relay.events.size
            assertTrue(name, alice.shares.send(alice.here()).isEmpty())
            assertEquals(name, sent, relay.events.size)
            // The next start is another matter, but none comes after signing out.
            alice.shares.start(GROUP)
            assertEquals(name, if (isSignOut) 0 else 1, alice.shares.own().size)
        }
        return isReached
    }

    private suspend fun ShareWorld.shareUntilAKeyIsDueUnseen(alice: Device) {
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(60)
        alice.service.setDeviceCount(GROUP, "bob", 2)
    }

    @Test fun nothingRunsOnAfterTheEnd() {
        for (work in Work.entries) for (wait in Wait.entries) for (isSignOut in listOf(false, true)) {
            // A first start has no position to take away.
            if (work == Work.FirstStart && wait == Wait.Relay) continue
            var count = 1
            while (cross(work, wait, isSignOut, count)) count += 1
            assertTrue("$work never waits in $wait", count > 1)
        }
    }
}
