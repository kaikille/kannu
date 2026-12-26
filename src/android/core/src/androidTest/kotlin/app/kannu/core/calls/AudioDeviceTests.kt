package app.kannu.core.calls

import android.media.AudioManager
import app.kannu.core.TestDevice
import app.kannu.core.waitUntil
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Test

/** What Android itself makes of a pick. All that the emulator offers a call is a loudspeaker. */
class AudioDeviceTests {
    private val manager = TestDevice.context.getSystemService(AudioManager::class.java)
    private val route = AudioRoute(TestDevice.context, onHold = {}, onTaken = {})
    private val devices get() = route.devices.value

    @After fun giveBack() = route.giveBack()

    private suspend fun take() {
        route.take()
        waitUntil("the devices are known") { devices.current != null }
    }

    private suspend fun waitUntilUsed(device: CallDevice) = waitUntil(
        "the call goes over ${device.kind}", found = { manager.communicationDevice?.type },
    ) { manager.communicationDevice?.id == device.id }

    @Test fun aCallGoesOverThePickedDeviceUntilTheRoomEnds() = runBlocking {
        assertEquals(CallDevices(), devices)
        take()
        val speaker = devices.all.single()
        assertEquals(CallDevice.Kind.Speaker, speaker.kind)
        assertEquals(CallDevices(listOf(speaker), speaker), devices)
        waitUntilUsed(speaker)

        route.pick(speaker)
        assertEquals(CallDevices(listOf(speaker), speaker, isPicked = true), devices)
        waitUntilUsed(speaker)
        route.pick(null)
        assertEquals(CallDevices(listOf(speaker), speaker), devices)

        route.pick(speaker)
        route.giveBack()
        assertEquals(CallDevices(), devices)
        take()
        assertEquals(CallDevices(listOf(speaker), speaker), devices)
    }

    @Test fun aPickOfADeviceThatIsGoneChangesNothing() = runBlocking {
        take()
        val before = devices
        route.pick(CallDevice(-1, CallDevice.Kind.Bluetooth, "Headset"))
        assertEquals(before, devices)
    }
}
