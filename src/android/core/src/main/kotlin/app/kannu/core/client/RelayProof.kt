package app.kannu.core.client

/**
 * Which groups have had an answer from their relays since those were connected anew, judged look by
 * look from what MarmotKit says of them. It has no network and no clock of its own, so that the rule
 * can be tested alone. Times are milliseconds of a clock that counts a sleep too. src/docs/map.md has
 * what Marmot does behind it.
 *
 * Made for relays that were connected at [begun], with the groups listed before that.
 */
internal class RelayProof(groupIds: Set<String>, listedBefore: Set<String>, private val begun: Long) {
    data class Group(
        /** Whether MarmotKit lists it as catching up. */
        val isListed: Boolean = false,
        /** Whether every relay it has is connected. */
        val isConnected: Boolean = false,
        /** Whether MarmotKit takes in what others change there. */
        val takesChangesIn: Boolean = false,
        val epoch: ULong = 0u,
    )

    /**
     * What was read from [from] to [to]. [isRenewed] says whether the account's worker answered at
     * once. The rest is an old copy when it did not.
     */
    class Look(val from: Long, val to: Long, val isRenewed: Boolean, val groups: Map<String, Group>)

    private class State(var isOldListing: Boolean, var since: Long) {
        var isListed = false

        /** Listed at least once since the new connection. */
        var wasListed = false
        var isHeldBack = false
        var isProven = false
        var epoch: ULong? = null
    }

    private val states = groupIds.associateWith { State(isOldListing = it in listedBefore, since = begun) }
    private var connected = begun
    private var last = begun
    private var isRepeated = false
    private var isLate = false
    private var hasSlept = false

    /**
     * A group that is not listed may just as well not have been looked at yet, so it counts only once
     * it was listed after the new connection and is not any more.
     */
    fun list(groupIds: Set<String>) {
        for ((id, state) in states) {
            state.isListed = id in groupIds
            if (!state.isListed) state.isOldListing = false
            else if (!state.isOldListing) state.wasListed = true
        }
    }

    fun add(look: Look) {
        val gap = look.to - last
        last = look.to
        isLate = look.to - begun > ANSWER_TIME
        hasSlept = hasSlept || gap > LONGEST_PAUSE
        list(look.groups.filterValues { it.isListed }.keys)
        for ((id, state) in states) {
            val group = look.groups[id] ?: Group()
            val isSameEpoch = state.epoch == group.epoch
            state.epoch = group.epoch
            val hasAnswered = look.isRenewed && group.isConnected && state.wasListed && !state.isListed
            state.isHeldBack = hasAnswered && !group.takesChangesIn
            if (!hasAnswered || !group.takesChangesIn || !isSameEpoch || gap > LONGEST_GAP) {
                state.since = look.to
                state.isProven = false
            } else if (look.from - state.since >= SETTLE_TIME && !isLate) {
                state.isProven = true
            }
        }
    }

    /** Starts the quiet time of every group again. */
    fun startAgain(now: Long) {
        for (state in states.values) {
            state.since = now
            state.isProven = false
        }
    }

    /**
     * The groups whose relays are to be connected once more, which happens once: the new connection
     * had nothing to ask for, or MarmotKit has not looked at it yet.
     */
    val unlisted: Set<String>
        get() = if (isRepeated || last - connected < LISTING_TIME) emptySet()
        else states.filterValues { !it.wasListed && !it.isListed }.keys

    fun connectedAgain(now: Long) {
        isRepeated = true
        connected = now
    }

    /** Whether a listing is still waited for, which can be over within a few milliseconds. */
    val isWaitingForListing: Boolean
        get() = last - connected < LISTING_TIME && states.values.any { !it.wasListed }

    /** Whether MarmotKit keeps the changes back in a group whose relays answered. */
    val isHeldBack: Boolean get() = states.values.any { it.isHeldBack }

    val isOver: Boolean get() = hasSlept || isLate || states.values.all { it.isProven }

    /** The groups whose relays answered and which have been quiet since, as of the last look. */
    val proven: Set<String>
        get() = if (hasSlept) emptySet() else states.filterValues { it.isProven }.keys

    companion object {
        /** How long a group has to be quiet for its roster to be as the relays have it. */
        const val SETTLE_TIME = 3_000L

        /** How long the relays get to answer with that. */
        const val ANSWER_TIME = 10_000L

        /** How soon after a new connection MarmotKit lists the group whose relay it is. */
        const val LISTING_TIME = 2_000L

        /** Nobody knows what went on between two looks that are further apart. */
        const val LONGEST_GAP = 1_000L

        /** After a longer one the phone slept, and the connections are from before that. */
        const val LONGEST_PAUSE = 5_000L

        /** How far into a second of the system's clock a new connection is still made. */
        const val LATEST_START = 100L

        /**
         * How long a new connection waits, by the system's clock. Marmot counts in whole seconds what a
         * relay owes: with the connection in one second and the answer in the next it lists the group
         * on, for seconds or until the connection after that.
         */
        fun untilConnecting(wallClock: Long): Long {
            val into = wallClock % 1000
            return if (into > LATEST_START) 1000 - into else 0
        }
    }
}
