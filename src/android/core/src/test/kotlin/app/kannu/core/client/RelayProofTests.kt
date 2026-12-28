package app.kannu.core.client

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * When a group's relays count as having answered, as src/docs/map.md has it, over values that
 * MarmotKit could give.
 */
class RelayProofTests {
    /** A proof whose looks come every tenth of a second, by a clock the test moves. */
    private class Run(vararg groupIds: String = arrayOf("a", "b"), listedBefore: Set<String> = emptySet()) {
        var now = 3_600_000L
        var isRenewed = true
        val groups = groupIds.associateWith { RelayProof.Group(false, true, true, 1u) }.toMutableMap()
        val proof = RelayProof(groupIds.toSet(), listedBefore, now)

        fun change(id: String, change: RelayProof.Group.() -> RelayProof.Group) {
            groups[id] = groups.getValue(id).change()
        }

        fun look(after: Long = 100, taking: Long = 0) {
            now += after
            val look = RelayProof.Look(now, now + taking, isRenewed, groups.toMap())
            now += taking
            proof.add(look)
        }

        fun lookFor(time: Long) {
            val end = now + time
            while (now < end) look()
        }

        /** Lists a group once, as MarmotKit does until its relays have answered. */
        fun answer(id: String) {
            change(id) { copy(isListed = true) }
            look()
            change(id) { copy(isListed = false) }
            look()
        }
    }

    @Test
    fun aGroupCountsOnceItWasQuietForThreeSeconds() {
        val run = Run("a")
        run.answer("a")
        run.lookFor(2800)
        assertEquals(emptySet<String>(), run.proof.proven)
        assertFalse(run.proof.isOver)
        run.look()
        assertEquals(setOf("a"), run.proof.proven)
        assertTrue(run.proof.isOver)
    }

    @Test
    fun ofTwoGroupsTheOneWithASilentRelayDoesNotCount() {
        val run = Run()
        run.change("b") { copy(isListed = true) }
        run.answer("a")
        run.lookFor(9700)
        assertEquals(setOf("a"), run.proof.proven)
        assertFalse(run.proof.isOver)
        run.lookFor(200)
        assertTrue(run.proof.isOver)
        assertEquals(setOf("a"), run.proof.proven)
    }

    @Test
    fun aGroupThatWasNeverListedDoesNotCount() {
        val run = Run()
        run.answer("a")
        run.lookFor(1700)
        assertEquals(emptySet<String>(), run.proof.unlisted)
        run.look()
        assertEquals(setOf("b"), run.proof.unlisted)
        run.proof.connectedAgain(run.now)
        run.lookFor(3000)
        // Its relay is connected once more and no oftener.
        assertEquals(emptySet<String>(), run.proof.unlisted)
        assertEquals(setOf("a"), run.proof.proven)
        run.lookFor(6000)
        assertTrue(run.proof.isOver)
        assertEquals(setOf("a"), run.proof.proven)
    }

    @Test
    fun aGroupListedAfterItsSecondConnectionCounts() {
        val run = Run("a")
        run.lookFor(2000)
        assertEquals(setOf("a"), run.proof.unlisted)
        run.proof.connectedAgain(run.now)
        run.look()
        // Between two looks.
        run.proof.list(setOf("a"))
        assertFalse(run.proof.isWaitingForListing)
        run.proof.list(emptySet())
        run.look()
        run.lookFor(3000)
        assertEquals(setOf("a"), run.proof.proven)
    }

    @Test
    fun aListingIsLookedForInTheTwoSecondsAfterEachConnection() {
        val run = Run("a")
        run.lookFor(1900)
        assertTrue(run.proof.isWaitingForListing)
        run.look()
        assertFalse(run.proof.isWaitingForListing)
        run.proof.connectedAgain(run.now)
        assertTrue(run.proof.isWaitingForListing)
    }

    @Test
    fun aConnectionIsMadeAtTheStartOfASecond() {
        assertEquals(0L, RelayProof.untilConnecting(1766480000000))
        assertEquals(0L, RelayProof.untilConnecting(1766480000100))
        assertEquals(899L, RelayProof.untilConnecting(1766480000101))
        assertEquals(1L, RelayProof.untilConnecting(1766480000999))
    }

    @Test
    fun aListingFromBeforeTheNewConnectionSaysNothing() {
        val run = Run("a", listedBefore = setOf("a"))
        run.change("a") { copy(isListed = true) }
        run.lookFor(2500)
        assertEquals(emptySet<String>(), run.proof.unlisted)
        run.change("a") { copy(isListed = false) }
        run.lookFor(4000)
        assertEquals(emptySet<String>(), run.proof.proven)
        assertEquals(setOf("a"), run.proof.unlisted)
        run.answer("a")
        run.lookFor(3000)
        assertEquals(setOf("a"), run.proof.proven)
    }

    private fun isStillProvenAfter(change: Run.() -> Unit): Boolean {
        val run = Run()
        run.answer("a")
        run.lookFor(3000)
        assertEquals(setOf("a"), run.proof.proven)
        run.change()
        val isStill = "a" in run.proof.proven
        // Nor is it proven before another three seconds have passed.
        run.lookFor(2900)
        if (!isStill) assertEquals(emptySet<String>(), run.proof.proven)
        run.look()
        assertEquals(setOf("a"), run.proof.proven)
        return isStill
    }

    @Test
    fun whatIsNotQuietStartsTheThreeSecondsAgain() {
        fun once(change: RelayProof.Group.() -> RelayProof.Group): Run.() -> Unit = {
            val before = groups.getValue("a")
            change("a", change)
            look()
            groups["a"] = before
        }
        assertTrue(isStillProvenAfter { look() })
        assertFalse(isStillProvenAfter(once { copy(isListed = true) }))
        assertFalse(isStillProvenAfter(once { copy(isConnected = false) }))
        assertFalse(isStillProvenAfter(once { copy(takesChangesIn = false) }))
        assertFalse(isStillProvenAfter {
            isRenewed = false
            look()
            isRenewed = true
        })
        // MarmotKit took in a change, and the next one may be on its way.
        assertFalse(isStillProvenAfter {
            change("a") { copy(epoch = 2u) }
            look()
        })
        assertFalse(isStillProvenAfter { proof.startAgain(now) })
    }

    @Test
    fun aGapBetweenTwoLooksStartsEveryGroupAgain() {
        for ((gap, isStill) in listOf(1000L to true, 1100L to false)) {
            val run = Run()
            run.answer("a")
            run.lookFor(2900)
            run.look(gap)
            assertEquals(isStill, "a" in run.proof.proven)
            run.lookFor(3000)
            assertEquals(setOf("a"), run.proof.proven)
        }
    }

    @Test
    fun theTimeALookTakesIsNotQuiet() {
        val run = Run("a")
        run.answer("a")
        // What was read last may have changed right after.
        repeat(4) { run.look(0, 800) }
        assertEquals(emptySet<String>(), run.proof.proven)
        run.look(0, 800)
        assertEquals(setOf("a"), run.proof.proven)
    }

    @Test
    fun aSleepEndsTheProofWithNothing() {
        val run = Run()
        run.answer("a")
        run.lookFor(3000)
        assertEquals(setOf("a"), run.proof.proven)
        run.look(5100)
        assertTrue(run.proof.isOver)
        assertEquals(emptySet<String>(), run.proof.proven)
        // Also with time left for three quiet seconds.
        val early = Run()
        early.answer("a")
        early.look(5100)
        early.lookFor(3500)
        assertEquals(emptySet<String>(), early.proof.proven)
    }

    @Test
    fun nothingIsProvenAfterTenSeconds() {
        val run = Run()
        run.answer("a")
        run.lookFor(6800)
        run.answer("b")
        // Three seconds after b was last listed, the ten are over.
        run.lookFor(2800)
        assertFalse(run.proof.isOver)
        run.look()
        assertTrue(run.proof.isOver)
        assertEquals(setOf("a"), run.proof.proven)

        // What was proven in time is so no longer when the last look finds something new.
        val other = Run()
        other.answer("a")
        other.lookFor(9800)
        assertEquals(setOf("a"), other.proof.proven)
        other.change("a") { copy(epoch = 2u) }
        other.look()
        assertTrue(other.proof.isOver)
        assertEquals(emptySet<String>(), other.proof.proven)
    }

    @Test
    fun saysWhenMarmotKeepsChangesBackInAGroupWhoseRelaysAnswered() {
        val run = Run()
        run.change("a") { copy(takesChangesIn = false) }
        run.look()
        assertFalse(run.proof.isHeldBack)
        run.answer("a")
        assertTrue(run.proof.isHeldBack)
        run.change("a") { copy(takesChangesIn = true) }
        run.look()
        assertFalse(run.proof.isHeldBack)
    }
}
