package app.kannu.core

import android.content.Context
import android.util.Log
import androidx.test.platform.app.InstrumentationRegistry
import app.kannu.core.client.KannuClient
import app.kannu.core.client.KannuConfiguration
import dev.ipf.marmotkit.Marmot
import dev.ipf.marmotkit.MarmotOptions
import dev.ipf.marmotkit.RelayPolicyFfi
import dev.ipf.marmotkit.SecretStore
import dev.ipf.marmotkit.marmotDeploymentNeutral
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

/** The files of the storage, and the mark beside it, that hold one of [texts]. */
fun KannuConfiguration.filesHolding(vararg texts: String): List<File> =
    listOf(rootPath, "$rootPath.sign-out")
        .flatMap { File(it).walkTopDown().filter(File::isFile) }
        .filter { file -> file.readBytes().toString(Charsets.ISO_8859_1).let { texts.any(it::contains) } }

/** What MarmotKit's removal of an account has to leave empty, or the next start keeps the storage. */
val KannuConfiguration.accountDirectories: List<String>
    get() = File(rootPath, "accounts").list().orEmpty().toList()

/** MarmotKit itself on a client's storage, for what [KannuClient] has no call for. */
fun openMarmot(configuration: KannuConfiguration, store: SecretStore): Marmot = Marmot.newWithConfiguration(
    configuration.rootPath, configuration.relays,
    MarmotOptions(
        relayPolicy = RelayPolicyFfi.ALLOW_LOOPBACK, secretStore = store,
        deployment = marmotDeploymentNeutral().copy(keychainService = configuration.keychainService)))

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

suspend fun waitUntil(
    stage: String, atMost: Duration = 60.seconds, found: () -> Any? = { null }, condition: suspend () -> Boolean,
) {
    val start = TimeSource.Monotonic.markNow()
    while (!condition()) {
        if (start.elapsedNow() > atMost) throw AssertionError("timed out waiting until $stage, found ${found()}")
        delay(50.milliseconds)
    }
}
