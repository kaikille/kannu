package app.kannu.core.location

/**
 * What carries the positions between the members' devices, outside the group's messages: the Nostr
 * relays of `KannuConfiguration.positionRelays`. Tests use a fake.
 */
interface PositionTransport {
    /** How many of the relays have to take an event. */
    enum class Reach { One, All }

    /**
     * Hands the event to every relay side by side and waits until as many took it, no longer than
     * [SEND_LIMIT] with connecting. Throws [PositionNotTaken] when they did not. A relay that refuses
     * it as `duplicate:` or `replaced:` has it or a later one of the same key, and counts as one that
     * took it.
     */
    suspend fun send(event: PositionEvent, reach: Reach)

    /**
     * Asks the relays for the newest event of each author and for the next ones as they come, in place
     * of the authors asked for before. Without authors it asks for nothing. Does not wait for a relay.
     * [onEvent] gets each event unchecked, on a thread of the transport's.
     */
    fun subscribe(authors: Set<String>, onEvent: (PositionEvent) -> Unit)

    /** A send still waiting fails, and every later one at once. */
    fun close()

    companion object {
        /** In milliseconds. */
        const val SEND_LIMIT = 5_000L
    }
}

/** [isClockWrong] says whether a relay refused the event for its time, which is this device's clock. */
class PositionNotTaken(message: String, val isClockWrong: Boolean = false) : Exception(message)
