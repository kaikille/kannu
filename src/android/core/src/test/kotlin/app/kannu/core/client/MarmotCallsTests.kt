package app.kannu.core.client

import dev.ipf.marmotkit.InternalException
import dev.ipf.marmotkit.MarmotKitException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.flow.collect
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class MarmotCallsTests {
    private val client = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    @Test fun aCommandRunsToItsEndWhenItsCallerGoesAway() = runBlocking {
        val goesOn = CompletableDeferred<Unit>()
        val ended = CompletableDeferred<Unit>()
        val caller = launch(Dispatchers.IO, CoroutineStart.UNDISPATCHED) {
            client.toTheEnd {
                goesOn.await()
                ended.complete(Unit)
            }
        }
        caller.cancelAndJoin()
        goesOn.complete(Unit)
        withTimeout(5_000) { ended.await() }
    }

    @Test fun aCommandThatFailsTellsItsCallerAndLeavesTheScopeOpen() {
        assertThrows(KannuError.StorageBusy::class.java) {
            runBlocking { client.toTheEnd { throw MarmotKitException.RuntimeBusy() } }
        }
        assertEquals(1, runBlocking { client.toTheEnd { 1 } })
    }

    @Test fun aPanicInsideMarmotKitIsAnErrorTheAppShows() {
        val inACall = assertThrows(KannuError::class.java) {
            runBlocking { mapped { throw InternalException("panicked") } }
        }
        assertEquals(KannuError.Other("InternalException: panicked"), inACall)
        assertThrows(KannuError.Other::class.java) {
            runBlocking { mappedFlow<Int> { throw InternalException("panicked") }.collect() }
        }
    }

    @Test fun aFlowThatOtherThreadsFillGivesTheNewestValueAndThenItsError() {
        // Often, since the reader and the error race.
        repeat(1000) {
            val values = mutableListOf<Int>()
            assertThrows(KannuError.StorageBusy::class.java) {
                runBlocking {
                    mappedChannelFlow {
                        for (value in 1..100) trySend(value)
                        throw MarmotKitException.RuntimeBusy()
                    }.collect { values += it }
                }
            }
            assertEquals(100, values.last())
        }
    }

    @Test fun aReaderThatStopsIsNoError() = runBlocking {
        assertEquals(1, mappedFlow { while (true) emit(1) }.first())
        var isCancelled = false
        val reader = launch(Dispatchers.IO, CoroutineStart.UNDISPATCHED) {
            try {
                mapped { CompletableDeferred<Unit>().await() }
            } catch (error: KannuError) {
                throw AssertionError("a cancelled call was reported as $error")
            } finally {
                isCancelled = true
            }
        }
        reader.cancelAndJoin()
        assertTrue(isCancelled)
    }
}
