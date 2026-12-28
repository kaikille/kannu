package app.kannu.core.viewmodels

import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationSource
import app.kannu.core.location.Position
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.FakeLocationShareStore
import app.kannu.testing.FakeLocationSource
import app.kannu.testing.FakePositionRelay
import app.kannu.testing.fakeLocations
import app.kannu.testing.testAccount
import java.time.Instant
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.currentTime
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.test.testTimeSource
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class LocationMapModelTests {
    private class Sauna(val scope: TestScope) {
        val hub = FakeGroupHub { Instant.ofEpochMilli(now) }
        val relay = FakePositionRelay()
        val now: Long get() = BEGAN * 1000 + scope.currentTime

        inner class Phone(id: String, latitude: Double) {
            val source = FakeLocationSource(Position(latitude, 25.0, 5, BEGAN))
            val store = FakeLocationShareStore()
            val service = FakeChatService().apply {
                setMembers(GROUP, "alice", "bob", "carol")
                clock = { Instant.ofEpochMilli(now) }
                this@Sauna.hub.add(this, id)
            }
            val locations = fakeLocations(
                scope.backgroundScope, testAccount(id), service, source, listOf(relay), store,
                scope.testTimeSource, { now })
            val map = LocationMapModel(testAccount(id), GROUP, service, locations, now = { now })
            fun open(): Job = scope.backgroundScope.launch { map.observe() }.also { scope.runCurrent() }
            fun share() {
                locations.start(GROUP, null)
                scope.runCurrent()
                assertEquals(1, locations.own.size)
            }
        }

        val alice = Phone("alice", 60.0)
        val bob = Phone("bob", 61.0)

        fun pass(seconds: Long) {
            scope.advanceTimeBy(seconds * 1000)
            scope.runCurrent()
        }
    }

    private fun inTheSauna(test: suspend Sauna.() -> Unit) = runTest { Sauna(this).test() }

    @Test fun showsWhoSharesFirstAndWhereTheyAre() = inTheSauna {
        assertNull(alice.map.people)
        alice.open()
        assertEquals(listOf("alice", "bob", "carol"), alice.map.people!!.map { it.accountId })
        assertTrue(alice.map.people!!.none { it.isSharing })
        bob.share()
        val people = alice.map.people!!
        assertEquals(listOf("bob", "alice", "carol"), people.map { it.accountId })
        assertEquals(61.0, people[0].position!!.latitude, 0.0)
        pass(120)
        assertEquals("its age goes on without a new one", 120L, alice.map.people!![0].age)
    }

    @Test fun asksTheRelaysOnlyWhileItIsOpen() = inTheSauna {
        bob.share()
        assertTrue("sharing alone reads nobody", relay.watched.isEmpty())
        val open = alice.open()
        assertEquals(1, relay.watched.size)
        open.cancel()
        scope.runCurrent()
        assertTrue(relay.watched.isEmpty())
    }

    @Test fun measuresTheOwnPositionEachMinuteWhereItMay() = inTheSauna {
        alice.source.access = LocationSource.Access.None
        alice.open()
        pass(61)
        assertEquals(0, alice.source.measured)
        assertNull(alice.locations.here)
        alice.source.access = LocationSource.Access.Rough
        pass(60)
        assertEquals(1, alice.source.measured)
        assertEquals(60.0, alice.locations.here!!.latitude, 0.0)
        pass(60)
        assertEquals(2, alice.source.measured)
        assertTrue("nobody gets it", relay.events.isEmpty())
    }

    @Test fun aMapThatCouldNotBeOpenedIsTriedAgainAndSaysSoOnce() = inTheSauna {
        bob.share()
        alice.store.failure = KannuError.StorageNotWritable
        alice.open()
        assertEquals(KannuError.StorageNotWritable, alice.map.error)
        alice.map.error = null
        pass(10)
        assertNull(alice.map.error)
        alice.store.failure = null
        pass(10)
        assertEquals("bob", alice.map.people!![0].accountId)
        assertTrue(alice.map.people!![0].isSharing)
    }

    @Test fun knowsAShareOfAnotherDeviceOfTheAccount() = inTheSauna {
        val tablet = Phone("alice", 62.0)
        alice.open()
        assertFalse(alice.map.isSharedElsewhere)
        tablet.share()
        assertTrue(alice.map.isSharedElsewhere)
        alice.locations.stop(GROUP)
        assertEquals(LocationSharesModel.End(GROUP, LocationShares.Stopped.Told, isElsewhere = true), alice.locations.end)
        assertFalse(alice.map.isSharedElsewhere)
        assertTrue("the other device heeds the stop", tablet.locations.own.isEmpty())
    }

    private companion object {
        const val GROUP = "group"
        const val BEGAN = 1_767_225_600L
    }
}
