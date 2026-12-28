package app.kannu.core.location

import app.kannu.core.calls.CallLog
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupRoster
import kotlin.coroutines.CoroutineContext
import kotlin.math.min
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.job
import kotlinx.coroutines.joinAll
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

/**
 * The location shares in one account's groups: who shares now and where they are, and the shares this
 * device runs. src/docs/map.md has the rules, which every platform implements alike.
 *
 * All of it runs on [context], one step at a time, so what stands between two suspension points is
 * done as a whole. A call that changes something runs to its end also when its caller goes away.
 */
class LocationShares private constructor(
    private val account: Account,
    private val service: ChatService,
    private val transport: PositionTransport,
    private val store: LocationShareStore,
    private val context: CoroutineContext,
    private val now: () -> Long,
    kept: List<OwnLocationShare>,
) {
    /** A member whose location share counts now. */
    data class Sharer(
        val accountId: String,
        /** The share's end in seconds since 1970. Null for one that runs until the person stops it. */
        val until: Long?,
        /** When its last 4840 was sent, in seconds since 1970. */
        val announcedAt: Long,
        /** Null before the first position, after the closing event and for one a day old. */
        val position: Position? = null,
        /** How old the position is, in seconds. */
        val age: Long = 0,
    )

    /** A share this device runs. */
    data class Own(
        val groupId: String,
        val until: Long?,
        /**
         * Whether no relay of the group answered at the last send, so that the others get no position.
         * Over with the first send that one answers, which each later send tries for.
         */
        val hasNoAnswer: Boolean,
        /**
         * When a relay last took a position of it, or when it was last announced if that was later, in
         * seconds since 1970.
         */
        val lastSentAt: Long,
        /** Whether a relay refused the last position for its time, which is this device's clock. */
        val isClockWrong: Boolean,
    )

    /** What became of a position in one group. */
    enum class Outcome {
        Sent,

        /**
         * Less than [MIN_INTERVAL] after the last one under the share's key, or after the last time the
         * relays were asked, which serves every share at once.
         */
        TooSoon,

        /**
         * The share is over: its time came, another device of the account ended or replaced it, or this
         * device is no longer in the group.
         */
        Ended,

        /** No relay of the group answered, so someone taken out of it could still have the key. */
        NoAnswer,

        /** The group could not be read, the position not sent or a new key not handed out. */
        Failed,
    }

    /** How far a stop came. */
    enum class Stopped {
        /** The group was told, and no position is left on a relay. */
        Told,

        /** It has ended here. The group or a relay is still to be told, which [resume] does. */
        Waiting,

        /**
         * As [Waiting], and this device could not write it down. Every later call tries again. An app
         * that is closed before one succeeds may run the share again after its next start, or leave the
         * group untold.
         */
        NotKept,
    }

    /**
     * How far a notice of this account's has come, the furthest last. One the group went on without is
     * no longer among the stored ones.
     */
    private enum class Told { No, Refused, Waiting, Published }

    /** What one account said of its shares in a group: the 4840 with the highest `at`, and the ends. */
    private class Said(var latest: LocationShareNotice.On? = null, val ended: MutableSet<String> = mutableSetOf())

    /** The newest event taken from an account's share. */
    private class Taken(val share: String, val event: PositionEvent, val position: Position?)

    /** Whether work for a group is under way, and whether it was asked for since that began. */
    private class Turn {
        var isRunning = false
        var isDue = false
    }

    private class Group {
        var isRead = false

        /** The reads that failed since the last one that worked. */
        var failures = 0
        var isReadAgain = false

        /** How often this device left it. */
        var departures = 0
        val reading = Turn()
        val checking = Turn()
        var roster = GroupRoster()

        /** By account, as the rest. */
        var said = mutableMapOf<String, Said>()
        val taken = mutableMapOf<String, Taken>()

        /** The newest event of the share that counts that is still too far ahead of the clock. */
        val early = mutableMapOf<String, PositionEvent>()

        fun of(accountId: String): Said = said.getOrPut(accountId, ::Said)
    }

    /** One closing event and one 4841 of a share at a time. */
    private class Turns {
        val closing = Mutex()
        val telling = Mutex()
    }

    private data class Asked(val accountId: String, val author: String, val key: String)

    private val scope = CoroutineScope(SupervisorJob() + context)

    /**
     * One start, one send or one look at a running share at a time. Ending a share never waits for it.
     * Taken before the others.
     */
    private val working = Mutex()

    /** One look at a group at a time, so that no older one replaces a newer. */
    private val looking = Mutex()

    private val groups = mutableMapOf<String, Group>()
    private var openGroup: String? = null

    /**
     * How often a map was opened or closed. An [openMap] that finds another count after its look leaves
     * the map to the later call.
     */
    private var mapChanges = 0
    private var asked = emptySet<Asked>()

    /** The shares of this device, by the share's id. */
    private val own = kept.associateByTo(LinkedHashMap()) { it.share }
    private val turns = mutableMapOf<String, Turns>()

    /** The shares that were stopped since the app started and still owe something. */
    private val stopped = mutableSetOf<String>()

    /** The shares for whose group no relay answered at the last look, and when that was. */
    private val unanswered = mutableSetOf<String>()
    private var lookedAt = 0L
    private var isClockWrong = false

    /**
     * How often a group's share was stopped here, or its invitation accepted. A start that finds another
     * count than it began with gives up.
     */
    private val stops = mutableMapOf<String, Int>()
    private var isSigningOut = false
    private var hasSignedOut = false

    /** Whether the store has [own] as it is, and whether it has every end among them. */
    private var isSaved = true
    private var isStopSaved = true

    // Never full, so that no change is lost on a slow listener.
    private val changed = MutableSharedFlow<String>(extraBufferCapacity = Int.MAX_VALUE)

    /**
     * The group in which something changed, a share of this device's too. What only time changes, such
     * as an age or an end, is not told: ask [sharers] again.
     */
    val changes: SharedFlow<String> get() = changed

    init {
        // A change of these groups is heeded from the start on.
        for (share in own.values) group(share.groupId)
        // Listens before anything else can happen in a group.
        scope.launch(start = CoroutineStart.UNDISPATCHED) { service.groupEvents.collect(::handle) }
    }

    /** What is owed when the app ends is written down, and the next start goes on with it. */
    suspend fun close() = withContext(NonCancellable + context) {
        openGroup = null
        transport.close()
        scope.coroutineContext.job.cancelAndJoin()
        keep()
    }

    private fun group(id: String): Group = groups.getOrPut(id, ::Group)

    private fun seconds(): Long = now() / 1000

    private suspend fun <T> toTheEnd(body: suspend () -> T): T = scope.async { body() }.await()

    /** Null for work that failed, which the log then tells. */
    private inline fun <T : Any> attempt(what: String, body: () -> T): T? = try {
        body()
    } catch (error: CancellationException) {
        throw error
    } catch (error: Exception) {
        CallLog.note { "location shares: $what failed: $error" }
        null
    }

    // What the group says

    private fun handle(event: GroupEvent) {
        if (event.accountId != account.id) return
        val groupId = event.groupId
        val payload = event.payload
        if (payload is GroupEvent.Payload.Message) {
            if (LocationShareNotice.parse(payload.message.kind, payload.message.content) == null) return
        } else {
            // A join or a change of the group: who is a member may have changed.
            val group = groups[groupId] ?: return
            if (payload is GroupEvent.Payload.Left) {
                group.isRead = true
                group.roster = group.roster.copy(isThisDeviceIn = false)
                group.departures += 1
                // Now and not by the look, which may find this device back in the group already.
                endAll(groupId)
            }
        }
        val group = group(groupId)
        // A check waits for a send too, which what the others share does not.
        inTurn(group.reading) {
            read(groupId)
            publish(groupId)
            if (ownIds(groupId).isNotEmpty()) inTurn(group.checking) { checkAll(groupId) }
        }
    }

    /**
     * Runs one kind of work for a group, one at a time. However often it is asked for meanwhile, it runs
     * once more after that.
     */
    private fun inTurn(turn: Turn, work: suspend () -> Unit) {
        turn.isDue = true
        if (turn.isRunning) return
        turn.isRunning = true
        scope.launch {
            while (turn.isDue) {
                turn.isDue = false
                attempt("heeding a change") { work() }
            }
            turn.isRunning = false
        }
    }

    private suspend fun react(groupId: String) {
        read(groupId)
        publish(groupId)
        checkAll(groupId)
    }

    private suspend fun checkAll(groupId: String) {
        for (id in ownIds(groupId)) check(id)
    }

    /** The last 4840 of someone whose share counts now. */
    private fun counting(said: Said): LocationShareNotice.On? {
        val latest = said.latest ?: return null
        val now = now()
        val isInTime = latest.at <= now + NOTICE_LIFETIME && now - latest.at < NOTICE_LIFETIME
        val isOver = latest.until.let { it != null && now / 1000 >= it }
        return latest.takeIf { isInTime && !isOver && latest.share !in said.ended }
    }

    /** The members who share now, by account. */
    private fun counting(group: Group): Map<String, LocationShareNotice.On> =
        if (!group.roster.isThisDeviceIn) emptyMap()
        else group.said.filterKeys { it in group.roster.devices }
            .mapNotNull { (accountId, said) -> counting(said)?.let { accountId to it } }.toMap()

    /** Judges everything that is stored of the group anew: what counted before may be invalidated now. */
    private suspend fun look(groupId: String): GroupRoster = looking.withLock {
        val everyone = mutableMapOf<String, Said>()
        // One that is through meanwhile is gone from own, and its 4841 may not be among those read.
        fun addEnded() {
            val ended = own.values.filter { it.hasEnded && it.groupId == groupId }.map { it.share }
            if (ended.isNotEmpty()) everyone.getOrPut(account.id, ::Said).ended += ended
        }
        val departures = group(groupId).departures
        addEnded()
        var roster = service.roster(groupId, account)
        val last = now() + NOTICE_LIFETIME
        for (stored in service.storedGroupEvents(groupId, KINDS, account)) {
            val notice = LocationShareNotice.parse(stored.message.kind, stored.message.content)
            if (notice == null || !stored.isPublished) continue
            val said = everyone.getOrPut(stored.message.senderId, ::Said)
            when (notice) {
                is LocationShareNotice.Off -> said.ended += notice.share
                is LocationShareNotice.On ->
                    if (notice.at <= last && isLater(notice, said.latest)) said.latest = notice
            }
        }
        addEnded()
        val group = group(groupId)
        // The roster may be from before this device was taken out.
        if (group.departures != departures) roster = roster.copy(isThisDeviceIn = false)
        group.isRead = true
        group.failures = 0
        group.roster = roster
        group.said = everyone
        roster
    }

    /** Whether the group still is one. MarmotKit may not have told that an admin disbanded it. */
    private suspend fun isDisbanded(groupId: String): Boolean =
        attempt("reading a group") { look(groupId).isDisbanded } ?: false

    /**
     * Looks at a group that was read before. When that fails, what was read stays, and it goes again
     * after a second and then at longer and longer intervals.
     */
    private suspend fun read(groupId: String) {
        if (attempt("reading a group") { look(groupId) } != null) return
        val group = group(groupId)
        val wait = (1 shl min(group.failures, MAX_DOUBLINGS)).seconds
        group.failures += 1
        val hasLeft = group.isRead && !group.roster.isThisDeviceIn
        if (hasLeft || group.isReadAgain) return
        group.isReadAgain = true
        scope.launch {
            delay(wait)
            group.isReadAgain = false
            if (group.failures > 0) react(groupId)
        }
    }

    /**
     * Reads who shares with a group from this device's storage, which every later event of a share there
     * does too. Throws what the service throws.
     */
    suspend fun follow(groupId: String) = toTheEnd {
        look(groupId)
        publish(groupId)
    }

    private fun publish(groupId: String) {
        ask()
        changed.tryEmit(groupId)
    }

    /** False while MarmotKit holds the notice back. */
    private suspend fun tell(notice: LocationShareNotice, groupId: String): Boolean {
        val isPublished = service.sendGroupEvent(notice.kind, notice.content(), emptyList(), groupId, account)
        read(groupId)
        publish(groupId)
        return isPublished
    }

    /** What this account told a group, and how far each notice came. */
    private suspend fun ownNotices(groupId: String): List<Pair<LocationShareNotice, Told>> =
        service.storedGroupEvents(groupId, KINDS, account).mapNotNull { (message, isPublished) ->
            val notice = LocationShareNotice.parse(message.kind, message.content)
            if (notice == null || message.senderId != account.id) return@mapNotNull null
            val isWaiting = seconds() - message.sentAt.epochSecond < REFUSED_AFTER
            notice to if (isPublished) Told.Published else if (isWaiting) Told.Waiting else Told.Refused
        }

    private suspend fun told(groupId: String, isIt: (LocationShareNotice) -> Boolean): Told =
        ownNotices(groupId).filter { isIt(it.first) }.maxOfOrNull { it.second } ?: Told.No

    // The map

    /** The members who share with the group now, this account too. */
    suspend fun sharers(groupId: String): List<Sharer> = withContext(context) {
        val group = groups[groupId] ?: return@withContext emptyList()
        takeDue(group)
        val now = seconds()
        counting(group).map { (accountId, latest) ->
            val position = group.taken[accountId]?.takeIf { it.share == latest.share }?.position
                ?.takeIf { now - it.measuredAt < PositionEvent.LIFETIME }
            Sharer(
                accountId, latest.until, announcedAt = latest.at / 1000, position,
                age = position?.let { (now - it.measuredAt).coerceAtLeast(0) } ?: 0)
        }.sortedBy { it.accountId }
    }

    /**
     * Takes the group's positions from the relays until [closeMap] or the next call. Reads the group as
     * [follow] does, and throws only when nothing has read it before.
     */
    suspend fun openMap(groupId: String) = toTheEnd {
        mapChanges += 1
        val change = mapChanges
        // What counted when it was read may have been left out since, with no event of its own.
        if (group(groupId).isRead) read(groupId) else look(groupId)
        if (mapChanges == change) {
            openGroup = groupId
            ask()
        }
    }

    suspend fun closeMap() = toTheEnd {
        mapChanges += 1
        openGroup = null
        ask()
    }

    private fun ask() {
        // Asked again also for the same authors under another account or key: a relay hands an event over
        // once, and one that no key opened then may open now.
        val wanted = openGroup?.let { counting(group(it)) }.orEmpty()
            .map { (accountId, latest) -> Asked(accountId, latest.author, latest.key) }.toSet()
        if (wanted == asked) return
        asked = wanted
        transport.subscribe(wanted.map { it.author }.toSet()) { event ->
            if (event.isSound) scope.launch { take(event) }
        }
    }

    private fun take(event: PositionEvent) {
        val groupId = openGroup ?: return
        val group = group(groupId)
        var isTaken = false
        // Two accounts can name the same author: a member can copy another one's 4840.
        for ((accountId, said) in group.said) {
            val latest = counting(said)?.takeIf { it.author == event.pubkey } ?: continue
            if (event.createdAt <= seconds() + MAX_AHEAD) {
                if (takes(event, latest, accountId, group)) isTaken = true
                continue
            }
            // The relay hands it over once, so it waits here for its time.
            val early = group.early[accountId]
            val isNewest = early == null || early.pubkey != event.pubkey || isNewer(event, early)
            if (isNewest && event.open(latest.key) != null) group.early[accountId] = event
        }
        if (isTaken) changed.tryEmit(groupId)
    }

    private fun takes(event: PositionEvent, latest: LocationShareNotice.On, accountId: String, group: Group): Boolean {
        val expiration = event.expiration ?: return false
        val taken = group.taken[accountId]
        val isPast = expiration <= seconds() || latest.until.let { it != null && event.createdAt >= it }
        if (isPast || taken != null && taken.event.pubkey == event.pubkey && !isNewer(event, taken.event)) return false
        val opened = event.open(latest.key) ?: return false
        group.taken[accountId] = Taken(latest.share, event, opened.position)
        return true
    }

    /** Takes the events that came too early and are no longer. */
    private fun takeDue(group: Group) {
        val due = group.early.filterValues { it.createdAt <= seconds() + MAX_AHEAD }
        group.early -= due.keys
        for ((accountId, event) in due) {
            val latest = counting(group.of(accountId)) ?: continue
            if (latest.author == event.pubkey) takes(event, latest, accountId, group)
        }
    }

    // The shares of this device

    /** The shares this device runs now. */
    suspend fun own(): List<Own> = withContext(context) {
        own.values.filter { !it.hasEnded && !isOver(it) }.map { share ->
            val sentAt = (share.replaced + listOfNotNull(share.current)).maxOfOrNull { it.lastSentAt } ?: 0
            Own(
                share.groupId, share.until, hasNoAnswer = share.share in unanswered,
                lastSentAt = maxOf(sentAt, share.at / 1000), isClockWrong)
        }
    }

    /**
     * Whether something of a share that was stopped is still to go out, which [resume] tries again. With
     * [orPassed] also of one whose time came: its closing event waits for the next wake, since one at the
     * second of the end would tell the phone's midnight.
     */
    suspend fun isOwing(orPassed: Boolean): Boolean =
        withContext(context) { own.values.any { it.hasEnded || orPassed && isOver(it) } }

    private fun ownIds(groupId: String? = null): List<String> =
        own.values.filter { groupId == null || it.groupId == groupId }.map { it.share }

    /** Keeps the shares as they are now, and none of them once the account has signed out. */
    private fun save() {
        isSaved = false
        store.save(account.id, if (hasSignedOut) emptyList() else own.values.toList())
        isSaved = true
        isStopSaved = true
    }

    /** Tries again to keep what could not be kept. */
    private fun keep() {
        if (isSaved || attempt("keeping the shares") { save() } != null || isStopSaved) return
        // The older list would have a share that was stopped run again after a restart. On a full disk it
        // can still be deleted.
        if (attempt("deleting the kept shares") { store.save(account.id, emptyList()) } != null) isStopSaved = true
    }

    /** Applies and keeps a change of a share. Null when the share is gone. */
    private fun change(id: String, apply: (OwnLocationShare) -> OwnLocationShare): OwnLocationShare? {
        val changed = apply(own[id] ?: return null)
        own[id] = changed
        save()
        return changed
    }

    /** Ends a share here, which [keep] then writes down. */
    private fun endNow(share: OwnLocationShare, owesOff: Boolean) {
        val id = share.share
        group(share.groupId).of(account.id).ended += id
        if (owesOff) stopped += id
        if (share.hasEnded) return
        isSaved = false
        // Without keys it is another device's, which no restart runs here.
        if (share.current != null) isStopSaved = false
        val replaced = share.replaced + listOfNotNull(share.current)
        own[id] = share.copy(hasEnded = true, owesOff = owesOff, current = null, replaced = replaced)
    }

    /** Ends every share of this device in a group. */
    private fun endAll(groupId: String) {
        for (share in own.values.filter { it.groupId == groupId }) endNow(share, owesOff = true)
    }

    /** Ends a share, here also when that cannot be written down. */
    private fun end(id: String, owesOff: Boolean) {
        val share = own[id] ?: return
        endNow(share, owesOff)
        keep()
        publish(share.groupId)
    }

    /**
     * Ends this device's shares of a group whose invitation the person accepts, since one from before it
     * is not to go on. For the app to call before `ChatService.acceptInvitation`: it sends nothing, and
     * the next [resume] or look tells the group. A start that waits meanwhile shares nothing. When it
     * cannot be written down the share has ended all the same and every later call tries again, but an app
     * that is closed before one succeeds may run the share again after its next start.
     */
    suspend fun endBeforeAccepting(groupId: String) = toTheEnd {
        countStop(groupId)
        endAll(groupId)
        keep()
        changed.tryEmit(groupId)
        Unit
    }

    private fun countStop(groupId: String) {
        stops[groupId] = (stops[groupId] ?: 0) + 1
    }

    /**
     * Above the highest `at` of the account's own 4840s in the group, this device's unpublished ones too,
     * also when its clock is behind.
     */
    private fun nextAt(groupId: String): Long {
        val now = now()
        val latest = group(groupId).said[account.id]?.latest?.at
        val said = own.values.filter { it.groupId == groupId }.map { it.at } + listOfNotNull(latest)
        return maxOf(now, said.filter { it <= now + NOTICE_LIFETIME }.maxOfOrNull { it + 1 } ?: now)
    }

    private fun isOver(share: OwnLocationShare): Boolean = isPast(share.until)

    private fun isPast(until: Long?): Boolean = until != null && until <= seconds()

    private fun isRecent(at: Long): Boolean = seconds() - at in 0 until MIN_INTERVAL

    private fun isNewKeyDue(share: OwnLocationShare, roster: GroupRoster, told: Told): Boolean {
        if (share.epoch != roster.epoch || share.devices != roster.devices) return true
        // A clock that was set back leaves the next event under the key, or the 4840, too far ahead for a
        // reader.
        if ((share.current?.lastEventAt ?: 0) > seconds() + MAX_AHEAD) return true
        val age = now() - share.at
        return told >= Told.Waiting && (age >= RENEW_AFTER || age < -NOTICE_LIFETIME)
    }

    /** How far the 4840 with the share's current keys has come. */
    private suspend fun announced(share: OwnLocationShare): Told {
        val author = share.current?.author?.publicKey
        return told(share.groupId) { it is LocationShareNotice.On && it.share == share.share && it.author == author }
    }

    /** Looks up how far the 4840 has come, and keeps whether it was published. */
    private suspend fun settle(id: String): Told {
        val share = own[id]?.takeIf { !it.hasEnded } ?: return Told.No
        val told = announced(share)
        val isAnnounced = told == Told.Published
        if (share.isAnnounced != isAnnounced) change(id) { it.copy(isAnnounced = isAnnounced) }
        return told
    }

    /** Hands the share's current keys to the group. */
    private suspend fun announce(id: String) {
        val share = change(id) {
            if (it.hasEnded) it else it.copy(at = nextAt(it.groupId), isAnnounced = false)
        } ?: return
        val keys = share.current ?: return
        val author = keys.author ?: throw KannuError.Other("a share's key is none")
        val notice = LocationShareNotice.On(id, share.at, author.publicKey, keys.key, share.until)
        if (tell(notice, share.groupId)) change(id) { it.copy(isAnnounced = true) }
    }

    private fun isCurrent(position: Position): Boolean =
        position.isSound && seconds() - position.measuredAt <= PositionEvent.MAX_MEASURED_BEFORE

    /**
     * Whether what the relays answered then still says who is in the group. Not after a sleep, nor once
     * the clock was set back.
     */
    private fun holds(answeredAt: Long): Boolean = now() - answeredAt in 0..ANSWER_LIFETIME

    /**
     * Shares with a group until a time in seconds since 1970, or until [stop], in place of a share of this
     * account that runs there. An end that has passed starts nothing, nor does a start that a [stop] or
     * [stopAll] overtakes. Takes as long as `ChatService.catchUp`. Throws [KannuError.NoRelayAnswered]
     * when no relay of the group answered and another error when the group could not be told, and nothing
     * is shared then.
     *
     * A position goes out in the same call when MarmotKit published the 4840 at once and the group is
     * still as the relays had it. The next [send] is due at once when it did not.
     */
    suspend fun start(groupId: String, until: Long? = null, position: Position? = null) = toTheEnd {
        val stops = stops[groupId]
        val departures = group(groupId).departures
        working.withLock {
            startWith(groupId, until, position, departures) { !isSigningOut && this.stops[groupId] == stops }
        }
    }

    private suspend fun startWith(
        groupId: String, until: Long?, position: Position?, departures: Int, isWanted: () -> Boolean,
    ) {
        keep()
        if (!isWanted() || isPast(until)) return
        if (isDisbanded(groupId)) {
            for (id in ownIds(groupId)) {
                end(id, owesOff = false)
                tidy(id)
            }
            throw KannuError.NotReady
        }
        val isCaughtUp = groupId in catchUp(setOf(groupId))
        val answeredAt = now()
        if (!isWanted()) return
        if (!isCaughtUp) throw KannuError.NoRelayAnswered
        val roster = look(groupId)
        if (!roster.isThisDeviceIn) throw KannuError.NotReady
        for (id in ownIds(groupId)) {
            end(id, owesOff = true)
            finish(id)
        }
        if (!isWanted()) return
        if (group(groupId).departures != departures) throw KannuError.NotReady
        val share = OwnLocationShare(
            groupId, LocationShareNotice.randomShare(), until, OwnLocationShare.Keys.random(),
            epoch = roster.epoch, devices = roster.devices)
        // From here on a stop finds it and ends it.
        own[share.share] = share
        try {
            save()
        } catch (error: Exception) {
            own -= share.share
            throw error
        }
        try {
            announce(share.share)
        } catch (error: Exception) {
            // The 4840 may have gone out all the same.
            end(share.share, owesOff = true)
            if (isWanted()) throw error
        }
        if (position != null) sendFirst(share.share, position, answeredAt)
    }

    /**
     * Sends a new share's position right after its 4840, while the relays' answer from before that still
     * holds. One that cannot go is left to the next send, which asks the relays itself.
     */
    private suspend fun sendFirst(id: String, position: Position, answeredAt: Long) {
        attempt("sending the first position") {
            val share = own[id]?.takeIf { it.isAnnounced && isCurrent(position) } ?: return
            val roster = look(share.groupId)
            if (holds(answeredAt) && goesOn(id) && !isNewKeyDue(share, roster, Told.Published)) {
                put(id, position, answeredAt)
            }
        }
        tidy(id)
    }

    /**
     * Sends the position to every group this device shares with, by group. Empty when there is none and for
     * a position that is not sound or was measured over an hour ago. Takes as long as [start] when a
     * position is due: it goes only to a group whose relays answered in this call. One that was measured an
     * hour ago by then goes nowhere, and those groups are not among these.
     */
    suspend fun send(position: Position): Map<String, Outcome> = toTheEnd {
        val outcomes = mutableMapOf<String, Outcome>()
        val looked = mutableListOf<String>()
        working.withLock { sendAll(position, outcomes, looked) }
        // Only now, so that a relay which is silent to one of these holds up no position and no start.
        for (id in looked) tidy(id)
        outcomes
    }

    /** Sends the position and gives the shares that may owe something else since. */
    private suspend fun sendAll(
        position: Position, outcomes: MutableMap<String, Outcome>, looked: MutableList<String>,
    ) {
        keep()
        if (!isCurrent(position)) return
        val due = mutableListOf<OwnLocationShare>()
        for (id in ownIds()) {
            val share = own[id]?.takeIf { !it.hasEnded } ?: continue
            val waiting = if (isOver(share)) null else waitingOutcome(share)
            if (waiting != null) {
                outcomes[share.groupId] = waiting
            } else if (isOver(share) || isDisbanded(share.groupId)) {
                end(id, owesOff = false)
                looked += id
                outcomes[share.groupId] = Outcome.Ended
            } else {
                due += share
            }
        }
        if (due.isEmpty()) return
        val caughtUp = catchUp(due.map { it.groupId }.toSet())
        val answeredAt = now()
        lookedAt = answeredAt / 1000
        val isStillCurrent = isCurrent(position)
        for ((groupId, id) in due) {
            val isAnswered = groupId in caughtUp
            if (isAnswered) looked += id
            if (isAnswered && !isStillCurrent) continue
            val outcome = when {
                own[id]?.hasEnded != false -> Outcome.Ended
                isAnswered -> sendTo(id, position, answeredAt)
                else -> Outcome.NoAnswer
            }
            noteAnswer(id, groupId, isAnswered && outcome != Outcome.NoAnswer)
            outcomes[groupId] = outcome
        }
    }

    /** Sends what a share owes besides its positions, by what is known of it now. */
    private suspend fun tidy(id: String) {
        val share = own[id] ?: return
        if (share.hasEnded) finish(id) else if (share.isAnnounced) closeReplaced(id)
    }

    private fun noteAnswer(id: String, groupId: String, isAnswered: Boolean) {
        val isChanged = if (isAnswered) unanswered.remove(id) else unanswered.add(id)
        if (isChanged) changed.tryEmit(groupId)
    }

    /**
     * The groups whose roster is as their relays have it. Someone who was taken out still has the key of a
     * group that is not among them, so nothing goes there.
     */
    private suspend fun catchUp(groupIds: Set<String>): Set<String> =
        attempt("catching up") { service.catchUp(groupIds, account) }.orEmpty()

    /** Whether the group has the share's current keys, or will without another 4840. */
    private suspend fun isOnItsWay(share: OwnLocationShare): Boolean =
        share.isAnnounced || attempt("reading a group") { announced(share) >= Told.Waiting } ?: false

    /** What becomes of a share's next position when it has to wait, by what is known of its group. */
    private suspend fun waitingOutcome(share: OwnLocationShare): Outcome? {
        val isOnItsWay = isOnItsWay(share)
        // Every share goes out after the same look at the relays, so none asks for another within the
        // minute, apart from the first position under a key.
        val hasLooked = isRecent(lookedAt)
        if (share.share in unanswered) return if (hasLooked) Outcome.NoAnswer else null
        val last = share.current?.lastSentAt ?: 0
        if (!isOnItsWay || !(isRecent(last) || last > 0 && hasLooked)) return null
        val group = group(share.groupId)
        val isKeyDue = group.isRead && isNewKeyDue(share, group.roster, Told.Published)
        return if (isKeyDue) null else Outcome.TooSoon
    }

    private suspend fun sendTo(id: String, position: Position, answeredAt: Long): Outcome {
        val share = own[id] ?: return Outcome.Ended
        return attempt("sending a position") {
            val roster = look(share.groupId)
            if (!goesOn(id)) return Outcome.Ended
            var told = settle(id)
            if (isNewKeyDue(share, roster, told)) {
                change(id) {
                    if (it.hasEnded) it else it.copy(
                        current = OwnLocationShare.Keys.random(), replaced = it.replaced + listOfNotNull(it.current),
                        epoch = roster.epoch, devices = roster.devices, isAnnounced = false)
                }
                told = Told.No
            }
            // Before the 4840, so that whoever reads the new key finds a position under it.
            val outcome = put(id, position, answeredAt)
            if (outcome != Outcome.Ended && outcome != Outcome.NoAnswer && told < Told.Waiting) announce(id)
            outcome
        } ?: Outcome.Failed
    }

    /** Sends the position under the share's current keys. */
    private suspend fun put(id: String, position: Position, answeredAt: Long): Outcome {
        if (own[id]?.current?.let { isRecent(it.lastSentAt) } == true) return Outcome.TooSoon
        val share = change(id) {
            it.copy(current = it.current?.copy(lastEventAt = maxOf(seconds(), it.current.lastEventAt + 1)))
        }
        val keys = share?.current ?: return Outcome.Ended
        if (share.until != null && share.until <= keys.lastEventAt) return Outcome.Ended
        val event = keys.author?.let { PositionEvent.make(position, it, keys.key, keys.lastEventAt) }
            ?: throw KannuError.Other("the position could not be encrypted")
        if (!holds(answeredAt)) return Outcome.NoAnswer
        try {
            transport.send(event, PositionTransport.Reach.One)
        } catch (error: PositionNotTaken) {
            setClockWrong(error.isClockWrong, share.groupId)
            throw error
        }
        setClockWrong(false, share.groupId)
        change(id) { it.copy(current = it.current?.copy(lastSentAt = seconds())) }
        return Outcome.Sent
    }

    private fun setClockWrong(isWrong: Boolean, groupId: String) {
        if (isClockWrong == isWrong) return
        isClockWrong = isWrong
        changed.tryEmit(groupId)
    }

    /** Ends a share that is over by what the group said at the last look. False for one that has ended. */
    private suspend fun goesOn(id: String): Boolean {
        val share = own[id]?.takeIf { !it.hasEnded } ?: return false
        val group = group(share.groupId)
        val said = group.said[account.id]
        val latest = said?.latest
        val isIn = !group.isRead || group.roster.isThisDeviceIn
        val isStopped = said != null && id in said.ended
        var isReplaced = false
        var isStopping = false
        if (isIn && !isStopped) {
            val notices = ownNotices(share.groupId).filter { it.first.share == id }
            // Of a stop that this device could not keep before a restart.
            isStopping = notices.any { it.first is LocationShareNotice.Off }
            // One that was refused or left out holds no place against a share started since.
            val newest = notices.filter { it.second >= Told.Waiting }.mapNotNull { it.first as? LocationShareNotice.On }
                .maxWithOrNull(BY_TIME)
            isReplaced = latest != null && latest.share != id &&
                if (newest != null) BY_TIME.compare(latest, newest) > 0
                else compareValuesBy(latest.at to latest.author, share.at to share.current?.author?.publicKey.orEmpty(),
                    { it.first }, { it.second }) > 0
        }
        if (isIn && !isStopped && !isStopping && !isReplaced) return true
        // A device that is out of the group owes it the 4841 until it is in it again: a new invitation would
        // show the person as sharing, with no device that does.
        end(id, owesOff = !isReplaced)
        return false
    }

    /**
     * Sends what an ended share still owes. True once nothing is left and its keys are gone. Never waits
     * for a start or a send.
     */
    private suspend fun finish(id: String): Boolean {
        if (!(own[id] ?: return true).hasEnded) return false
        // Neither waits for the other: the group's relays can be silent while the position's answer.
        coroutineScope {
            launch { closeReplaced(id) }
            tellEnd(id)
        }
        val left = own[id] ?: return true
        if (left.owesOff || left.replaced.isNotEmpty()) return false
        own -= id
        stopped -= id
        turns -= id
        unanswered -= id
        attempt("deleting the keys of a share") { save() }
        return true
    }

    /** Finishes shares side by side, and gives those that are not through, or not within a limit. */
    private suspend fun finishAll(ids: List<String>, limit: Duration? = null): Set<String> {
        val left = ids.toMutableSet()
        val all = ids.map { id -> scope.launch { if (finish(id)) left -= id } }
        if (limit == null) all.joinAll() else withTimeoutOrNull(limit) { all.joinAll() }
        return left.toSet()
    }

    private suspend fun tellEnd(id: String): Unit = turnsOf(id).telling.withLock {
        val share = own[id]?.takeIf { it.owesOff } ?: return
        attempt("telling the group that a share ended") {
            if (isEndTold(share)) change(id) { it.copy(owesOff = false) }
        }
    }

    private fun turnsOf(id: String): Turns = turns.getOrPut(id, ::Turns)

    /** Tells the group that a share has ended. True once the 4841 is published or changes nothing. */
    private suspend fun isEndTold(share: OwnLocationShare): Boolean {
        // What a share owes that was stopped since the app started goes out whatever the clock says, which
        // may have been moved ahead.
        if (share.share !in stopped && (isOver(share) || now() - share.at >= NOTICE_LIFETIME)) return true
        val roster = service.roster(share.groupId, account)
        if (roster.isDisbanded) return true
        val off = LocationShareNotice.Off(share.share)
        val told = told(share.groupId) { it == off }
        if (told >= Told.Waiting) return told == Told.Published
        return roster.isThisDeviceIn && tell(off, share.groupId)
    }

    /** Takes away the position under each earlier key of the share, and then deletes the key. */
    private suspend fun closeReplaced(id: String): Unit = turnsOf(id).closing.withLock {
        val share = own[id] ?: return
        // The key may have changed again since, and the group has the last one until the next 4840.
        if (!share.hasEnded && !share.isAnnounced) return
        // Side by side, since a silent relay keeps each waiting.
        coroutineScope {
            for (keys in share.replaced) launch { if (isPositionGone(id, keys)) forget(id, keys) }
        }
    }

    /** Takes away the position under a key. False when a relay may still have it. */
    private suspend fun isPositionGone(id: String, keys: OwnLocationShare.Keys): Boolean {
        val author = keys.author
        if (keys.lastEventAt <= 0 || author == null) return true
        val now = seconds()
        val next = keys.lastEventAt + 1
        val dates = if (now < keys.lastEventAt + PositionEvent.LIFETIME) listOf(maxOf(now, next)) else {
            // By this clock the relays have dropped the position.
            if (id !in stopped) return true
            // With a clock that was moved ahead they take the first of these, otherwise the second.
            listOf(next, now)
        }
        return dates.any { date ->
            val event = PositionEvent.make(null, author, keys.key, date) ?: return true
            // A relay that missed it would go on handing out the position.
            attempt("taking a position away") { transport.send(event, PositionTransport.Reach.All) } != null
        }
    }

    /** Deletes an earlier key of a share. */
    private fun forget(id: String, keys: OwnLocationShare.Keys) {
        attempt("deleting a key") {
            change(id) { share -> share.copy(replaced = share.replaced.filter { it.secret != keys.secret }) }
            Unit
        }
    }

    /**
     * Ends the account's share with the group, whichever device runs it. Waits for no start or send that is
     * under way, and neither shares anything more. Throws only when the group could not be read and no
     * share of the account is known there.
     */
    suspend fun stop(groupId: String): Stopped = toTheEnd {
        countStop(groupId)
        val ids = ownIds(groupId)
        for (id in ids) end(id, owesOff = true)
        // Beside the look, which takes longer the more the group has said.
        val isFinished = scope.async { finishAll(ids).isEmpty() }
        val failure = try {
            look(groupId)
            null
        } catch (error: CancellationException) {
            throw error
        } catch (error: Exception) {
            // What was read last stands.
            CallLog.note { "location shares: reading a group failed: $error" }
            error
        }
        val elsewhere = shareElsewhere(groupId)
        if (elsewhere != null) end(elsewhere, owesOff = true)
        if (failure != null && ids.isEmpty() && elsewhere == null) throw failure
        val isElsewhereTold = elsewhere == null || finishAll(listOf(elsewhere)).isEmpty()
        val isTold = isFinished.await() && isElsewhereTold
        keep()
        when {
            !isStopSaved || !isTold && !isSaved -> Stopped.NotKept
            isTold -> Stopped.Told
            else -> Stopped.Waiting
        }
    }

    /**
     * The account's share that another device runs, kept here without its keys until its 4841 is published.
     * The clock has no say in it: one that was moved ahead would call the share over.
     */
    private fun shareElsewhere(groupId: String): String? {
        val said = group(groupId).said[account.id] ?: return null
        val latest = said.latest?.takeIf { it.share !in said.ended && it.share !in own } ?: return null
        own[latest.share] = OwnLocationShare(groupId, latest.share, latest.until, at = latest.at)
        return latest.share
    }

    /**
     * Ends every share of this device before the account signs out, within the limit, and deletes their keys
     * whether that worked or not. This object shares nothing from then on. Gives the groups that were not
     * told, or whose last position is still on a relay. Throws when the store cannot be written.
     */
    suspend fun stopAll(limit: Duration = SIGN_OUT_LIMIT): Set<String> = toTheEnd {
        isSigningOut = true
        val groupOf = own.mapValues { it.value.groupId }
        for (id in groupOf.keys) end(id, owesOff = true)
        val left = finishAll(groupOf.keys.toList(), limit)
        // What is still under way has its keys in memory alone from here on.
        hasSignedOut = true
        save()
        left.map(groupOf::getValue).toSet()
    }

    /**
     * Goes on with what is left of a stop or a change of key and ends the shares that are over; a new key
     * goes out with the next position. For the app's start and for each time the system wakes it.
     */
    suspend fun resume() = toTheEnd {
        keep()
        val left = groups.filterValues { it.failures > 0 }.keys
        for (groupId in own.values.map { it.groupId }.toSet() + left) react(groupId)
    }

    /** Goes on with a share by what the group said at the last look. */
    private suspend fun check(id: String) {
        val share = own[id] ?: return
        if (share.hasEnded || isOver(share)) {
            end(id, owesOff = false)
        } else {
            working.withLock {
                attempt("checking a share") { if (goesOn(id)) settle(id) } ?: return
            }
        }
        tidy(id)
    }

    companion object {
        /** How long a 4840 counts, in milliseconds, how far ahead of the clock one may be. */
        const val NOTICE_LIFETIME = 7L * 24 * 3600 * 1000

        /** How old one gets before the next goes out. */
        const val RENEW_AFTER = 6L * 24 * 3600 * 1000

        /** Seconds between two positions under one key. */
        const val MIN_INTERVAL = 60L

        /** How many seconds ahead of the clock a position's event may be before it has to wait. */
        const val MAX_AHEAD = 600L

        /** How long after the relays answered a position may still go out, in milliseconds. */
        const val ANSWER_LIFETIME = 10_000L
        val SIGN_OUT_LIMIT = 10.seconds

        /**
         * Seconds after which a notice that MarmotKit still holds back counts as refused: it keeps the row of
         * one it refused as it keeps that of one that waits.
         */
        private const val REFUSED_AFTER = 3600L
        private const val MAX_DOUBLINGS = 6
        private val KINDS = listOf(LocationShareNotice.ON_KIND, LocationShareNotice.OFF_KIND)
        private val BY_TIME = compareBy<LocationShareNotice.On>({ it.at }, { it.author })

        /**
         * Follows the groups' events from here on. Throws when the store cannot be read. Only tests give a
         * [context], which has to run one step at a time, and [now], in milliseconds since 1970.
         */
        suspend fun open(
            account: Account, service: ChatService, transport: PositionTransport, store: LocationShareStore,
            context: CoroutineContext = Dispatchers.IO.limitedParallelism(1),
            now: () -> Long = System::currentTimeMillis,
        ): LocationShares = withContext(context) {
            LocationShares(account, service, transport, store, context, now, store.load(account.id))
        }

        private fun isLater(notice: LocationShareNotice.On, than: LocationShareNotice.On?): Boolean =
            than == null || BY_TIME.compare(notice, than) > 0

        /**
         * Whether an event is newer than another. Of two with the same time the one with the lower id counts,
         * as relays have it.
         */
        private fun isNewer(event: PositionEvent, than: PositionEvent): Boolean =
            event.createdAt > than.createdAt || event.createdAt == than.createdAt && event.id < than.id
    }
}
