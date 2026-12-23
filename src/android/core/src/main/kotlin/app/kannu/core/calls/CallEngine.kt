package app.kannu.core.calls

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
    suspend fun setMuted(isMuted: Boolean)

    /** Opens a link and returns its offer, complete with this device's network candidates. */
    suspend fun offer(link: String): String

    /** Opens a link from the other device's offer and returns the answer, complete as above. */
    suspend fun answer(link: String, offer: String): String
    suspend fun accept(answer: String, link: String)
    suspend fun close(link: String)

    /** Every change of a link's state, for one reader. */
    val updates: Flow<CallLinkUpdate>
    val audioState: StateFlow<CallAudioState>
}
