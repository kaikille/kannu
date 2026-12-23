package app.kannu.core.calls

import android.media.AudioManager
import app.kannu.core.Collected
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.client.KannuError
import app.kannu.core.viewmodels.VoiceRoomModel
import app.kannu.core.waitUntil
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.testAccount
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

internal val silent = WebRtcCallEngine.Options(
    stunServers = emptyList(), audio = WebRtcCallEngine.Audio.Silent, isLoopbackOnly = true,
    gatheringTimeout = 5.seconds)

/**
 * Real WebRTC, every engine in this one process. The engines run without an audio device and offer
 * only loopback addresses, so the tests open no microphone and send nothing to a network. The one
 * engine with a microphone, in [withoutThePermissionTheMicrophoneIsDenied], never gets to open it, and
 * the one that offers the device's own addresses, in [theFirstOfferOfACallHoldsAnAddress], has nobody
 * to send to.
 */
class WebRtcCallEngineTests {
    private val log = StageLog()

    /** Two started engines, with every state their links went through. */
    private class Engines(scope: CoroutineScope) {
        val alice = WebRtcCallEngine(TestDevice.context, silent)
        val bob = WebRtcCallEngine(TestDevice.context, silent)
        private val aliceUpdates = Collected(alice.updates, scope)
        private val bobUpdates = Collected(bob.updates, scope)
        val aliceStates get() = aliceUpdates.all.filter { it.link == TO_BOB }.map { it.state }
        val bobStates get() = bobUpdates.all.filter { it.link == TO_ALICE }.map { it.state }
    }

    /** Ends the readers and the engines, also of a test that failed. */
    private fun withEngines(test: suspend Engines.() -> Unit) = runBlocking {
        val readers = CoroutineScope(Dispatchers.Default)
        val engines = Engines(readers)
        try {
            engines.alice.start()
            engines.bob.start()
            engines.test()
        } finally {
            engines.alice.stop()
            engines.bob.stop()
            readers.cancel()
        }
    }

    private suspend fun WebRtcCallEngine.received(link: String) = audioCounters(link)?.packetsReceived ?: 0

    @Test fun twoEnginesConnectAndCarryAudio() = withEngines {
        val offer = alice.offer(TO_BOB)
        assertTrue(offer.contains("m=audio"))
        assertTrue(offer.contains("a=fingerprint:sha-256 "))
        val candidates = offer.split("\r\n").filter { it.startsWith("a=candidate:") }
        assertTrue(candidates.isNotEmpty())
        assertTrue(candidates.all { " 127.0.0.1 " in it || " ::1 " in it })

        val answer = bob.answer(TO_ALICE, offer)
        assertTrue(answer.contains("a=fingerprint:sha-256 "))
        alice.accept(answer, TO_BOB)
        log.stage("offer ${offer.length} bytes with ${candidates.size} candidates, answer ${answer.length} bytes")

        waitUntil("both links connect", 20.seconds) {
            aliceStates.lastOrNull() == CallLinkState.Connected && bobStates.lastOrNull() == CallLinkState.Connected
        }
        // Encrypted audio packets arriving at both ends: the link carries media.
        waitUntil("audio arrives at both", 20.seconds) {
            alice.received(TO_BOB) > 20 && bob.received(TO_ALICE) > 20
        }
        log.stage("audio packets: ${alice.audioCounters(TO_BOB)}, ${bob.audioCounters(TO_ALICE)}")
        val audio = TestDevice.context.getSystemService(AudioManager::class.java)
        assertTrue(audio.activeRecordingConfigurations.isEmpty())
        assertEquals(AudioManager.MODE_NORMAL, audio.mode)

        alice.close(TO_BOB)
        assertNull(alice.audioCounters(TO_BOB))
        assertEquals(CallLinkState.Connected, aliceStates.last())
    }

    /** WebRTC makes silence without a pause between its buffers unless the engine holds it back. */
    @Test fun silenceGoesOutAtThePaceOfSpeech() = withEngines {
        alice.accept(bob.answer(TO_ALICE, alice.offer(TO_BOB)), TO_BOB)
        waitUntil("audio arrives", 20.seconds) { bob.received(TO_ALICE) > 20 }
        val before = alice.audioCounters(TO_BOB)!!.packetsSent
        delay(4.seconds)
        val sent = alice.audioCounters(TO_BOB)!!.packetsSent - before
        log.stage("$sent audio packets in 4 seconds")
        // One packet holds 20 ms.
        assertTrue("$sent packets", sent in 100..220)
    }

    /** design.md, "Video format and quality": VP8 is what every app can send and show. */
    @Test fun everyDescriptionHasAVideoSectionWithVp8Alone() = withEngines {
        val offer = alice.offer(TO_BOB)
        val answer = bob.answer(TO_ALICE, offer)
        for (description in listOf(offer, answer)) {
            assertTrue(description.encodeToByteArray().size <= CallSignal.MAX_DESCRIPTION_BYTES)
            assertEquals(2, description.split("\r\nm=").size - 1)
            val video = description.substringAfter("m=video")
            assertTrue(video.contains("a=sendrecv"))
            val codecs = video.split("\r\n").filter { it.startsWith("a=rtpmap:") }
                .map { it.substringAfter(' ').substringBefore('/') }
            log.stage("video codecs: $codecs")
            assertEquals("VP8", codecs.first())
            assertEquals(setOf("VP8", "rtx", "red", "ulpfec"), codecs.toSet())
        }
    }

    @Test fun anOfferWithoutAVideoSectionIsAnsweredWithoutOne() = withEngines {
        val offer = alice.offer(TO_BOB)
        val audioOnly = offer.substringBefore("m=video").replace("a=group:BUNDLE 0 1", "a=group:BUNDLE 0")
        assertNotEquals(offer, audioOnly)
        val answer = bob.answer(TO_ALICE, audioOnly)
        assertTrue(answer.contains("m=audio"))
        assertFalse(answer.contains("m=video"))
    }

    @Test fun aForgedAnswerNeverConnects() = aForgedDescriptionNeverConnects(isAnswer = true)

    @Test fun aForgedOfferNeverConnects() = aForgedDescriptionNeverConnects(isAnswer = false)

    /**
     * What the design rests on: a device only links to the holder of the certificate whose
     * fingerprint came in the description it was given.
     */
    private fun aForgedDescriptionNeverConnects(isAnswer: Boolean) = withEngines {
        val offer = alice.offer(TO_BOB)
        val answer = bob.answer(TO_ALICE, if (isAnswer) offer else withAnotherFingerprint(offer))
        alice.accept(if (isAnswer) withAnotherFingerprint(answer) else answer, TO_BOB)
        fun deceivedStates() = if (isAnswer) aliceStates else bobStates
        fun otherStates() = if (isAnswer) bobStates else aliceStates
        waitUntil("the deceived device's link fails", 40.seconds) {
            deceivedStates().lastOrNull() == CallLinkState.Failed
        }
        assertFalse(CallLinkState.Connected in deceivedStates())
        // The other device checked a true description, so it may get as far as connected before the
        // refusal reaches it. It does not stay there and hears nothing.
        waitUntil("the other device's link is down", 40.seconds) {
            otherStates().lastOrNull() != CallLinkState.Connected
        }
        assertEquals(0L, alice.received(TO_BOB))
        assertEquals(0L, bob.received(TO_ALICE))
        log.stage("forged ${if (isAnswer) "answer" else "offer"}: ${deceivedStates()}, other ${otherStates()}")
    }

    @Test fun aDescriptionThatIsNoneIsRefused() = withEngines {
        val error = try {
            bob.answer(TO_ALICE, "not a description")
            null
        } catch (error: KannuError) {
            error
        }
        assertTrue(error is KannuError.Other)
    }

    /** Each would play as a sound of its own. */
    @Test fun aDescriptionWithTwoAudioSectionsIsRefused() = withEngines {
        fun String.withItsAudioTwice() = this + "m=audio" + substringAfter("m=audio").substringBefore("m=video")
        suspend fun refusal(call: suspend () -> Unit) = try {
            call()
            null
        } catch (error: KannuError) {
            error
        }
        val refused = KannuError.Other("a description with more than one audio section")
        val offer = alice.offer(TO_BOB)
        assertEquals(refused, refusal { bob.answer(TO_ALICE, offer.withItsAudioTwice()) })
        val answer = bob.answer(TO_ALICE, offer)
        assertEquals(refused, refusal { alice.accept(answer.withItsAudioTwice(), TO_BOB) })
    }

    /**
     * Each engine starts WebRTC's watch over the networks anew, and it knows none at first. The
     * delay stands for this device's own join, which goes over a relay before the first answer to it.
     */
    @Test fun theFirstOfferOfACallHoldsAnAddress() = offersHoldAnAddress(30.seconds) { delay(300) }

    /** Another device's join can come right after the start, before WebRTC knows a network. */
    @Test fun anOfferRightAfterTheStartHoldsAnAddress() =
        offersHoldAnAddress(WebRtcCallEngine.Options().gatheringTimeout) {}

    private fun offersHoldAnAddress(gatheringTimeout: Duration, beforeOffering: suspend () -> Unit) = runBlocking {
        repeat(5) {
            val engine = WebRtcCallEngine(
                TestDevice.context, silent.copy(isLoopbackOnly = false, gatheringTimeout = gatheringTimeout))
            try {
                engine.start()
                beforeOffering()
                val offer = withTimeout(10.seconds) { engine.offer(TO_BOB) }
                assertTrue(offer.contains("a=candidate:"))
            } finally {
                engine.stop()
            }
        }
    }

    /** A leave can come while an offer still waits, here for a server on loopback that never answers. */
    @Test fun aLinkClosedWhileItGathersThrows() = runBlocking {
        val engine = WebRtcCallEngine(TestDevice.context, silent.copy(stunServers = listOf("stun:127.0.0.1:9")))
        engine.start()
        try {
            val opening = async(Dispatchers.Default) {
                try {
                    engine.offer(TO_BOB)
                } catch (error: KannuError) {
                    error
                }
            }
            waitUntil("the link") { engine.audioCounters(TO_BOB) != null }
            delay(500)
            assertFalse(opening.isCompleted)
            engine.close(TO_BOB)
            assertEquals(KannuError.Other("the link was closed"), opening.await())
            assertNull(engine.audioCounters(TO_BOB))
        } finally {
            engine.stop()
        }
    }

    /** Any member can send one, and a parser that recurses would end the app. */
    @Test fun aDeeplyNestedEventIsIgnored() = runBlocking(Dispatchers.Main) {
        for (nested in listOf("[", "{\"a\":")) {
            assertNull(CallSignal.parse(CallSignal.JOIN_KIND, nested.repeat(200_000)))
        }
    }

    @Test fun withoutThePermissionTheMicrophoneIsDenied() = runBlocking {
        val engine = WebRtcCallEngine(
            TestDevice.context, silent.copy(audio = WebRtcCallEngine.Audio.Microphone))
        val error = try {
            engine.start()
            null
        } catch (error: KannuError) {
            error
        }
        assertEquals(KannuError.MicrophoneDenied, error)
        assertEquals(
            AudioManager.MODE_NORMAL, TestDevice.context.getSystemService(AudioManager::class.java).mode)
    }

    /**
     * Three accounts, each with the room's model over a real engine, the group a table in memory.
     * All join at the same moment, so offers cross, and every device still ends up linked to both
     * others.
     */
    @Test fun threeDevicesFormAMesh() = runBlocking {
        val hub = FakeGroupHub()
        val names = listOf("alice", "bob", "carol")
        val main = CoroutineScope(Dispatchers.Main)
        val rooms = names.map { name ->
            val service = FakeChatService()
            service.setMembers("group", *names.toTypedArray())
            hub.add(service, name)
            VoiceRoomModel(testAccount(name), service, WebRtcCallEngine(TestDevice.context, silent), main)
        }
        suspend fun links(room: VoiceRoomModel) = withContext(Dispatchers.Main) { room.participants.map { it.link } }
        try {
            withContext(Dispatchers.Main) { rooms.forEach { main.launch { it.observe() } } }
            withContext(Dispatchers.Main) { rooms.map { main.launch { it.join("group") } } }.forEach { it.join() }
            waitUntil("every device is linked to both others", 40.seconds) {
                rooms.all { links(it) == listOf(CallLinkState.Connected, CallLinkState.Connected) }
            }
            withContext(Dispatchers.Main) {
                for (room in rooms) {
                    assertEquals(names - room.account.id, room.participants.map { it.id.accountId }.sorted())
                }
                rooms[2].leave()
            }
            waitUntil("the others drop the one that left", 20.seconds) {
                rooms.take(2).all { links(it) == listOf(CallLinkState.Connected) }
            }
            log.stage("three devices linked, and one left")
        } finally {
            withContext(Dispatchers.Main) { rooms.forEach { it.leave() } }
            main.cancel()
        }
    }

    private companion object {
        const val TO_BOB = "to-bob"
        const val TO_ALICE = "to-alice"

        /** Changes one hex digit of the certificate fingerprint in a description. */
        fun withAnotherFingerprint(sdp: String): String {
            val at = sdp.indexOf("a=fingerprint:sha-256 ") + "a=fingerprint:sha-256 ".length
            return sdp.replaceRange(at, at + 1, if (sdp[at] == '0') "1" else "0")
        }
    }
}
