package app.kannu.core.viewmodels

import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShareNotice
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationShares.Stopped
import app.kannu.core.location.LocationSource
import app.kannu.core.location.Position
import app.kannu.core.viewmodels.LocationSharesModel.Start
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.FakeLocationShareStore
import app.kannu.testing.FakeLocationSource
import app.kannu.testing.FakePositionRelay
import app.kannu.testing.fakeLocations
import app.kannu.testing.testAccount
import java.time.Instant
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.async
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.currentTime
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.test.testTimeSource
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class LocationSharesModelTests {
    private class Phone(val scope: TestScope) {
        val now: Long get() = BEGAN * 1000 + scope.currentTime
        val service = FakeChatService().apply {
            setMembers(GROUP, "alice", "bob")
            setMembers(OTHER, "alice", "carol")
            clock = { Instant.ofEpochMilli(now) }
            FakeGroupHub { Instant.ofEpochMilli(now) }.add(this, "alice")
        }
        val relay = FakePositionRelay()
        val store = FakeLocationShareStore()
        val source = FakeLocationSource(Position(1.0, 2.0, 5, BEGAN))
        var wasStoppedOutside = false
        val model = open()

        fun open(): LocationSharesModel = fakeLocations(
            scope.backgroundScope, testAccount("alice"), service, source, listOf(relay), store,
            scope.testTimeSource, { now }, { wasStoppedOutside })

        fun pass(seconds: Long) {
            scope.advanceTimeBy(seconds * 1000)
            scope.runCurrent()
        }

        fun notices() = service.sentEvents.mapNotNull { LocationShareNotice.parse(it.kind, it.content) }
        fun started() {
            model.start(GROUP, null)
            scope.runCurrent()
            assertNull(model.start)
            assertEquals(listOf(GROUP), model.own.map { it.groupId })
        }
    }

    private fun onAPhone(test: suspend Phone.() -> Unit) = runTest { Phone(this).test() }

    @Test fun aStartTellsTheGroupAndSendsAPosition() = onAPhone {
        model.start(GROUP, BEGAN + 3600)
        assertEquals("shown at the tap", Start.Trying(GROUP), model.start)
        assertTrue(model.isActive)
        scope.runCurrent()
        assertNull(model.start)
        assertEquals(listOf(GROUP to BEGAN + 3600), model.own.map { it.groupId to it.until })
        assertEquals(1, notices().size)
        assertEquals(1, relay.events.size)
        assertTrue(model.isActive)
        assertFalse(model.isPaused)
    }

    @Test fun aPauseKeepsTheShareAndSendsNothing() = onAPhone {
        started()
        model.pause()
        assertTrue(model.isPaused)
        assertFalse(model.isActive)
        pass(600)
        assertTrue("nothing is due", model.wake())
        assertEquals(1, relay.events.size)
        model.goOn()
        scope.runCurrent()
        assertFalse(model.isPaused)
        assertEquals(2, relay.events.size)
        assertEquals("the group heard of one share", 1, notices().size)
    }

    @Test fun aPauseGivesUpAStart() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        pass(3)
        model.pause()
        service.silentGroups.clear()
        pass(60)
        assertNull(model.start)
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertEquals(0, relay.events.size)
    }

    @Test fun theKeptSharesAreReadBeforeTheyCount() = onAPhone {
        assertFalse(model.isRead)
        model.wake()
        assertTrue(model.isRead)
    }

    @Test fun aStartTriesUntilTheGroupsRelayAnswers() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        scope.runCurrent()
        assertEquals(Start.Trying(GROUP, isWaiting = true), model.start)
        pass(30)
        assertEquals(Start.Trying(GROUP, isWaiting = true), model.start)
        assertEquals("nobody was told", 0, notices().size)
        service.silentGroups.clear()
        pass(1)
        assertNull(model.start)
        assertEquals(1, notices().size)
        assertEquals(1, relay.events.size)
    }

    @Test fun aStartEndsAfterAMinuteWithoutAnAnswer() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        pass(58)
        assertEquals(Start.Trying(GROUP, isWaiting = true), model.start)
        pass(2)
        assertEquals(Start.Failed(GROUP, hasNoAnswer = true), model.start)
        assertFalse(model.isActive)
        val tries = service.catchUps.size
        pass(60)
        assertEquals("it does not go on", tries, service.catchUps.size)
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        model.startWasRead()
        assertNull(model.start)
    }

    @Test fun aStartThatCouldNotBeToldIsNotTriedAgain() = onAPhone {
        service.sendFailure = KannuError.Other("offline")
        model.start(GROUP, null)
        scope.runCurrent()
        assertEquals(Start.Failed(GROUP, hasNoAnswer = false), model.start)
    }

    @Test fun givingUpEndsTheTries() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        pass(5)
        model.giveUp()
        assertNull(model.start)
        assertFalse(model.isActive)
        service.silentGroups.clear()
        pass(60)
        assertEquals(0, notices().size)
        assertEquals(emptyList<LocationShares.Own>(), model.own)
    }

    @Test fun givingUpWhileTheGroupIsToldEndsTheShare() = onAPhone {
        val isSent = CompletableDeferred<Unit>()
        service.beforeSendingEvent = { isSent.await() }
        model.start(GROUP, null)
        scope.runCurrent()
        model.giveUp()
        service.beforeSendingEvent = {}
        isSent.complete(Unit)
        scope.runCurrent()
        assertEquals(listOf(LocationShareNotice.On::class, LocationShareNotice.Off::class), notices().map { it::class })
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertTrue("no position went out", relay.events.isEmpty())
        assertFalse(model.isActive)
    }

    @Test fun aNewStartWaitsForTheOneThatWasGivenUp() = onAPhone {
        val isSent = CompletableDeferred<Unit>()
        service.beforeSendingEvent = { isSent.await() }
        model.start(GROUP, null)
        scope.runCurrent()
        model.giveUp()
        model.start(GROUP, BEGAN + 600)
        scope.runCurrent()
        service.beforeSendingEvent = {}
        isSent.complete(Unit)
        pass(1)
        assertNull(model.start)
        assertEquals(listOf(GROUP to BEGAN + 600), model.own.map { it.groupId to it.until })
    }

    @Test fun oneStartAtATime() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        scope.runCurrent()
        model.start(OTHER, null)
        assertEquals(GROUP, model.start?.groupId)
    }

    @Test fun aStopEndsTheShareAndSaysHowFarItCame() = onAPhone {
        started()
        model.stop(GROUP)
        assertEquals(LocationSharesModel.End(GROUP, Stopped.Told), model.end)
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertEquals(emptySet<String>(), model.stopping)
        assertFalse(model.isActive)
        model.endWasRead()
        assertNull(model.end)
    }

    @Test fun aStopDuringAStartEndsTheStart() = onAPhone {
        service.silentGroups += GROUP
        model.start(GROUP, null)
        pass(3)
        model.stop(GROUP)
        assertNull(model.start)
        service.silentGroups.clear()
        pass(60)
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertTrue(notices().none { it is LocationShareNotice.On })
    }

    @Test fun aStopWithoutANetworkWaitsAndGoesOutLater() = onAPhone {
        started()
        relay.refuses = true
        service.sendFailure = KannuError.Other("offline")
        model.stop(GROUP)
        assertEquals(Stopped.Waiting, model.end?.stopped)
        assertTrue(model.isOwing)
        assertFalse("a phone does not stay awake for it", model.isActive)
        relay.refuses = false
        service.sendFailure = null
        scope.backgroundScope.launch { model.observe() }
        pass(61)
        assertFalse(model.isOwing)
    }

    @Test fun stoppingAllEndsEveryShare() = onAPhone {
        started()
        model.start(OTHER, null)
        scope.runCurrent()
        assertEquals(setOf(GROUP, OTHER), model.own.map { it.groupId }.toSet())
        model.stopAll()
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertEquals(2, notices().count { it is LocationShareNotice.Off })
    }

    @Test fun afterARestartNothingGoesOutBeforeTheTap() = onAPhone {
        started()
        model.close()
        val sent = relay.events.size
        val again = open()
        again.wake()
        assertTrue(again.isPaused)
        assertFalse(again.isActive)
        assertEquals(sent, relay.events.size)
        pass(60)
        again.goOn()
        scope.runCurrent()
        assertFalse(again.isPaused)
        assertTrue(again.isActive)
        assertEquals(sent + 1, relay.events.size)
    }

    @Test fun aStopInTheSystemsSettingsEndsEveryShare() = onAPhone {
        started()
        model.close()
        wasStoppedOutside = true
        val again = open()
        again.wake()
        assertEquals(emptyList<LocationShares.Own>(), again.own)
        assertEquals(1, notices().count { it is LocationShareNotice.Off })
    }

    @Test fun losingThePermissionEndsEveryShare() = onAPhone {
        started()
        source.access = LocationSource.Access.None
        assertTrue(model.wake())
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertEquals(1, notices().count { it is LocationShareNotice.Off })
    }

    @Test fun aRoughPermissionKeepsSharing() = onAPhone {
        started()
        source.access = LocationSource.Access.Rough
        pass(60)
        assertTrue(model.wake())
        assertEquals(1, model.own.size)
    }

    @Test fun aWakeSaysWhetherTheGroupsGotThePosition() = onAPhone {
        started()
        pass(600)
        assertTrue(model.wake())
        assertEquals(2, relay.events.size)
        relay.refuses = true
        pass(600)
        assertFalse("refused", model.wake())
        relay.refuses = false
        pass(60)
        source.position = null
        assertFalse("not found", model.wake())
        assertTrue(model.hasNoPosition)
        source.position = Position(1.0, 2.0, 5, now / 1000)
        assertTrue(model.wake())
        assertFalse(model.hasNoPosition)
    }

    @Test fun twoWakesAtOnceSendOnePosition() = onAPhone {
        started()
        pass(600)
        val isMeasured = CompletableDeferred<Unit>()
        source.onMeasure = { isMeasured.await() }
        val measured = source.measured
        val wakes = List(2) { scope.async { model.wake() } }
        scope.runCurrent()
        isMeasured.complete(Unit)
        assertEquals(listOf(true, true), wakes.map { it.await() })
        assertEquals(measured + 1, source.measured)
        assertEquals(2, relay.events.size)
    }

    @Test fun aShareWhoseTimeCameStopsTheSending() = onAPhone {
        model.start(GROUP, BEGAN + 900)
        scope.runCurrent()
        pass(1200)
        assertTrue(model.wake())
        assertEquals(emptyList<LocationShares.Own>(), model.own)
        assertFalse(model.isActive)
        assertFalse(model.isPaused)
    }

    @Test fun countsWhoSharesWithTheGroupsItFollows() = onAPhone {
        model.follow(listOf(GROUP, OTHER))
        scope.runCurrent()
        assertEquals(emptyMap<String, Int>(), model.counts)
        started()
        assertEquals(mapOf(GROUP to 1), model.counts)
        model.stop(GROUP)
        assertEquals(emptyMap<String, Int>(), model.counts)
    }

    @Test fun aGroupThatCouldNotBeReadIsReadLater() = onAPhone {
        store.failure = KannuError.StorageNotWritable
        model.follow(listOf(GROUP))
        scope.runCurrent()
        store.failure = null
        scope.backgroundScope.launch { model.observe() }
        pass(10)
        started()
        assertEquals(mapOf(GROUP to 1), model.counts)
    }

    @Test fun signingOutEndsTheSharesAndSaysWhetherEveryGroupKnows() = onAPhone {
        started()
        assertTrue(model.endAll())
        assertEquals(1, notices().count { it is LocationShareNotice.Off })
        assertEquals(emptyList<LocationShares.Own>(), model.own)
    }

    @Test fun signingOutWithoutANetworkSaysThatAGroupWasNotTold() = onAPhone {
        started()
        relay.refuses = true
        service.sendFailure = KannuError.Other("offline")
        assertFalse(model.endAll())
    }

    @Test fun nothingWorksAfterTheClose() = onAPhone {
        model.close()
        assertNotNull(runCatching { model.openMap(GROUP) }.exceptionOrNull())
    }

    @Test fun saysWhatTheOthersMissOnceItLasts() {
        val share = LocationShares.Own(
            GROUP, null, hasNoAnswer = false, lastSentAt = BEGAN, isClockWrong = false)
        assertNull(ShareTrouble.of(share, BEGAN + 1799))
        assertEquals(ShareTrouble.NotTaken(BEGAN, false), ShareTrouble.of(share, BEGAN + 1800))
        assertEquals(
            ShareTrouble.NotTaken(BEGAN, true), ShareTrouble.of(share.copy(isClockWrong = true), BEGAN + 1800))
        assertEquals(ShareTrouble.NoAnswer, ShareTrouble.of(share.copy(hasNoAnswer = true), BEGAN))
    }

    private companion object {
        const val GROUP = "group"
        const val OTHER = "other"
        const val BEGAN = 1_767_225_600L
    }
}
