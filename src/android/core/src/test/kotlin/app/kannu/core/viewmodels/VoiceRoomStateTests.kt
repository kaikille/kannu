@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.viewmodels

import app.kannu.core.calls.CallChime
import app.kannu.core.calls.CallChoices
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallPeer
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.CallSound
import app.kannu.core.client.KannuError
import app.kannu.core.viewmodels.VoiceRoomModel.Connection
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** What a room shows of the call and of its people, and what this device tells and plays. */
class VoiceRoomStateTests {
    private fun Room.participant(peer: CallPeer) = model.participants.single { it.id == peer }
    private fun Room.joins() = sent<CallSignal.Join>().size
    private fun Room.heres() = sent<CallSignal.Here>().map { it.second }

    // A link that is lost

    @Test fun aLostLinkIsJoinedForFourTimesAndThenGivenUp() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.emit(CallLinkState.Failed, toBob)
        assertEquals(1, room.joins())
        assertTrue(room.participant(bob).isConnectingAgain)
        assertEquals(Connection.ConnectingAgain, room.model.connection)
        // The looks come every 5 seconds, so a join is up to that much late.
        for ((wait, count) in listOf(1 to 2, 8 to 2, 6 to 3, 29 to 3, 6 to 4, 84 to 4, 6 to 5)) {
            room.wait(wait.seconds)
            assertEquals("after $wait more", count, room.joins())
        }
        assertTrue(room.participant(bob).isConnectingAgain)
        room.wait(35.seconds)
        assertFalse(room.participant(bob).isConnectingAgain)
        assertEquals(Connection.Incomplete, room.model.connection)
        room.wait(10.minutes)
        assertEquals(5, room.joins())
    }

    @Test fun aLinkThatHeldForAMinuteHasAllItsJoinsAgain() = runTest {
        val room = Room(this).joined()
        room.emit(CallLinkState.Failed, room.linkedTo(bob))
        room.wait(1.seconds)
        assertEquals(2, room.joins())
        // Back for less than a minute, it goes on where it was.
        val again = room.linkedTo(bob)
        assertEquals(Connection.Connected, room.model.connection)
        room.wait(50.seconds)
        room.emit(CallLinkState.Failed, again)
        room.wait(8.seconds)
        assertEquals(2, room.joins())
        room.wait(7.seconds)
        assertEquals(3, room.joins())
        val third = room.linkedTo(bob)
        room.wait(61.seconds)
        room.emit(CallLinkState.Failed, third)
        room.wait(1.seconds)
        assertEquals(4, room.joins())
    }

    @Test fun withoutARelayNoJoinIsSaidAndNoneIsCounted() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.service.hasRelay = false
        room.emit(CallLinkState.Failed, toBob)
        room.wait(5.minutes)
        assertEquals(1, room.joins())
        assertTrue(room.participant(bob).isConnectingAgain)
        room.service.hasRelay = true
        room.wait(5.seconds)
        assertEquals(2, room.joins())
    }

    @Test fun aLinkThatNeverConnectedIsNotJoinedFor() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        assertEquals(Connection.Connecting, room.model.connection)
        room.emit(CallLinkState.Failed, room.engine.offered.single())
        room.wait(20.seconds)
        assertEquals(1, room.joins())
        assertFalse(room.participant(bob).isConnectingAgain)
        assertEquals(Connection.Incomplete, room.model.connection)
    }

    @Test fun aDeviceThatLeftIsNotJoinedFor() = runTest {
        val room = Room(this).joined()
        room.emit(CallLinkState.Failed, room.linkedTo(bob))
        room.receive(CallSignal.Leave, bob)
        room.wait(20.seconds)
        assertEquals(1, room.joins())
        assertEquals(Connection.Alone, room.model.connection)
    }

    @Test fun theCallSaysTheFirstOfItsStatesThatIsTrueOfAnyDevice() = runTest {
        val room = Room(this)
        assertEquals(Connection.Alone, room.model.connection)
        room.joined()
        val toBob = room.linkedTo(bob)
        assertEquals(Connection.Connected, room.model.connection)
        room.receive(CallSignal.Join, carol)
        assertEquals(Connection.Connecting, room.model.connection)
        assertFalse(room.participant(carol).isConnectingAgain)
        // WebRTC looks for a way back by itself for a while.
        room.emit(CallLinkState.Connecting, toBob)
        assertTrue(room.participant(bob).isConnectingAgain)
        assertEquals(Connection.ConnectingAgain, room.model.connection)
        room.emit(CallLinkState.Connected, toBob)
        room.emit(CallLinkState.Failed, room.engine.offered.last())
        assertEquals(Connection.Incomplete, room.model.connection)
    }

    // Who speaks and who is muted

    @Test fun whoIsLoudIsShownAsSpeakingAndForAMomentAfter() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        var packets = 0L
        fun hear(loudness: Int?) {
            packets += 10
            room.engine.sounds[toBob] = CallSound(packets, packets, loudness)
            room.wait(200.milliseconds)
        }
        hear(46)
        assertFalse(room.participant(bob).isSpeaking)
        hear(45)
        assertTrue(room.participant(bob).isSpeaking)
        repeat(3) { hear(90) }
        assertTrue(room.participant(bob).isSpeaking)
        hear(90)
        assertFalse(room.participant(bob).isSpeaking)
        // A loudness that stands still because nothing arrives is no speech.
        hear(20)
        room.wait(800.milliseconds)
        assertFalse(room.participant(bob).isSpeaking)
    }

    @Test fun aLinkThatLivesWithoutSoundIsAMutedPersons() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.engine.sounds[toBob] = CallSound(100, 99, 30)
        room.wait(200.milliseconds)
        // A last sign, and then nothing at all arrives: the network is gone, and nobody muted.
        room.engine.sounds[toBob] = CallSound(100, 100, 30)
        room.wait(2.seconds)
        assertFalse(room.participant(bob).isMuted)
        for (signs in 101L..102L) {
            room.engine.sounds[toBob] = CallSound(100, signs, 30)
            room.wait(200.milliseconds)
        }
        assertTrue(room.participant(bob).isMuted)
        room.engine.sounds[toBob] = CallSound(101, 103, 127)
        room.wait(200.milliseconds)
        assertFalse(room.participant(bob).isMuted)
    }

    @Test fun aLinkThatIsGoneShowsNobodySpeakingOrMuted() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.engine.sounds[toBob] = CallSound(1, 1, 20)
        room.wait(200.milliseconds)
        assertTrue(room.participant(bob).isSpeaking)
        room.emit(CallLinkState.Connecting, toBob)
        assertFalse(room.participant(bob).isSpeaking)
    }

    @Test fun thePersonSeesThatTheyAreHeard() = runTest {
        val room = Room(this).joined()
        room.engine.loudness = 20
        room.wait(1.seconds)
        // There is nobody to hear it.
        assertFalse(room.model.isSpeaking)
        room.linkedTo(bob)
        room.wait(200.milliseconds)
        assertTrue(room.model.isSpeaking)
        room.model.setMuted(true)
        assertFalse(room.model.isSpeaking)
        room.wait(1.seconds)
        assertFalse(room.model.isSpeaking)
        room.model.setMuted(false)
        room.wait(200.milliseconds)
        assertTrue(room.model.isSpeaking)
        room.model.leave()
        assertFalse(room.model.isSpeaking)
    }

    // What the person chooses

    @Test fun whoIsMutedBeforeTheyJoinIsMutedFromTheStart() = runTest {
        val room = Room(this)
        room.model.setMuted(true)
        assertTrue(room.model.isMuted)
        room.engine.beforeStarting = { assertTrue(room.engine.muted.isEmpty()) }
        room.joined()
        assertEquals(listOf(true), room.engine.muted)
        room.model.setMuted(true)
        runCurrent()
        assertEquals(1, room.engine.muted.size)

        // And in the next room, until the person says otherwise.
        room.engine.beforeStarting = {}
        room.model.leave()
        assertTrue(room.model.isMuted)
        room.model.join(GROUP)
        assertTrue(room.engine.isMuted)
        room.model.setMuted(false)
        runCurrent()
        assertFalse(room.engine.isMuted)
        assertFalse(room.engine.isSilenced)
    }

    @Test fun aSwitchWhileTheMicrophoneOpensCounts() = runTest {
        val room = Room(this)
        room.engine.beforeStarting = { delay(1.seconds) }
        backgroundScope.launch { room.model.join(GROUP) }
        room.wait(500.milliseconds)
        room.model.setMuted(true)
        room.wait(1.seconds)
        assertEquals(GROUP, room.model.joinedGroupId)
        assertTrue(room.engine.isMuted)
    }

    @Test fun whoIsDeafenedHearsNobodyAndIsNotHeard() = runTest {
        val room = Room(this).joined()
        room.model.setDeafened(true)
        runCurrent()
        assertTrue(room.engine.isMuted)
        assertTrue(room.engine.isSilenced)
        assertFalse(room.model.isMuted)
        room.model.setDeafened(false)
        runCurrent()
        assertFalse(room.engine.isMuted)
        assertFalse(room.engine.isSilenced)

        // Undeafened, a muted person is muted still. Unmuted, a deafened one hears again.
        room.model.setMuted(true)
        room.model.setDeafened(true)
        room.model.setDeafened(false)
        runCurrent()
        assertTrue(room.engine.isMuted)
        assertFalse(room.engine.isSilenced)
        room.model.setDeafened(true)
        room.model.setMuted(true)
        assertTrue(room.model.isDeafened)
        room.model.setMuted(false)
        runCurrent()
        assertFalse(room.model.isDeafened)
        assertFalse(room.engine.isMuted)
        assertFalse(room.engine.isSilenced)
    }

    @Test fun aVolumeHoldsForEveryDeviceOfThePersonAndEveryRoom() = runTest {
        val room = Room(this).joined()
        val first = room.linkedTo(bob)
        assertEquals(100, room.engine.volumes[first])
        room.linkedTo(carol)
        room.engine.volumes.clear()
        room.model.setVolume("bob", 30)
        runCurrent()
        assertEquals(mapOf(first to 30), room.engine.volumes)
        assertEquals(30, room.participant(bob).volume)
        assertEquals(100, room.participant(carol).volume)
        val phone = room.linkedTo(bob.copy(sessionId = "00000000000000b1"))
        assertEquals(30, room.engine.volumes[phone])

        room.model.leave()
        room.model.setVolume("bob", 300)
        room.model.join(GROUP)
        assertEquals(CallChoices.MAX_VOLUME, room.engine.volumes[room.linkedTo(bob)])
        room.model.setVolume("bob", 100)
        assertTrue(room.choices.value.volumes.isEmpty())
    }

    @Test fun aNewLinkHasItsVolumeBeforeItsDescriptionGoesOut() = runTest {
        val room = Room(this).joined()
        room.model.setVolume("bob", 0)
        room.service.beforeSending = { assertEquals(listOf(0), room.engine.volumes.values.toList()) }
        room.receive(CallSignal.Join, bob)
        assertEquals(1, room.sent<CallSignal.Offer>().size)
    }

    // What the device tells the room of its hearing

    @Test fun aDeafenedDeviceTellsTheRoomOnceForQuickSwitches() = runTest {
        val room = Room(this)
        room.model.setDeafened(true)
        room.wait(2.seconds)
        assertTrue(room.heres().isEmpty())
        room.model.setDeafened(false)
        room.joined()
        room.model.setDeafened(true)
        room.wait(500.milliseconds)
        room.model.setDeafened(false)
        room.model.setDeafened(true)
        assertTrue(room.heres().isEmpty())
        room.wait(500.milliseconds)
        assertEquals(listOf(CallSignal.Here(true, 1)), room.heres())
        room.model.setDeafened(false)
        room.wait(1.seconds)
        assertEquals(listOf(CallSignal.Here(true, 1), CallSignal.Here(false, 2)), room.heres())
        // A mute is seen from the sound that stops, and told to nobody.
        room.model.setMuted(true)
        room.wait(2.seconds)
        assertEquals(2, room.heres().size)
    }

    @Test fun whoComesToADeafenedPersonIsToldToo() = runTest {
        val room = Room(this)
        room.model.setDeafened(true)
        room.joined()
        room.wait(1.seconds)
        assertTrue(room.heres().isEmpty())
        room.linkedTo(bob)
        room.wait(1.seconds)
        assertEquals(listOf(CallSignal.Here(true, 1)), room.heres())
    }

    @Test fun whatTheDeviceCouldNotTellItTellsLater() = runTest {
        val room = Room(this).joined()
        room.service.sendFailure = KannuError.Other("offline")
        room.model.setDeafened(true)
        room.wait(1.seconds)
        room.service.sendFailure = null
        room.service.hasRelay = false
        room.wait(10.seconds)
        assertTrue(room.heres().isEmpty())
        room.service.hasRelay = true
        room.wait(5.seconds)
        assertEquals(listOf(true), room.heres().map { it.isDeafened })
        room.wait(1.minutes)
        assertEquals(1, room.heres().size)
    }

    @Test fun aSwitchWhileOneIsOnItsWayIsToldAfterIt() = runTest {
        val room = Room(this).joined()
        room.service.beforeSending = { delay(3.seconds) }
        room.model.setDeafened(true)
        room.wait(2.seconds)
        room.model.setDeafened(false)
        room.wait(1.seconds)
        room.wait(5.seconds)
        assertEquals(listOf(CallSignal.Here(true, 1), CallSignal.Here(false, 2)), room.heres())
    }

    @Test fun aDeviceThatSaidNothingForFiveMinutesSaysItIsThere() = runTest {
        val room = Room(this).joined()
        room.wait(4.minutes + 50.seconds)
        assertTrue(room.heres().isEmpty())
        room.wait(15.seconds)
        assertEquals(listOf(CallSignal.Here(false, 1)), room.heres())
        room.wait(4.minutes)
        // Anything else that is sent says it as well.
        room.receive(CallSignal.Join, bob)
        room.wait(4.minutes)
        assertEquals(1, room.heres().size)
        room.wait(65.seconds)
        assertEquals(2, room.heres().size)
        room.model.leave()
        room.wait(10.minutes)
        assertEquals(2, room.heres().size)
    }

    @Test fun whatADeviceSaysOfItsHearingIsShownByTheHighestNumber() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Here(true, 2), bob)
        // Any fresh event shows that its sender is in the room.
        assertEquals(1, room.engine.offered.size)
        assertTrue(room.participant(bob).isDeafened)
        room.receive(CallSignal.Here(false, 1), bob)
        assertTrue(room.participant(bob).isDeafened)
        room.receive(CallSignal.Here(false, 3), bob)
        assertFalse(room.participant(bob).isDeafened)
        room.receive(CallSignal.Here(true, 4), carol)
        assertFalse(room.participant(bob).isDeafened)
    }

    @Test fun aSignOfLifeLeavesALinkThatFailedAlone() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.emit(CallLinkState.Failed, room.engine.offered.single())
        room.receive(CallSignal.Here(false, 1), bob)
        assertEquals(1, room.engine.offered.size)
        assertEquals(listOf(CallLinkState.Failed), room.links)
    }

    // Chimes

    @Test fun aChimeSaysWhoComesAndWhoGoes() = runTest {
        val room = Room(this)
        room.receive(CallSignal.Join, bob, age = 20.seconds)
        room.joined()
        // Bob was there before, and Carol comes.
        room.linkedTo(bob)
        assertTrue(room.engine.chimes.isEmpty())
        val toCarol = room.linkedTo(carol)
        assertEquals(listOf(CallChime.Came), room.engine.chimes)
        // A link that comes back is nobody who comes.
        room.emit(CallLinkState.Failed, toCarol)
        room.wait(2.seconds)
        room.linkedTo(carol)
        assertEquals(listOf(CallChime.Came), room.engine.chimes)
        room.receive(CallSignal.Leave, carol)
        assertEquals(listOf(CallChime.Came, CallChime.Went), room.engine.chimes)
        // Two that go at once are one chime, also of one taken out of the group.
        room.linkedTo(carol.copy(sessionId = "00000000000000c1"))
        room.wait(2.seconds)
        room.service.setMembers(GROUP, "alice", "bob")
        room.groupChanged()
        room.receive(CallSignal.Leave, bob)
        assertEquals(
            listOf(CallChime.Came, CallChime.Went, CallChime.Came, CallChime.Went), room.engine.chimes)
    }

    @Test fun oneWhoSawTheJoinBeforeThisDeviceEnteredMakesNoChime() = runTest {
        val room = Room(this).joined()
        // The join was sent before this device's own and arrives after it.
        room.receive(CallSignal.Join, bob, age = 5.seconds)
        room.emit(CallLinkState.Connected, room.engine.offered.single())
        assertTrue(room.engine.chimes.isEmpty())
    }

    @Test fun oneWhoNeverConnectedMakesNoChime() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Leave, bob)
        assertTrue(room.engine.chimes.isEmpty())
    }

    @Test fun noChimeForADeafenedPersonNorWithTheSwitchOff() = runTest {
        val room = Room(this).joined()
        room.model.setDeafened(true)
        room.linkedTo(bob)
        assertTrue(room.engine.chimes.isEmpty())
        room.model.setDeafened(false)
        room.model.setChimes(false)
        assertFalse(room.model.hasChimes)
        room.receive(CallSignal.Leave, bob)
        assertTrue(room.engine.chimes.isEmpty())
        room.model.setChimes(true)
        room.wait(2.seconds)
        room.linkedTo(carol)
        assertEquals(listOf(CallChime.Came), room.engine.chimes)
    }

    // The record of a room this device is not in

    @Test fun aDeviceStaysOnRecordForTwelveMinutesAfterItsNewestEvent() = runTest {
        val room = Room(this)
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Join, carol, age = 11.minutes)
        assertEquals(listOf(bob, carol), room.model.seen[GROUP]?.map { it.id })
        room.wait(90.seconds)
        assertEquals(listOf(bob), room.model.seen[GROUP]?.map { it.id })
        room.wait(6.minutes)
        room.receive(CallSignal.Here(false, 1), bob)
        // One that comes late says nothing new.
        room.receive(CallSignal.Join, bob, age = 7.minutes)
        room.wait(11.minutes)
        assertEquals(listOf(bob), room.model.seen[GROUP]?.map { it.id })
        room.wait(90.seconds)
        assertNull(room.model.seen[GROUP])
    }

    @Test fun theRecordStartsAgainAfterItRanOut() = runTest {
        val room = Room(this)
        repeat(2) {
            room.receive(CallSignal.Join, bob)
            room.wait(13.minutes)
            assertNull(room.model.seen[GROUP])
        }
    }
}
