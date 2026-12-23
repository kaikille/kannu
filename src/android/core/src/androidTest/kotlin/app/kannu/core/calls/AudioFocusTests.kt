package app.kannu.core.calls

import android.media.AudioFocusRequest
import android.media.AudioManager
import app.kannu.core.TestDevice
import app.kannu.core.waitUntil
import java.util.concurrent.CopyOnWriteArrayList
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Test

/** Android's own hand-over of the sound. Nothing is played or recorded. */
class AudioFocusTests {
    private val manager = TestDevice.context.getSystemService(AudioManager::class.java)
    private val holds = CopyOnWriteArrayList<Boolean>()
    private val route = AudioRoute(TestDevice.context, onHold = { holds += it }, onTaken = {})

    @After fun giveBack() = route.giveBack()

    private fun request(gain: Int) = AudioFocusRequest.Builder(gain).setOnAudioFocusChangeListener {}.build()

    @Test fun anotherCallHoldsTheRoomUntilItEnds() = runBlocking {
        route.take()
        assertEquals(emptyList<Boolean>(), holds.toList())
        val call = request(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
        manager.requestAudioFocus(call)
        waitUntil("the room is on hold") { holds.toList() == listOf(true) }
        manager.abandonAudioFocusRequest(call)
        waitUntil("the room goes on") { holds.toList() == listOf(true, false) }
        assertEquals(AudioManager.MODE_IN_COMMUNICATION, manager.mode)
    }

    @Test fun soundThatNeverComesBackDoesNotHoldTheRoom() = runBlocking {
        route.take()
        val call = request(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
        val music = request(AudioManager.AUDIOFOCUS_GAIN)
        manager.requestAudioFocus(call)
        waitUntil("the room is on hold") { holds.toList() == listOf(true) }
        manager.requestAudioFocus(music)
        waitUntil("the room goes on beside it") { holds.toList() == listOf(true, false) }
        manager.abandonAudioFocusRequest(call)
        manager.abandonAudioFocusRequest(music)
        Unit
    }

    @Test fun aRouteThatWasGivenBackHearsNothing() = runBlocking {
        route.take()
        route.giveBack()
        val call = request(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
        manager.requestAudioFocus(call)
        delay(500)
        manager.abandonAudioFocusRequest(call)
        assertEquals(emptyList<Boolean>(), holds.toList())
        assertEquals(AudioManager.MODE_NORMAL, manager.mode)
    }
}
