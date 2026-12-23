package app.kannu.core.viewmodels

import app.kannu.core.calls.CallLog
import kotlin.time.Duration
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * Notices that the app did not run for a while, as when the system pauses it, by the time between
 * two looks at the clock. A room then says its join again.
 */
internal class PauseWatch(
    private val scope: CoroutineScope,
    private val interval: Duration,
    private val longest: Duration,
    private val clock: () -> Duration,
) {
    private var watching: Job? = null

    /**
     * After a pause of more than [longest], calls [rejoin] at every look until it answers true or as
     * much time has passed.
     */
    fun start(rejoin: suspend () -> Boolean) {
        watching?.cancel()
        var last = clock()
        watching = scope.launch {
            var deadline: Duration? = null
            while (true) {
                delay(interval)
                val time = clock()
                if (time - last > longest) {
                    CallLog.note { "the app did not run for ${time - last}" }
                    deadline = time + longest
                }
                if (deadline != null && (time > deadline || rejoin())) deadline = null
                last = time
            }
        }
    }

    fun stop() {
        watching?.cancel()
        watching = null
    }
}
