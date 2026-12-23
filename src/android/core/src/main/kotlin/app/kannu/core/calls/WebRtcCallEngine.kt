package app.kannu.core.calls

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.SystemClock
import android.view.Surface
import app.kannu.core.BuildConfig
import app.kannu.core.client.KannuConfiguration
import app.kannu.core.client.KannuError
import java.nio.ByteBuffer
import java.util.concurrent.ConcurrentHashMap
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.webrtc.AudioSource
import org.webrtc.AudioTrack
import org.webrtc.DataChannel
import org.webrtc.DefaultVideoDecoderFactory
import org.webrtc.EglBase
import org.webrtc.EglRenderer
import org.webrtc.GlRectDrawer
import org.webrtc.IceCandidate
import org.webrtc.Logging
import org.webrtc.MediaConstraints
import org.webrtc.MediaStream
import org.webrtc.MediaStreamTrack.MediaType
import org.webrtc.NetworkMonitor
import org.webrtc.PeerConnection
import org.webrtc.PeerConnectionFactory
import org.webrtc.RtpTransceiver
import org.webrtc.SdpObserver
import org.webrtc.SessionDescription
import org.webrtc.SoftwareVideoEncoderFactory
import org.webrtc.VideoFrame
import org.webrtc.VideoSink
import org.webrtc.VideoTrack
import org.webrtc.audio.JavaAudioDeviceModule

/**
 * The call engine on WebRTC. The only file that imports the WebRTC build, so another build replaces
 * this file and nothing else.
 */
class WebRtcCallEngine(context: Context, private val options: Options = Options()) : CallEngine {
    enum class Audio {
        Microphone,

        /**
         * No microphone and no loudspeaker: the engine sends silence. For tests, which must never
         * open the microphone.
         */
        Silent,
    }

    data class Options(
        val stunServers: List<String> = KannuConfiguration.defaultStunServers,
        val audio: Audio = Audio.Microphone,
        /** Offers only this device's loopback addresses, so a test stays off the network. */
        val isLoopbackOnly: Boolean = false,
        /**
         * How long an offer or an answer waits for the device's candidates before it goes out with
         * the ones found so far.
         */
        val gatheringTimeout: Duration = 2.seconds,
    )

    /** Audio packets a link has sent and received, as WebRTC's statistics count them. */
    internal data class AudioCounters(val packetsSent: Long, val packetsReceived: Long)

    private class Media(
        val factory: PeerConnectionFactory, val module: JavaAudioDeviceModule, val source: AudioSource,
        val track: AudioTrack,
    )

    private class Link(val connection: PeerConnection, val observer: LinkObserver, val screen: LinkScreen)

    private val context = context.applicationContext

    /** Everything below is touched by one coroutine at a time. */
    private val turn = Dispatchers.Default.limitedParallelism(1)
    private val scope = CoroutineScope(turn)
    private val route = AudioRoute(
        this.context, onHold = { report { copy(isOnHold = it) } }, onTaken = { report { copy(isTaken = it) } })
    private var trouble = AudioTrouble()
    private var media: Media? = null

    /** [show] reads it too, on its caller's thread. */
    private val links = ConcurrentHashMap<String, Link>()
    private val reports = Channel<CallLinkUpdate>(Channel.UNLIMITED)
    private val screenReports = Channel<CallScreenUpdate>(Channel.UNLIMITED)

    override val updates: Flow<CallLinkUpdate> = reports.receiveAsFlow()
    override val screenUpdates: Flow<CallScreenUpdate> = screenReports.receiveAsFlow()
    override val audioState = MutableStateFlow(CallAudioState.Working)

    override suspend fun start() = withContext(turn) {
        if (media != null) return@withContext
        if (options.audio == Audio.Microphone) {
            val permission = context.checkSelfPermission(Manifest.permission.RECORD_AUDIO)
            if (permission != PackageManager.PERMISSION_GRANTED) throw KannuError.MicrophoneDenied
            route.take()
        }
        val initialization = PeerConnectionFactory.InitializationOptions.builder(context)
        // Without a logger of the app's, WebRTC writes network and audio states to the system's log.
        if (!BuildConfig.DEBUG) initialization.setInjectableLogger({ _, _, _ -> }, Logging.Severity.LS_NONE)
        PeerConnectionFactory.initialize(initialization.createInitializationOptions())
        val recording = RecordingReports { report { copy(hasFailed = it) } }
        val module = JavaAudioDeviceModule.builder(context).setAudioRecordErrorCallback(recording)
            .setAudioRecordStateCallback(recording).setAudioBufferCallback(PacedSilence).createAudioDeviceModule()
        if (options.audio == Audio.Silent) {
            // Must hold before the first link exists: its audio track opens the microphone.
            module.setAudioRecordEnabled(false)
            module.setSpeakerMute(true)
        }
        val builder = PeerConnectionFactory.builder().setAudioDeviceModule(module)
            .setVideoEncoderFactory(SoftwareVideoEncoderFactory())
            .setVideoDecoderFactory(DefaultVideoDecoderFactory(null))
        if (options.isLoopbackOnly) builder.setOptions(PeerConnectionFactory.Options().apply {
            disableNetworkMonitor = true
            networkIgnoreMask = PeerConnectionFactory.Options.ADAPTER_TYPE_ETHERNET or
                PeerConnectionFactory.Options.ADAPTER_TYPE_WIFI or
                PeerConnectionFactory.Options.ADAPTER_TYPE_CELLULAR or
                PeerConnectionFactory.Options.ADAPTER_TYPE_VPN
        })
        // WebRTC would start it with the first link and gather that link's candidates before it knows a network.
        if (!options.isLoopbackOnly) NetworkMonitor.getInstance().startMonitoring(context, "")
        val factory = builder.createPeerConnectionFactory()
        val source = factory.createAudioSource(MediaConstraints())
        media = Media(factory, module, source, factory.createAudioTrack("audio", source))
    }

    override suspend fun stop() = withContext(turn) {
        links.keys.toList().forEach(::drop)
        val media = media ?: return@withContext
        this@WebRtcCallEngine.media = null
        media.track.dispose()
        media.source.dispose()
        media.factory.dispose()
        media.module.release()
        if (!options.isLoopbackOnly) NetworkMonitor.getInstance().stopMonitoring()
        if (options.audio == Audio.Microphone) route.giveBack()
        obey(AudioTrouble())
    }

    override suspend fun setMuted(isMuted: Boolean) = withContext(turn) {
        media?.track?.setEnabled(!isMuted)
        Unit
    }

    override suspend fun offer(link: String): String = withContext(turn) {
        val opened = open(link)
        val section = opened.connection.addTransceiver(
            MediaType.MEDIA_TYPE_VIDEO,
            RtpTransceiver.RtpTransceiverInit(RtpTransceiver.RtpTransceiverDirection.SEND_RECV))
        limitCodecs(section)
        opened.watch(section)
        val offer = created { opened.connection.createOffer(it, MediaConstraints()) }
        describe(link, opened, offer)
    }

    override suspend fun answer(link: String, offer: String): String = withContext(turn) {
        val remote = SessionDescription(SessionDescription.Type.OFFER, playingOneAudioStream(offer))
        val opened = open(link)
        set { opened.connection.setRemoteDescription(it, remote) }
        check(link, opened)
        // The video section the offer made. A transceiver added here would get a section of its own.
        opened.connection.transceivers
            .firstOrNull { it.mediaType == MediaType.MEDIA_TYPE_VIDEO && !it.isStopped }
            ?.let {
                it.setDirection(RtpTransceiver.RtpTransceiverDirection.SEND_RECV)
                limitCodecs(it)
                opened.watch(it)
            }
        val answer = created { opened.connection.createAnswer(it, MediaConstraints()) }
        describe(link, opened, answer)
    }

    override suspend fun accept(answer: String, link: String) = withContext(turn) {
        val opened = links[link] ?: throw KannuError.Other("no such link")
        val remote = SessionDescription(SessionDescription.Type.ANSWER, playingOneAudioStream(answer))
        set { opened.connection.setRemoteDescription(it, remote) }
    }

    override suspend fun close(link: String) = withContext(turn) { drop(link) }

    override fun show(link: String, surface: Surface): AutoCloseable =
        links[link]?.screen?.show(surface) ?: AutoCloseable {}

    internal suspend fun audioCounters(link: String): AudioCounters? = withContext(turn) {
        val opened = links[link] ?: return@withContext null
        val counted = CompletableDeferred<AudioCounters>()
        opened.connection.getStats { report ->
            fun packets(type: String, member: String) = report.statsMap.values
                .filter { it.type == type && it.members["kind"] == "audio" }
                .sumOf { (it.members[member] as? Number)?.toLong() ?: 0 }
            counted.complete(
                AudioCounters(packets("outbound-rtp", "packetsSent"), packets("inbound-rtp", "packetsReceived")))
        }
        counted.await()
    }

    // Sound

    /** For Android's and WebRTC's own threads. What still arrives after a stop is dropped. */
    private fun report(change: AudioTrouble.() -> AudioTrouble) {
        scope.launch { if (media != null) obey(trouble.change()) }
    }

    private fun obey(trouble: AudioTrouble) {
        this.trouble = trouble
        audioState.value = trouble.state
        if (options.audio == Audio.Silent) return
        media?.module?.setSpeakerMute(trouble.isOnHold)
        media?.module?.setMicrophoneMute(trouble.isOnHold)
    }

    // Links

    private fun open(id: String): Link {
        val media = media ?: throw KannuError.Other("the call engine is not started")
        drop(id)
        val servers = options.stunServers.map { PeerConnection.IceServer.builder(it).createIceServer() }
        val configuration = PeerConnection.RTCConfiguration(servers).apply {
            sdpSemantics = PeerConnection.SdpSemantics.UNIFIED_PLAN
            bundlePolicy = PeerConnection.BundlePolicy.MAXBUNDLE
            rtcpMuxPolicy = PeerConnection.RtcpMuxPolicy.REQUIRE
            tcpCandidatePolicy = PeerConnection.TcpCandidatePolicy.DISABLED
            continualGatheringPolicy = PeerConnection.ContinualGatheringPolicy.GATHER_ONCE
        }
        val observer = LinkObserver(id, reports)
        val connection = media.factory.createPeerConnection(configuration, observer)
            ?: throw KannuError.Other("WebRTC could not open a link")
        // One transceiver that sends this device's audio and receives the other's. On an answering
        // link the offer's audio section takes it over.
        connection.addTrack(media.track, listOf("kannu"))
        connection.setBitrate(null, ASSUMED_BITRATE, null)
        return Link(connection, observer, LinkScreen(id, screenReports, scope)).also { links[id] = it }
    }

    private fun Link.watch(section: RtpTransceiver) {
        (section.receiver.track() as? VideoTrack)?.addSink(screen)
    }

    private fun drop(id: String) {
        val link = links.remove(id) ?: return
        link.connection.dispose()
        link.screen.close()
    }

    /** A closed link's connection is freed memory, so each wait is followed by this. */
    private fun check(id: String, link: Link) {
        if (links[id] !== link) throw KannuError.Other("the link was closed")
    }

    /**
     * Sets the local description and returns it once every candidate is in it, or after the timeout
     * with the ones found by then.
     */
    private suspend fun describe(id: String, link: Link, description: SessionDescription): String {
        check(id, link)
        set { link.connection.setLocalDescription(it, description) }
        withTimeoutOrNull(options.gatheringTimeout) { link.observer.gathered.await() }
        check(id, link)
        val sdp = link.connection.localDescription?.description
            ?: throw KannuError.Other("WebRTC made no session description")
        return if (options.isLoopbackOnly) keepingLoopbackCandidates(sdp) else sdp
    }

    /**
     * VP8 with the entries that resend and protect its packets. Without the other codecs a
     * description stays far below what one group event may carry.
     */
    private fun limitCodecs(section: RtpTransceiver) {
        val codecs = media?.factory?.getRtpReceiverCapabilities(MediaType.MEDIA_TYPE_VIDEO)?.codecs ?: return
        section.setCodecPreferences(
            listOf("VP8", "rtx", "red", "ulpfec").flatMap { name -> codecs.filter { it.name.equals(name, true) } })
    }

    private suspend fun created(start: (SdpObserver) -> Unit): SessionDescription {
        val observer = DescriptionObserver()
        start(observer)
        return observer.result.await() ?: throw KannuError.Other("WebRTC made no session description")
    }

    private suspend fun set(start: (SdpObserver) -> Unit) {
        val observer = DescriptionObserver()
        start(observer)
        observer.result.await()
    }

    private companion object {
        /** WebRTC's own start is 300 kbit/s, at which a shared screen's first picture takes seconds. */
        const val ASSUMED_BITRATE = 1_500_000

        fun keepingLoopbackCandidates(sdp: String): String = sdp.split("\r\n").filter { line ->
            !line.startsWith("a=candidate:") || line.split(" ").getOrNull(4) in setOf("127.0.0.1", "::1")
        }.joinToString("\r\n")
    }
}

/** WebRTC calls this on a thread of its own, which the two hand-overs never hold up. */
internal class LinkObserver(private val link: String, private val reports: Channel<CallLinkUpdate>) :
    PeerConnection.Observer {
    /** Not when WebRTC has gathered nothing, which it also reports while it knows no network yet. */
    val gathered = CompletableDeferred<Unit>()
    private var hasCandidate = false

    override fun onConnectionChange(newState: PeerConnection.PeerConnectionState) {
        val state = when (newState) {
            PeerConnection.PeerConnectionState.CONNECTED -> CallLinkState.Connected
            PeerConnection.PeerConnectionState.FAILED -> CallLinkState.Failed
            // WebRTC keeps trying a link that lost its packets, and reports failed when it gives up.
            PeerConnection.PeerConnectionState.CONNECTING,
            PeerConnection.PeerConnectionState.DISCONNECTED -> CallLinkState.Connecting
            else -> return
        }
        reports.trySend(CallLinkUpdate(link, state))
    }

    override fun onIceGatheringChange(newState: PeerConnection.IceGatheringState) {
        if (newState == PeerConnection.IceGatheringState.COMPLETE && hasCandidate) gathered.complete(Unit)
    }

    override fun onIceCandidate(candidate: IceCandidate) {
        hasCandidate = true
    }

    override fun onSignalingChange(newState: PeerConnection.SignalingState) {}
    override fun onIceConnectionChange(newState: PeerConnection.IceConnectionState) {}
    override fun onIceConnectionReceivingChange(isReceiving: Boolean) {}
    override fun onIceCandidatesRemoved(candidates: Array<IceCandidate>) {}
    override fun onAddStream(stream: MediaStream) {}
    override fun onRemoveStream(stream: MediaStream) {}
    override fun onDataChannel(channel: DataChannel) {}
    override fun onRenegotiationNeeded() {}
}

/** The screen that arrives on a link. WebRTC hands its pictures over on a thread of its own. */
internal class LinkScreen(
    private val link: String, private val reports: Channel<CallScreenUpdate>, private val scope: CoroutineScope,
    /** In milliseconds. */
    private val clock: () -> Long = SystemClock::elapsedRealtime,
) : VideoSink, AutoCloseable {
    private var newest: VideoFrame? = null
    private var newestAt = 0L
    private var size: ScreenSize? = null
    private var isClosed = false
    private val renderers = mutableSetOf<EglRenderer>()

    @Synchronized
    override fun onFrame(frame: VideoFrame) {
        if (isClosed) return
        frame.retain()
        newest?.release()
        newest = frame
        newestAt = clock()
        if (size == null) scope.launch {
            while (true) delay(timeLeft() ?: break)
        }
        report(ScreenSize(frame.rotatedWidth, frame.rotatedHeight))
        renderers.forEach { it.onFrame(frame) }
    }

    fun show(surface: Surface): AutoCloseable {
        val renderer = EglRenderer("screen")
        renderer.init(null as EglBase.Context?, EglBase.CONFIG_PLAIN, GlRectDrawer())
        renderer.createEglSurface(surface)
        synchronized(this) {
            renderers += renderer
            newest?.let(renderer::onFrame)
        }
        return AutoCloseable {
            synchronized(this) { renderers -= renderer }
            // Waits for the renderer's thread.
            renderer.release()
        }
    }

    @Synchronized
    override fun close() {
        isClosed = true
        end()
    }

    /** Milliseconds until the screen counts as off without another picture, or null once it does. */
    @Synchronized
    private fun timeLeft(): Long? {
        if (size == null) return null
        val left = newestAt + PICTURE_TIMEOUT - clock()
        if (left > 0) return left
        end()
        return null
    }

    private fun end() {
        newest?.release()
        newest = null
        report(null)
    }

    private fun report(size: ScreenSize?) {
        if (size == this.size) return
        this.size = size
        reports.trySend(CallScreenUpdate(link, size))
    }

    private companion object {
        const val PICTURE_TIMEOUT = 3_000L
    }
}

internal class DescriptionObserver : SdpObserver {
    /** The description WebRTC created, or null when it was asked to set one. */
    val result = CompletableDeferred<SessionDescription?>()

    override fun onCreateSuccess(description: SessionDescription) {
        result.complete(description)
    }

    override fun onSetSuccess() {
        result.complete(null)
    }

    override fun onCreateFailure(message: String?) = fail(message)
    override fun onSetFailure(message: String?) = fail(message)

    private fun fail(message: String?) {
        result.completeExceptionally(KannuError.Other(message ?: "WebRTC refused a session description"))
    }
}

/**
 * Without a microphone, which is also how WebRTC goes on after one that failed, its recording thread
 * hands over silence as fast as it can make it, and within a minute the app is out of memory. This
 * keeps it at the pace of a microphone.
 */
private object PacedSilence : JavaAudioDeviceModule.AudioBufferCallback {
    private const val BUFFER_MILLISECONDS = 10L

    override fun onBuffer(
        buffer: ByteBuffer, audioFormat: Int, channelCount: Int, sampleRate: Int, bytesRead: Int, captureTimeNs: Long,
    ): Long {
        if (bytesRead == 0) SystemClock.sleep(BUFFER_MILLISECONDS)
        return captureTimeNs
    }
}

/** What keeps this device from being heard or from hearing, the strongest reason first. */
private data class AudioTrouble(
    val isOnHold: Boolean = false, val hasFailed: Boolean = false, val isTaken: Boolean = false,
) {
    val state: CallAudioState
        get() = when {
            isOnHold -> CallAudioState.OnHold
            hasFailed -> CallAudioState.MicrophoneFailed
            isTaken -> CallAudioState.MicrophoneTaken
            else -> CallAudioState.Working
        }
}

private class RecordingReports(private val hasFailed: (Boolean) -> Unit) :
    JavaAudioDeviceModule.AudioRecordErrorCallback, JavaAudioDeviceModule.AudioRecordStateCallback {
    override fun onWebRtcAudioRecordInitError(message: String) = failed(message)
    override fun onWebRtcAudioRecordStartError(
        code: JavaAudioDeviceModule.AudioRecordStartErrorCode, message: String,
    ) = failed(message)
    override fun onWebRtcAudioRecordError(message: String) = failed(message)
    override fun onWebRtcAudioRecordStart() = hasFailed(false)
    override fun onWebRtcAudioRecordStop() {}

    private fun failed(message: String) {
        CallLog.note { "the microphone failed: $message" }
        hasFailed(true)
    }
}
