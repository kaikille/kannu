package app.kannu.core.viewmodels

import app.kannu.core.calls.CallLog
import kotlin.time.Duration

/**
 * Notices that the app did not run for a while, as when the system pauses it, by the time between
 * two looks at the clock. A room then says its join again.
 */
internal class PauseWatch(private val longest: Duration, private val clock: () -> Duration) {
    private var last = Duration.ZERO
    private var until: Duration? = null

    fun start() {
        last = clock()
        until = null
    }

    /** Whether a pause of more than [longest] ended no longer ago than that, and no join answered it. */
    fun look(): Boolean {
        val time = clock()
        if (time - last > longest) {
            CallLog.note { "the app did not run for ${time - last}" }
            until = time + longest
        }
        until?.let { if (time > it) until = null }
        last = time
        return until != null
    }

    fun answer() {
        until = null
    }

    fun now(): Duration = clock()
}
