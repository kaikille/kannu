package app.kannu.core.calls

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.log10
import kotlin.math.roundToInt
import org.webrtc.AudioTrackSink

/** In decibels below the loudest there is, 127 for silence, as WebRTC writes it into its packets. */
internal object Loudness {
    private const val SILENCE = 127

    /**
     * How far the loudest sample of speech lies above its loudness, which is that of all its samples
     * together. src/docs/android.md has the measurement.
     */
    private const val PEAK_ABOVE_LOUDNESS = 12

    /** Of the mean of the samples' squares, where the loudest sample is 1. */
    fun ofPower(power: Double): Int =
        if (power <= 0) SILENCE else (-10 * log10(power)).roundToInt().coerceIn(0, SILENCE)

    /** From the loudest sample, all that WebRTC's statistics have of this device's own sound. */
    fun ofPeak(peak: Double): Int = (ofPower(peak * peak) + PEAK_ABOVE_LOUDNESS).coerceAtMost(SILENCE)
}

/**
 * How loud the newest 20 ms of another device's sound were, before the volume it is played at.
 * WebRTC hands over 10 ms at a time on its playing thread.
 */
internal class LoudnessSink : AudioTrackSink {
    @Volatile var loudness: Int? = null
        private set
    private var before = 0.0

    override fun onData(
        audioData: ByteBuffer, bitsPerSample: Int, sampleRate: Int, numberOfChannels: Int, numberOfFrames: Int,
        absoluteCaptureTimestampMs: Long,
    ) {
        if (bitsPerSample != Short.SIZE_BITS) return
        val samples = audioData.duplicate().order(ByteOrder.nativeOrder()).asShortBuffer()
        val count = minOf(numberOfFrames * numberOfChannels, samples.remaining())
        if (count == 0) return
        var sum = 0.0
        for (at in 0 until count) {
            val sample = samples[at] / 32768.0
            sum += sample * sample
        }
        val power = sum / count
        loudness = Loudness.ofPower((before + power) / 2)
        before = power
    }
}
