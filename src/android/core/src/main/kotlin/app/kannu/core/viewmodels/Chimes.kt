package app.kannu.core.viewmodels

import app.kannu.core.calls.CallChime
import app.kannu.core.calls.CallPeer
import java.time.Instant
import kotlin.time.Duration

/** Which of the others came and went while this device is in a room, and which chime that calls for. */
internal class Chimes(private val apart: Duration) {
    private var enteredAt = 0L
    private var present = emptySet<CallPeer>()
    private val coming = mutableSetOf<CallPeer>()

    /** Those whose link connected in this stay. */
    private val heard = mutableSetOf<CallPeer>()

    /** When a chime of each kind was last due. */
    private val last = mutableMapOf<CallChime, Duration>()

    /** The device entered a room where those are known to be already. */
    fun start(enteredAt: Instant, present: Set<CallPeer>) {
        // An event tells its time in whole seconds.
        this.enteredAt = enteredAt.epochSecond
        this.present = present
        coming.clear()
        heard.clear()
        last.clear()
    }

    fun joined(peer: CallPeer, sentAt: Instant) {
        if (sentAt.epochSecond >= enteredAt && peer !in present) coming += peer
    }

    fun connected(peer: CallPeer, now: Duration): CallChime? {
        val isFirst = heard.add(peer)
        val isComing = coming.remove(peer)
        return if (isFirst && isComing) due(CallChime.Came, now) else null
    }

    fun left(peer: CallPeer, now: Duration): CallChime? {
        coming -= peer
        return if (heard.remove(peer)) due(CallChime.Went, now) else null
    }

    private fun due(chime: CallChime, now: Duration): CallChime? {
        last[chime]?.let { if (now - it < apart) return null }
        last[chime] = now
        return chime
    }
}
