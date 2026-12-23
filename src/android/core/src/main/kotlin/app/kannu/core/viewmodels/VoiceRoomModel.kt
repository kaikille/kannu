package app.kannu.core.viewmodels

import android.os.SystemClock
import android.view.Surface
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallEngine
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallLinkUpdate
import app.kannu.core.calls.CallLog
import app.kannu.core.calls.CallPeer
import app.kannu.core.calls.CallScreenUpdate
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.ScreenSize
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import java.time.Instant
import java.util.UUID
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlin.time.toKotlinDuration
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

/**
 * The voice rooms of one account on this device: the room it is in, its links to the other devices
 * there, and who was seen in the rooms it is not in. src/docs/design.md has the rules as the spec
 * every platform follows. It lives as long as the account is signed in, so a call goes on whatever
 * is on screen.
 */
class VoiceRoomModel(
    val account: Account,
    private val service: ChatService,
    private val engine: CallEngine,
    private val scope: CoroutineScope,
    private val timing: Timing = Timing(),
    private val now: () -> Instant = Instant::now,
    /** Goes on while the phone sleeps and is never set. */
    clock: () -> Duration = { SystemClock.elapsedRealtime().milliseconds },
    private val makeId: () -> String = CallSignal::randomId,
) {
    data class Participant(
        val id: CallPeer,
        /** Null when the group's member list has no name for the account. */
        val name: String?,
        val isOwnAccount: Boolean,
        /** Null for a device seen in a room this device is not in. */
        val link: CallLinkState?,
        /** The size of its screen's pictures, or null when it shares none. */
        val screen: ScreenSize? = null,
    )

    data class Timing(
        /**
         * A join, an offer or an answer older or newer than this by its sender's clock is not acted
         * on.
         */
        val maxEventAge: Duration = 60.seconds,
        /** A link that has not connected within this time has failed. */
        val connectTimeout: Duration = 30.seconds,
        /** A leave waits this long for its event to be sent. */
        val leaveTimeout: Duration = 10.seconds,
        /** How often a device in the room checks whether the app was paused. */
        val pauseCheck: Duration = 5.seconds,
        /** A screen that filled the display fills it again when it is back within this time. */
        val fullScreenGap: Duration = 10.seconds,
    )

    var joinedGroupId: String? by mutableStateOf(null)
        private set
    var isJoining by mutableStateOf(false)
        private set

    /** True while the others are being told that this device left. */
    val isLeaving: Boolean get() = leavesUnderWay > 0
    var isMuted by mutableStateOf(false)
        private set
    var audioState by mutableStateOf(CallAudioState.Working)
        private set

    /** The other devices in the joined room. */
    var participants: List<Participant> by mutableStateOf(emptyList())
        private set

    /** The device whose screen is shown: the first in the list that shares one. */
    val shownSharer: Participant? get() = participants.firstOrNull { it.screen != null }

    /** Whether the person wants the shown screen on the whole display. */
    var isScreenFull by mutableStateOf(false)

    /**
     * By group, the devices seen joining a room this device is not in. Only a hint: a device that
     * dropped out without leaving stays listed.
     */
    var seen: Map<String, List<Participant>> by mutableStateOf(emptyMap())
        private set
    var error: KannuError? by mutableStateOf(null)

    private enum class LinkPhase { Offering, Answering, Established }

    /** What the two devices call the link in their events is [id], which the offering device picked. */
    private class Link(val id: String, var phase: LinkPhase) {
        /**
         * What the engine calls it. Never taken from an event, so no member can aim at another
         * member's link.
         */
        val engineId: String = UUID.randomUUID().toString()
        var state = CallLinkState.Connecting
        var hasConnected = false
        var screen: ScreenSize? = null

        /** Whether it carries sound or is being opened. One that lost its packets does not count. */
        val isAlive: Boolean
            get() = state == CallLinkState.Connected || (state == CallLinkState.Connecting && !hasConnected)
    }

    private var leavesUnderWay by mutableIntStateOf(0)

    /** True once the person wants out of the room whose join is under way. */
    private var isJoinUnwanted = false
    private var session: String? = null
    private var fullScreenEnd: Job? = null
    private val pauseWatch = PauseWatch(scope, timing.pauseCheck, timing.maxEventAge, clock)
    private val ownSessions = mutableSetOf<String>()
    private val links = mutableMapOf<CallPeer, Link>()
    private val hints = mutableMapOf<String, Set<CallPeer>>()

    /** Devices that said they left. A join of theirs that arrives late is not acted on. */
    private val gone = mutableSetOf<CallPeer>()
    private val members = mutableMapOf<String, Map<String, GroupMember>>()

    /** Follows the groups' events and the engine until the account signs out. */
    suspend fun observe() = coroutineScope {
        launch { service.groupEvents.collect(::handle) }
        launch { engine.updates.collect(::apply) }
        launch { engine.screenUpdates.collect(::apply) }
        launch { engine.audioState.collect { audioState = it } }
        Unit
    }

    suspend fun join(groupId: String) {
        if (isJoining || joinedGroupId == groupId) return
        isJoining = true
        isJoinUnwanted = false
        val sessionId = makeId()
        try {
            leaveRoom()
            members[groupId] = memberList(groupId)
            if (isJoinUnwanted) return
            engine.start()
            if (isJoinUnwanted) return engine.stop()
            ownSessions += sessionId
            session = sessionId
            joinedGroupId = groupId
            hints -= groupId
            publish()
            pauseWatch.start(::rejoin)
        } catch (error: KannuError) {
            CallLog.note { "join failed before sending: $error" }
            if (!isJoinUnwanted) this.error = error
            return
        } finally {
            isJoining = false
        }
        try {
            send(CallSignal.Join, sessionId, groupId)
        } catch (error: KannuError) {
            if (session != sessionId) return
            leaveRoom()
            this.error = error
        }
    }

    /** Leaves the room, or ends a join that is under way. */
    suspend fun leave() {
        isJoinUnwanted = true
        leaveRoom()
    }

    private suspend fun leaveRoom() {
        val groupId = joinedGroupId ?: return
        val sessionId = session ?: return
        val connected = links.filterValues { it.state == CallLinkState.Connected }.keys.toSet()
        leavesUnderWay += 1
        try {
            endRoom()
            hints[groupId] = connected
            publish()
            engine.stop()
            val sending = scope.launch {
                try {
                    send(CallSignal.Leave, sessionId, groupId)
                } catch (_: KannuError) {
                    // The others see the link fail.
                }
            }
            withTimeoutOrNull(timing.leaveTimeout) { sending.join() }
        } finally {
            leavesUnderWay -= 1
        }
    }

    /** Says the join again after a pause, unless every link lives, and answers whether it did. */
    private suspend fun rejoin(): Boolean {
        val groupId = joinedGroupId ?: return false
        val session = session ?: return false
        if (links.isNotEmpty() && links.values.all { it.isAlive }) return false
        return try {
            send(CallSignal.Join, session, groupId)
            true
        } catch (_: KannuError) {
            false
        }
    }

    suspend fun setMuted(isMuted: Boolean) {
        if (joinedGroupId == null) return
        this.isMuted = isMuted
        engine.setMuted(isMuted)
    }

    /**
     * Draws the device's screen on [surface] until the result is closed, which comes before the
     * surface goes.
     */
    fun show(sharer: CallPeer, surface: Surface) =
        ScreenDrawing { links[sharer]?.let { engine.show(it.engineId, surface) } }

    // Events from the group

    private suspend fun handle(event: GroupEvent) {
        if (event.accountId != account.id) return
        val groupId = event.groupId
        when (val payload = event.payload) {
            GroupEvent.Payload.Joined, GroupEvent.Payload.StateChanged -> {
                if (groupId !in members) return
                members[groupId] = memberListOrNull(groupId) ?: return
                dropNonMembers(groupId)
            }
            GroupEvent.Payload.Left -> {
                val wasInRoom = groupId == joinedGroupId
                members -= groupId
                hints -= groupId
                if (wasInRoom) endRoom()
                publish()
                // Nothing this device sends would reach the group any more.
                if (wasInRoom) {
                    engine.stop()
                    CallLog.note { "the room ended: this device is in the group no more" }
                }
            }
            is GroupEvent.Payload.Message -> {
                val message = payload.message
                val (sessionId, signal) = CallSignal.parse(message.kind, message.content) ?: return
                val peer = CallPeer(message.senderId, sessionId)
                // MarmotKit may hand a device its own events back.
                if (peer.accountId == account.id && sessionId in ownSessions) return
                CallLog.note { "got ${signal.kind} from ${peer.short}/$sessionId, ${age(message.sentAt)} old" }
                if (!isMember(peer.accountId, groupId)) {
                    CallLog.note { "dropped: ${peer.short} is not a member" }
                    return
                }
                receive(signal, peer, groupId, message.sentAt)
            }
        }
    }

    private fun receive(signal: CallSignal, peer: CallPeer, groupId: String, sentAt: Instant) {
        if (signal == CallSignal.Leave) {
            gone += peer
            hints[groupId]?.let { hints[groupId] = it - peer }
            if (groupId == joinedGroupId) closeLink(peer)
            publish()
            return
        }
        if (age(sentAt).absoluteValue > timing.maxEventAge || peer in gone) {
            CallLog.note { "dropped: too old, or its sender has left" }
            return
        }
        val session = session
        if (groupId != joinedGroupId || session == null) {
            hints[groupId] = hints[groupId].orEmpty() + peer
            publish()
            return
        }
        val me = CallPeer(account.id, session)
        when (signal) {
            is CallSignal.Offer -> if (signal.to == me) receiveOffer(signal, peer, me)
            is CallSignal.Answer -> if (signal.to == me) receiveAnswer(signal, peer)
            else -> {}
        }
        // A device says its join again when the app was paused and lost a link.
        if (signal == CallSignal.Join && links[peer]?.isAlive == false) closeLink(peer)
        // Any fresh event shows its sender is in the room, also when its join never arrived.
        if (peer !in links) startOffer(peer)
    }

    private fun startOffer(peer: CallPeer) {
        val link = Link(makeId(), LinkPhase.Offering)
        open(link, peer)
        negotiate(link, peer) { CallSignal.Offer(peer, link.id, engine.offer(link.engineId)) }
    }

    private fun receiveOffer(offer: CallSignal.Offer, peer: CallPeer, me: CallPeer) {
        links[peer]?.let { existing ->
            if (existing.id == offer.link) return
            // Both devices offered. The offer of the lower one stands while it can still be answered.
            if (existing.phase == LinkPhase.Offering && existing.state != CallLinkState.Failed && me < peer) return
            closeLink(peer)
        }
        val link = Link(offer.link, LinkPhase.Answering)
        open(link, peer)
        negotiate(link, peer) { CallSignal.Answer(peer, link.id, engine.answer(link.engineId, offer.sdp)) }
    }

    private fun receiveAnswer(answer: CallSignal.Answer, peer: CallPeer) {
        val link = links[peer] ?: return
        if (link.id != answer.link || link.phase != LinkPhase.Offering) return
        link.phase = LinkPhase.Established
        scope.launch {
            try {
                engine.accept(answer.sdp, link.engineId)
            } catch (error: KannuError) {
                CallLog.note { "link to ${peer.short} refused its answer: $error" }
                fail(link, peer)
            }
        }
    }

    private fun open(link: Link, peer: CallPeer) {
        links[peer] = link
        publish()
        scope.launch {
            delay(timing.connectTimeout)
            if (links[peer] === link && !link.hasConnected) fail(link, peer)
        }
    }

    /**
     * Asks the engine for the link's description and sends it, unless the link was closed or
     * replaced while the engine gathered its candidates.
     */
    private fun negotiate(link: Link, peer: CallPeer, describe: suspend () -> CallSignal) {
        val groupId = joinedGroupId ?: return
        val session = session ?: return
        scope.launch {
            try {
                val signal = describe()
                if (links[peer] !== link) return@launch
                send(signal, session, groupId)
                if (link.phase == LinkPhase.Answering) link.phase = LinkPhase.Established
            } catch (error: KannuError) {
                CallLog.note { "link to ${peer.short} failed while negotiating: $error" }
                fail(link, peer)
            }
        }
    }

    // Links

    private fun apply(update: CallLinkUpdate) {
        val (peer, link) = links.entries.firstOrNull { it.value.engineId == update.link } ?: return
        if (link.state == CallLinkState.Failed) return
        if (update.state == CallLinkState.Failed) return fail(link, peer)
        link.state = update.state
        CallLog.note { "link to ${peer.short} is ${update.state}" }
        if (update.state == CallLinkState.Connected) link.hasConnected = true
        publish()
    }

    private fun apply(update: CallScreenUpdate) {
        val (peer, link) = links.entries.firstOrNull { it.value.engineId == update.link } ?: return
        if (link.state == CallLinkState.Failed) return
        if ((link.screen == null) != (update.size == null)) {
            CallLog.note { "the screen of ${peer.short} is ${if (update.size == null) "off" else "on"}" }
        }
        link.screen = update.size
        publish()
    }

    private fun fail(link: Link, peer: CallPeer) {
        if (links[peer] !== link) return
        link.state = CallLinkState.Failed
        link.screen = null
        CallLog.note { "link to ${peer.short} failed" }
        publish()
        scope.launch { engine.close(link.engineId) }
    }

    private fun closeLink(peer: CallPeer) {
        val link = links.remove(peer) ?: return
        scope.launch { engine.close(link.engineId) }
    }

    private fun endRoom() {
        pauseWatch.stop()
        joinedGroupId = null
        session = null
        links.clear()
        isMuted = false
        isScreenFull = false
    }

    // Members

    private suspend fun memberList(groupId: String): Map<String, GroupMember> =
        service.members(groupId, account).associateBy { it.id }

    private suspend fun memberListOrNull(groupId: String): Map<String, GroupMember>? = try {
        memberList(groupId)
    } catch (error: KannuError) {
        CallLog.note { "the members could not be read: $error" }
        null
    }

    private suspend fun isMember(accountId: String, groupId: String): Boolean {
        if (members[groupId]?.containsKey(accountId) == true) return true
        val list = memberListOrNull(groupId) ?: return false
        members[groupId] = list
        return accountId in list
    }

    private suspend fun dropNonMembers(groupId: String) {
        val current = members[groupId] ?: return
        hints[groupId]?.let { peers -> hints[groupId] = peers.filterTo(mutableSetOf()) { it.accountId in current } }
        if (groupId == joinedGroupId) {
            if (account.id !in current) {
                // Removed from the group: nothing this device sends would reach it any more.
                endRoom()
                engine.stop()
            } else {
                links.keys.filter { it.accountId !in current }.forEach(::closeLink)
            }
        }
        publish()
    }

    // Helpers

    private suspend fun send(signal: CallSignal, session: String, groupId: String) {
        val content = signal.content(session)
        try {
            service.sendGroupEvent(signal.kind, content, tags = emptyList(), groupId, account)
            CallLog.note { "sent ${signal.kind} as $session, ${content.length} characters" }
        } catch (error: KannuError) {
            CallLog.note { "sending ${signal.kind} failed: $error" }
            throw error
        }
    }

    private fun publish() {
        participants = links.map { (peer, link) -> participant(peer, joinedGroupId, link.state, link.screen) }
            .sortedWith(inOrder)
        seen = hints.filterValues { it.isNotEmpty() }.mapValues { (groupId, peers) ->
            peers.map { participant(it, groupId, link = null) }.sortedWith(inOrder)
        }
        if (shownSharer != null) {
            fullScreenEnd?.cancel()
            fullScreenEnd = null
        } else if (isScreenFull && fullScreenEnd == null) fullScreenEnd = scope.launch {
            delay(timing.fullScreenGap)
            isScreenFull = false
            fullScreenEnd = null
        }
    }

    private fun participant(
        peer: CallPeer, groupId: String?, link: CallLinkState?, screen: ScreenSize? = null,
    ) = Participant(
        peer, members[groupId]?.get(peer.accountId)?.displayName, isOwnAccount = peer.accountId == account.id, link,
        screen)

    private fun age(sentAt: Instant): Duration = java.time.Duration.between(sentAt, now()).toKotlinDuration()

    private val CallPeer.short get() = accountId.take(8)

    private companion object {
        val inOrder = compareBy<Participant>({ it.name.orEmpty() }, { it.id })
    }
}

/** A screen on a surface, as long as it is not closed. */
class ScreenDrawing(private val draw: () -> AutoCloseable?) : AutoCloseable {
    private var drawing = draw()

    /**
     * For a surface that has another size: in the emulator WebRTC goes on drawing at the size it
     * had first.
     */
    fun redraw() {
        drawing?.close()
        drawing = draw()
    }

    override fun close() {
        drawing?.close()
        drawing = null
    }
}
