package app.kannu.core.calls

import android.graphics.Color
import android.graphics.PixelFormat
import android.media.ImageReader
import app.kannu.core.Collected
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.waitUntil
import java.nio.ByteBuffer
import kotlin.time.Duration
import kotlin.time.Duration.Companion.nanoseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.webrtc.JavaI420Buffer
import org.webrtc.MediaConstraints
import org.webrtc.MediaStreamTrack.MediaType
import org.webrtc.PeerConnection
import org.webrtc.PeerConnectionFactory
import org.webrtc.RtpTransceiver
import org.webrtc.SdpObserver
import org.webrtc.SessionDescription
import org.webrtc.SoftwareVideoDecoderFactory
import org.webrtc.SoftwareVideoEncoderFactory
import org.webrtc.VideoFrame
import org.webrtc.audio.JavaAudioDeviceModule

/** A screen that arrives from a sender of generated pictures, over loopback, as VP8. */
class SharedScreenTests {
    private val log = StageLog()

    private class Watched(scope: CoroutineScope) {
        val engine = WebRtcCallEngine(TestDevice.context, silent)
        private val updates = Collected(engine.screenUpdates, scope)
        val sizes get() = updates.all.filter { it.link == LINK }.map { it.size }
    }

    private fun watching(test: suspend Watched.(ScreenSender) -> Unit) = runBlocking {
        val readers = CoroutineScope(Dispatchers.Default)
        val watched = Watched(readers)
        watched.engine.start()
        val sender = ScreenSender()
        try {
            watched.test(sender)
        } finally {
            watched.engine.stop()
            sender.stop()
            readers.cancel()
        }
    }

    /** design.md, "On a link": on from the first picture, off 3 seconds after the last. */
    @Test fun aScreenIsOnWhileItsPicturesArrive() = watching { sender ->
        sender.accept(engine.answer(LINK, sender.offer()))
        delay(1.seconds)
        assertEquals(emptyList<ScreenSize?>(), sizes)

        val shared = sharedWithoutAPause(sender)
        assertEquals(listOf(ScreenSize(640, 360)), shared.sizes)
        log.stage("off ${shared.silence} after the last picture was sent")
        assertTrue("${shared.silence}", shared.silence in 2.5.seconds..5.seconds)

        sender.share(ScreenSize(640, 360), Color.RED)
        waitUntil("the screen is on again", 20.seconds) { sizes.last() != null }
        engine.close(LINK)
        waitUntil("a closed link has no screen", 1.seconds) { sizes.last() == null }
    }

    private class Shared(val sizes: List<ScreenSize?>, val silence: Duration)

    /**
     * What was reported while pictures went out for 5 seconds, and how long after the last one the screen was
     * off. Shares again only when a busy emulator held the sender itself up, since no pictures turn a screen off.
     */
    private suspend fun Watched.sharedWithoutAPause(sender: ScreenSender): Shared {
        repeat(5) {
            val before = sizes.size
            sender.share(ScreenSize(640, 360), Color.RED)
            waitUntil("the screen is on", 20.seconds) { sizes.size > before }
            delay(5.seconds)
            sender.pause()
            val reported = sizes.drop(before)
            waitUntil("the screen is off", 5.seconds) { sizes.last() == null }
            val silence = (System.nanoTime() - sender.newestAt).nanoseconds
            if (sender.longestPause <= 2.seconds) return Shared(reported, silence)
            log.stage("sharing again, since the sender paused for ${sender.longestPause}")
        }
        throw AssertionError("The sender paused for over 2 seconds in each of 5 shares")
    }

    /** The other direction. An open surface follows the share, and one opened later starts with its newest picture. */
    @Test fun aSurfaceShowsTheNewestPicture() = watching { sender ->
        engine.accept(sender.answer(engine.offer(LINK)), LINK)
        val red = ScreenSize(640, 360)
        val blue = ScreenSize(360, 640)
        DrawnSurface(engine).use { surface ->
            sender.share(red, Color.RED)
            waitUntil("the open surface is red", 20.seconds, surface::color) { surface.color() == Color.RED }
            sender.pause()
            sender.share(blue, Color.BLUE)
            waitUntil("the open surface is blue", 20.seconds, surface::color) { surface.color() == Color.BLUE }
        }
        // A busy emulator can turn the screen off between the two.
        assertEquals(listOf(red, blue), sizes.filterNotNull().distinct())

        sender.pause()
        delay(500)
        DrawnSurface(engine).use { surface ->
            waitUntil("a new surface is blue", 2.seconds, surface::color) { surface.color() == Color.BLUE }
        }
    }

    /** A surface the screen of [LINK] is drawn on. */
    private class DrawnSurface(engine: WebRtcCallEngine) : AutoCloseable {
        private val reader = ImageReader.newInstance(320, 180, PixelFormat.RGBA_8888, 2)
        private val drawing = engine.show(LINK, reader.surface)
        private var newest: Int? = null

        /** Red or blue in the middle of the newest picture, or null for anything else. */
        fun color(): Int? {
            reader.acquireLatestImage()?.use { image ->
                val plane = image.planes[0]
                val at = 90 * plane.rowStride + 160 * plane.pixelStride
                val (red, green, blue) = List(3) { plane.buffer.get(at + it).toInt() and 0xff }
                newest = when {
                    red > 200 && green < 60 && blue < 60 -> Color.RED
                    blue > 200 && green < 60 && red < 60 -> Color.BLUE
                    else -> null
                }
            }
            return newest
        }

        override fun close() {
            drawing.close()
            reader.close()
        }
    }

    private companion object {
        const val LINK = "link"
    }
}

/**
 * What a device that shares its screen does, with plain WebRTC: 30 pictures a second of one colour. As
 * silent and as local as the engine beside it, which has to be started first.
 */
private class ScreenSender {
    private val module = JavaAudioDeviceModule.builder(TestDevice.context).createAudioDeviceModule().apply {
        setAudioRecordEnabled(false)
        setSpeakerMute(true)
    }
    private val factory = PeerConnectionFactory.builder().setAudioDeviceModule(module)
        .setOptions(PeerConnectionFactory.Options().apply {
            disableNetworkMonitor = true
            networkIgnoreMask = PeerConnectionFactory.Options.ADAPTER_TYPE_ETHERNET or
                PeerConnectionFactory.Options.ADAPTER_TYPE_WIFI or
                PeerConnectionFactory.Options.ADAPTER_TYPE_CELLULAR or
                PeerConnectionFactory.Options.ADAPTER_TYPE_VPN
        })
        .setVideoEncoderFactory(SoftwareVideoEncoderFactory())
        .setVideoDecoderFactory(SoftwareVideoDecoderFactory())
        .createPeerConnectionFactory()
    private val source = factory.createVideoSource(true)
    private val track = factory.createVideoTrack("screen", source)
    private val observer = LinkObserver("sender", Channel(Channel.UNLIMITED))
    private val connection = factory.createPeerConnection(
        PeerConnection.RTCConfiguration(emptyList()).apply {
            sdpSemantics = PeerConnection.SdpSemantics.UNIFIED_PLAN
            tcpCandidatePolicy = PeerConnection.TcpCandidatePolicy.DISABLED
        }, observer)!!.apply { setBitrate(null, 1_500_000, null) }
    private var pictures: Thread? = null

    /** When the newest picture went out, on the clock of [System.nanoTime]. */
    @Volatile var newestAt = 0L
        private set

    /** The longest time of the last share without a new picture. */
    @Volatile var longestPause = Duration.ZERO
        private set

    suspend fun offer(): String {
        connection.addTransceiver(MediaType.MEDIA_TYPE_AUDIO)
        connection.addTransceiver(track)
        return describe { connection.createOffer(it, MediaConstraints()) }
    }

    suspend fun answer(offer: String): String {
        result { connection.setRemoteDescription(it, SessionDescription(SessionDescription.Type.OFFER, offer)) }
        val section = connection.transceivers.first { it.mediaType == MediaType.MEDIA_TYPE_VIDEO }
        section.setDirection(RtpTransceiver.RtpTransceiverDirection.SEND_RECV)
        section.sender.setTrack(track, false)
        return describe { connection.createAnswer(it, MediaConstraints()) }
    }

    suspend fun accept(answer: String) {
        result { connection.setRemoteDescription(it, SessionDescription(SessionDescription.Type.ANSWER, answer)) }
    }

    /** A square goes across the top, since WebRTC drops most pictures of a screen that stands still. */
    fun share(size: ScreenSize, color: Int) {
        val still = picture(size, color)
        longestPause = Duration.ZERO
        newestAt = System.nanoTime()
        pictures = Thread {
            try {
                for (step in generateSequence(0) { it + 1 }) {
                    val picture = JavaI420Buffer.allocate(size.width, size.height)
                    picture.dataY.put(still.dataY)
                    picture.dataU.put(still.dataU)
                    picture.dataV.put(still.dataV)
                    val left = step * 8 % (size.width - 32)
                    for (y in 0..<32) for (x in left..<left + 32) picture.dataY.put(y * picture.strideY + x, 0)
                    val frame = VideoFrame(picture, 0, System.nanoTime())
                    source.capturerObserver.onFrameCaptured(frame)
                    frame.release()
                    measurePause()
                    newestAt = System.nanoTime()
                    Thread.sleep(33)
                }
            } catch (_: InterruptedException) {
            }
        }.apply { start() }
    }

    fun pause() {
        pictures?.interrupt()
        pictures?.join()
        if (pictures != null) measurePause()
        pictures = null
    }

    private fun measurePause() {
        longestPause = maxOf(longestPause, (System.nanoTime() - newestAt).nanoseconds)
    }

    fun stop() {
        pause()
        connection.dispose()
        track.dispose()
        source.dispose()
        factory.dispose()
        module.release()
    }

    private suspend fun describe(create: (SdpObserver) -> Unit): String {
        val description = result(create)
        result { connection.setLocalDescription(it, description) }
        observer.gathered.await()
        return connection.localDescription.description.split("\r\n")
            .filter { !it.startsWith("a=candidate:") || " 127.0.0.1 " in it || " ::1 " in it }.joinToString("\r\n")
    }

    private suspend fun result(start: (SdpObserver) -> Unit) = DescriptionObserver().also(start).result.await()

    private fun picture(size: ScreenSize, color: Int): JavaI420Buffer {
        val (red, green, blue) = Triple(Color.red(color), Color.green(color), Color.blue(color))
        val buffer = JavaI420Buffer.allocate(size.width, size.height)
        fun fill(plane: ByteBuffer, value: Double) {
            while (plane.hasRemaining()) plane.put(value.toInt().toByte())
        }
        // BT.601, the narrow range that WebRTC draws.
        fill(buffer.dataY, 16 + 0.257 * red + 0.504 * green + 0.098 * blue)
        fill(buffer.dataU, 128 - 0.148 * red - 0.291 * green + 0.439 * blue)
        fill(buffer.dataV, 128 + 0.439 * red - 0.368 * green - 0.071 * blue)
        return buffer
    }
}
