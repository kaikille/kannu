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

    @Test fun thePickedDeviceIsTriedFirstWhileItIsThere() {
        val headset = CallDevice(1, CallDevice.Kind.Bluetooth, "Buds")
        val speaker = CallDevice(2, CallDevice.Kind.Speaker, null)
        val earpiece = CallDevice(3, CallDevice.Kind.Earpiece, null)
        val all = listOf(headset, speaker, earpiece)
        assertEquals(all, AudioRoute.inOrder(all, picked = null))
        assertEquals(listOf(earpiece, headset, speaker), AudioRoute.inOrder(all, earpiece))
        assertEquals(listOf(speaker, earpiece), AudioRoute.inOrder(listOf(speaker, earpiece), headset))
    }
}
