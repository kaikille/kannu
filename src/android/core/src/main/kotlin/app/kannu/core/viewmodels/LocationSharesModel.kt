package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallLog
import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationShares.Outcome
import app.kannu.core.location.LocationShares.Stopped
import app.kannu.core.location.LocationSource
import app.kannu.core.location.Position
import kotlin.time.Duration
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeSource
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.job
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/**
 * Who shares their location with the account's groups, for as long as it is signed in, and the shares
 * of this phone: their start, their positions and their stop.
 *
 * [makeShares] is tried again until it works, since the phone's key store can be busy.
 * [wasStoppedOutside] says whether the person ended Kannu in the system's settings while it shared,
 * which counts as their Stop.
 */
class LocationSharesModel(
    scope: CoroutineScope,
    val source: LocationSource,
    private val interval: Duration = 10.seconds,
    private val time: TimeSource = TimeSource.Monotonic,
    private val now: () -> Long = System::currentTimeMillis,
    private val wasStoppedOutside: () -> Boolean = { false },
    private val makeShares: suspend () -> LocationShares,
) {
    /** How far the person's last start is. */
    sealed interface Start {
        val groupId: String

        /** [isWaiting] once the group's relay gave no answer to the first try. */
        data class Trying(override val groupId: String, val isWaiting: Boolean = false) : Start

        /** Nothing is shared. [hasNoAnswer] says whether that is because no relay answered. */
        data class Failed(override val groupId: String, val hasNoAnswer: Boolean) : Start
    }

    /** How far the person's last stop came. [isElsewhere] says that it ended a share of another device. */
    data class End(val groupId: String, val stopped: Stopped, val isElsewhere: Boolean = false)

    /** How many members share now, by group. A group where nobody does is not there. */
    var counts: Map<String, Int> by mutableStateOf(emptyMap())
        private set

    /** The shares of this phone that have not ended. */
    var own: List<LocationShares.Own> by mutableStateOf(emptyList())
        private set

    /** Whether the kept shares were read, so that [own] holds them. */
    var isRead by mutableStateOf(false)
        private set

    /** Null when nothing was started, and once the last start worked or was given up. */
    var start: Start? by mutableStateOf(null)
        private set
    var end: End? by mutableStateOf(null)
        private set

    /** The groups whose stop is under way. */
    var stopping: Set<String> by mutableStateOf(emptySet())
        private set

    /** Whether the positions of [own] go out. It takes the person's tap, also after a restart. */
    private var isSending by mutableStateOf(false)

    /** This phone's own last measured position. */
    var here: Position? by mutableStateOf(null)
        private set

    /** Whether the last measurement found nothing. */
    var hasNoPosition by mutableStateOf(false)
        private set

    /** Whether something of a share that has ended is still to go out, at the next [wake]. */
    var isOwing by mutableStateOf(false)
        private set
    var error: KannuError? by mutableStateOf(null)

    /** Whether this phone has to stay awake for its shares. */
    val isActive: Boolean get() = start is Start.Trying || isSending && own.isNotEmpty()

    /** Whether shares wait for the person's tap, after a restart, an update or a stop by the system. */
    val isPaused: Boolean get() = own.isNotEmpty() && !isSending

    private val work = CoroutineScope(scope.coroutineContext + SupervisorJob(scope.coroutineContext.job))
    private val opening = Mutex()
    private var opened: LocationShares? = null
    private var isClosed = false
    private val followed = mutableSetOf<String>()

    /** Those of them that could not be read yet. */
    private val unread = mutableSetOf<String>()
    private var starting: Job? = null

    /** Counts the starts, so that one that was given up knows a later one of the same group from itself. */
    private var starts = 0
    private var sending: Deferred<Boolean>? = null
    private var looks = 0
    private val changed = MutableSharedFlow<String>(extraBufferCapacity = Int.MAX_VALUE)

    /** The group in which something changed. */
    val changes: SharedFlow<String> get() = changed

    private suspend fun shares(): LocationShares = opening.withLock {
        opened?.let { return it }
        if (isClosed) throw KannuError.NotReady
        withContext(NonCancellable) {
            val shares = makeShares()
            opened = shares
            work.launch {
                shares.changes.collect {
                    refresh()
                    changed.emit(it)
                }
            }
            if (wasStoppedOutside()) shares.own().forEach { shares.stop(it.groupId) }
            shares
        }
    }

    /** Null for work that failed, which the log then tells. */
    private suspend fun <T : Any> attempt(what: String, body: suspend () -> T): T? = try {
        body()
    } catch (error: CancellationException) {
        throw error
    } catch (error: Exception) {
        CallLog.note { "location shares: $what failed: ${error::class.simpleName}" }
        null
    }

    private suspend fun refresh() {
        val shares = opened ?: return
        val running = shares.own()
        own = running
        isRead = true
        if (running.isEmpty() && start !is Start.Trying) isSending = false
        isOwing = shares.isOwing(orPassed = true)
        counts = followed.associateWith { shares.sharers(it).size }.filterValues { it > 0 }
    }

    /** Counts who shares with the groups from here on. */
    fun follow(groupIds: Collection<String>) {
        val added = groupIds.filter(followed::add)
        if (added.isEmpty()) return
        unread += added
        work.launch { readUnread() }
    }

    private suspend fun readUnread() {
        for (groupId in unread.toList()) attempt("reading a group") {
            shares().follow(groupId)
            unread -= groupId
        }
        refresh()
    }

    /**
     * Keeps [own] and [counts] as they are now while Kannu is on the screen, and tries again what failed.
     * It also sends a position at once, as the person came back.
     */
    suspend fun observe() {
        work.launch { wake() }
        while (true) {
            delay(interval)
            if (unread.isNotEmpty()) readUnread()
            looks += 1
            if (looks % LOOKS_TO_RESUME == 0) attempt("resuming") {
                if (shares().isOwing(orPassed = false)) shares().resume()
            }
            refresh()
        }
    }

    /**
     * Goes on with what is owed and sends a position where shares run, as at each of the phone's alarms.
     * False when some group has not got it, so that it is to be tried again before the next alarm.
     */
    suspend fun wake(): Boolean = work.async {
        attempt("resuming") { shares().resume() }
        refresh()
        if (own.isNotEmpty() && source.access == LocationSource.Access.None) {
            // Android ends the app that loses the permission, so this is the first moment to heed it.
            for (share in own) end(share.groupId)
        }
        if (isSending && own.isNotEmpty()) send() else true
    }.await()

    /** One at a time: who asks while a position is on its way gets the answer to that one. */
    private suspend fun send(): Boolean =
        (sending ?: work.async { sendOnce() }.also { sending = it }).await()

    private suspend fun sendOnce(): Boolean = try {
        val position = measure()
        val outcomes = position?.let { attempt("sending") { shares().send(it) } }
        refresh()
        outcomes != null && outcomes.values.all { it == Outcome.Sent || it == Outcome.Ended }
    } finally {
        sending = null
    }

    /** Measures where this phone is, for its own map too. */
    suspend fun measure(): Position? {
        val position = source.measure()
        hasNoPosition = position == null
        if (position != null) here = position
        return position
    }

    /**
     * Shares with the group until then, in seconds since 1970, or until the person stops it. Call it only
     * after their tap, with the location allowed. A group whose relay does not answer is tried for
     * [START_LIMIT].
     */
    fun start(groupId: String, until: Long?) {
        if (start is Start.Trying) return
        val earlier = starting
        starts += 1
        val number = starts
        fun isWanted() = number == starts && start is Start.Trying
        start = Start.Trying(groupId)
        end = null
        starting = work.launch {
            // One that was given up may still be on its way, and its stop would end this one.
            earlier?.join()
            val began = time.markNow()
            var hasNoAnswer: Boolean
            while (true) {
                if (!isWanted()) return@launch
                hasNoAnswer = try {
                    val recent = here?.takeIf { now() / 1000 - it.measuredAt < RECENT }
                    shares().start(groupId, until, recent)
                    return@launch finishStart(groupId, isWanted())
                } catch (error: CancellationException) {
                    throw error
                } catch (error: Exception) {
                    CallLog.note { "location shares: a start failed: ${error::class.simpleName}" }
                    error == KannuError.NoRelayAnswered
                }
                if (!hasNoAnswer || began.elapsedNow() + RETRY_DELAY >= START_LIMIT) break
                if (isWanted()) start = Start.Trying(groupId, isWaiting = true)
                delay(RETRY_DELAY)
            }
            if (isWanted()) start = Start.Failed(groupId, hasNoAnswer)
            refresh()
        }
    }

    private suspend fun finishStart(groupId: String, isWanted: Boolean) {
        if (!isWanted) {
            // Given up while the group was being told.
            end(groupId)
            return
        }
        isSending = true
        start = null
        refresh()
        // One under way may have left before this share was there.
        sending?.join()
        send()
    }

    /** Ends a start that has not worked yet. */
    fun giveUp() {
        if (start is Start.Trying) start = null
    }

    fun startWasRead() {
        if (start is Start.Failed) start = null
    }

    /** Goes on with shares that are paused. Call it only after the person's tap. */
    suspend fun goOn() {
        attempt("reading the shares") { shares() }
        refresh()
        if (!isPaused) return
        isSending = true
        work.launch { send() }
    }

    /** Sends nothing more until [goOn], for when the phone lets Kannu go on no longer. */
    fun pause() {
        giveUp()
        isSending = false
    }

    /** Ends the account's share with the group, whichever device runs it. */
    suspend fun stop(groupId: String) {
        if (start?.groupId == groupId) start = null
        work.launch { end(groupId) }.join()
    }

    /** Ends every share of this phone. */
    suspend fun stopAll() {
        giveUp()
        work.launch { for (share in own) launch { end(share.groupId) } }.join()
    }

    private suspend fun end(groupId: String) {
        stopping += groupId
        val isElsewhere = own.none { it.groupId == groupId }
        try {
            val stopped = shares().stop(groupId)
            // The one that left the most is the one to tell of.
            if (end.let { it == null || it.groupId == groupId || stopped > it.stopped }) {
                end = End(groupId, stopped, isElsewhere)
            }
        } catch (error: CancellationException) {
            throw error
        } catch (error: Exception) {
            this.error = KannuError.of(error)
        } finally {
            stopping -= groupId
            refresh()
        }
    }

    fun endWasRead() {
        end = null
    }

    suspend fun sharers(groupId: String): List<LocationShares.Sharer> = opened?.sharers(groupId).orEmpty()

    /** Throws when the group cannot be read. */
    suspend fun openMap(groupId: String) = shares().openMap(groupId)

    suspend fun closeMap() {
        opened?.closeMap()
    }

    /** Before the invitation to the group is accepted. */
    suspend fun endBeforeAccepting(groupId: String) {
        attempt("ending before an invitation is accepted") { shares().endBeforeAccepting(groupId) }
    }

    /**
     * Ends every share before the account signs out, after which this model shares nothing more. False when
     * some group was not told.
     */
    suspend fun endAll(): Boolean {
        giveUp()
        return shares().stopAll().isEmpty().also { refresh() }
    }

    /** What is owed is kept, and the next model of the account goes on with it. */
    suspend fun close() = withContext(NonCancellable) {
        isClosed = true
        work.cancel()
        opening.withLock { opened?.close() }
    }

    companion object {
        /** How long a start goes on trying for a relay's answer. */
        val START_LIMIT = 1.minutes
        val RETRY_DELAY = 1.seconds

        /** How many seconds old a position may be that goes out with the start. */
        private const val RECENT = 60L
        private const val LOOKS_TO_RESUME = 6
    }
}

/** What the others miss of a share, and why. */
sealed interface ShareTrouble {
    /** No relay of the group answers, so they get no new position until one does. */
    data object NoAnswer : ShareTrouble

    /** No relay has taken a position since then, in seconds since 1970. */
    data class NotTaken(val since: Long, val isClockWrong: Boolean) : ShareTrouble

    companion object {
        /** How long nothing was taken before it is told, in seconds. */
        const val PATIENCE = 30L * 60

        fun of(share: LocationShares.Own, nowSeconds: Long): ShareTrouble? = when {
            share.hasNoAnswer -> NoAnswer
            nowSeconds - share.lastSentAt >= PATIENCE -> NotTaken(share.lastSentAt, share.isClockWrong)
            else -> null
        }
    }
}
