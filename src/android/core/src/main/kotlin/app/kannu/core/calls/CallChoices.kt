package app.kannu.core.calls

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.writeWhole
import java.io.File
import java.io.IOException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonObject

/** What the person chose for the sound of their calls on this device, for every room and between rooms. */
data class CallChoices(
    /** How loud each account is played, in percent, without those at [NORMAL_VOLUME]. */
    val volumes: Map<String, Int> = emptyMap(),
    /** Whether a short sound says that someone came or went. */
    val hasChimes: Boolean = true,
    /** Whether the person closed their microphone. */
    val isMuted: Boolean = false,
    /** Whether they hear nobody and nobody hears them, whatever [isMuted] says. */
    val isDeafened: Boolean = false,
) {
    val isMicrophoneClosed: Boolean get() = isMuted || isDeafened

    fun volume(accountId: String): Int = volumes[accountId] ?: NORMAL_VOLUME

    /** Percent beyond 0 and [MAX_VOLUME] counts as the nearer of them. */
    fun withVolume(accountId: String, percent: Int): CallChoices {
        val within = percent.coerceIn(0, MAX_VOLUME)
        return copy(volumes = if (within == NORMAL_VOLUME) volumes - accountId else volumes + (accountId to within))
    }

    /** Unmuting ends a deafening too: who wants to be heard wants to hear the answer. */
    fun withMuted(isMuted: Boolean) = copy(isMuted = isMuted, isDeafened = isDeafened && isMuted)

    companion object {
        const val NORMAL_VOLUME = 100
        const val MAX_VOLUME = 200
    }
}

/**
 * The choices as Compose snapshot state that the main thread alone changes, kept in [file] from one
 * run of the app to the next. Without a file they last as long as the app runs.
 */
class KeptCallChoices(
    private val scope: CoroutineScope,
    private val file: File? = null,
    private val writing: CoroutineDispatcher = Dispatchers.IO.limitedParallelism(1),
) {
    var value: CallChoices by mutableStateOf(read())
        private set

    /** What [file] has. Only [writing] looks at it once the first value is read. */
    private var written = value

    fun change(change: (CallChoices) -> CallChoices) {
        val changed = change(value)
        if (changed == value) return
        value = changed
        if (file != null) scope.launch(writing) { write(file) }
    }

    /** Goes back to how it all was at first, as at a sign-out. */
    fun forget() = change { CallChoices() }

    /** Writes the newest, so of many quick changes few reach the storage. */
    private fun write(file: File) {
        val newest = value
        if (newest == written) return
        val fields = buildJsonObject {
            putJsonObject(VOLUMES) { newest.volumes.forEach { (accountId, percent) -> put(accountId, percent) } }
            put(CHIMES, newest.hasChimes)
            put(MUTED, newest.isMuted)
            put(DEAFENED, newest.isDeafened)
        }
        try {
            file.writeWhole(fields.toString())
            written = newest
        } catch (error: IOException) {
            CallLog.note { "the choices for calls were not written: $error" }
        }
    }

    private fun read(): CallChoices = if (file?.exists() != true) CallChoices() else try {
        val fields = Json.parseToJsonElement(file.readText()).jsonObject
        fun flag(name: String) = fields.getValue(name).jsonPrimitive.boolean
        val kept = CallChoices(hasChimes = flag(CHIMES), isMuted = flag(MUTED), isDeafened = flag(DEAFENED))
        fields.getValue(VOLUMES).jsonObject.entries.fold(kept) { choices, (accountId, percent) ->
            choices.withVolume(accountId, percent.jsonPrimitive.int)
        }
    } catch (error: Exception) {
        if (error !is IOException && error !is SerializationException && error !is IllegalArgumentException &&
            error !is NoSuchElementException
        ) throw error
        CallLog.note { "the choices for calls could not be read: $error" }
        CallChoices()
    }

    private companion object {
        const val VOLUMES = "volumes"
        const val CHIMES = "hasChimes"
        const val MUTED = "isMuted"
        const val DEAFENED = "isDeafened"
    }
}
