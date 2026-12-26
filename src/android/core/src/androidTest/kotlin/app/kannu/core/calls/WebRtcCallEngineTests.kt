package app.kannu.core.calls

import android.media.AudioManager
import app.kannu.core.Collected
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.client.KannuError
import app.kannu.core.viewmodels.SpeechWatch
import app.kannu.core.viewmodels.VoiceRoomModel
import app.kannu.core.waitUntil
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.testAccount
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicInteger
import kotlin.math.PI
import kotlin.math.sin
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
    private class Engines(
        scope: CoroutineScope, ofAlice: WebRtcCallEngine.Options, ofBob: WebRtcCallEngine.Options,
    ) {
        val alice = WebRtcCallEngine(TestDevice.context, ofAlice)
        val bob = WebRtcCallEngine(TestDevice.context, ofBob)
        private val aliceUpdates = Collected(alice.updates, scope)
        private val bobUpdates = Collected(bob.updates, scope)
        val aliceStates get() = aliceUpdates.all.filter { it.link == TO_BOB }.map { it.state }
        val bobStates get() = bobUpdates.all.filter { it.link == TO_ALICE }.map { it.state }
    }

    /** Ends the readers and the engines, also of a test that failed. */
    private fun withEngines(
        ofAlice: WebRtcCallEngine.Options = silent, ofBob: WebRtcCallEngine.Options = silent,
        test: suspend Engines.() -> Unit,
    ) = runBlocking {
        val readers = CoroutineScope(Dispatchers.Default)
        val engines = Engines(readers, ofAlice, ofBob)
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

    /**
     * Counts the buffers a microphone would have filled. Android shows its mark for an open microphone
     * for as long as WebRTC asks for them.
     */
    private class Recorded {
        private val buffers = AtomicInteger()
        val count get() = buffers.get()
        val options = silent.copy(sound = { _, _ -> buffers.incrementAndGet() })
    }

    private suspend fun WebRtcCallEngine.received(link: String) = audioCounters(link)?.packetsReceived ?: 0

    private suspend fun Engines.link() {
        alice.accept(bob.answer(TO_ALICE, alice.offer(TO_BOB)), TO_BOB)
        waitUntil("both links connect", 20.seconds) {
            aliceStates.lastOrNull() == CallLinkState.Connected && bobStates.lastOrNull() == CallLinkState.Connected
        }
    }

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

    /** The others see who is muted from a link that lives and brings no sound. */
    @Test fun aMutedDeviceSendsNoSoundAndStaysLinked() = Recorded().let { withEngines(it.options) {
        link()
        waitUntil("audio arrives", 20.seconds) { bob.received(TO_ALICE) > 20 }
        assertTrue(it.count > 0)
        alice.setMuted(true)
        delay(500)
        val muted = bob.sound(TO_ALICE)!!
        val recorded = it.count
        delay(3.seconds)
        assertEquals(recorded, it.count)
        val later = bob.sound(TO_ALICE)!!
        log.stage("muted: $muted, then $later")
        assertTrue("${later.packets - muted.packets} packets", later.packets - muted.packets <= 1)
        assertTrue(later.signs > muted.signs)
        assertTrue(alice.received(TO_BOB) > 100)
        alice.setMuted(false)
        waitUntil("audio arrives again") { bob.received(TO_ALICE) > later.packets + 20 }
        assertEquals(
            listOf(CallLinkState.Connected), bobStates.dropWhile { state -> state != CallLinkState.Connected })
    } }

    /** With the offer of a muted device, and with its answer. */
    @Test fun aDeviceMutedBeforeTheLinkIsHeardOnceItUnmutes() {
        val ofAlice = Recorded()
        val ofBob = Recorded()
        withEngines(ofAlice.options, ofBob.options) {
            alice.setMuted(true)
            bob.setMuted(true)
            link()
            delay(2.seconds)
            assertEquals(0L, alice.received(TO_BOB))
            assertEquals(0L, bob.received(TO_ALICE))
            assertEquals(0, ofAlice.count)
            alice.setMuted(false)
            waitUntil("alice is heard") { bob.received(TO_ALICE) > 20 }
            assertEquals(0L, alice.received(TO_BOB))
            assertEquals(0, ofBob.count)
            bob.setMuted(false)
            waitUntil("bob is heard") { alice.received(TO_BOB) > 20 }
        }
    }

    @Test fun aSoundIsAsLoudHereAsAtTheOthersAndNobodyElseIsLoud() = withEngines(silent.copy(sound = Syllables())) {
        assertNull(alice.ownLoudness())
        assertNull(alice.sound(TO_BOB))
        link()
        val own = mutableListOf<Int>()
        val heard = mutableListOf<Int>()
        val silence = mutableListOf<Int>()
        // At nothing and at twice, how loud this device plays it changes nothing of who speaks.
        repeat(60) {
            if (it % 20 == 0) bob.setVolume(it * 5, TO_ALICE)
            delay(100)
            alice.ownLoudness()?.let(own::add)
            bob.sound(TO_ALICE)?.loudness?.let(heard::add)
            bob.ownLoudness()?.let(silence::add)
        }
        log.stage("own $own, heard $heard, silence $silence")
        val loud = SpeechWatch.QUIETEST
        // WebRTC's number for this device's own sound falls by 12 dB in each 0.1 seconds.
        assertTrue(own.count { it <= loud } in 30..57)
        assertTrue(heard.chunked(20).all { part -> part.count { it <= loud } in 5..15 })
        assertTrue(silence.isNotEmpty() && silence.none { it <= loud })
        alice.setMuted(true)
        assertNull(alice.ownLoudness())
    }

    @Test fun anEngineStartsHeardAndHearing() = withEngines {
        alice.setMuted(true)
        alice.setSilenced(true)
        alice.stop()
        alice.start()
        link()
        waitUntil("alice is heard", 20.seconds) { bob.received(TO_ALICE) > 20 }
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

    /** Half a second of a voice's tones, then half a second of nothing. */
    private class Syllables : (ByteBuffer, Int) -> Unit {
        private var at = 0L

        override fun invoke(buffer: ByteBuffer, rate: Int) {
            val samples = buffer.duplicate().order(ByteOrder.nativeOrder())
            samples.clear()
            while (samples.remaining() >= Short.SIZE_BYTES) {
                val time = at.toDouble() / rate
                val tone = (1..8).sumOf { sin(2 * PI * 150 * it * time) / it }
                samples.putShort(if (time % 1 < 0.5) (tone * 6_000).toInt().toShort() else 0)
                at += 1
            }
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
