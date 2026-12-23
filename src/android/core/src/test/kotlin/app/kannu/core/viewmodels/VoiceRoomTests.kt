@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.viewmodels

import android.graphics.SurfaceTexture
import android.view.Surface
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallPeer
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.ScreenSize
import app.kannu.core.client.KannuError
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.FakeChatService
import app.kannu.testing.testAccount
import java.time.Instant
import java.util.UUID
import kotlin.time.Duration
import kotlin.time.Duration.Companion.hours
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlin.time.toJavaDuration
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

private const val GROUP = "group"
private val bob = CallPeer("bob", "00000000000000b0")
private val carol = CallPeer("carol", "00000000000000c0")

/**
 * The voice room's rules, against a fake engine and a fake group. Alice ranks below Bob and Bob
 * below Carol, as their account names do.
 */
class VoiceRoomTests {
    @Test fun aDeviceInTheRoomOffersToTheOneThatJoins() = runTest {
        val room = Room(this).joined()
        assertEquals(listOf(CallSignal.JOIN_KIND), room.service.sentEvents.map { it.kind })
        assertEquals(1, room.engine.startCount)

        room.receive(CallSignal.Join, bob)
        val (session, offer) = room.sent<CallSignal.Offer>().single()
        val engineLink = room.engine.offered.single()
        assertEquals(bob, offer.to)
        assertEquals(room.me.sessionId, session)
        assertEquals("offer:$engineLink", offer.sdp)
        assertNotEquals(engineLink, offer.link)
        assertEquals(listOf(CallLinkState.Connecting), room.links)
        assertEquals("Bob", room.model.participants.single().name)

        room.receive(CallSignal.Answer(room.me, offer.link, "bob's answer"), bob)
        assertEquals(listOf(FakeCallEngine.Accepted(engineLink, "bob's answer")), room.engine.accepted)

        room.engine.emit(CallLinkState.Connected, engineLink)
        runCurrent()
        assertEquals(listOf(CallLinkState.Connected), room.links)
    }

    @Test fun theDeviceThatJoinsAnswersAnOffer() = runTest {
        val room = Room(this).joined()
        val offer = CallSignal.Offer(room.me, "00000000000000f1", "bob's offer")
        room.receive(offer, bob)
        val engineLink = room.engine.answered.single().link
        assertEquals("bob's offer", room.engine.answered.single().offer)
        assertEquals(
            CallSignal.Answer(bob, "00000000000000f1", "answer:$engineLink"),
            room.sent<CallSignal.Answer>().single().second)
        assertTrue(room.engine.offered.isEmpty())

        // A relay may deliver the same event twice.
        room.receive(offer, bob)
        assertEquals(1, room.engine.answered.size)
    }

    @Test fun whenBothOfferTheLowerDevicesOfferStands() = runTest {
        // Alice ranks below Bob: her offer stands and his is dropped.
        val alice = Room(this).joined()
        alice.receive(CallSignal.Join, bob)
        alice.receive(CallSignal.Offer(alice.me, "00000000000000f1", "bob's offer"), bob)
        assertTrue(alice.engine.answered.isEmpty())
        assertTrue(alice.engine.closed.isEmpty())
        val stands = alice.sent<CallSignal.Offer>().single().second
        alice.receive(CallSignal.Answer(alice.me, stands.link, "bob's answer"), bob)
        assertEquals(1, alice.engine.accepted.size)

        // Carol ranks above Bob: she drops her own offer and answers his.
        val carol = Room(this, account = "carol").joined()
        carol.receive(CallSignal.Join, bob)
        val dropped = carol.engine.offered.single()
        carol.receive(CallSignal.Offer(carol.me, "00000000000000f2", "bob's offer"), bob)
        val answer = carol.sent<CallSignal.Answer>().single().second
        assertEquals(bob, answer.to)
        assertEquals("00000000000000f2", answer.link)
        assertEquals(listOf(dropped), carol.engine.closed)
        assertEquals(1, carol.model.participants.size)

        // Bob's answer to the offer Carol dropped changes nothing.
        val stale = carol.sent<CallSignal.Offer>().single().second
        carol.receive(CallSignal.Answer(carol.me, stale.link, "late"), bob)
        assertTrue(carol.engine.accepted.isEmpty())
    }

    @Test fun staleEventsStartNothing() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob, age = 2.hours)
        room.receive(CallSignal.Join, carol, age = -2.hours)
        room.receive(CallSignal.Offer(room.me, "00000000000000f1", "old"), bob, age = 61.seconds)
        assertTrue(room.engine.offered.isEmpty())
        assertTrue(room.engine.answered.isEmpty())
        assertTrue(room.model.participants.isEmpty())

        // A device that was offline hears hours later that a room was joined.
        val outside = Room(this)
        outside.receive(CallSignal.Join, bob, age = 2.hours)
        assertTrue(outside.model.seen.isEmpty())

        room.receive(CallSignal.Join, bob, age = 59.seconds)
        assertEquals(1, room.engine.offered.size)
    }

    @Test fun aDeviceThatLeavesIsDroppedAndItsLateJoinIgnored() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Leave, bob)
        assertEquals(room.engine.offered, room.engine.closed)
        assertTrue(room.model.participants.isEmpty())

        // Relays keep no order: the join may arrive after the leave.
        room.receive(CallSignal.Join, bob)
        assertEquals(1, room.engine.offered.size)

        // The same account joining again does so as a new session.
        room.receive(CallSignal.Join, CallPeer("bob", "00000000000000b1"))
        assertEquals(2, room.engine.offered.size)
    }

    @Test fun eventsFromOutsideTheGroupAreIgnored() = runTest {
        val mallory = CallPeer("mallory", "00000000000000e0")
        val room = Room(this).joined()
        room.receive(CallSignal.Join, mallory)
        room.receive(CallSignal.Offer(room.me, "00000000000000f1", "mallory's offer"), mallory)
        assertTrue(room.engine.offered.isEmpty())
        assertTrue(room.engine.answered.isEmpty())
        assertTrue(room.model.participants.isEmpty())

        val outside = Room(this)
        outside.receive(CallSignal.Join, mallory)
        assertTrue(outside.model.seen.isEmpty())
    }

    @Test fun someoneInvitedWhileTheRoomIsOpenIsLetIn() = runTest {
        val room = Room(this).joined()
        room.service.setMembers(GROUP, "alice", "bob", "carol", "dave")
        room.receive(CallSignal.Join, CallPeer("dave", "00000000000000d0"))
        assertEquals(listOf("Dave"), room.model.participants.map { it.name })
    }

    @Test fun aMemberRemovedFromTheGroupLosesItsLink() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Join, carol)
        assertEquals(listOf(bob, carol), room.model.participants.map { it.id })

        room.service.setMembers(GROUP, "alice", "carol")
        room.groupChanged()
        assertEquals(listOf(carol), room.model.participants.map { it.id })
        assertEquals(listOf(room.engine.offered.first()), room.engine.closed)

        // Removed itself, the device ends its call and sends nothing more to the group.
        room.service.setMembers(GROUP, "carol")
        room.groupChanged()
        assertNull(room.model.joinedGroupId)
        assertEquals(1, room.engine.stopCount)
        assertTrue(room.sent<CallSignal.Leave>().isEmpty())
    }

    @Test fun twoDevicesOfOneAccountLinkLikeAnyTwoDevices() = runTest {
        val room = Room(this).joined()
        // MarmotKit handing the device its own join back starts nothing.
        room.receive(CallSignal.Join, room.me)
        assertTrue(room.engine.offered.isEmpty())

        val phone = CallPeer("alice", "00000000000000a9")
        room.receive(CallSignal.Join, phone)
        assertEquals(phone, room.sent<CallSignal.Offer>().single().second.to)
        assertEquals(listOf(true), room.model.participants.map { it.isOwnAccount })

        // An offer for the phone is not this device's to answer.
        room.receive(CallSignal.Offer(phone, "00000000000000f1", "for the phone"), bob)
        assertTrue(room.engine.answered.isEmpty())
    }

    @Test fun anAnswerCountsOnlyFromTheDeviceThatWasOffered() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        val link = room.sent<CallSignal.Offer>().single().second.link

        room.receive(CallSignal.Answer(room.me, link, "carol's answer"), carol)
        room.receive(
            CallSignal.Answer(room.me, link, "another session"), CallPeer("bob", "00000000000000b7"))
        room.receive(CallSignal.Answer(room.me, "00000000000000f9", "another link"), bob)
        assertTrue(room.engine.accepted.isEmpty())

        room.receive(CallSignal.Answer(room.me, link, "bob's answer"), bob)
        room.receive(CallSignal.Answer(room.me, link, "a second answer"), bob)
        assertEquals(listOf("bob's answer"), room.engine.accepted.map { it.answer })
    }

    @Test fun anyFreshEventShowsItsSenderIsInTheRoom() = runTest {
        // Bob's join never arrived, his answer to Carol did.
        val room = Room(this).joined()
        room.receive(CallSignal.Answer(carol, "00000000000000f1", "for carol"), bob)
        assertEquals(bob, room.sent<CallSignal.Offer>().single().second.to)
        assertTrue(room.engine.accepted.isEmpty())
    }

    @Test fun aLinkThatDoesNotConnectInTimeFails() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        advanceTimeBy(30.seconds)
        assertEquals(listOf(CallLinkState.Connecting), room.links)
        advanceTimeBy(1.milliseconds)
        runCurrent()
        assertEquals(listOf(CallLinkState.Failed), room.links)
        assertEquals(room.engine.offered, room.engine.closed)

        // Bob offering anew replaces the failed link.
        room.receive(CallSignal.Offer(room.me, "00000000000000f1", "again"), bob)
        room.engine.emit(CallLinkState.Connected, room.engine.answered.single().link)
        advanceTimeBy(31.seconds)
        assertEquals(listOf(CallLinkState.Connected), room.links)
    }

    @Test fun outsideTheRoomADeviceSeesWhoJoinsAndLeaves() = runTest {
        val room = Room(this)
        room.receive(CallSignal.Join, bob)
        val seen = room.model.seen[GROUP]?.single()
        assertEquals(bob, seen?.id)
        assertEquals("Bob", seen?.name)
        assertNull(seen?.link)
        assertTrue(room.engine.offered.isEmpty())
        assertTrue(room.service.sentEvents.isEmpty())

        room.receive(CallSignal.Leave, bob)
        assertTrue(room.model.seen.isEmpty())
    }

    @Test fun leavingSaysSoAndReleasesTheEngine() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Join, carol)
        room.engine.emit(CallLinkState.Connected, room.engine.offered.first())
        runCurrent()

        room.model.setMuted(true)
        assertTrue(room.model.isMuted)
        assertTrue(room.engine.isMuted)

        room.model.leave()
        assertNull(room.model.joinedGroupId)
        assertTrue(room.model.participants.isEmpty())
        assertFalse(room.model.isMuted)
        assertEquals(1, room.engine.stopCount)
        assertEquals(room.me.sessionId, room.sent<CallSignal.Leave>().single().first)
        // Whoever was connected is still in the room after this device left it.
        assertEquals(listOf(bob), room.model.seen[GROUP]?.map { it.id })

        // Joining again is a new session.
        room.model.join(GROUP)
        val sessions = room.sent<CallSignal.Join>().map { it.first }
        assertEquals(2, sessions.toSet().size)
    }

    @Test fun joiningAnotherRoomLeavesTheFirst() = runTest {
        val room = Room(this).joined()
        room.service.setMembers("other", "alice")
        room.model.join("other")
        assertEquals("other", room.model.joinedGroupId)
        assertEquals(
            listOf(CallSignal.JOIN_KIND to GROUP, CallSignal.LEAVE_KIND to GROUP, CallSignal.JOIN_KIND to "other"),
            room.service.sentEvents.map { it.kind to it.groupId })
    }

    @Test fun aLeaveEndsAJoinThatWaitsForTheMembers() = runTest {
        val room = Room(this)
        room.service.beforeAnswering = { delay(5.seconds) }
        backgroundScope.launch { room.model.join(GROUP) }
        runCurrent()
        assertTrue(room.model.isJoining)
        room.model.leave()
        advanceTimeBy(6.seconds)
        assertFalse(room.model.isJoining)
        assertNull(room.model.joinedGroupId)
        assertEquals(0, room.engine.startCount)
        assertTrue(room.service.sentEvents.isEmpty())
        assertNull(room.model.error)

        // The next join is a new wish.
        room.model.join(GROUP)
        assertEquals(GROUP, room.model.joinedGroupId)
    }

    @Test fun aLeaveWhileTheMicrophoneOpensClosesItAgain() = runTest {
        val room = Room(this)
        room.engine.beforeStarting = { delay(1.seconds) }
        backgroundScope.launch { room.model.join(GROUP) }
        runCurrent()
        room.model.leave()
        advanceTimeBy(2.seconds)
        assertEquals(1, room.engine.startCount)
        assertEquals(1, room.engine.stopCount)
        assertNull(room.model.joinedGroupId)
        assertTrue(room.service.sentEvents.isEmpty())
    }

    @Test fun aJoinThatFailsAfterTheLeaveSaysNothing() = runTest {
        val room = Room(this)
        room.engine.beforeStarting = { delay(1.seconds) }
        room.engine.startFailure = KannuError.Other("the microphone is busy")
        backgroundScope.launch { room.model.join(GROUP) }
        runCurrent()
        room.model.leave()
        advanceTimeBy(2.seconds)
        assertFalse(room.model.isJoining)
        assertNull(room.model.error)
    }

    @Test fun aLeaveBeforeTheJoinIsSentIsNoFailedJoin() = runTest {
        val room = Room(this)
        room.service.beforeSending = { delay(5.seconds) }
        backgroundScope.launch { room.model.join(GROUP) }
        runCurrent()
        assertEquals(GROUP, room.model.joinedGroupId)
        assertFalse(room.model.isJoining)

        room.service.sendFailure = KannuError.Other("offline")
        backgroundScope.launch { room.model.leave() }
        runCurrent()
        assertNull(room.model.joinedGroupId)
        assertTrue(room.model.isLeaving)
        advanceTimeBy(6.seconds)
        assertFalse(room.model.isLeaving)
        assertNull(room.model.error)
        assertEquals(1, room.engine.stopCount)
    }

    @Test fun aLeaveThatCannotBeSentEndsAfterItsTime() = runTest {
        val room = Room(this).joined()
        room.service.beforeSending = { awaitCancellation() }
        backgroundScope.launch { room.model.leave() }
        runCurrent()
        assertEquals(1, room.engine.stopCount)
        advanceTimeBy(9.seconds)
        assertTrue(room.model.isLeaving)
        advanceTimeBy(2.seconds)
        assertFalse(room.model.isLeaving)
    }

    @Test fun aFailedLinkStaysFailed() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        val link = room.engine.offered.single()
        advanceTimeBy(31.seconds)
        room.engine.emit(CallLinkState.Connected, link)
        runCurrent()
        assertEquals(listOf(CallLinkState.Failed), room.links)

        // One WebRTC gives up on is closed too.
        room.receive(CallSignal.Join, carol)
        room.engine.emit(CallLinkState.Failed, room.engine.offered.last())
        runCurrent()
        assertEquals(listOf(CallLinkState.Failed, CallLinkState.Failed), room.links)
        assertEquals(room.engine.offered, room.engine.closed)
    }

    @Test fun theFirstSharingDeviceInTheListIsShown() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Join, carol)
        val (toBob, toCarol) = room.engine.offered
        assertEquals(listOf(null, null), room.screens)
        assertNull(room.model.shownSharer)

        val size = ScreenSize(1920, 1080)
        room.screen(size, toCarol)
        assertEquals(carol, room.model.shownSharer?.id)
        assertEquals(listOf(null, size), room.screens)

        room.screen(size, toBob)
        assertEquals(bob, room.model.shownSharer?.id)
        assertEquals(listOf(size, size), room.screens)

        room.screen(null, toBob)
        assertEquals(carol, room.model.shownSharer?.id)
        room.screen(ScreenSize(960, 540), toCarol)
        assertEquals(listOf(null, ScreenSize(960, 540)), room.screens)

        // A screen of a link the room does not have changes nothing.
        room.screen(size, "no such link")
        assertEquals(listOf(null, ScreenSize(960, 540)), room.screens)

        room.receive(CallSignal.Leave, carol)
        assertNull(room.model.shownSharer)
        assertEquals(listOf(bob), room.model.participants.map { it.id })
    }

    @Test fun aLinkThatFailsShowsNoScreen() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        val toBob = room.engine.offered.single()
        room.screen(ScreenSize(1920, 1080), toBob)
        assertEquals(bob, room.model.shownSharer?.id)

        room.engine.acceptFailure = KannuError.Other("no such answer")
        val link = room.sent<CallSignal.Offer>().single().second.link
        room.receive(CallSignal.Answer(room.me, link, "bob's answer"), bob)
        assertEquals(listOf(CallLinkState.Failed), room.links)
        assertEquals(listOf(null), room.screens)

        // The news of its screen may come after the failure.
        room.screen(ScreenSize(1920, 1080), toBob)
        assertEquals(listOf(null), room.screens)
    }

    @Test fun aDevicesScreenIsDrawnUntilTheViewIsDone() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        val surface = Surface(SurfaceTexture(0))
        val drawing = room.model.show(bob, surface)
        assertEquals(room.engine.offered, room.engine.shown)
        drawing.close()
        assertTrue(room.engine.shown.isEmpty())
        room.model.show(carol, surface).close()
    }

    @Test fun aSurfaceOfAnotherSizeIsDrawnAnew() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        val surface = Surface(SurfaceTexture(0))
        var drawn = 0
        room.engine.draw = {
            drawn += 1
            // The old drawing has to be over before the next begins.
            assertEquals(1, room.engine.shown.size)
        }
        val drawing = room.model.show(bob, surface)
        drawing.redraw()
        assertEquals(2, drawn)
        assertEquals(room.engine.offered, room.engine.shown)
        drawing.close()
        assertTrue(room.engine.shown.isEmpty())
    }

    @Test fun aScreenOnTheWholeDisplayComesBackAfterAGap() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        val size = ScreenSize(1920, 1080)
        room.screen(size, toBob)
        room.model.isScreenFull = true

        repeat(2) {
            room.screen(null, toBob)
            advanceTimeBy(9.seconds)
            room.screen(size, toBob)
            assertTrue(room.model.isScreenFull)
        }

        room.screen(null, toBob)
        advanceTimeBy(10.seconds)
        assertTrue(room.model.isScreenFull)
        runCurrent()
        assertFalse(room.model.isScreenFull)
        room.screen(size, toBob)
        assertFalse(room.model.isScreenFull)
    }

    @Test fun theNextRoomDoesNotFillTheDisplay() = runTest {
        val room = Room(this).joined()
        room.screen(ScreenSize(1920, 1080), room.linkedTo(bob))
        room.model.isScreenFull = true
        room.model.leave()
        assertFalse(room.model.isScreenFull)
    }

    @Test fun theRoomSaysWhatKeepsTheSoundAway() = runTest {
        val room = Room(this).joined()
        assertEquals(CallAudioState.Working, room.model.audioState)
        room.engine.audioState.value = CallAudioState.OnHold
        runCurrent()
        assertEquals(CallAudioState.OnHold, room.model.audioState)
    }

    @Test fun aDeviceTakenOutOfTheGroupEndsItsRoomWithoutAskingForTheMembers() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.service.failure = KannuError.Other("no such group")
        room.groupLeft("another group")
        assertEquals(GROUP, room.model.joinedGroupId)
        assertEquals(0, room.engine.stopCount)

        room.groupLeft()
        assertNull(room.model.joinedGroupId)
        assertTrue(room.model.participants.isEmpty())
        assertTrue(room.model.seen.isEmpty())
        assertEquals(1, room.engine.stopCount)
        assertFalse(room.model.isLeaving)
        assertTrue(room.sent<CallSignal.Leave>().isEmpty())

        // MarmotKit can say it once more, such as at the next start.
        room.groupLeft()
        assertEquals(1, room.engine.stopCount)
    }

    @Test fun aDeviceTakenOutOfTheGroupNoLongerShowsWhoIsInItsRoom() = runTest {
        val room = Room(this)
        room.receive(CallSignal.Join, bob)
        assertEquals(listOf(bob), room.model.seen[GROUP]?.map { it.id })
        room.groupLeft()
        assertTrue(room.model.seen.isEmpty())
        assertEquals(0, room.engine.stopCount)
    }

    @Test fun aMemberListThatCannotBeReadLeavesTheRoomAsItIs() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.service.setMembers(GROUP, "alice", "carol")
        room.service.failure = KannuError.Other("busy")
        room.groupChanged()
        assertEquals(listOf(bob), room.model.participants.map { it.id })
        assertEquals(0, room.engine.stopCount)

        // The next change that can be read is taken whole.
        room.service.failure = null
        room.groupChanged()
        assertTrue(room.model.participants.isEmpty())
        assertEquals(GROUP, room.model.joinedGroupId)
    }

    @Test fun aDeviceThatWasPausedSaysItsJoinAgain() = runTest {
        val room = Room(this).joined()
        // As long as an event stays fresh is no pause.
        room.pass(60.seconds)
        assertEquals(1, room.sent<CallSignal.Join>().size)

        room.pass(61.seconds)
        assertEquals(List(2) { room.me.sessionId }, room.sent<CallSignal.Join>().map { it.first })
        assertEquals(GROUP, room.model.joinedGroupId)
        repeat(20) { room.pass(5.seconds) }
        assertEquals(2, room.sent<CallSignal.Join>().size)

        // Out of the room nothing is said.
        room.model.leave()
        room.pass(61.seconds)
        assertEquals(2, room.sent<CallSignal.Join>().size)
    }

    @Test fun aPausedDeviceSaysNothingWhileEveryLinkLives() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        val toCarol = room.linkedTo(carol)
        room.pass(61.seconds)
        assertEquals(1, room.sent<CallSignal.Join>().size)

        // WebRTC notices after a while that a link died, and the first to go counts.
        room.engine.emit(CallLinkState.Connecting, toCarol)
        room.pass(5.seconds)
        assertEquals(2, room.sent<CallSignal.Join>().size)
        room.engine.emit(CallLinkState.Failed, toBob)
        room.pass(5.seconds)
        assertEquals(2, room.sent<CallSignal.Join>().size)
    }

    @Test fun aPausedDeviceSaysItsJoinAlsoWithANewLink() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.pass(61.seconds)
        // Carol joined at the end of the pause, and her link is opened before Bob's is seen dead.
        room.linkedTo(carol)
        room.pass(5.seconds)
        assertEquals(1, room.sent<CallSignal.Join>().size)
        room.engine.emit(CallLinkState.Failed, toBob)
        room.pass(5.seconds)
        assertEquals(2, room.sent<CallSignal.Join>().size)
        assertEquals(listOf(CallLinkState.Failed, CallLinkState.Connected), room.links)
    }

    @Test fun aLinkLostLongAfterAPauseIsNoReasonToJoinAgain() = runTest {
        val room = Room(this).joined()
        val toBob = room.linkedTo(bob)
        room.pass(61.seconds)
        repeat(13) { room.pass(5.seconds) }
        room.engine.emit(CallLinkState.Failed, toBob)
        room.pass(5.seconds)
        assertEquals(1, room.sent<CallSignal.Join>().size)
    }

    @Test fun aJoinAfterAPauseIsTriedUntilItIsSent() = runTest {
        val room = Room(this).joined()
        room.service.sendFailure = KannuError.Other("offline")
        room.pass(61.seconds)
        assertEquals(GROUP, room.model.joinedGroupId)
        assertNull(room.model.error)
        assertEquals(1, room.sent<CallSignal.Join>().size)
        room.service.sendFailure = null
        room.pass(5.seconds)
        assertEquals(2, room.sent<CallSignal.Join>().size)
    }

    @Test fun aSecondJoinReplacesOnlyADeadLink() = runTest {
        val room = Room(this).joined()
        room.receive(CallSignal.Join, bob)
        room.receive(CallSignal.Join, bob)
        val link = room.engine.offered.single()
        room.engine.emit(CallLinkState.Connected, link)
        room.receive(CallSignal.Join, bob)
        assertEquals(listOf(link), room.engine.offered)
        assertTrue(room.engine.closed.isEmpty())

        room.engine.emit(CallLinkState.Failed, link)
        // Another event of the device does not reopen it.
        room.receive(CallSignal.Answer(carol, "00000000000000f1", "for carol"), bob)
        assertEquals(1, room.engine.offered.size)
        room.receive(CallSignal.Join, bob)
        assertEquals(2, room.engine.offered.size)
        assertEquals(setOf(link), room.engine.closed.toSet())
        assertEquals(listOf(CallLinkState.Connecting), room.links)

        // Nor does one that lost its packets count, before WebRTC gives it up.
        val second = room.engine.offered.last()
        room.engine.emit(CallLinkState.Connected, second)
        room.engine.emit(CallLinkState.Connecting, second)
        room.receive(CallSignal.Join, bob)
        assertEquals(3, room.engine.offered.size)
        assertEquals(setOf(link, second), room.engine.closed.toSet())
    }

    @Test fun withoutTheMicrophoneNobodyJoins() = runTest {
        val room = Room(this)
        room.engine.startFailure = KannuError.MicrophoneDenied
        room.model.join(GROUP)
        assertNull(room.model.joinedGroupId)
        assertFalse(room.model.isJoining)
        assertEquals(KannuError.MicrophoneDenied, room.model.error)
        assertTrue(room.service.sentEvents.isEmpty())
    }

    @Test fun aJoinThatCannotBeSentLeavesTheRoom() = runTest {
        val room = Room(this)
        room.service.sendFailure = KannuError.Other("offline")
        room.model.join(GROUP)
        assertNull(room.model.joinedGroupId)
        assertEquals(1, room.engine.stopCount)
        assertEquals(KannuError.Other("offline"), room.model.error)
    }
}

/**
 * One account's voice room model with its fakes. Events are delivered as the account's own
 * MarmotKit would deliver them, and everything they start has ended when [receive] returns.
 */
private class Room(private val test: TestScope, account: String = "alice") {
    val service = FakeChatService()
    val engine = FakeCallEngine()
    private val now = Instant.ofEpochSecond(1_800_000_000)

    /** The time the app did not run, which the test's own clock knows nothing of. */
    private var paused = Duration.ZERO

    // Sessions and links in a known order: the first is the device's session.
    private var nextId = if (account == "alice") 0xa0 else 0xc5
    val me = CallPeer(account, "%016x".format(nextId))
    val model = VoiceRoomModel(
        testAccount(account), service, engine, test.backgroundScope, now = { now },
        clock = { test.testScheduler.currentTime.milliseconds + paused }, makeId = { "%016x".format(nextId++) })

    val links get() = model.participants.map { it.link }
    val screens get() = model.participants.map { it.screen }

    init {
        service.setMembers(GROUP, "alice", "bob", "carol")
        test.backgroundScope.launch { model.observe() }
        test.runCurrent()
    }

    suspend fun joined(): Room {
        model.join(GROUP)
        assertEquals(GROUP, model.joinedGroupId)
        return this
    }

    /** Lets the device look at the clock once, [time] after its last look. */
    fun pass(time: Duration) {
        val look = VoiceRoomModel.Timing().pauseCheck
        paused += time - look
        test.advanceTimeBy(look)
        test.runCurrent()
    }

    /** Has a device join and its link connect, and returns the engine's name for the link. */
    fun linkedTo(peer: CallPeer): String {
        receive(CallSignal.Join, peer)
        return engine.offered.last().also {
            engine.emit(CallLinkState.Connected, it)
            test.runCurrent()
        }
    }

    fun receive(signal: CallSignal, peer: CallPeer, age: Duration = Duration.ZERO) = push(
        GroupEvent.Payload.Message(GroupMessage(
            UUID.randomUUID().toString(), peer.accountId, signal.kind, signal.content(peer.sessionId),
            emptyList(), now - age.toJavaDuration())))

    fun screen(size: ScreenSize?, link: String) {
        engine.emit(size, link)
        test.runCurrent()
    }

    fun groupChanged() = push(GroupEvent.Payload.StateChanged)

    fun groupLeft(groupId: String = GROUP) = push(GroupEvent.Payload.Left, groupId)

    private fun push(payload: GroupEvent.Payload, groupId: String = GROUP) {
        check(service.groupEvents.tryEmit(GroupEvent(me.accountId, groupId, payload)))
        test.runCurrent()
    }

    /** What this device sent of one kind, each with the session it was sent as. */
    inline fun <reified T : CallSignal> sent(): List<Pair<String, T>> = service.sentEvents
        .mapNotNull { CallSignal.parse(it.kind, it.content) }
        .mapNotNull { (session, signal) -> (signal as? T)?.let { session to it } }
}
