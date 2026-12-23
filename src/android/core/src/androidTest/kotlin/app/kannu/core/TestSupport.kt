package app.kannu.core

import android.content.Context
import android.util.Log
import androidx.test.platform.app.InstrumentationRegistry
import app.kannu.core.client.KannuClient
import app.kannu.core.client.KannuConfiguration
import java.io.File
import java.util.UUID
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeSource
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.launch

/** The test app of this process. MarmotKit is initialized once, by whichever test asks first. */
object TestDevice {
    val context: Context = InstrumentationRegistry.getInstrumentation().targetContext

    /** The relay the instrumentation names, such as `-e KannuTestRelay ws://127.0.0.1:7777`. */
    val relay: String? = InstrumentationRegistry.getArguments().getString(KannuConfiguration.TEST_RELAY_EXTRA)

    init {
        KannuClient.initialize(context)
    }
}

/** Storage for the throwaway accounts of one test, removed after it. */
class TestRoots {
    private val directory = File(TestDevice.context.noBackupFilesDir, "test-${UUID.randomUUID()}").canonicalFile

    /** Without a [relay] nothing answers, and an account stays unpublished. */
    fun configuration(name: String, relay: String = "ws://127.0.0.1:9") = KannuConfiguration(
        rootPath = File(directory, name).apply { mkdirs() }.path, relays = listOf(relay),
        inboxRelays = listOf(relay), discoveryRelays = listOf(relay), allowsLoopbackRelays = true)

    fun remove() {
        directory.deleteRecursively()
    }
}

/** Everything a flow has given so far, read beside the test. */
class Collected<T>(flow: Flow<T>, scope: CoroutineScope) {
    val all = CopyOnWriteArrayList<T>()
    val last: T? get() = all.lastOrNull()

    init {
        scope.launch(Dispatchers.Default, CoroutineStart.UNDISPATCHED) { flow.collect { all += it } }
    }
}

class StageLog {
    private val start = TimeSource.Monotonic.markNow()

    fun stage(text: String) {
        Log.i("kannu-test", "+${start.elapsedNow().inWholeMilliseconds} ms: $text")
    }
}

suspend fun waitUntil(stage: String, atMost: Duration = 60.seconds, condition: suspend () -> Boolean) {
    val start = TimeSource.Monotonic.markNow()
    while (!condition()) {
        if (start.elapsedNow() > atMost) throw AssertionError("timed out waiting until $stage")
        delay(50.milliseconds)
    }
}
