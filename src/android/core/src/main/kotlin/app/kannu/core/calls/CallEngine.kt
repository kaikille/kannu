package app.kannu.core.calls

import android.view.Surface
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.StateFlow

enum class CallLinkState { Connecting, Connected, Failed }

/** What Android leaves the call of the sound, whatever the person muted. */
enum class CallAudioState {
    Working,

    /** Another call has the sound for now. The room is neither played nor spoken to. */
    OnHold,

    /** The microphone did not open, or stopped. The others are still heard. */
    MicrophoneFailed,

    /** Another app has the microphone. The others are still heard. */
    MicrophoneTaken,
}

data class CallLinkUpdate(val link: String, val state: CallLinkState)

data class ScreenSize(val width: Int, val height: Int)

/** The size of the pictures of the other device's screen, or null once it shares none. */
data class CallScreenUpdate(val link: String, val size: ScreenSize?)

/**
 * What arrived on a link so far: the sound packets, and the packets of any kind that show the other
 * device is there. [loudness] is that of the newest sound, in decibels below the loudest there is,
 * whatever volume it is played at.
 */
data class CallSound(val packets: Long, val signs: Long, val loudness: Int?)

/** A short sound for the person at this device alone. */
enum class CallChime { Came, Went }

/** Something that both plays a call and records it: Android has one device at a time for a call. */
data class CallDevice(val id: Int, val kind: Kind, /** Null for one built in. */ val name: String?) {
    enum class Kind { Speaker, Earpiece, Wired, Bluetooth }
}

/** The devices a call can go over now, and the one it goes over. Empty outside a room. */
data class CallDevices(
    val all: List<CallDevice> = emptyList(),
    val current: CallDevice? = null,
    /** Whether the person picked [current]. Else Kannu did, a headset before the phone's speaker. */
    val isPicked: Boolean = false,
)

/**
 * The media side of a voice room: one direct link per other device. `VoiceRoomModel` decides which
 * links exist and carries the session descriptions; the engine knows nothing of groups or members.
 * [WebRtcCallEngine] is the real one, tests use a fake. A call that fails throws a `KannuError`.
 */
interface CallEngine {
    /** Starts capturing. Throws `KannuError.MicrophoneDenied` without the permission. */
    suspend fun start()

    /** Closes every link and releases the microphone. */
    suspend fun stop()

    /** Muted, the device sends no sound packets and has its microphone closed. */
    suspend fun setMuted(isMuted: Boolean)

    /** Whether the room is heard at all. Every start begins with a room that is. */
    suspend fun setSilenced(isSilenced: Boolean)

    /** How loud a link is played: 0 to 200 percent. */
    suspend fun setVolume(percent: Int, link: String)
    suspend fun play(chime: CallChime)

    /** Null for a link that is not there. */
    suspend fun sound(link: String): CallSound?

    /** How loud this device's newest sound is, by [CallSound.loudness]'s measure, or null while it sends none. */
    suspend fun ownLoudness(): Int?

    /** Puts the call on a device until the room ends or the device goes. Null leaves it to Kannu again. */
    suspend fun pick(device: CallDevice?)

    /** Opens a link and returns its offer, complete with this device's network candidates. */
    suspend fun offer(link: String): String

    /** Opens a link from the other device's offer and returns the answer, complete as above. */
    suspend fun answer(link: String, offer: String): String
    suspend fun accept(answer: String, link: String)
    suspend fun close(link: String)

    /**
     * Draws the screen that arrives on a link on [surface], stretched to it and from its newest picture
     * on, until the result is closed. The surface may go once the close returns.
     */
    fun show(link: String, surface: Surface): AutoCloseable

    /** Every change of a link's state, for one reader. */
    val updates: Flow<CallLinkUpdate>

    /** Every change of a link's screen, for one reader. */
    val screenUpdates: Flow<CallScreenUpdate>
    val audioState: StateFlow<CallAudioState>
    val devices: StateFlow<CallDevices>
}
