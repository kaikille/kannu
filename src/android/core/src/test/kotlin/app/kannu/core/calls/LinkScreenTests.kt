package app.kannu.core.calls

import kotlin.time.Duration.Companion.milliseconds
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Test
import org.webrtc.VideoFrame

@OptIn(ExperimentalCoroutinesApi::class)
class LinkScreenTests {
    /** WebRTC's decoder has 300 pictures and gives none while all are held. */
    @Test fun onlyTheNewestPictureIsHeld() = runTest {
        val watched = Watched(this)
        val pictures = List(3) { Picture(640, 360) }
        pictures.forEach(watched::receive)
        assertEquals(listOf(0, 0, 1), pictures.map { it.holders })
        watched.screen.close()
        assertEquals(listOf(0, 0, 0), pictures.map { it.holders })

        val late = Picture(640, 360)
        watched.receive(late)
        assertEquals(0, late.holders)
        assertEquals(listOf(ScreenSize(640, 360), null), watched.sizes)
    }

    @Test fun aScreenIsOffThreeSecondsAfterItsLastPicture() = runTest {
        val watched = Watched(this)
        val last = Picture(360, 640)
        watched.receive(Picture(640, 360))
        advanceTimeBy(2_900.milliseconds)
        watched.receive(last)
        advanceTimeBy(3_000.milliseconds)
        assertEquals(listOf(ScreenSize(640, 360), ScreenSize(360, 640)), watched.sizes)
        assertEquals(1, last.holders)
        runCurrent()
        assertEquals(listOf(null), watched.sizes)
        assertEquals(0, last.holders)

        watched.receive(Picture(640, 360))
        assertEquals(listOf(ScreenSize(640, 360)), watched.sizes)
    }
}

@OptIn(ExperimentalCoroutinesApi::class)
private class Watched(test: TestScope) {
    private val reports = Channel<CallScreenUpdate>(Channel.UNLIMITED)
    val screen = LinkScreen("link", reports, test.backgroundScope) { test.testScheduler.currentTime }

    /** The sizes reported since the last look. */
    val sizes get() = generateSequence { reports.tryReceive().getOrNull() }.map { it.size }.toList()

    /** WebRTC gives up its own hold once the screen has returned. */
    fun receive(picture: Picture) = VideoFrame(picture, 0, 0).let {
        screen.onFrame(it)
        it.release()
    }
}

private class Picture(private val width: Int, private val height: Int) : VideoFrame.Buffer {
    var holders = 1
        private set

    override fun getWidth() = width
    override fun getHeight() = height

    override fun retain() {
        holders += 1
    }

    override fun release() {
        holders -= 1
    }

    override fun toI420(): VideoFrame.I420Buffer = throw UnsupportedOperationException()
    override fun cropAndScale(
        cropX: Int, cropY: Int, cropWidth: Int, cropHeight: Int, scaleWidth: Int, scaleHeight: Int,
    ): VideoFrame.Buffer = throw UnsupportedOperationException()
}
