package app.kannu.core.viewmodels

import android.os.SystemClock
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.delay

/** Whether any relay can be reached. It looks at a fixed pace, since only a loss that lasts is shown. */
class ConnectionModel(
    private val service: ChatService,
    private val interval: Duration = 5.seconds,
    private val clock: () -> Duration = { SystemClock.elapsedRealtime().milliseconds },
) {
    var isLost by mutableStateOf(false)
        private set

    /** Looks until the app leaves the screen. Each call counts from the start, as after a sleep. */
    suspend fun observe() {
        var misses = 0
        var last = clock()
        while (true) {
            val time = clock()
            // The device slept, and its connections had no time to come back yet.
            if (time - last > interval * 2) misses = 0
            last = time
            misses = if (findsRelay()) 0 else misses + 1
            // After a sleep too, the line goes only once a relay is there.
            isLost = misses >= PATIENCE || isLost && misses > 0
            delay(interval)
        }
    }

    private suspend fun findsRelay(): Boolean = try {
        service.isConnected()
    } catch (_: KannuError) {
        false
    }

    private companion object {
        /** The looks in a row that find none before it is said, so that a start or a short break is not. */
        const val PATIENCE = 4
    }
}
