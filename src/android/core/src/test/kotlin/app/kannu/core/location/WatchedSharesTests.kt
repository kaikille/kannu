package app.kannu.core.location

import app.kannu.core.location.ShareWorld.Device
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupMessage
import java.time.Instant
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** What a member who watches learns, by the rules of src/docs/map.md. */
class WatchedSharesTests {
    private val first = Announced(3)
    private val second = Announced(4)
    private val other = Announced(5, "b2000000000000000000000000000002")

    /** Bob has the group's map open. */
    private fun watching(test: suspend ShareWorld.(Device) -> Unit) = runInWorld {
        val bob = device("bob")
        bob.shares.follow(GROUP)
        bob.shares.openMap(GROUP)
        test(bob)
    }

    @Test fun aMemberWhoSharesIsShownWithTheirLastPosition() = watching { bob ->
        bob.receive(first.on(until = START + 3600), "alice")
        pass(30)
        assertEquals(LocationShares.Sharer("alice", START + 3600, announcedAt = START), bob.sharer("alice"))
        relay.push(first.event(1.0, START + 30))
        pass(300)
        assertEquals(Position(1.0, 2.5, 5, START + 30), bob.position("alice"))
        assertEquals(300L, bob.sharer("alice")?.age)
        assertEquals(1, bob.shares.sharers(GROUP).size)
        assertTrue(bob.shares.sharers(OTHER).isEmpty())
    }

    @Test fun everyChangeIsToldWithItsGroup() = watching { bob ->
        val told = mutableListOf<String>()
        val listening = begin { bob.shares.changes.collect { told += it } }
        bob.receive(first.on(), "alice")
        settle()
        assertEquals(listOf(GROUP), told)
        val event = first.event(1.0, START)
        relay.push(event)
        settle()
        assertEquals(2, told.size)
        // The other relay's copy.
        secondRelay.push(event)
        settle()
        assertEquals(2, told.size)
        listening.cancel()
    }

    @Test fun theNewestAnnouncementCounts() = watching { bob ->
        bob.receive(first.on(START * 1000 + 5), "alice")
        assertEquals(START, bob.sharer("alice")?.announcedAt)
        relay.push(first.event(1.0, START))
        bob.receive(second.on(START * 1000 + 4, START + 60), "alice")
        assertNull(bob.sharer("alice")?.until)
        bob.receive(first.on(START * 1000 + 5), "alice")
        assertEquals(1.0, bob.latitude("alice"))

        bob.receive(second.on(START * 1000 + 6, START + 60), "alice")
        assertEquals(START + 60, bob.sharer("alice")?.until)
        relay.push(first.event(2.0, START + 1))
        assertEquals(1.0, bob.latitude("alice"))
        relay.push(second.event(3.0, START + 1))
        assertEquals(3.0, bob.latitude("alice"))
    }

    @Test fun ofTwoWithTheSameTimeTheHigherAuthorCounts() = watching { bob ->
        val (lower, higher) = listOf(first, second).sortedBy { it.author.publicKey }
        bob.receive(higher.on(), "alice")
        bob.receive(lower.on(), "alice")
        settle()
        relay.push(lower.event(1.0, START))
        relay.push(higher.event(2.0, START))
        assertEquals(2.0, bob.latitude("alice"))
        bob.receive(lower.on(), "carol")
        bob.receive(higher.on(), "carol")
        assertNull(bob.latitude("carol"))
        relay.push(higher.event(3.0, START + 1))
        assertEquals(3.0, bob.latitude("carol"))
    }

    @Test fun anEndCountsUnderEveryKeyAndBeforeItsStart() = watching { bob ->
        bob.receive(first.on(), "alice")
        bob.receive(LocationShareNotice.Off(first.share), "alice")
        assertNull(bob.sharer("alice"))
        // The phone changed its key before it learned of the Stop.
        bob.receive(second.on(START * 1000 + 9), "alice")
        assertNull(bob.sharer("alice"))

        bob.receive(LocationShareNotice.Off(other.share), "carol")
        bob.receive(other.on(), "carol")
        assertNull(bob.sharer("carol"))
    }

    @Test fun anotherMemberCannotEndAShare() = watching { bob ->
        bob.receive(first.on(), "alice")
        bob.receive(LocationShareNotice.Off(first.share), "carol")
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun whatTheGroupWentOnWithoutCountsNoLonger() = watching { bob ->
        val newer = second.on(START * 1000 + 1)
        bob.receive(first.on(), "alice")
        bob.receive(newer, "alice")
        settle()
        relay.push(second.event(2.0, START))
        assertEquals(2.0, bob.latitude("alice"))
        bob.service.invalidate(newer.content())
        bob.groupChanged()
        settle()
        relay.push(first.event(1.0, START + 1))
        assertEquals(1.0, bob.latitude("alice"))

        val off = LocationShareNotice.Off(first.share)
        bob.receive(off, "alice")
        assertNull(bob.sharer("alice"))
        bob.service.invalidate(off.content())
        bob.groupChanged()
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun noOlderShareTakesThePlaceOfOneThatEnded() = watching { bob ->
        bob.receive(first.on(), "alice")
        bob.receive(other.on(START * 1000 + 1), "alice")
        bob.receive(LocationShareNotice.Off(other.share), "alice")
        assertNull(bob.sharer("alice"))

        bob.receive(first.on(), "carol")
        bob.receive(other.on(START * 1000 + 1, START + 60), "carol")
        pass(60)
        assertNull(bob.sharer("carol"))
    }

    @Test fun aShareCountsUntilItsEnd() = watching { bob ->
        bob.receive(first.on(until = START + 60), "alice")
        pass(59)
        assertNotNull(bob.sharer("alice"))
        pass(1)
        assertNull(bob.sharer("alice"))
    }

    @Test fun anAnnouncementCountsForAWeekOnBothSidesOfTheClock() = watching { bob ->
        bob.receive(first.on(), "alice")
        now = (START + 7 * DAY) * 1000 - 1
        assertNotNull(bob.sharer("alice"))
        now += 1
        assertNull(bob.sharer("alice"))

        now = START * 1000
        bob.receive(other.on((START + 7 * DAY) * 1000), "carol")
        assertNotNull(bob.sharer("carol"))
        // One further ahead is as if it were not there, so an older one still counts.
        bob.receive(second.on((START + 7 * DAY) * 1000 + 1), "carol")
        settle()
        relay.push(other.event(1.0, START))
        assertEquals(1.0, bob.latitude("carol"))
    }

    @Test fun anAnnouncementReadBeforeTheClockWasSetBackHoldsNothingBack() = watching { bob ->
        pass(30 * DAY)
        bob.receive(first.on(now), "alice")
        assertNotNull(bob.sharer("alice"))
        pass(-30 * DAY)
        assertNull(bob.sharer("alice"))
        bob.receive(second.on(), "alice")
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun anAppThatStartsLaterReadsWhatIsStored() = watching { bob ->
        bob.receive(other.on(START * 1000 + 1), "carol")
        bob.receive(LocationShareNotice.Off(other.share), "carol")
        bob.receive(first.on(), "alice")
        bob.restart()
        assertTrue(bob.shares.sharers(GROUP).isEmpty())
        bob.shares.follow(GROUP)
        assertNotNull(bob.sharer("alice"))
        assertNull(bob.sharer("carol"))

        bob.restart()
        bob.shares.openMap(GROUP)
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun onlyMembersOfTheGroupAreShown() = watching { bob ->
        bob.receive(first.on(), "alice")
        bob.receive(other.on(), "dave")
        assertNull(bob.sharer("dave"))
        assertNotNull(bob.sharer("alice"))
        bob.service.setMembers(GROUP, "bob", "carol")
        bob.groupChanged()
        assertNull(bob.sharer("alice"))
    }

    @Test fun theRelaysAreAskedOnlyWhileTheMapIsOpen() = watching { bob ->
        bob.shares.closeMap()
        bob.receive(first.on(), "alice")
        settle()
        assertTrue(relay.asked.isEmpty())

        bob.shares.openMap(GROUP)
        // What a look finds unchanged is not asked again.
        bob.shares.follow(GROUP)
        bob.receive(other.on(), "carol")
        settle()
        bob.receive(second.on(START * 1000 + 1), "alice")
        settle()
        relay.push(second.event(1.0, START))
        assertEquals(1.0, bob.latitude("alice"))
        bob.receive(LocationShareNotice.Off(first.share), "alice")
        settle()
        val asked = listOf(listOf(first), listOf(first, other), listOf(second, other), listOf(other))
        assertEquals(asked.map { of -> of.map { it.author.publicKey }.toSet() }, relay.asked)
        bob.shares.closeMap()
        relay.push(other.event(1.0, START))
        assertNull(bob.position("carol"))
        assertEquals(4, relay.asked.size)
    }

    @Test fun aLateOrRepeatedPositionChangesNothing() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        relay.push(first.event(2.0, START - 1))
        assertEquals(1.0, bob.latitude("alice"))
        relay.push(first.event(3.0, START + 1))
        assertEquals(3.0, bob.latitude("alice"))
    }

    @Test fun ofTwoPositionsWithTheSameTimeTheLowerIdCounts() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        val events = listOf(1.0, 2.0).map { it to first.event(it, START) }.sortedBy { it.second.id }
        val (expected, lower) = events[0]
        relay.push(events[1].second)
        relay.push(lower)
        assertEquals(expected, bob.latitude("alice"))
        relay.push(events[1].second)
        assertEquals(expected, bob.latitude("alice"))
    }

    @Test fun aPositionFromTheFutureWaitsForItsTime() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START + 600))
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(0L, bob.sharer("alice")?.age)
        // A relay hands each of these over once.
        relay.push(first.event(2.0, START + 601))
        assertEquals(1.0, bob.latitude("alice"))
        pass(1)
        assertEquals(2.0, bob.latitude("alice"))

        relay.push(first.event(4.0, START + 700))
        relay.push(first.event(3.0, START + 650))
        relay.push(first.copy(key = "8".repeat(64)).event(5.0, START + 701))
        settle()
        pass(98)
        assertEquals(2.0, bob.latitude("alice"))
        pass(1)
        assertEquals(4.0, bob.latitude("alice"))
    }

    @Test fun whatWaitedUnderAKeyGoesWithIt() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        relay.push(first.event(2.0, START + 760))
        settle()
        bob.receive(second.on(START * 1000 + 1), "alice")
        settle()
        // It holds back none of the new key.
        relay.push(second.event(3.0, START + 700))
        assertEquals(1.0, bob.latitude("alice"))
        pass(100)
        assertEquals(3.0, bob.latitude("alice"))
        pass(60)
        assertEquals(3.0, bob.latitude("alice"))
    }

    @Test fun anEarlyEventOfAnEarlierKeyIsNeverTaken() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START + 700))
        settle()
        // The same person again under another author, whose key opens the old event too.
        bob.receive(second.on(START * 1000 + 1), "alice")
        settle()
        pass(700)
        assertNotNull(bob.sharer("alice"))
        assertNull(bob.latitude("alice"))
    }

    @Test fun anExpiredPositionIsIgnored() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        settle()
        pass(DAY + 1)
        relay.push(first.event(2.0, START + 1))
        settle()
        pass(-2)
        assertEquals(1.0, bob.latitude("alice"))
        relay.push(first.event(2.0, START + 1))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun aPositionFromTheSharesEndOnIsIgnored() = watching { bob ->
        bob.receive(first.on(until = START + 60), "alice")
        settle()
        relay.push(first.event(1.0, START + 60))
        assertNull(bob.latitude("alice"))
        relay.push(first.event(2.0, START + 59))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun aPositionGoesADayAfterItWasMeasured() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(PositionEvent.make(Position(1.0, 2.5, 5, START - 1000), first.author, first.key, START)!!)
        settle()
        pass(DAY - 1001)
        assertEquals(1.0, bob.latitude("alice"))
        assertEquals(DAY - 1, bob.sharer("alice")?.age)
        pass(1)
        assertNull(bob.latitude("alice"))
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun aClosingEventTakesThePositionAwayAndTheShareGoesOn() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        relay.push(first.closing(START + 1))
        assertNotNull(bob.sharer("alice"))
        assertNull(bob.latitude("alice"))
        relay.push(first.event(1.0, START))
        assertNull(bob.latitude("alice"))
        relay.push(first.event(2.0, START + 2))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun thePositionStaysThroughAChangeOfKey() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        settle()
        bob.receive(second.on(START * 1000 + 1), "alice")
        assertEquals(1.0, bob.latitude("alice"))
        relay.push(first.closing(START + 1))
        assertEquals(1.0, bob.latitude("alice"))
        // The new key's clock starts anew.
        relay.push(second.event(2.0, START - 5))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun thePositionGoesWithItsShare() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        relay.push(first.event(1.0, START))
        settle()
        bob.receive(other.on(START * 1000 + 1), "alice")
        assertNotNull(bob.sharer("alice"))
        assertNull(bob.latitude("alice"))
    }

    @Test fun anEventThatIsNotWholeOrNotOfTheShareIsIgnored() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        val event = first.event(1.0, START)
        relay.push(event.copy(sig = (if (event.sig[0] == 'a') "b" else "a") + event.sig.drop(1)))
        relay.push(first.copy(key = "8".repeat(64)).event(1.0, START))
        assertNull(bob.latitude("alice"))
        // Neither holds back a sound one of the same time.
        relay.push(first.event(2.0, START - 1))
        assertEquals(2.0, bob.latitude("alice"))
    }

    @Test fun aMemberWhoCopiesAnAuthorTakesNobodyOffTheMap() = watching { bob ->
        bob.receive(first.on(), "alice")
        val copied = first.on(START * 1000 + 1).copy(key = "8".repeat(64))
        bob.receive(copied, "carol")
        settle()
        relay.push(first.event(1.0, START))
        assertEquals(1.0, bob.latitude("alice"))
        assertNull(bob.latitude("carol"))
        bob.receive(copied.copy(at = copied.at + 1, key = first.key), "carol")
        settle()
        relay.push(first.event(2.0, START + 1))
        assertEquals(2.0, bob.latitude("alice"))
        assertEquals(2.0, bob.latitude("carol"))
    }

    @Test fun aCopiedAuthorThatComesFirstHidesNobody() = watching { bob ->
        bob.receive(first.on().copy(key = "8".repeat(64)), "carol")
        settle()
        relay.carry(first.event(1.0, START))
        assertNull(bob.latitude("carol"))
        // The relay is asked again, since it hands an event over once.
        bob.receive(first.on(), "alice")
        assertEquals(1.0, bob.latitude("alice"))
    }

    @Test fun nobodyMovesAnotherMember() = watching { bob ->
        val carols = other.copy(key = "8".repeat(64))
        bob.receive(first.on(), "alice")
        bob.receive(carols.on(), "carol")
        settle()
        // Everyone in the group has every key, so Carol can seal with Alice's.
        relay.push(PositionEvent.make(Position(9.0, 2.5, 5, START), carols.author, first.key, START)!!)
        assertNull(bob.latitude("alice"))
        assertNull(bob.latitude("carol"))
    }

    @Test fun eventsOfAnotherAccountOfTheDeviceAreLeftAlone() = watching { bob ->
        val notice = first.on()
        bob.push(
            GroupEvent.Payload.Message(
                GroupMessage("message", "alice", notice.kind, notice.content(), emptyList(), Instant.EPOCH)),
            to = "dora")
        assertNull(bob.sharer("alice"))
    }

    @Test fun openingTheMapJudgesTheGroupAgain() = watching { bob ->
        bob.receive(first.on(), "alice")
        bob.receive(other.on(), "carol")
        settle()
        bob.shares.closeMap()
        // No event says so.
        bob.service.invalidate(first.on().content())
        bob.shares.openMap(GROUP)
        assertNull(bob.sharer("alice"))
        assertNotNull(bob.sharer("carol"))
        bob.service.setMembers(GROUP, "alice", "bob")
        bob.shares.openMap(GROUP)
        assertNull(bob.sharer("carol"))

        // One that cannot be read shows what was read last.
        bob.receive(first.on(), "alice")
        settle()
        bob.service.failure = offline
        bob.shares.openMap(GROUP)
        assertNotNull(bob.sharer("alice"))
        assertEquals(offline, errorOf { bob.shares.openMap(OTHER) })
    }

    @Test fun aGroupThatCouldNotBeReadIsReadAgain() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        bob.service.failure = offline
        bob.receive(LocationShareNotice.Off(first.share), "alice")
        assertNotNull(bob.sharer("alice"))
        bob.service.failure = null
        bob.shares.resume()
        assertNull(bob.sharer("alice"))

        bob.receive(other.on(START * 1000 + 1), "alice")
        settle()
        bob.service.failure = offline
        bob.receive(LocationShareNotice.Off(other.share), "alice")
        assertNotNull(bob.sharer("alice"))
        bob.service.failure = null
        // Without anyone asking, after a second.
        wait(1.seconds)
        assertNull(bob.sharer("alice"))
    }

    @Test fun aGroupIsReadAgainAtLongerAndLongerIntervals() = runInWorld {
        val bob = device("bob")
        bob.service.failure = offline
        bob.receive(first.on(), "alice")
        settle()
        for (seconds in listOf(1, 2, 4, 8, 16, 32, 64, 64)) wait(seconds.seconds)
        assertNull(bob.sharer("alice"))
        bob.service.failure = null
        wait(63.seconds)
        assertNull(bob.sharer("alice"))
        wait(1.seconds)
        assertNotNull(bob.sharer("alice"))
    }

    @Test fun onlyWhatMayChangeAShareIsRead() = watching { bob ->
        var reads = 0
        bob.service.duringRoster = { reads += 1 }
        fun readsAfter(event: GroupEvent): Int {
            reads = 0
            bob.service.pushEvent(event)
            settle()
            return reads
        }
        fun message(kind: Int) = GroupEvent.Payload.Message(
            GroupMessage("chat", "alice", kind, first.on().content(), emptyList(), Instant.EPOCH))
        assertEquals(0, readsAfter(GroupEvent("bob", GROUP, message(GroupMessage.CHAT_KIND))))
        assertEquals(0, readsAfter(GroupEvent("bob", "nobody follows", GroupEvent.Payload.StateChanged)))
        assertEquals(1, readsAfter(GroupEvent("bob", GROUP, GroupEvent.Payload.StateChanged)))
        assertEquals(1, readsAfter(GroupEvent("bob", "nobody follows", message(LocationShareNotice.ON_KIND))))
    }

    @Test fun aMapThatIsStillReadUndoesNoLaterCall() = watching { bob ->
        bob.receive(first.on(), "alice")
        settle()
        val released = CompletableDeferred<Unit>()
        bob.service.duringRoster = { released.await() }
        val closed = begin { bob.shares.openMap(GROUP) }
        bob.shares.closeMap()
        val older = begin { bob.shares.openMap(GROUP) }
        val newer = begin { bob.shares.openMap(OTHER) }
        released.complete(Unit)
        closed.await()
        older.await()
        newer.await()
        assertTrue(relay.watched.isEmpty())
    }

    @Test fun aFloodOfEventsIsReadOnceMore() = watching { bob ->
        val released = CompletableDeferred<Unit>()
        var looks = 0
        bob.service.duringRoster = {
            looks += 1
            released.await()
        }
        bob.groupChanged()
        settle()
        assertEquals(1, looks)
        repeat(50) { bob.groupChanged() }
        bob.receive(first.on(), "alice")
        settle()
        released.complete(Unit)
        assertNotNull(bob.sharer("alice"))
        assertEquals(2, looks)
    }

    @Test fun theRelaysAreAskedForMembersAlone() = watching { bob ->
        bob.receive(first.on(), "dave")
        settle()
        assertTrue(relay.asked.isEmpty())
        bob.service.setMembers(GROUP, "alice", "bob", "dave")
        bob.groupChanged()
        settle()
        assertEquals(1, relay.asked.size)
        bob.service.changeRoster(GROUP) { copy(isThisDeviceIn = false) }
        bob.groupChanged()
        settle()
        assertTrue(bob.shares.sharers(GROUP).isEmpty())
        assertTrue(relay.watched.isEmpty())
        assertEquals(1, relay.asked.size)
    }

    @Test fun aLookThatBeganBeforeThisDeviceLeftDoesNotBringItBack() = watching { bob ->
        bob.receive(first.on(), "alice")
        assertNotNull(bob.sharer("alice"))
        var looks = 0
        bob.service.duringRoster = {
            looks += 1
            if (looks > 1) throw offline
            bob.leaveAndHeed()
        }
        bob.shares.follow(GROUP)
        assertTrue(bob.shares.sharers(GROUP).isEmpty())
    }

    @Test fun theListHasWhoSharesFirstAndTheOwnAccountBeforeThem() {
        val members = listOf("carol", "alice", "bob", "dave").map { GroupMember(it, it) }
        val place = Position(1.0, 2.5, 5, START)
        val sharers = listOf(
            LocationShares.Sharer("dave", until = null, announcedAt = START - DAY),
            LocationShares.Sharer("bob", START + 60, announcedAt = START - DAY + 1),
            LocationShares.Sharer("alice", until = null, announcedAt = START - DAY, place, age = 7))
        val people = mapPeople(members, sharers, ownId = "bob", now = START)
        assertEquals(listOf("bob", "alice", "dave", "carol"), people.map { it.accountId })
        assertEquals(MapPerson("bob", "bob", isOwn = true, isSharing = true, until = START + 60), people[0])
        assertEquals(MapPerson("alice", "alice", isSharing = true, position = place, age = 7), people[1])
        assertEquals(MapPerson("dave", "dave", isSharing = true, isSilent = true), people[2])
        assertFalse(people[3].isSharing)
    }
}
