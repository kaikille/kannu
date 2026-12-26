package app.kannu.core.calls

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.sin

/** Two notes, up for one who came and down for one who went, played beside the call where the call is. */
internal class ChimePlayer : AutoCloseable {
    private val tracks = mutableMapOf<CallChime, AudioTrack>()

    fun play(chime: CallChime) {
        try {
            val track = tracks.getOrPut(chime) { track(samples(chime)) }
            // A track that played to its end begins again only once it is stopped and rewound.
            track.stop()
            track.reloadStaticData()
            track.play()
        } catch (error: RuntimeException) {
            // Android has only so many tracks for all apps. The call goes on without the chime.
            CallLog.note { "no chime: $error" }
        }
    }

    override fun close() {
        tracks.values.forEach(AudioTrack::release)
        tracks.clear()
    }

    private fun track(samples: ShortArray): AudioTrack = AudioTrack.Builder()
        .setAudioAttributes(
            AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build())
        .setAudioFormat(
            AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT).setSampleRate(RATE)
                .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
        .setTransferMode(AudioTrack.MODE_STATIC)
        .setBufferSizeInBytes(samples.size * Short.SIZE_BYTES).build()
        .also { it.write(samples, 0, samples.size) }

    internal companion object {
        const val RATE = 48_000
        private const val LOW = 523.25
        private const val HIGH = 783.99

        /** In seconds. */
        private const val LENGTH = 0.3
        private const val FIRST_NOTE = 0.11

        /** Of the loudest there is, about as loud as speech. */
        private const val LOUDEST = 1.0 / 7

        fun samples(chime: CallChime) = ShortArray((LENGTH * RATE).toInt()) { index ->
            val at = index.toDouble() / RATE
            val isFirst = at < FIRST_NOTE
            val since = if (isFirst) at else at - FIRST_NOTE
            val left = (if (isFirst) FIRST_NOTE else LENGTH) - at
            val note = if ((chime == CallChime.Came) == isFirst) LOW else HIGH
            // Both ends of a note are drawn in, so that neither clicks.
            val edge = minOf(1.0, since / 0.005, left / 0.02)
            (LOUDEST * Short.MAX_VALUE * edge * exp(-since / 0.12) * sin(2 * PI * note * since)).toInt().toShort()
        }
    }
}
