package app.kannu.core.location

import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShares.Outcome
import app.kannu.core.location.LocationShares.Stopped
import app.kannu.testing.FakeLocationShareStore
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** How a share ends, by the rules of src/docs/map.md. */
class EndedSharesTests {
    private fun off(notice: LocationShareNotice) = LocationShareNotice.Off(notice.share)

    @Test fun stopTellsTheGroupTakesThePositionAwayAndDeletesTheKeys() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(Stopped.Told, alice.shares.stop(GROUP))
        val share = alice.announced().single()
        assertEquals(listOf(share, off(share)), alice.sent())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(share))
        assertEquals(START + 1, relay.events[1].createdAt)
        assertTrue(alice.kept.isEmpty())
        assertTrue(alice.shares.own().isEmpty())
        assertNull(bob.sharer("alice"))
        assertTrue(alice.shares.send(alice.here()).isEmpty())
    }

    @Test fun aShareWithoutAPositionNeedsNoClosingEvent() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        assertEquals(Stopped.Told, alice.shares.stop(GROUP))
        assertTrue(relay.events.isEmpty())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStopWithoutANetworkIsNotLost() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.sendFailure = offline
        setRelaysRefuse(true)
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        assertTrue(alice.shares.own().isEmpty())
        assertNull(alice.sharer("alice"))
        pass(60)
        assertTrue(alice.shares.send(alice.here()).isEmpty())

        alice.restart()
        assertTrue(alice.shares.own().isEmpty())
        // Each part goes once it can, alone.
        setRelaysRefuse(false)
        alice.shares.resume()
        assertEquals(2, relay.events.size)
        assertEquals(1, alice.sent().size)
        assertEquals(1, alice.kept.size)
        alice.service.sendFailure = null
        alice.shares.resume()
        assertEquals(2, relay.events.size)
        assertEquals(2, alice.sent().size)
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aClosingEventGoesAgainUntilEveryRelayTookIt() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        secondRelay.refuses = true
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        alice.shares.resume()
        assertEquals(1, alice.kept[0].replaced.size)
        secondRelay.refuses = false
        pass(100)
        alice.shares.resume()
        assertTrue(alice.kept.isEmpty())
        assertEquals(2, secondRelay.events.size)
        assertTrue(secondRelay.events[1].closes(alice.announced()[0]))
        assertEquals(seconds, secondRelay.events[1].createdAt)
        assertEquals(2, alice.sent().size)
    }

    @Test fun anEndCountsAsToldOnlyOnceItIsPublished() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.service.holdsBack = true
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        alice.shares.resume()
        assertEquals(2, alice.sent().size)
        assertEquals(1, alice.kept.size)
        alice.service.dropHeld()
        alice.shares.resume()
        assertEquals(3, alice.sent().size)
        assertEquals(1, alice.kept.size)
        alice.service.publishHeld()
        settle()
        assertTrue(alice.kept.isEmpty())
        assertEquals(3, alice.sent().size)
        assertNull(bob.sharer("alice"))
    }

    @Test fun whatIsLeftOfAStopWaitsForNoSend() = sharing { alice, _ ->
        alice.shares.start(OTHER)
        alice.shares.start(GROUP)
        alice.service.sendFailure = offline
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        settle()
        alice.service.sendFailure = null
        val released = CompletableDeferred<Unit>()
        alice.service.duringCatchUp = { released.await() }
        val sent = begin { alice.send() }
        assertEquals(2, alice.kept.size)
        alice.groupChanged()
        settle()
        assertEquals(1, alice.kept.size)
        assertFalse(sent.isCompleted)
        released.complete(Unit)
        sent.await()
    }

    @Test fun whatIsLeftOfAStopIsGivenUpOnceItChangesNothing() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.sendFailure = offline
        setRelaysRefuse(true)
        alice.shares.stop(GROUP)
        alice.restart()
        pass(DAY - 1)
        alice.shares.resume()
        assertEquals(1, alice.kept[0].replaced.size)
        pass(1)
        var tries = 0
        relay.onSend = { tries += 1 }
        alice.shares.resume()
        assertTrue(alice.kept[0].replaced.isEmpty())
        assertEquals(0, tries)
        now = (START + 7 * DAY) * 1000 - 1
        alice.shares.resume()
        assertEquals(1, alice.kept.size)
        now += 1
        alice.shares.resume()
        assertTrue(alice.kept.isEmpty())
    }

    // Another device of the account

    @Test fun aStopOnTheComputerEndsTheShareOfThePhone() = sharing { alice, bob ->
        val computer = device("alice")
        alice.shares.start(GROUP)
        alice.send(1.0)
        assertEquals(Stopped.Told, computer.shares.stop(GROUP))
        val share = alice.announced().single()
        assertEquals(listOf(off(share)), computer.sent())
        settle()
        assertTrue(alice.kept.isEmpty())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(share))
        assertEquals(1, alice.sent().size)
        assertNull(bob.sharer("alice"))

        // Nothing is left to stop.
        assertEquals(Stopped.Told, computer.shares.stop(GROUP))
        assertEquals(1, computer.sent().size)
        computer.service.failure = offline
        assertEquals(offline, errorOf { computer.shares.stop(GROUP) })
    }

    @Test fun aStopOnAComputerWithoutANetworkIsNotLostEither() = sharing { alice, _ ->
        val computer = device("alice")
        alice.shares.start(GROUP, START + 3600)
        computer.service.sendFailure = offline
        assertEquals(Stopped.Waiting, computer.shares.stop(GROUP))
        assertNull(computer.sharer("alice"))
        assertTrue(computer.shares.own().isEmpty())
        assertEquals(START + 3600, computer.kept.single().until)

        computer.restart()
        computer.service.sendFailure = null
        computer.shares.resume()
        assertEquals(listOf(off(alice.sent()[0])), computer.sent())
        assertTrue(computer.kept.isEmpty())
        settle()
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStopTellsOfAShareElsewhereWhileThisDevicesOwnWaits() = sharing { alice, _ ->
        val tablet = device("alice")
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.sendFailure = offline
        setRelaysRefuse(true)
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        settle()
        alice.service.sendFailure = null
        setRelaysRefuse(false)
        val released = CompletableDeferred<Unit>()
        relay.onSend = { released.await() }
        tablet.shares.start(GROUP)
        val stopped = begin { alice.shares.stop(GROUP) }
        assertTrue(tablet.shares.own().isEmpty())
        assertFalse(stopped.isCompleted)
        released.complete(Unit)
        assertEquals(Stopped.Told, stopped.await())
    }

    @Test fun aComputerThatCannotWriteStillStopsThePhone() = sharing { alice, _ ->
        val computer = device("alice")
        computer.store.failure = offline
        alice.shares.start(GROUP)
        assertEquals(Stopped.Told, computer.shares.stop(GROUP))
        alice.shares.start(GROUP)
        computer.service.sendFailure = offline
        // A restart would forget to tell the group.
        assertEquals(Stopped.NotKept, computer.shares.stop(GROUP))
        computer.store.failure = null
    }

    @Test fun anotherMembersEndOfAShareEndsNothing() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        val off = off(alice.sent()[0])
        alice.receive(off, "carol")
        settle()
        assertEquals(Outcome.Sent, alice.send(1.0))
        assertEquals(1, alice.shares.own().size)
        assertEquals(Stopped.Told, alice.shares.stop(GROUP))
        assertEquals(2, alice.sent().size)
        assertEquals(off, alice.sent()[1])
    }

    @Test fun aStopThatCrossesAChangeOfKeyStillEndsTheShare() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        val off = off(alice.sent()[0])
        pass(60)
        alice.service.setDeviceCount(GROUP, "bob", 2)
        // The computer's 4841 reaches the others first and the phone only after its new 4840.
        bob.receive(off, "alice")
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertNull(bob.sharer("alice"))
        alice.receive(off, "alice")
        settle()
        assertTrue(alice.kept.isEmpty())
        bob.rest()
        assertNull(bob.sharer("alice"))
        assertEquals(2, alice.sent().size)
        assertTrue(relay.events.last().closes(alice.announced()[1]))
    }

    // Clocks

    @Test fun aClockThatWasMovedAheadMakesNoStopSilent() = sharing { alice, bob ->
        alice.shares.start(GROUP, START + 3600)
        alice.send(1.0)
        assertEquals(1.0, bob.latitude("alice"))
        alice.behind = 30 * DAY * 1000
        assertEquals(Stopped.Told, alice.shares.stop(GROUP))
        val first = alice.announced()[0]
        assertEquals(listOf(first, off(first)), alice.sent())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(first))
        assertEquals(START + 1, relay.events[1].createdAt)
        assertNull(bob.sharer("alice"))

        alice.behind = 0
        val computer = device("alice")
        alice.shares.start(GROUP, START + 3600)
        computer.behind = 30 * DAY * 1000
        assertEquals(Stopped.Told, computer.shares.stop(GROUP))
        assertEquals(listOf(off(alice.announced()[1])), computer.sent())
    }

    @Test fun aStopThatFailedWithAClockMovedAheadIsTriedAgain() = sharing { alice, _ ->
        for (hasRestarted in listOf(false, true)) {
            alice.shares.start(GROUP, seconds + 3600, alice.here(1.0))
            val share = alice.announced().last()
            val sent = alice.sent().size
            val count = relay.events.size
            settle()
            alice.behind = 30 * DAY * 1000
            alice.service.sendFailure = offline
            setRelaysRefuse(true)
            repeat(2) { assertEquals(Stopped.Waiting, alice.shares.stop(GROUP)) }
            // Stops that the app does not know of any more, so that the next one has to say so again.
            if (hasRestarted) alice.restart()
            alice.service.sendFailure = null
            assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
            setRelaysRefuse(false)
            assertEquals(Stopped.Told, alice.shares.stop(GROUP))
            assertEquals(sent + 1, alice.sent().size)
            assertEquals(off(share), alice.sent().last())
            assertEquals(count + 1, relay.events.size)
            assertTrue(relay.events.last().closes(share))
            assertTrue(alice.kept.isEmpty())
            alice.behind = 0
            pass(60)
        }
    }

    @Test fun aPositionThatIsADayOldHoldsNoStopUp() = sharing { alice, _ ->
        // The relays have dropped it, and refuse what has expired.
        for (each in listOf(relay, secondRelay)) {
            each.onSend = { if (it.expiration!! <= seconds) throw PositionNotTaken("expired") }
        }
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(DAY + 1)
        assertEquals(Stopped.Told, alice.shares.stop(GROUP))
        assertTrue(alice.kept.isEmpty())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))

        alice.shares.start(GROUP)
        alice.send(2.0)
        pass(DAY + 1)
        assertTrue(alice.shares.stopAll().isEmpty())
    }

    // The share's own end

    @Test fun atItsTimeAShareEndsAndItsPositionIsTakenAway() = sharing { alice, bob ->
        alice.shares.start(GROUP, START + 60)
        alice.send(1.0)
        pass(60)
        assertTrue(alice.shares.own().isEmpty())
        assertEquals(Outcome.Ended, alice.send(2.0))
        assertTrue(alice.kept.isEmpty())
        assertNull(bob.sharer("alice"))
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))

        alice.shares.start(GROUP, START + 120)
        alice.send(3.0)
        pass(60)
        alice.shares.resume()
        assertTrue(alice.kept.isEmpty())
        assertEquals(4, relay.events.size)
        assertTrue(relay.events[3].closes(alice.announced()[1]))
        // The group knows the end, so no 4841 goes.
        assertEquals(2, alice.sent().size)
    }

    @Test fun aStopFromBeforeARestartTellsNobodyPastTheSharesEnd() = sharing { alice, _ ->
        alice.shares.start(GROUP, START + 60)
        alice.service.sendFailure = offline
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        alice.restart()
        pass(60)
        alice.service.sendFailure = null
        alice.shares.resume()
        assertEquals(1, alice.sent().size)
        assertTrue(alice.kept.isEmpty())
    }

    // What waits for what

    @Test fun aStopDoesNotWaitUntilTheGroupIsRead() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        settle()
        val released = CompletableDeferred<Unit>()
        var looks = 0
        // The first look is the stop's own.
        alice.service.duringRoster = { if (++looks == 1) released.await() }
        val stopped = begin { alice.shares.stop(GROUP) }
        assertEquals(off(alice.sent()[0]), alice.sent()[1])
        assertFalse(stopped.isCompleted)
        released.complete(Unit)
        assertEquals(Stopped.Told, stopped.await())
        assertEquals(2, alice.sent().size)
    }

    @Test fun thePositionGoesWhileTheGroupIsNotReachedAndTheOtherWayRound() = sharing { alice, _ ->
        val released = CompletableDeferred<Unit>()
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.send(1.0)
        assertEquals(2, relay.events.size)
        val (first, second) = alice.announced()

        alice.service.beforeSendingEvent = { released.await() }
        val one = begin { alice.shares.stop(GROUP) }
        assertEquals(3, relay.events.size)
        assertTrue(relay.events[2].closes(first))
        assertEquals(2, alice.sent().size)

        alice.service.beforeSendingEvent = {}
        relay.onSend = { released.await() }
        val two = begin { alice.shares.stop(OTHER) }
        assertEquals(3, alice.sent().size)
        assertEquals(off(second), alice.sent()[2])
        assertEquals(3, relay.events.size)
        released.complete(Unit)
        assertEquals(Stopped.Told, one.await())
        assertEquals(Stopped.Told, two.await())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStartThatAStopOvertookIsNoFailure() = sharing { alice, _ ->
        alice.service.beforeSendingEvent = {
            if (it.kind == LocationShareNotice.ON_KIND) {
                assertEquals(Stopped.Told, alice.shares.stop(GROUP))
                alice.service.sendFailure = offline
            }
        }
        alice.shares.start(GROUP)
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStartAfterAStopThatIsUnderWayRunsOn() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        val released = CompletableDeferred<Unit>()
        alice.service.beforeSendingEvent = { if (it.kind == LocationShareNotice.OFF_KIND) released.await() }
        val stopped = begin { alice.shares.stop(GROUP) }
        // The first share's end waits here too, so the new one starts once it is through.
        val started = begin { alice.shares.start(GROUP, START + 3600) }
        assertFalse(started.isCompleted)
        released.complete(Unit)
        assertEquals(Stopped.Told, stopped.await())
        started.await()
        assertEquals(listOf(GROUP to START + 3600), alice.ownEnds())
        assertEquals(3, alice.sent().size)
    }

    @Test fun aStopInOneGroupLeavesAStartInAnotherAlone() = sharing { alice, _ ->
        alice.service.duringCatchUp = { alice.shares.stop(OTHER) }
        alice.shares.start(GROUP)
        assertEquals(1, alice.shares.own().size)
    }

    @Test fun aStopThatCannotReadTheGroupSaysSo() = sharing { alice, _ ->
        alice.service.failure = offline
        assertEquals(offline, errorOf { alice.shares.stop(GROUP) })
        alice.service.failure = null

        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.failure = offline
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        assertTrue(alice.shares.own().isEmpty())
        alice.service.failure = null

        alice.shares.start(GROUP)
        alice.service.failure = offline
        alice.store.failure = offline
        assertEquals(Stopped.NotKept, alice.shares.stop(GROUP))
        alice.store.failure = null
    }

    // A device that is out of the group

    @Test fun aRemovedDeviceStopsAndTellsTheGroupOnceItIsBack() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.restart()
        alice.service.changeRoster(GROUP) { copy(isThisDeviceIn = false) }
        alice.groupChanged()
        settle()
        val share = alice.announced().single()
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(share))
        alice.shares.resume()
        assertTrue(alice.shares.own().isEmpty())
        val kept = alice.kept.single()
        assertTrue(kept.replaced.isEmpty())
        assertNull(kept.current)
        assertEquals(1, alice.sent().size)

        alice.service.changeRoster(GROUP) { copy(isThisDeviceIn = true) }
        alice.groupChanged()
        settle()
        assertTrue(alice.kept.isEmpty())
        assertEquals(off(share), alice.sent().last())
        assertNull(bob.sharer("alice"))
        assertTrue(alice.shares.send(alice.here()).isEmpty())
    }

    @Test fun aRemovalLearnedBeforeASendEndsTheShareToo() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(60)
        alice.service.changeRoster(GROUP) { copy(isThisDeviceIn = false) }
        assertEquals(Outcome.Ended, alice.send(2.0))
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
        assertTrue(alice.shares.own().isEmpty())
    }

    @Test fun aDeviceThatLeftTheGroupEndsItsShareAlsoWhenTheGroupCannotBeRead() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.receive(Announced(5).on(), "bob")
        assertNotNull(alice.sharer("bob"))
        alice.service.failure = offline
        alice.left()
        settle()
        assertTrue(alice.shares.sharers(GROUP).isEmpty())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
        assertTrue(alice.shares.own().isEmpty())
    }

    @Test fun aRemovalEndsTheShareAlsoWhereThisDeviceIsBackAlready() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.left()
        settle()
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
        assertEquals(listOf(alice.sent()[0], off(alice.sent()[0])), alice.sent())
        assertEquals(2, relay.events.size)

        // One that was started since runs on, and one that was starting then does not.
        alice.shares.start(GROUP)
        alice.groupChanged()
        settle()
        assertEquals(Outcome.Sent, alice.send(2.0))
        alice.service.beforeSendingEvent = { if (it.kind == LocationShareNotice.OFF_KIND) alice.leaveAndHeed() }
        assertEquals(KannuError.NotReady, errorOf { alice.shares.start(GROUP) })
        alice.service.beforeSendingEvent = {}
        assertTrue(alice.shares.own().isEmpty())
        assertEquals(4, alice.sent().size)
    }

    @Test fun aRemovalInTheMiddleOfASendStopsIt() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.service.duringCatchUp = { alice.leaveAndHeed() }
        assertEquals(Outcome.Ended, alice.send())
        assertTrue(relay.events.isEmpty())
    }

    // A disbanded group. What MarmotKit says of it can be missed.

    @Test fun aGroupThatMarmotSaysIsDisbandedEndsTheShareAtOnce() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.disband(GROUP)
        alice.left()
        settle()
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
        // MarmotKit can say it again at the next start.
        alice.restart()
        alice.left()
        settle()
        assertTrue(alice.shares.send(alice.here()).isEmpty())
        assertEquals(1, alice.sent().size)
        assertEquals(2, relay.events.size)
    }

    @Test fun aWakeKeepsNothingOfAShareInADisbandedGroup() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.disband(GROUP)
        alice.restart()
        alice.shares.resume()
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
        assertEquals(1, alice.sent().size)
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
    }

    @Test fun noShareStartsInADisbandedGroupAndOneThatRunsThereEnds() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.service.disband(GROUP)
        val asked = alice.service.catchUps.size
        assertEquals(KannuError.NotReady, errorOf { alice.shares.start(GROUP) })
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
        assertEquals(1, alice.sent().size)
        assertEquals(asked, alice.service.catchUps.size)
    }

    @Test fun aSendEndsTheShareInADisbandedGroupAndAsksNoRelayForIt() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.send(1.0)
        pass(60)
        alice.service.disband(GROUP)
        assertEquals(mapOf(GROUP to Outcome.Ended, OTHER to Outcome.Sent), alice.shares.send(alice.here(2.0)))
        assertEquals(setOf(OTHER), alice.service.catchUps.last())
        assertEquals(OTHER, alice.kept.single().groupId)
        assertEquals(2, alice.sent().size)
        assertEquals(4, relay.events.size)
        assertTrue(relay.events[3].closes(alice.announced()[0]))
    }

    @Test fun aGroupDisbandedWhileTheRelaysAreAskedGetsNoPosition() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.service.duringCatchUp = { alice.service.disband(GROUP) }
        assertEquals(Outcome.NoAnswer, alice.send(1.0))
        assertTrue(relay.events.isEmpty())
        pass(60)
        assertEquals(Outcome.Ended, alice.send(1.0))
        assertTrue(alice.kept.isEmpty())
    }

    // Accepting an invitation

    @Test fun acceptingAnInvitationEndsAShareFromBeforeIt() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.shares.send(alice.here(1.0))
        val share = alice.announced()[0]
        // Taken out and invited again while the app was closed.
        alice.restart()
        var told = 0
        val listening = begin { alice.shares.changes.collect { told += 1 } }
        alice.shares.endBeforeAccepting(GROUP)
        settle()
        listening.cancel()
        assertEquals(1, told)
        assertEquals(listOf(OTHER to null), alice.ownEnds())
        assertTrue(alice.kept[0].hasEnded)
        assertEquals(2, alice.sent().size)
        assertEquals(2, relay.events.size)
        alice.shares.resume()
        assertEquals(3, alice.sent().size)
        assertEquals(off(share), alice.sent()[2])
        assertEquals(3, relay.events.size)
        assertTrue(relay.events[2].closes(share))
        assertEquals(1, alice.kept.size)

        alice.shares.start(GROUP)
        alice.shares.resume()
        pass(60)
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(2, alice.shares.own().size)
    }

    @Test fun acceptingWaitsForNothingAndFailsNever() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.store.failure = offline
        // A send that is under way.
        alice.service.duringCatchUp = { alice.shares.endBeforeAccepting(GROUP) }
        assertEquals(Outcome.Ended, alice.send())
        alice.service.duringCatchUp = {}
        assertTrue(relay.events.isEmpty())
        assertTrue(alice.shares.own().isEmpty())
        alice.store.failure = null
        alice.shares.resume()
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStartThatWaitedThroughARemovalSharesNothing() = sharing { alice, _ ->
        alice.shares.start(OTHER)
        for (isAccepted in listOf(false, true)) {
            val released = CompletableDeferred<Unit>()
            alice.service.duringCatchUp = { released.await() }
            pass(60)
            val sent = begin { alice.send(1.0) }
            val started = begin { errorOf { alice.shares.start(GROUP) } }
            // The person asked from before the invitation that puts this device back.
            if (isAccepted) alice.shares.endBeforeAccepting(GROUP) else alice.left()
            settle()
            released.complete(Unit)
            sent.await()
            assertEquals(if (isAccepted) null else KannuError.NotReady, started.await())
            assertEquals(1, alice.shares.own().size)
            assertEquals(1, alice.sent().size)
        }
    }

    // Signing out

    @Test fun signingOutEndsEveryShareOfThisDevice() = sharing { alice, _ ->
        val tablet = device("alice")
        alice.shares.start(GROUP)
        alice.send(1.0)
        tablet.shares.start(OTHER)
        assertTrue(alice.shares.stopAll().isEmpty())
        assertEquals(2, alice.sent().size)
        assertEquals(off(alice.sent()[0]), alice.sent()[1])
        assertEquals(2, relay.events.size)
        assertTrue(alice.kept.isEmpty())
        assertEquals(1, tablet.shares.own().size)
        // Nothing starts any more.
        alice.shares.start(OTHER)
        assertTrue(alice.shares.own().isEmpty())
    }

    @Test fun signingOutWaitsNoLongerThanItsLimit() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        val released = CompletableDeferred<Unit>()
        relay.onSend = { released.await() }
        val left = begin { alice.shares.stopAll(100.milliseconds) }
        wait(99.milliseconds)
        assertFalse(left.isCompleted)
        wait(1.milliseconds)
        assertTrue(left.isCompleted)
        assertEquals(setOf(GROUP), left.await())
        assertTrue(alice.kept.isEmpty())
        released.complete(Unit)
        settle()
        assertTrue(alice.kept.isEmpty())
        assertEquals(10.seconds, LocationShares.SIGN_OUT_LIMIT)
    }

    @Test fun signingOutWithoutANetworkNamesTheGroupsAndDeletesTheKeys() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.send(1.0)
        alice.shares.stop(OTHER)
        setRelaysRefuse(true)
        assertEquals(setOf(GROUP), alice.shares.stopAll())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aSignOutThatCannotDeleteTheKeysSaysSo() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.store.failure = offline
        assertEquals(offline, errorOf { alice.shares.stopAll() })
        assertTrue(alice.shares.own().isEmpty())
        alice.store.failure = null
    }

    // A store that cannot be written

    @Test fun aStopThatCannotBeKeptIsSaidAndTriedAgain() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.sendFailure = offline
        alice.store.failure = offline
        assertEquals(Stopped.NotKept, alice.shares.stop(GROUP))
        assertTrue(alice.shares.own().isEmpty())
        alice.store.failure = null
        assertFalse(alice.kept[0].hasEnded)
        alice.shares.resume()
        assertTrue(alice.kept[0].hasEnded)

        alice.restart()
        assertTrue(alice.shares.own().isEmpty())
        alice.service.sendFailure = null
        alice.shares.resume()
        assertEquals(2, alice.sent().size)
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun everyLaterStepTriesToKeepAStop() = sharing { alice, _ ->
        val steps = listOf<suspend () -> Unit>(
            { alice.send() }, { alice.shares.start(OTHER, START) }, { alice.shares.stop(OTHER) },
            { alice.shares.resume() }, { alice.stop() })
        // Whether the group was told all the same, after which nothing of the share is left to keep.
        for (isTold in listOf(true, false)) for (step in steps) {
            alice.restart()
            alice.shares.start(GROUP)
            if (!isTold) alice.service.sendFailure = offline
            alice.store.failure = offline
            assertEquals(Stopped.NotKept, alice.shares.stop(GROUP))
            alice.store.failure = null
            step()
            val kept = alice.kept
            assertEquals(isTold, kept.isEmpty())
            assertTrue(isTold || kept[0].hasEnded)
            alice.service.sendFailure = null
        }
    }

    @Test fun onAFullDiskAStoppedShareDoesNotRunAgain() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.service.sendFailure = offline
        alice.store.isFull = true
        assertEquals(Stopped.NotKept, alice.shares.stop(GROUP))
        assertTrue(alice.kept.isEmpty())
        // The rest of the stop is still known, and kept once there is room.
        alice.store.isFull = false
        alice.shares.resume()
        assertTrue(alice.kept[0].hasEnded)
    }

    @Test fun aStopThatMarmotHoldsBackIsHeededAfterARestart() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.service.holdsBack = true
        alice.store.failure = offline
        assertEquals(Stopped.NotKept, alice.shares.stop(GROUP))
        val before = relay.events.size
        // An app that was killed: nothing more is saved.
        alice.store.failure = null
        val older = alice.kept
        assertFalse(older[0].hasEnded)
        alice.stop()
        alice.store = FakeLocationShareStore("alice" to older)
        alice.restart()
        pass(60)
        assertEquals(Outcome.Ended, alice.send(2.0))
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(relay.events.drop(before).all { it.closes(alice.announced()[0]) })
        assertEquals(2, alice.sent().size)
        alice.service.publishHeld()
        settle()
        assertTrue(alice.kept.isEmpty())
    }
}
