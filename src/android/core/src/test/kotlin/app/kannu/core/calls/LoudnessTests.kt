package app.kannu.core.calls

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.pow
import kotlin.math.sin
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LoudnessTests {
    /** 10 ms of a tone, on each of [channels]. */
    private fun LoudnessSink.hear(amplitude: Double, channels: Int = 1) {
        val frames = 480
        val data = ByteBuffer.allocateDirect(frames * channels * 2).order(ByteOrder.nativeOrder())
        for (at in 0 until frames) repeat(channels) {
            data.putShort((amplitude * Short.MAX_VALUE * sin(2 * PI * at / 48)).toInt().toShort())
        }
        data.rewind()
        onData(data, 16, 48_000, channels, frames, 0)
    }

    @Test fun theLoudnessIsThatOfTheNewestTwentyMilliseconds() {
        val sink = LoudnessSink()
        assertNull(sink.loudness)
        sink.hear(0.0)
        assertEquals(127, sink.loudness)
        repeat(2) { sink.hear(1.0) }
        assertEquals(3, sink.loudness)
        sink.hear(0.0)
        assertEquals(6, sink.loudness)
        repeat(2) { sink.hear(0.1, channels = 2) }
        assertEquals(23, sink.loudness)
        repeat(2) { sink.hear(0.0) }
        assertEquals(127, sink.loudness)
    }

    @Test fun aPeakCountsAsTwelveDecibelsBelowItself() {
        assertEquals(127, Loudness.ofPeak(0.0))
        assertEquals(12, Loudness.ofPeak(1.0))
        assertEquals(45, Loudness.ofPeak(10.0.pow(-33.0 / 20)))
        assertEquals(127, Loudness.ofPeak(10.0.pow(-120.0 / 20)))
    }

    @Test fun aChimeGoesUpForWhoComesAndDownForWhoGoes() {
        fun crossings(samples: List<Short>) = samples.zipWithNext().count { (one, next) -> one < 0 && next >= 0 }
        for (chime in CallChime.entries) {
            val samples = ChimePlayer.samples(chime).toList()
            assertEquals(14_400, samples.size)
            assertEquals(0, samples.first().toInt())
            assertTrue(samples.last() in -20..20)
            assertTrue(samples.max() in 3_000..4_700)
            // Of the first 0.1 second and of the 0.1 second from the second note on.
            val first = crossings(samples.take(4_800))
            val second = crossings(samples.drop(5_280).take(4_800))
            val (low, high) = if (chime == CallChime.Came) first to second else second to first
            assertTrue("$low and $high", low in 51..53 && high in 77..79)
        }
    }
}
