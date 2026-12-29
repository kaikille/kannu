package app.kannu.core.location

import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShares.Outcome
import app.kannu.core.location.LocationShares.Stopped
import app.kannu.testing.FakeLocationShareStore
import kotlinx.coroutines.CompletableDeferred
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** How a share starts, sends and changes its key, by the rules of src/docs/map.md. */
class OwnSharesTests {
    @Test fun aShareTellsTheGroupAndThenSendsPositions() = sharing { alice, bob ->
        alice.shares.start(GROUP, START + 3600)
        val notice = alice.sent().single() as LocationShareNotice.On
        assertEquals(START * 1000, notice.at)
        assertEquals(START + 3600, notice.until)
        assertTrue(relay.events.isEmpty())
        val own = alice.shares.own().single()
        assertEquals(LocationShares.Own(GROUP, START + 3600, false, lastSentAt = START, false), own)
        assertNotNull(alice.sharer("alice"))

        pass(5)
        assertEquals(Outcome.Sent, alice.send())
        val event = relay.events.single()
        assertEquals(START + 5, event.createdAt)
        // Its end would tell the relay when the share ends.
        assertEquals(START + 5 + DAY, event.expiration)
        assertEquals(relay.events, secondRelay.events)
        assertEquals(OpenedPosition(alice.here()), event.under(notice))
        assertEquals(1.5, bob.latitude("alice"))
        assertEquals(1, alice.sent().size)
        assertEquals(START + 5, alice.shares.own().single().lastSentAt)
    }

    @Test fun twoSharesHaveNothingInCommon() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.send()
        val (first, second) = alice.announced()
        assertNotEquals(first.share, second.share)
        assertNotEquals(first.author, second.author)
        assertNotEquals(first.key, second.key)
        assertEquals(2, relay.events.size)
        assertNotNull(relay.events[0].under(first))
        assertNotNull(relay.events[1].under(second))
    }

    @Test fun anEndThatHasPassedStartsNothing() = sharing { alice, _ ->
        alice.shares.start(GROUP, START)
        assertTrue(alice.sent().isEmpty())
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStartTheGroupWasNotToldOfSharesNothing() = sharing { alice, _ ->
        alice.service.sendFailure = offline
        assertEquals(offline, errorOf { alice.shares.start(GROUP) })
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.shares.send(alice.here()).isEmpty())
        assertTrue(relay.events.isEmpty())

        // The 4840 may have gone out all the same, so its end is still told.
        alice.service.sendFailure = null
        alice.shares.resume()
        assertTrue(alice.sent().single() is LocationShareNotice.Off)
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun nothingStartsWhereTheGroupCannotBeLookedAt() = sharing { alice, _ ->
        alice.service.catchUpFailure = offline
        assertEquals(KannuError.NoRelayAnswered, errorOf { alice.shares.start(GROUP) })
        alice.service.catchUpFailure = null
        alice.service.silentGroups += GROUP
        assertEquals(KannuError.NoRelayAnswered, errorOf { alice.shares.start(GROUP) })
        alice.service.silentGroups.clear()
        alice.service.changeRoster(GROUP) { copy(isThisDeviceIn = false) }
        assertEquals(KannuError.NotReady, errorOf { alice.shares.start(GROUP) })
        assertTrue(alice.sent().isEmpty())
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun keysThatCannotBeKeptAreNeverHandedOut() = sharing { alice, _ ->
        alice.store.failure = offline
        assertEquals(offline, errorOf { alice.shares.start(GROUP) })
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.sent().isEmpty())
        assertEquals(offline, errorOf { alice.restart() })
        alice.store.failure = null
        alice.restart()
    }

    @Test fun onAFullDiskAFailedStartLeavesTheOtherShares() = sharing { alice, _ ->
        alice.shares.start(OTHER)
        alice.store.isFull = true
        assertNotNull(errorOf { alice.shares.start(GROUP) })
        assertEquals(listOf(OTHER to null), alice.ownEnds())
        assertEquals(1, alice.sent().size)
        alice.restart()
        assertEquals(listOf(OTHER to null), alice.ownEnds())
    }

    // A start with a position at hand

    @Test fun aPositionAtHandGoesOutWithTheStart() = sharing { alice, bob ->
        relay.onSend = { assertEquals(1, alice.sent().size) }
        alice.shares.start(GROUP, position = alice.here(1.0))
        assertEquals(OpenedPosition(alice.here(1.0)), relay.events.single().under(alice.announced()[0]))
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(1, alice.service.catchUps.size)
        assertEquals(Outcome.TooSoon, alice.send(2.0))
        assertEquals(1, alice.service.catchUps.size)
    }

    @Test fun aPositionAtHandWaitsWhileMarmotHoldsTheAnnouncementBack() = sharing { alice, _ ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP, position = alice.here(1.0))
        assertTrue(relay.events.isEmpty())
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(2, alice.service.catchUps.size)
    }

    @Test fun aPositionAtHandWaitsWhenTheGroupChangedSinceItsRelaysAnswered() = sharing { alice, _ ->
        val changes = listOf(
            { alice.service.changeRoster(GROUP) { copy(epoch = 7u) } },
            { alice.service.setDeviceCount(GROUP, "bob", 2) },
            { alice.service.setMembers(GROUP, "alice", "bob") })
        for (change in changes) {
            val before = relay.events.size
            alice.service.beforeSendingEvent = { if (it.kind == LocationShareNotice.ON_KIND) change() }
            alice.shares.start(GROUP, position = alice.here(1.0))
            alice.service.beforeSendingEvent = {}
            assertEquals(before, relay.events.size)
            val old = alice.kept.last().current!!
            assertEquals(Outcome.Sent, alice.send(2.0))
            assertNull(relay.events[before].open(old.key))
            alice.shares.stop(GROUP)
        }
    }

    @Test fun aPositionAtHandWaitsWhenTheRelaysAnsweredTooLongAgo() = sharing { alice, _ ->
        for ((seconds, count) in listOf(10L to 1, 11L to 0, -1L to 0)) {
            val before = relay.events.size
            alice.service.beforeSendingEvent = { if (it.kind == LocationShareNotice.ON_KIND) pass(seconds) }
            alice.shares.start(GROUP, position = alice.here(1.0))
            alice.service.beforeSendingEvent = {}
            assertEquals("after $seconds s", before + count, relay.events.size)
            assertEquals("after $seconds s", if (count == 1) Outcome.TooSoon else Outcome.Sent, alice.send(2.0))
            alice.shares.stop(GROUP)
        }
    }

    @Test fun aPositionAtHandThatCannotGoLeavesTheShareRunning() = sharing { alice, _ ->
        setRelaysRefuse(true)
        alice.shares.start(GROUP, position = alice.here(1.0))
        setRelaysRefuse(false)
        assertEquals(Outcome.Sent, alice.send(2.0))
        alice.shares.stop(GROUP)

        val before = relay.events.size
        val old = alice.here(1.0).copy(measuredAt = seconds - PositionEvent.MAX_MEASURED_BEFORE - 1)
        alice.shares.start(GROUP, position = old)
        assertEquals(before, relay.events.size)
        assertEquals(0L, alice.kept[0].current?.lastEventAt)
        assertEquals(1, alice.shares.own().size)
    }

    @Test fun noPositionAtHandGoesOutWhereThisDeviceIsNotInTheGroupAnyMore() = sharing { alice, _ ->
        alice.service.beforeSendingEvent = {
            alice.service.changeRoster(GROUP) { copy(isThisDeviceIn = false) }
        }
        alice.shares.start(GROUP, position = alice.here(1.0))
        assertTrue(relay.events.isEmpty())
        assertTrue(alice.shares.own().isEmpty())
        // It owes the 4841, and has no key left.
        assertTrue(alice.kept.single().replaced.isEmpty())
    }

    // One share after another

    @Test fun aSecondStartEndsTheFirst() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        alice.shares.start(GROUP, START + 60)
        val (first, second) = alice.announced()
        assertEquals(listOf(first, LocationShareNotice.Off(first.share), second), alice.sent())
        assertNotEquals(first.share, second.share)
        assertTrue(second.at > first.at)
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(first))
        assertEquals(listOf(GROUP to START + 60), alice.ownEnds())
        // The new share's first position does not wait for the last one of the old.
        assertEquals(Outcome.Sent, alice.send(2.0))
    }

    @Test fun aShareOnASecondPhoneEndsTheFirstAlsoWithItsClockBehind() = sharing { alice, bob ->
        val tablet = device("alice")
        tablet.behind = -3600_000
        alice.shares.start(GROUP)
        alice.send(1.0)
        assertEquals(1.0, bob.latitude("alice"))
        tablet.shares.start(GROUP)
        assertEquals(START * 1000 + 1, tablet.announced()[0].at)
        settle()
        assertTrue(alice.shares.own().isEmpty())
        assertTrue(alice.kept.isEmpty())
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
        pass(60)
        assertTrue(alice.shares.send(alice.here()).isEmpty())
        assertEquals(2, relay.events.size)
        assertEquals(1, alice.sent().size)
        assertEquals(Outcome.Sent, tablet.send(2.0))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun aPhoneThatWasAsleepLearnsOfTheSecondOneBeforeItSends() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(60)
        val second = Announced(4, "b2000000000000000000000000000002")
        alice.service.duringCatchUp = { alice.receive(second.on(now), "alice") }
        assertEquals(Outcome.Ended, alice.send(2.0))
        assertEquals(2, relay.events.size)
        assertTrue(relay.events[1].closes(alice.announced()[0]))
        assertEquals(1, alice.sent().size)
        assertTrue(alice.kept.isEmpty())
    }

    // Sending

    @Test fun atMostOnePositionAMinute() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        assertEquals(Outcome.Sent, alice.send(1.0))
        pass(59)
        val looks = alice.service.catchUps.size
        assertEquals(Outcome.TooSoon, alice.send(2.0))
        assertEquals(looks, alice.service.catchUps.size)
        pass(1)
        assertEquals(Outcome.Sent, alice.send(3.0))
        // A clock that was set back holds nothing up.
        pass(-300)
        assertEquals(Outcome.Sent, alice.send(4.0))
        assertEquals(3, relay.events.size)
    }

    @Test fun aPositionNoRelayTookDoesNotCount() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        setRelaysRefuse(true)
        assertEquals(Outcome.Failed, alice.send(1.0))
        setRelaysRefuse(false)
        assertEquals(Outcome.Sent, alice.send(2.0))
        // The first try may have reached a relay unnoticed.
        assertEquals(START + 1, relay.events.single().createdAt)
    }

    @Test fun aRefusalForItsTimeIsSaidUntilAPositionIsTaken() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        relay.isClockWrong = true
        secondRelay.isClockWrong = true
        setRelaysRefuse(true)
        assertEquals(Outcome.Failed, alice.send(1.0))
        assertTrue(alice.shares.own().single().isClockWrong)
        setRelaysRefuse(false)
        assertEquals(Outcome.Sent, alice.send(1.0))
        assertFalse(alice.shares.own().single().isClockWrong)
    }

    @Test fun oneRelayIsEnoughForAPosition() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        relay.refuses = true
        assertEquals(Outcome.Sent, alice.send(1.0))
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(Outcome.TooSoon, alice.send(2.0))
    }

    @Test fun eachEventIsDatedAfterTheLastOneOfItsKey() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(-300)
        alice.send(2.0)
        val (first, second) = relay.events
        assertEquals(first.pubkey, second.pubkey)
        assertEquals(START + 1, second.createdAt)
    }

    @Test fun onePositionGoesToEveryGroupAfterOneCatchUp() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        val looks = alice.service.catchUps.size
        assertEquals(mapOf(GROUP to Outcome.Sent, OTHER to Outcome.Sent), alice.shares.send(alice.here()))
        assertEquals(looks + 1, alice.service.catchUps.size)
        assertEquals(2, relay.events.size)
    }

    @Test fun withoutALookAtTheGroupNothingIsSent() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.service.catchUpFailure = offline
        assertEquals(
            mapOf(GROUP to Outcome.NoAnswer, OTHER to Outcome.NoAnswer), alice.shares.send(alice.here()))
        assertTrue(relay.events.isEmpty())
        alice.service.catchUpFailure = null
        pass(60)
        assertEquals(Outcome.Sent, alice.send())
    }

    @Test fun aPositionThatIsNotSoundOrOldIsNotSent() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        assertTrue(alice.shares.send(alice.here().copy(accuracy = -1)).isEmpty())
        assertTrue(alice.shares.send(alice.here().copy(measuredAt = START - 3601)).isEmpty())
        assertTrue(relay.events.isEmpty())
        // Only the start asked the relays.
        assertEquals(1, alice.service.catchUps.size)
        assertEquals(
            mapOf(GROUP to Outcome.Sent), alice.shares.send(alice.here().copy(measuredAt = START - 3600)))
    }

    @Test fun aSilentGroupGetsNoPositionAndItsShareSaysSo() = sharing { alice, _ ->
        suspend fun unanswered() = alice.shares.own().associate { it.groupId to it.hasNoAnswer }
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        settle()
        alice.service.silentGroups += GROUP
        var told = 0
        val listening = begin { alice.shares.changes.collect { if (it == GROUP) told += 1 } }
        assertEquals(mapOf(GROUP to Outcome.NoAnswer, OTHER to Outcome.Sent), alice.shares.send(alice.here()))
        assertEquals(mapOf(GROUP to true, OTHER to false), unanswered())
        settle()
        assertEquals(1, told)
        assertNotNull(relay.events.single().under(alice.announced()[1]))

        // The relays are asked again once a minute, and the first answer ends it.
        val looks = alice.service.catchUps.size
        assertEquals(Outcome.NoAnswer, alice.send())
        assertEquals(looks, alice.service.catchUps.size)
        pass(60)
        assertEquals(Outcome.NoAnswer, alice.send())
        assertEquals(looks + 1, alice.service.catchUps.size)
        settle()
        assertEquals(1, told)
        pass(60)
        alice.service.silentGroups.clear()
        assertEquals(Outcome.Sent, alice.send())
        assertEquals(false, unanswered()[GROUP])
        settle()
        assertEquals(2, told)
        listening.cancel()
    }

    @Test fun aPositionGoesOutOnlyWhileTheRelaysAnswerHolds() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        var late = 0L
        var hasAnswered = false
        alice.service.duringCatchUp = { hasAnswered = true }
        // In the look after the relays' answer, as when the phone sleeps there.
        alice.service.duringRoster = {
            if (hasAnswered) pass(late)
            hasAnswered = false
        }
        for (seconds in listOf(11L, 3600L, -1L)) {
            pass(120)
            alice.service.changeRoster(GROUP) { copy(epoch = now.toULong()) }
            late = seconds
            val count = relay.events.size
            assertEquals("after $seconds s", Outcome.NoAnswer, alice.send(2.0))
            assertEquals("after $seconds s", count, relay.events.size)
            assertTrue("after $seconds s", alice.shares.own().single().hasNoAnswer)
        }
        // Nor does the group get a key without a position under it.
        assertEquals(1, alice.sent().size)
        pass(120)
        late = 10
        assertEquals(Outcome.Sent, alice.send(3.0))
        assertEquals(2, alice.sent().size)
        assertFalse(alice.shares.own().single().hasNoAnswer)
    }

    @Test fun aGroupThatIsSentToLateIsLeftOut() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        relay.onSend = { pass(11) }
        assertEquals(mapOf(GROUP to Outcome.Sent, OTHER to Outcome.NoAnswer), alice.shares.send(alice.here()))
        assertEquals(1, relay.events.size)
    }

    @Test fun aPositionThatGrewOldWhileTheRelaysWereAskedIsNotSent() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.service.duringCatchUp = { pass(1) }
        assertTrue(alice.shares.send(alice.here().copy(measuredAt = START - 3600)).isEmpty())
        assertTrue(relay.events.isEmpty())
        assertEquals(1, alice.shares.own().size)
    }

    @Test fun theRelaysAreAskedOnceAMinuteForAllShares() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        assertEquals(Outcome.Sent, alice.send())
        pass(30)
        alice.shares.start(OTHER)
        // The first position of a share does not wait.
        val looks = alice.service.catchUps.size
        assertEquals(mapOf(GROUP to Outcome.TooSoon, OTHER to Outcome.Sent), alice.shares.send(alice.here()))
        assertEquals(looks + 1, alice.service.catchUps.size)
        // From then on they go together.
        pass(30)
        assertEquals(mapOf(GROUP to Outcome.TooSoon, OTHER to Outcome.TooSoon), alice.shares.send(alice.here()))
        assertEquals(looks + 1, alice.service.catchUps.size)
        pass(30)
        assertEquals(mapOf(GROUP to Outcome.Sent, OTHER to Outcome.Sent), alice.shares.send(alice.here()))
        assertEquals(looks + 2, alice.service.catchUps.size)
    }

    @Test fun aGroupThatCannotBeReadHoldsUpNoOther() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.service.rosterFailures[GROUP] = offline
        assertEquals(mapOf(GROUP to Outcome.Failed, OTHER to Outcome.Sent), alice.shares.send(alice.here()))
        assertNotNull(relay.events.single().under(alice.announced()[1]))

        alice.service.failure = offline
        pass(60)
        assertEquals(Outcome.NoAnswer, alice.send())
    }

    @Test fun noPositionIsDatedAtTheSharesEnd() = sharing { alice, _ ->
        alice.shares.start(GROUP, START + 60)
        pass(59)
        assertEquals(Outcome.Sent, alice.send(1.0))
        pass(-30)
        assertEquals(Outcome.Ended, alice.send(2.0))
        assertEquals(1, relay.events.size)
    }

    // Keys

    @Test fun theKeyStaysWhileTheMembersDo() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        repeat(3) {
            assertEquals(Outcome.Sent, alice.send())
            pass(3600)
            alice.restart()
        }
        assertEquals(1, alice.sent().size)
    }

    @Test fun theKeyStaysWhileTheEpochDoes() = sharing { alice, _ ->
        alice.service.changeRoster(GROUP) { copy(epoch = 7u) }
        alice.shares.start(GROUP)
        assertEquals(Outcome.Sent, alice.send())
        assertEquals(1, alice.sent().size)
        alice.service.changeRoster(GROUP) { copy(epoch = 8u) }
        repeat(2) {
            pass(60)
            assertEquals(Outcome.Sent, alice.send())
            assertEquals(2, alice.sent().size)
        }
    }

    @Test fun theKeyChangesWithTheMembersAndTheirDevices() = sharing { alice, bob ->
        alice.shares.start(GROUP, START + DAY)
        val changes = listOf(
            { alice.service.setMembers(GROUP, "alice", "bob", "carol", "dave") },
            { alice.service.setMembers(GROUP, "alice", "bob", "dave") },
            { alice.service.setMembers(GROUP, "alice", "bob", "erin") },
            { alice.service.setDeviceCount(GROUP, "bob", 2) },
            { alice.service.setDeviceCount(GROUP, "bob", 1) },
            // One device of an account in place of another leaves the counts alone.
            { alice.service.changeRoster(GROUP) { copy(epoch = 7u) } })
        var latitude = 0.0
        for ((index, change) in changes.withIndex()) {
            assertEquals(Outcome.Sent, alice.send(++latitude))
            change()
            pass(60)
            val before = relay.events.size
            assertEquals(Outcome.Sent, alice.send(++latitude))
            assertEquals(index + 2, alice.sent().size)
            val (last, next) = alice.announced().takeLast(2)
            assertEquals(last.share, next.share)
            assertEquals(last.until, next.until)
            assertNotEquals(last.author, next.author)
            assertNotEquals(last.key, next.key)
            assertTrue(next.at > last.at)
            assertEquals(before + 2, relay.events.size)
            assertEquals(latitude, relay.events[before].under(next)?.position?.latitude)
            assertTrue(relay.events[before + 1].closes(last))
            assertEquals(latitude, bob.latitude("alice"))
            pass(60)
        }
    }

    @Test fun aNewKeyIsKeptThenUsedThenToldAndTheOldOneClosedLast() = sharing { alice, bob ->
        val old = shareUntilAKeyIsDue(alice, bob)
        val steps = mutableListOf<String>()
        fun add(step: String) {
            if (steps.lastOrNull() != step) steps += step
        }
        alice.store.onSave = { add("kept") }
        alice.service.beforeSendingEvent = { add("told") }
        relay.onSend = { add(if (it.closes(old)) "closed" else "sent") }
        assertEquals(Outcome.Sent, alice.send())
        assertEquals(listOf("kept", "sent", "kept", "told", "kept", "closed", "kept"), steps)
    }

    @Test fun theFirstPositionUnderANewKeyDoesNotWait() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        assertEquals(Outcome.TooSoon, alice.send(2.0))
        alice.service.setDeviceCount(GROUP, "bob", 2)
        alice.groupChanged()
        settle()
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(2, alice.sent().size)
        assertEquals(2.0, bob.latitude("alice"))
        assertEquals(Outcome.TooSoon, alice.send(3.0))
    }

    @Test fun theKeyChangesAfterSixDays() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.send()
        now = (START + 6 * DAY) * 1000 - 1
        alice.send()
        assertEquals(1, alice.sent().size)
        pass(61)
        assertEquals(Outcome.Sent, alice.send(3.0))
        assertEquals(2, alice.sent().size)
        assertEquals(3.0, bob.latitude("alice"))
        pass(2 * DAY)
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun theKeyChangesWhenTheClockWasSetBack() = sharing { alice, bob ->
        // The phone's clock is an hour ahead when it starts, and then right.
        alice.behind = 3600_000
        alice.shares.start(GROUP)
        alice.shares.send(Position(1.0, 2.5, 5, START + 3600))
        assertNull(bob.latitude("alice"))
        alice.behind = 0
        pass(60)
        assertEquals(Outcome.Sent, alice.send(2.0))
        val (first, second) = alice.announced()
        assertTrue(second.at > first.at)
        assertEquals(2.0, bob.latitude("alice"))
        assertEquals(3, relay.events.size)
        assertTrue(relay.events[2].closes(first))
        assertEquals(START + 3601, relay.events[2].createdAt)
        assertTrue(alice.kept[0].replaced.isEmpty())
        pass(3600)
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun anAnnouncementLeftFarAheadBySettingTheClockBackIsSentAgain() = sharing { alice, bob ->
        alice.behind = 30 * DAY * 1000
        alice.shares.start(GROUP)
        alice.behind = 0
        assertNull(bob.sharer("alice"))
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(START * 1000, alice.announced().last().at)
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun aPhoneStoppedAnywhereInAChangeOfKeyGoesOn() {
        var saves = 0
        var stopped = -1
        do {
            sharing { alice, bob ->
                val old = shareUntilAKeyIsDue(alice, bob)
                val before = alice.store.saved.size
                alice.send(2.0)
                val saved = alice.store.saved.toList()
                // The new keys, the position's time before and after it went, the 4840's time before and
                // after it went, and the old keys gone.
                assertEquals(before + 6, saved.size)
                saves = 6
                stopped += 1
                val isPositionOut = stopped >= 3
                val isTold = stopped >= 5
                val told = alice.announced()
                val events = relay.events.toList()
                val kept = saved[before - 1 + stopped]

                // The world as it was then, for a phone that wakes with this list.
                val later = ShareWorld(this)
                val woken = later.device("alice", FakeLocationShareStore("alice" to kept))
                val watcher = later.device("bob")
                woken.service.setDeviceCount(GROUP, "bob", 2)
                watcher.shares.follow(GROUP)
                watcher.shares.openMap(GROUP)
                later.pass(180)
                later.relay.carry(events[0])
                if (isPositionOut) later.relay.carry(events[1])
                for (device in listOf(watcher, woken)) {
                    device.receive(old, "alice")
                    if (isTold) device.receive(told[1], "alice")
                }
                assertEquals(if (isTold) 2.0 else 1.0, watcher.latitude("alice"))

                assertEquals(Outcome.Sent, woken.send(3.0))
                assertEquals(3.0, watcher.latitude("alice"))
                val share = woken.kept.single()
                assertTrue(share.replaced.isEmpty())
                assertTrue(share.isAnnounced)
                assertNotEquals(old.author, share.current?.author?.publicKey)
                if (stopped > 0) assertEquals(kept[0].current?.secret, share.current?.secret)
                assertEquals(isTold, woken.sent().isEmpty())
                // Only the last list no longer holds the old key.
                assertEquals(stopped < saves, later.relay.events.any { it.closes(old) })
                later.close()
            }
        } while (stopped < saves)
    }

    @Test fun aRefusedAnnouncementGoesAgainUnderTheSameKeys() = sharing { alice, bob ->
        val old = shareUntilAKeyIsDue(alice, bob)
        alice.service.sendFailure = offline
        assertEquals(Outcome.Failed, alice.send(2.0))
        assertFalse(alice.shares.own().isEmpty())
        val tried = alice.kept[0]
        assertNotEquals(tried.replaced[0].secret, tried.current?.secret)
        assertFalse(tried.isAnnounced)
        // Whoever still reads the old key keeps its position.
        assertEquals(2, relay.events.size)
        assertEquals(1.0, bob.latitude("alice"))

        alice.service.sendFailure = null
        assertEquals(Outcome.TooSoon, alice.send(3.0))
        val second = alice.announced()[1]
        assertEquals(tried.current?.key, second.key)
        assertTrue(second.at > tried.at)
        assertEquals(3, relay.events.size)
        assertTrue(relay.events[2].closes(old))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun keysThatMayHaveGoneOutAreNotUsedAfterAnotherChange() = sharing { alice, bob ->
        val old = shareUntilAKeyIsDue(alice, bob)
        alice.service.sendFailure = offline
        assertEquals(Outcome.Failed, alice.send(2.0))
        val tried = alice.kept[0].current!!

        alice.service.setDeviceCount(GROUP, "bob", 1)
        alice.service.sendFailure = null
        assertEquals(Outcome.Sent, alice.send(3.0))
        assertNotEquals(tried.secret, alice.kept[0].current?.secret)
        assertEquals(2, alice.sent().size)
        assertNotEquals(tried.key, alice.announced()[1].key)
        // A position under each of the three keys, and the end of the first two in either order.
        assertEquals(5, relay.events.size)
        for (key in listOf(old.key, tried.key)) {
            assertTrue(relay.events.drop(3).any { it.open(key) == OpenedPosition(null) })
        }
        assertTrue(alice.kept[0].replaced.isEmpty())
    }

    // What MarmotKit holds back, refuses or drops

    @Test fun aHeldBackAnnouncementIsNotSentTwiceAndHoldsNoPositionUp() = sharing { alice, bob ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP)
        assertEquals(1, alice.shares.own().size)
        assertFalse(alice.kept[0].isAnnounced)
        assertNull(alice.sharer("alice"))
        assertEquals(Outcome.Sent, alice.send(1.0))
        val looks = alice.service.catchUps.size
        assertEquals(Outcome.TooSoon, alice.send(1.0))
        assertEquals(looks, alice.service.catchUps.size)
        pass(60)
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(1, alice.sent().size)
        assertFalse(alice.kept[0].isAnnounced)
        assertNull(bob.sharer("alice"))

        alice.service.publishHeld()
        assertEquals(2.0, bob.latitude("alice"))
        assertNotNull(alice.sharer("alice"))
        assertTrue(alice.kept[0].isAnnounced)
        assertEquals(1, alice.sent().size)
    }

    @Test fun theOldPositionStaysUntilTheNewKeyIsPublished() = sharing { alice, bob ->
        val old = shareUntilAKeyIsDue(alice, bob)
        alice.service.holdsBack = true
        assertEquals(Outcome.Sent, alice.send(2.0))
        alice.shares.resume()
        assertEquals(2, relay.events.size)
        assertEquals(1, alice.kept[0].replaced.size)
        assertEquals(1.0, bob.latitude("alice"))

        // It need not wait for the next position.
        alice.service.publishHeld()
        settle()
        assertTrue(alice.kept[0].replaced.isEmpty())
        assertEquals(3, relay.events.size)
        assertTrue(relay.events[2].closes(old))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun anAnnouncementTheGroupNeverGotGoesAgain() = sharing { alice, bob ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP)
        alice.service.dropHeld()
        alice.service.holdsBack = false
        assertEquals(Outcome.Sent, alice.send(1.0))
        val (first, second) = alice.announced()
        assertEquals(first.key, second.key)
        assertTrue(second.at > first.at)
        assertEquals(1.0, bob.latitude("alice"))

        // One that was published and then left out, also with the clock behind it.
        alice.service.invalidate(second.content())
        pass(-300)
        assertEquals(Outcome.Sent, alice.send(2.0))
        assertEquals(3, alice.sent().size)
        val third = alice.announced()[2]
        assertEquals(first.key, third.key)
        assertTrue(third.at > second.at)
    }

    @Test fun aChangeWhileAnAnnouncementWaitsMakesAnotherKey() = sharing { alice, bob ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(60)
        alice.service.changeRoster(GROUP) { copy(epoch = 1u) }
        assertEquals(Outcome.Sent, alice.send(2.0))
        val (first, second) = alice.announced()
        assertNotEquals(first.key, second.key)
        assertTrue(second.at > first.at)
        alice.service.publishHeld()
        assertEquals(2.0, bob.latitude("alice"))
        assertTrue(alice.kept[0].replaced.isEmpty())
        assertTrue(relay.events.last().closes(first))
    }

    @Test fun whatMarmotRefusedGoesAgainAfterAnHour() = sharing { alice, bob ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP)
        alice.service.refuseHeld()
        pass(3599)
        alice.send(1.0)
        assertEquals(1, alice.sent().size)
        pass(60)
        alice.service.holdsBack = false
        alice.send(2.0)
        val (first, second) = alice.announced()
        assertEquals(first.key, second.key)
        assertEquals(2.0, bob.latitude("alice"))

        alice.service.holdsBack = true
        assertEquals(Stopped.Waiting, alice.shares.stop(GROUP))
        alice.service.refuseHeld()
        pass(3599)
        alice.shares.resume()
        assertEquals(3, alice.sent().size)
        pass(1)
        alice.service.holdsBack = false
        alice.shares.resume()
        assertEquals(4, alice.sent().size)
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun anAnnouncementTheGroupNeverGotHoldsNoPlaceAgainstALaterShare() = sharing { alice, _ ->
        alice.shares.start(GROUP)
        alice.send(1.0)
        pass(70)
        alice.service.setDeviceCount(GROUP, "bob", 2)
        alice.send(2.0)
        assertEquals(2, alice.sent().size)
        alice.service.invalidate(alice.sent()[1].content())
        // From a second phone whose clock is 50 seconds behind.
        val second = Announced(4, "b2000000000000000000000000000002")
        alice.service.duringCatchUp = { alice.receive(second.on((START + 20) * 1000), "alice") }
        pass(60)
        assertEquals(Outcome.Ended, alice.send(3.0))
        assertEquals(2, alice.sent().size)
        settle()
        assertTrue(alice.kept.isEmpty())
    }

    @Test fun aStartTheGroupNeverGotIsNotEndedByTheShareBeforeIt() = sharing { alice, bob ->
        val before = Announced(4, "b2000000000000000000000000000002")
        alice.receive(before.on((START - 60) * 1000), "alice")
        alice.receive(LocationShareNotice.Off(before.share), "alice")
        alice.service.holdsBack = true
        alice.shares.start(GROUP)
        alice.service.dropHeld()
        alice.service.holdsBack = false
        assertEquals(Outcome.Sent, alice.send(1.0))
        assertEquals(1.0, bob.latitude("alice"))
    }

    // What waits for what

    @Test fun aRelaySilentToAnOldKeysEndHoldsNoPositionUpNorAStart() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        alice.shares.start(OTHER)
        alice.shares.send(alice.here(1.0))
        val old = alice.announced()[0]
        pass(60)
        alice.service.setDeviceCount(GROUP, "bob", 2)
        val released = CompletableDeferred<Unit>()
        relay.onSend = { if (it.pubkey == old.author) released.await() }
        val sent = begin { alice.shares.send(alice.here(2.0)) }
        assertEquals(4, relay.events.size)
        assertEquals(2.0, bob.latitude("alice"))
        val started = begin { alice.shares.start("third") }
        assertTrue(started.isCompleted)
        released.complete(Unit)
        assertEquals(mapOf(GROUP to Outcome.Sent, OTHER to Outcome.Sent), sent.await())
        assertTrue(relay.events[4].closes(old))
    }

    @Test fun oneOldKeysEndWaitsForNoOther() = sharing { alice, _ ->
        alice.service.holdsBack = true
        alice.shares.start(GROUP, position = alice.here(1.0))
        for (epoch in 1..3) {
            pass(60)
            alice.service.changeRoster(GROUP) { copy(epoch = epoch.toULong()) }
            assertEquals(Outcome.Sent, alice.send())
        }
        assertEquals(3, alice.kept[0].replaced.size)
        val count = relay.events.size
        val released = CompletableDeferred<Unit>()
        var tries = 0
        relay.onSend = { if (++tries == 1) released.await() }
        val stopped = begin { alice.shares.stop(GROUP) }
        assertEquals(count + 2, relay.events.size)
        released.complete(Unit)
        // The 4841 is held back.
        assertEquals(Stopped.Waiting, stopped.await())
        assertEquals(count + 3, relay.events.size)
    }

    @Test fun aCheckThatWaitedClosesNoKeyTheGroupStillHas() = sharing { alice, bob ->
        val first = shareUntilAKeyIsDue(alice, bob)
        val released = CompletableDeferred<Unit>()
        relay.onSend = { if (it.pubkey == first.author) released.await() }
        alice.service.holdsBack = true
        assertEquals(Outcome.Sent, alice.send(2.0))
        val second = alice.announced()[1]
        alice.service.publishHeld()
        settle()
        // One check sends the first key's end, and another one waits for it.
        val resumed = begin { alice.shares.resume() }
        assertFalse(resumed.isCompleted)
        pass(60)
        alice.service.setDeviceCount(GROUP, "bob", 1)
        assertEquals(Outcome.Sent, alice.send(3.0))
        assertFalse(alice.kept[0].isAnnounced)
        released.complete(Unit)
        resumed.await()
        assertFalse(relay.events.any { it.closes(second) })
        assertEquals(2.0, bob.latitude("alice"))
        alice.service.publishHeld()
        assertEquals(3.0, bob.latitude("alice"))
        assertTrue(relay.events.any { it.closes(second) })
    }

    @Test fun whatTheOthersShareIsReadWhileASendWaits() = sharing { alice, bob ->
        alice.shares.start(GROUP)
        settle()
        val released = CompletableDeferred<Unit>()
        alice.service.duringCatchUp = { released.await() }
        val sent = begin { alice.send() }
        assertFalse(sent.isCompleted)
        bob.shares.start(GROUP)
        assertNotNull(alice.sharer("bob"))
        released.complete(Unit)
        assertEquals(Outcome.Sent, sent.await())
    }

    @Test fun whatACallerGaveUpGoesOnToItsEnd() = sharing { alice, bob ->
        val released = CompletableDeferred<Unit>()
        alice.service.duringCatchUp = { released.await() }
        val started = begin { alice.shares.start(GROUP, position = alice.here(1.0)) }
        started.cancel()
        released.complete(Unit)
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(1, alice.shares.own().size)
    }

    // What is kept

    @Test fun keptSharesAreReadAsTheyWereWritten() {
        val keys = OwnLocationShare.Keys("0".repeat(63) + "3", "7".repeat(64), lastEventAt = 5, lastSentAt = 4)
        val shares = listOf(
            OwnLocationShare(
                GROUP, "a1", until = START, current = keys, replaced = listOf(keys.copy(lastSentAt = 0)), at = 9,
                isAnnounced = true, epoch = ULong.MAX_VALUE, devices = mapOf("alice" to 2, "bob" to 1)),
            OwnLocationShare(OTHER, "b2", hasEnded = true, owesOff = true))
        val text = OwnLocationShare.json(shares)
        assertEquals(shares, OwnLocationShare.fromJson(text))
        assertEquals(emptyList<OwnLocationShare>(), OwnLocationShare.fromJson(OwnLocationShare.json(emptyList())))
        for (broken in listOf(
            "", "[]", "{}", text.replace("\"version\":1", "\"version\":2"), text.replace("\"at\":9", "\"at\":\"x\""),
            text.replace("\"share\":\"a1\",", ""), text.dropLast(1))) {
            assertTrue(broken, runCatching { OwnLocationShare.fromJson(broken) }.isFailure)
        }
        assertFalse(listOf(keys.key, keys.secret).any { it in "$shares $keys" })
    }
}
