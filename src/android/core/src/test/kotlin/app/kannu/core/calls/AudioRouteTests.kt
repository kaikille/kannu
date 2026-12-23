package app.kannu.core.calls

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class AudioRouteTests {
    @Test fun aDeviceThatIsGoneIsPassedOver() {
        val asked = mutableListOf<String>()
        val taken = AudioRoute.firstTaken(listOf("headset", "earbuds", "speaker", "other")) {
            asked += it
            if (it == "headset") throw IllegalArgumentException("invalid port ID")
            it == "speaker"
        }
        assertEquals("speaker", taken)
        assertEquals(listOf("headset", "earbuds", "speaker"), asked)
        assertNull(AudioRoute.firstTaken(listOf("headset")) { throw IllegalArgumentException("invalid port ID") })
    }
}
