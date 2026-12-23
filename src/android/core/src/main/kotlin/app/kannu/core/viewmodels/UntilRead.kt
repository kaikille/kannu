package app.kannu.core.viewmodels

import androidx.compose.runtime.snapshotFlow
import app.kannu.core.client.KannuError
import kotlin.time.Duration
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first

/**
 * Returns once the person has closed the dialog of an error, and then [pause] later, so they can
 * leave a screen that goes on failing.
 */
internal suspend fun untilRead(pause: Duration, error: () -> KannuError?) {
    snapshotFlow(error).first { it == null }
    delay(pause)
}
