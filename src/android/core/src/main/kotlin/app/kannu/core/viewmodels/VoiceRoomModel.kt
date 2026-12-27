package app.kannu.core.viewmodels

import android.os.SystemClock
import android.view.Surface
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallChime
import app.kannu.core.calls.CallChoices
import app.kannu.core.calls.CallDevice
import app.kannu.core.calls.CallDevices
import app.kannu.core.calls.CallEngine
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallLinkUpdate
import app.kannu.core.calls.CallLog
import app.kannu.core.calls.CallPeer
import app.kannu.core.calls.CallScreenUpdate
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.KeptCallChoices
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
import kotlin.time.Duration.Companion.minutes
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
    private val choices: KeptCallChoices = KeptCallChoices(scope),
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
        /**
         * Whether the link was connected before in this stay, is not now, and may come back by
         * itself: it is being opened anew, or it failed and this device still says its join for it.
         */
        val isConnectingAgain: Boolean = false,
        val isSpeaking: Boolean = false,
        /** Whether the device sends no sound. One that sends silence is not told from a quiet person. */
        val isMuted: Boolean = false,
        /** Whether the device said that its person hears nobody. */
        val isDeafened: Boolean = false,
        /** How loud this device plays them, in percent. */
        val volume: Int = CallChoices.NORMAL_VOLUME,
    )

    /** How a call is, over all the other devices in its room, by the first of the spec's rows that is true. */
    enum class Connection { Alone, Connecting, Connected, ConnectingAgain, Incomplete }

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
        /**
         * How often a device in the room checks whether the app was paused, and whether a link that
         * failed calls for a join.
         */
        val pauseCheck: Duration = 5.seconds,
        /**
         * A device says its join again this long after a link that was connected failed, and then
         * this long after each such join while the link is still failed.
         */
        val joinAgainAfter: List<Duration> = listOf(1.seconds, 10.seconds, 30.seconds, 90.seconds),
        /** A link that was connected for this long has all those joins again when it fails. */
        val linkHolds: Duration = 60.seconds,
        /** How often a device in the room looks who is speaking and who is muted. */
        val soundCheck: Duration = 200.milliseconds,
        /** How long a person counts as speaking after the last loud look. */
        val speechHolds: Duration = 800.milliseconds,
        /** A link that lives and brought no sound packet for this long is a muted person's. */
        val mutedAfter: Duration = 1.seconds,
        /** Several who come, or go, within this time are one chime. */
        val chimesApart: Duration = 1.seconds,
        /** A device in the room says so when it has sent the room nothing for this long. */
        val hereEvery: Duration = 5.minutes,
        /** It says so this long after a switch of its hearing, once for all the switches meanwhile. */
        val hereGathers: Duration = 1.seconds,
        /** Outside the room a device stays on record this long after its newest event. */
        val recordHolds: Duration = 12.minutes,
        /** How often the record is looked through for those whose time is up. */
        val recordCheck: Duration = 30.seconds,
        /** A screen that filled the display fills it again when it is back within this time. */
        val fullScreenGap: Duration = 10.seconds,
    )

    var joinedGroupId: String? by mutableStateOf(null)
        private set
    var isJoining by mutableStateOf(false)
        private set

    /** True while the others are being told that this device left. */
    val isLeaving: Boolean get() = leavesUnderWay > 0

    /** What the person chose for every room, in a room or not. */
    val isMuted: Boolean get() = choices.value.isMuted
    val isDeafened: Boolean get() = choices.value.isDeafened
    val hasChimes: Boolean get() = choices.value.hasChimes

    /** Whether the person at this device speaks, as the others hear it. */
    var isSpeaking by mutableStateOf(false)
        private set
    var audioState by mutableStateOf(CallAudioState.Working)
        private set

    /** The other devices in the joined room. */
    var participants: List<Participant> by mutableStateOf(emptyList())
        private set

    val connection: Connection by derivedStateOf {
        when {
            participants.isEmpty() -> Connection.Alone
            participants.any { it.isConnectingAgain } -> Connection.ConnectingAgain
            participants.any { it.link == CallLinkState.Connecting } -> Connection.Connecting
            participants.any { it.link == CallLinkState.Failed } -> Connection.Incomplete
            else -> Connection.Connected
        }
    }

    /** What the call can go over, and what it goes over. */
    var devices by mutableStateOf(CallDevices())
        private set

    /** The device whose screen is shown: the first in the list that shares one. */
    val shownSharer: Participant? get() = participants.firstOrNull { it.screen != null }

    /** Whether the person wants the shown screen on the whole display. */
    var isScreenFull by mutableStateOf(false)

    /**
     * By group, the devices seen in a room this device is not in. Only a hint: a device that dropped
     * out without leaving stays listed for [Timing.recordHolds].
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

        /** Whether this device offered it. Set as the link is made, and the phase then moves on. */
        val isOwn = phase == LinkPhase.Offering
        var state = CallLinkState.Connecting
        var hasConnected = false

        /** When the other device sent the answer that the link took, by that device's clock. */
        var answeredAt: Instant? = null
        var screen: ScreenSize? = null

        /** Null while it is not connected. */
        var sound: SoundWatch? = null

        /** Whether it carries sound or is being opened. One that lost its packets does not count. */
        val isAlive: Boolean
            get() = state == CallLinkState.Connected || (state == CallLinkState.Connecting && !hasConnected)
    }

    /** A device whose link was connected in this stay. Times are the clock's. */
    private class Reached(var connectedAt: Duration) {
        /** The joins said for its failed link since a link to it last held. */
        var joins = 0

        /** When the next one is due, or after the last when it is given up. Null once it is. */
        var due: Duration? = null
    }

    private var leavesUnderWay by mutableIntStateOf(0)

    /** True once the person wants out of the room whose join is under way. */
    private var isJoinUnwanted = false
    private var session: String? = null
    private var fullScreenEnd: Job? = null
    private val pauseWatch = PauseWatch(timing.maxEventAge, clock)
    private val chimes = Chimes(timing.chimesApart)
    private var watches: List<Job> = emptyList()
    private var recordWatch: Job? = null
    private val ownSessions = mutableSetOf<String>()
    private val links = mutableMapOf<CallPeer, Link>()
    private val reached = mutableMapOf<CallPeer, Reached>()
    private var isJoiningAgain = false
    private var ownSpeech: SpeechWatch? = null

    /** What each device in the room said last of its hearing. */
    private val heard = mutableMapOf<CallPeer, CallSignal.Here>()

    /** The last number given in this stay, and when the device last sent the room something. */
    private var hereNumber = 0L
    private var saidAt = Duration.ZERO

    /** Whether a `here` waits for more switches, is on its way, or has yet to go. */
    private var isGatheringHere = false
    private var isSayingHere = false
    private var isHereOwed = false

    /** By group, when the newest event of each device on record was sent. */
    private val hints = mutableMapOf<String, Map<CallPeer, Instant>>()

    /** Devices that said they left. A join of theirs that arrives late is not acted on. */
    private val gone = mutableSetOf<CallPeer>()
    private val members = mutableMapOf<String, Map<String, GroupMember>>()

    /** Follows the groups' events and the engine until the account signs out. */
    suspend fun observe() = coroutineScope {
        launch { service.groupEvents.collect(::handle) }
        launch { engine.updates.collect(::apply) }
        launch { engine.screenUpdates.collect(::apply) }
        launch { engine.audioState.collect { audioState = it } }
        launch { engine.devices.collect { devices = it } }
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
            // Before any link, so that nobody hears a muted person.
            syncChoices()
            if (isJoinUnwanted) return engine.stop()
            ownSessions += sessionId
            session = sessionId
            joinedGroupId = groupId
            chimes.start(now(), hints[groupId]?.keys.orEmpty())
            hints -= groupId
            publish()
            pauseWatch.start()
            saidAt = pauseWatch.now()
            watches = listOf(scope.launch { watchLinks() }, scope.launch { watchSounds() })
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
            connected.forEach { record(it, groupId, now()) }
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

    // What the person chooses

    fun setMuted(isMuted: Boolean) = choose { it.withMuted(isMuted) }

    fun setDeafened(isDeafened: Boolean) = choose { it.copy(isDeafened = isDeafened) }

    fun setChimes(hasChimes: Boolean) = choose { it.copy(hasChimes = hasChimes) }

    fun setVolume(accountId: String, percent: Int) = choose { it.withVolume(accountId, percent) }

    /** Null has Kannu find the device again. */
    suspend fun pick(device: CallDevice?) = engine.pick(device)

    private fun choose(change: (CallChoices) -> CallChoices) {
        val before = choices.value
        choices.change(change)
        val chosen = choices.value
        if (session == null && !isJoining) return
        if (chosen.isMicrophoneClosed != before.isMicrophoneClosed || chosen.isDeafened != before.isDeafened) {
            scope.launch { syncChoices() }
        }
        if (chosen.isMicrophoneClosed) {
            isSpeaking = false
            ownSpeech = null
        }
        if (chosen.isDeafened != before.isDeafened) oweHere()
        if (chosen.volumes != before.volumes) {
            for ((peer, link) in links) {
                val percent = chosen.volume(peer.accountId)
                if (percent != before.volume(peer.accountId)) {
                    scope.launch { engine.setVolume(percent, link.engineId) }
                }
            }
            publish()
        }
    }

    /** Has the engine follow the newest choices. */
    private suspend fun syncChoices() {
        engine.setMuted(choices.value.isMicrophoneClosed)
        engine.setSilenced(choices.value.isDeafened)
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
            if (groupId == joinedGroupId) part(peer)
            publish()
            return
        }
        val session = session.takeIf { groupId == joinedGroupId }
        val oldest = if (session != null) timing.maxEventAge else timing.recordHolds
        if (age(sentAt) !in -timing.maxEventAge..oldest || peer in gone) {
            CallLog.note { "dropped: too old, or its sender has left" }
            return
        }
        if (session == null) {
            record(peer, groupId, sentAt)
            publish()
            return
        }
        val me = CallPeer(account.id, session)
        when (signal) {
            is CallSignal.Offer -> if (signal.to == me) receiveOffer(signal, sentAt, peer, me)
            is CallSignal.Answer -> if (signal.to == me) receiveAnswer(signal, sentAt, peer)
            is CallSignal.Here -> {
                if (signal.number > (heard[peer]?.number ?: 0)) heard[peer] = signal
                publish()
            }
            CallSignal.Join -> {
                chimes.joined(peer, sentAt)
                // A device says its join again when it lost a link.
                if (links[peer]?.isAlive == false) closeLink(peer)
            }
            CallSignal.Leave -> {}
        }
        // Any fresh event shows its sender is in the room, also when its join never arrived.
        if (peer !in links) startOffer(peer)
    }

    private fun startOffer(peer: CallPeer) {
        val link = Link(makeId(), LinkPhase.Offering)
        open(link, peer)
        negotiate(link, peer) { CallSignal.Offer(peer, link.id, engine.offer(link.engineId)) }
    }

    private fun receiveOffer(offer: CallSignal.Offer, sentAt: Instant, peer: CallPeer, me: CallPeer) {
        links[peer]?.let { existing ->
            if (existing.id == offer.link) return
            // Both devices offered. The link of the lower one's offer stands while it lives: a relay may
            // hand over the offer that the other gave up after its answer. One sent after the answer is
            // for a new link: the other lost its end, and this one may read as connected for a while.
            val stands = existing.isOwn && existing.isAlive && me < peer
            if (stands && sentAt <= (existing.answeredAt ?: Instant.MAX)) return
            closeLink(peer)
        }
        val link = Link(offer.link, LinkPhase.Answering)
        open(link, peer)
        negotiate(link, peer) { CallSignal.Answer(peer, link.id, engine.answer(link.engineId, offer.sdp)) }
    }

    private fun receiveAnswer(answer: CallSignal.Answer, sentAt: Instant, peer: CallPeer) {
        val link = links[peer] ?: return
        if (link.id != answer.link || link.phase != LinkPhase.Offering) return
        link.phase = LinkPhase.Established
        link.answeredAt = sentAt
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
                engine.setVolume(choices.value.volume(peer.accountId), link.engineId)
                send(signal, session, groupId)
                // The other device may have joined after this one was deafened.
                if (this@VoiceRoomModel.session == session && isDeafened) oweHere()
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
        if (update.state != CallLinkState.Connected) link.sound = null
        else if (link.sound == null) link.sound = SoundWatch(looksIn(timing.speechHolds), looksIn(timing.mutedAfter))
        if (update.state == CallLinkState.Connected && !link.hasConnected) {
            link.hasConnected = true
            val time = pauseWatch.now()
            reached.getOrPut(peer) { Reached(time) }.connectedAt = time
            play(chimes.connected(peer, time))
        }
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
        if (links[peer] !== link || link.state == CallLinkState.Failed) return
        link.state = CallLinkState.Failed
        link.screen = null
        link.sound = null
        CallLog.note { "link to ${peer.short} failed" }
        reached[peer]?.let { device ->
            val time = pauseWatch.now()
            if (link.hasConnected && time - device.connectedAt >= timing.linkHolds) device.joins = 0
            val wait = timing.joinAgainAfter.getOrNull(device.joins)
            device.due = wait?.let { time + it }
            if (device.joins == 0) scope.launch {
                val session = session
                delay(timing.joinAgainAfter.first())
                if (session == this@VoiceRoomModel.session) joinAgain()
            }
        }
        publish()
        scope.launch { engine.close(link.engineId) }
    }

    private fun closeLink(peer: CallPeer) {
        val link = links.remove(peer) ?: return
        scope.launch { engine.close(link.engineId) }
    }

    /** Closes the link to a device that is in the room no more. */
    private fun part(peer: CallPeer) {
        play(chimes.left(peer, pauseWatch.now()))
        closeLink(peer)
        heard -= peer
        reached -= peer
    }

    private fun play(chime: CallChime?) {
        if (chime != null && hasChimes && !isDeafened) scope.launch { engine.play(chime) }
    }

    private fun endRoom() {
        watches.forEach(Job::cancel)
        watches = emptyList()
        joinedGroupId = null
        session = null
        links.clear()
        reached.clear()
        heard.clear()
        hereNumber = 0
        isGatheringHere = false
        isSayingHere = false
        isHereOwed = false
        isJoiningAgain = false
        isSpeaking = false
        ownSpeech = null
        isScreenFull = false
    }

    // A link that is lost

    private suspend fun watchLinks(): Nothing {
        while (true) {
            delay(timing.pauseCheck)
            joinAgain()
            sayHereWhenDue()
        }
    }

    /** Says the join again after a pause, unless every link lives, and for a link that failed. */
    private suspend fun joinAgain() {
        val session = session ?: return
        val groupId = joinedGroupId ?: return
        val eachLives = links.isNotEmpty() && links.values.all { it.isAlive }
        val isAfterPause = pauseWatch.look() && !eachLives
        if (isJoiningAgain || isJoining || (!isAfterPause && lost().isEmpty())) return
        isJoiningAgain = true
        try {
            val isConnected = isAfterPause || hasRelay()
            if (this.session != session) return
            if (!isConnected) {
                // Without a relay nobody hears a join, so none is counted.
                lost().forEach {
                    it.joins = 0
                    it.due = pauseWatch.now()
                }
                publish()
                return
            }
            if (!isAfterPause && !isJoinDue()) return
            countJoin()
            send(CallSignal.Join, session, groupId)
            if (this.session == session && isAfterPause) pauseWatch.answer()
        } catch (_: KannuError) {
            // The next look tries again.
        } finally {
            if (this.session == session) isJoiningAgain = false
        }
    }

    private suspend fun hasRelay(): Boolean = try {
        service.isConnected()
    } catch (_: KannuError) {
        // MarmotKit could not tell, which says nothing of the relays.
        true
    }

    /** The devices whose link was connected and failed. */
    private fun lost(): List<Reached> =
        reached.filterKeys { links[it]?.state == CallLinkState.Failed }.values.toList()

    private fun isJoinDue(): Boolean {
        val time = pauseWatch.now()
        val due = lost().filter { device -> device.due?.let { time >= it } == true }
        val givenUp = due.filter { it.joins >= timing.joinAgainAfter.size }
        givenUp.forEach { it.due = null }
        if (givenUp.isNotEmpty()) publish()
        return due.size > givenUp.size
    }

    /** The join that is about to be sent reaches every device, so it counts for each that is lost. */
    private fun countJoin() {
        val waits = timing.joinAgainAfter
        for (device in lost()) {
            device.joins = minOf(device.joins + 1, waits.size)
            device.due = pauseWatch.now() + (waits.getOrNull(device.joins) ?: timing.connectTimeout)
        }
        publish()
    }

    // Who speaks and who is muted

    private suspend fun watchSounds(): Nothing {
        while (true) {
            delay(timing.soundCheck)
            lookAtSounds()
        }
    }

    private suspend fun lookAtSounds() {
        val connected = links.filterValues { it.sound != null }.toMap()
        if (connected.isEmpty()) return showOwnSpeech(null)
        var hasChanged = false
        for ((peer, link) in connected) {
            val sound = engine.sound(link.engineId) ?: continue
            val watch = link.sound?.takeIf { links[peer] === link } ?: continue
            val before = watch.isSpeaking to watch.isMuted
            watch.look(sound)
            hasChanged = hasChanged || before != watch.isSpeaking to watch.isMuted
        }
        showOwnSpeech(engine.ownLoudness())
        if (hasChanged) publish()
    }

    private fun showOwnSpeech(loudness: Int?) {
        if (choices.value.isMicrophoneClosed) return
        val watch = ownSpeech ?: SpeechWatch(looksIn(timing.speechHolds)).also { ownSpeech = it }
        watch.look(loudness)
        isSpeaking = watch.isSpeaking
    }

    private fun looksIn(time: Duration): Int = (time / timing.soundCheck).toInt()

    // What this device says of itself

    /** Has the device tell the room of its hearing a moment from now. */
    private fun oweHere() {
        val session = session ?: return
        if (isGatheringHere) return
        isGatheringHere = true
        scope.launch {
            delay(timing.hereGathers)
            if (this@VoiceRoomModel.session != session) return@launch
            isGatheringHere = false
            sayHere(session)
        }
    }

    /** Says so when one is owed, or when the device has long said nothing. */
    private fun sayHereWhenDue() {
        val session = session ?: return
        if (!isSayingHere && (isHereOwed || pauseWatch.now() - saidAt >= timing.hereEvery)) sayHere(session)
    }

    /** Says that the device is in the room, and whether it is deafened, or once the one on its way has gone. */
    private fun sayHere(session: String) {
        isHereOwed = isSayingHere
        if (isSayingHere) return
        val groupId = joinedGroupId ?: return
        isSayingHere = true
        val here = CallSignal.Here(isDeafened, ++hereNumber)
        scope.launch {
            val isSent = hasRelay() && try {
                send(here, session, groupId)
                true
            } catch (_: KannuError) {
                false
            }
            if (this@VoiceRoomModel.session != session) return@launch
            isSayingHere = false
            if (!isSent) isHereOwed = true else if (isHereOwed) sayHere(session)
        }
    }

    // Who is in the rooms this device is not in

    /** Puts a device on record in a room. */
    private fun record(peer: CallPeer, groupId: String, sentAt: Instant) {
        val known = hints[groupId].orEmpty()
        hints[groupId] = known + (peer to maxOf(known[peer] ?: sentAt, sentAt))
        if (recordWatch == null) recordWatch = scope.launch {
            while (hints.isNotEmpty()) {
                delay(timing.recordCheck)
                publish()
            }
            recordWatch = null
        }
    }

    /** Takes those off the record whose time is up. */
    private fun trimRecord() {
        for ((groupId, peers) in hints.toMap()) {
            val left = peers.filterValues { age(it) <= timing.recordHolds }
            if (left.isEmpty()) hints -= groupId else hints[groupId] = left
        }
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
        hints[groupId]?.let { peers -> hints[groupId] = peers.filterKeys { it.accountId in current } }
        if (groupId == joinedGroupId) {
            if (account.id !in current) {
                // Removed from the group: nothing this device sends would reach it any more.
                endRoom()
                engine.stop()
            } else {
                links.keys.filter { it.accountId !in current }.forEach(::part)
            }
        }
        publish()
    }

    // Helpers

    private suspend fun send(signal: CallSignal, session: String, groupId: String) {
        val content = signal.content(session)
        try {
            service.sendGroupEvent(signal.kind, content, tags = emptyList(), groupId, account)
            if (session == this.session) saidAt = pauseWatch.now()
            CallLog.note { "sent ${signal.kind} as $session, ${content.length} characters" }
        } catch (error: KannuError) {
            CallLog.note { "sending ${signal.kind} failed: $error" }
            throw error
        }
    }

    private fun publish() {
        trimRecord()
        participants = links.map { (peer, link) ->
            participant(peer, joinedGroupId, link.state).copy(
                screen = link.screen,
                isConnectingAgain = reached[peer]?.let { device ->
                    link.state == CallLinkState.Connecting || (link.state == CallLinkState.Failed && device.due != null)
                } == true,
                isSpeaking = link.sound?.isSpeaking == true, isMuted = link.sound?.isMuted == true,
                isDeafened = heard[peer]?.isDeafened == true, volume = choices.value.volume(peer.accountId),
            )
        }.sortedWith(inOrder)
        seen = hints.mapValues { (groupId, peers) ->
            peers.keys.map { participant(it, groupId, link = null) }.sortedWith(inOrder)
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

    private fun participant(peer: CallPeer, groupId: String?, link: CallLinkState?) = Participant(
        peer, members[groupId]?.get(peer.accountId)?.displayName, isOwnAccount = peer.accountId == account.id, link)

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
