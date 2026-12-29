package app.kannu.core.client

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.channels.ProducerScope
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.FlowCollector
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.flow.conflate
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.withContext

/** Runs a call off the main thread and turns what it throws into a [KannuError]. */
internal suspend fun <T> mapped(body: suspend () -> T): T = withContext(Dispatchers.IO) {
    try {
        body()
    } catch (error: Exception) {
        throw kannuError(error)
    }
}

/** A flow whose every value replaces the last, so a slow reader gets the newest alone. */
internal fun <T> mappedFlow(body: suspend FlowCollector<T>.() -> Unit): Flow<T> = flow {
    try {
        body()
    } catch (error: Exception) {
        throw kannuError(error)
    }
}.conflate().flowOn(Dispatchers.IO)

/** A [mappedFlow] whose values can come from any thread, through [ProducerScope.trySend]. */
internal fun <T> mappedChannelFlow(body: suspend ProducerScope<T>.() -> Unit): Flow<T> = channelFlow {
    try {
        body()
    } catch (error: CancellationException) {
        throw error
    } catch (error: Exception) {
        // Thrown here, it would cancel a reader that has yet to take the last value.
        close(kannuError(error))
    }
}.conflate().flowOn(Dispatchers.IO)

/**
 * Runs [body] to its end in this scope, also when the caller is cancelled while it waits. MarmotKit
 * aborts most calls whose coroutine is cancelled, which would leave a command half done.
 */
internal suspend fun <T> CoroutineScope.toTheEnd(body: suspend () -> T): T = async { mapped(body) }.await()

private fun kannuError(error: Exception): Exception =
    if (error is CancellationException) error else Mapping.error(error)
