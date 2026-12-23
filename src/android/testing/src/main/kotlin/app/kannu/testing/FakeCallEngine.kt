package app.kannu.testing

import android.view.Surface
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallEngine
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallLinkUpdate
import app.kannu.core.calls.CallScreenUpdate
import app.kannu.core.calls.ScreenSize
import app.kannu.core.client.KannuError
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow

/**
 * A call engine that connects nothing and records what it was asked. Its descriptions are "offer:"
 * and "answer:" followed by the engine's name for the link.
 */
class FakeCallEngine : CallEngine {
    data class Answered(val link: String, val offer: String)
    data class Accepted(val link: String, val answer: String)

    var startFailure: KannuError? = null
    var acceptFailure: KannuError? = null

    /** The time the microphone takes to open. */
    var beforeStarting: suspend () -> Unit = {}
    var startCount = 0
        private set
    var stopCount = 0
        private set
    var isMuted = false
        private set
    val offered = mutableListOf<String>()
    val answered = mutableListOf<Answered>()
    val accepted = mutableListOf<Accepted>()
    val closed = mutableListOf<String>()

    /** The links whose screens are drawn now. */
    val shown = mutableListOf<String>()

    /** What a screen looks like. */
    var draw: (Surface) -> Unit = {}

    override val updates = MutableSharedFlow<CallLinkUpdate>(extraBufferCapacity = 64)
    override val screenUpdates = MutableSharedFlow<CallScreenUpdate>(extraBufferCapacity = 64)
    override val audioState = MutableStateFlow(CallAudioState.Working)

    fun emit(state: CallLinkState, link: String) = check(updates.tryEmit(CallLinkUpdate(link, state)))
    fun emit(size: ScreenSize?, link: String) = check(screenUpdates.tryEmit(CallScreenUpdate(link, size)))

    override suspend fun start() {
        beforeStarting()
        startFailure?.let { throw it }
        startCount += 1
    }

    override suspend fun stop() {
        stopCount += 1
    }

    override suspend fun setMuted(isMuted: Boolean) {
        this.isMuted = isMuted
    }

    override suspend fun offer(link: String): String {
        offered += link
        return "offer:$link"
    }

    override suspend fun answer(link: String, offer: String): String {
        answered += Answered(link, offer)
        return "answer:$link"
    }

    override suspend fun accept(answer: String, link: String) {
        acceptFailure?.let { throw it }
        accepted += Accepted(link, answer)
    }

    override suspend fun close(link: String) {
        closed += link
    }

    override fun show(link: String, surface: Surface): AutoCloseable {
        shown += link
        draw(surface)
        return AutoCloseable { shown -= link }
    }
}
