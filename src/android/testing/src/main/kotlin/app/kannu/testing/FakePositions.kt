package app.kannu.testing

import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShareStore
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationSource
import app.kannu.core.location.OwnLocationShare
import app.kannu.core.location.Position
import app.kannu.core.location.PositionEvent
import app.kannu.core.location.PositionNotTaken
import app.kannu.core.location.PositionTransport
import app.kannu.core.models.Account
import app.kannu.core.viewmodels.LocationSharesModel
import kotlin.coroutines.ContinuationInterceptor
import kotlin.time.TimeSource
import kotlinx.coroutines.CoroutineScope

/**
 * A relay in memory that keeps the newest event of each key and hands it to whoever asks for that key,
 * and then each next one. It has no clock, so nothing expires there: a real relay may keep an expired
 * event too.
 */
class FakePositionRelay {
    var refuses = false

    /** Whether a refusal names the event's time, as with a clock that is wrong. */
    var isClockWrong = false

    /** Runs before the relay takes an event. */
    var onSend: suspend (PositionEvent) -> Unit = {}

    /** Every event the relay took, in order. */
    val events = mutableListOf<PositionEvent>()

    /** What it was asked for, in order. */
    val asked = mutableListOf<Set<String>>()
    private val kept = mutableMapOf<String, PositionEvent>()
    private val subscribers = mutableListOf<Subscriber>()

    internal class Subscriber(val authors: Set<String>, val onEvent: (PositionEvent) -> Unit)

    /** The keys that it hands events of to someone now. */
    val watched: Set<String> get() = subscribers.flatMap { it.authors }.toSet()

    suspend fun carry(event: PositionEvent) {
        onSend(event)
        if (refuses) throw PositionNotTaken("the fake relay refuses", isClockWrong)
        events += event
        if ((kept[event.pubkey]?.createdAt ?: 0) >= event.createdAt) return
        kept[event.pubkey] = event
        push(event)
    }

    /**
     * Hands an event to those who asked for its key and keeps nothing, as a relay that repeats or makes up
     * an event would.
     */
    fun push(event: PositionEvent) {
        for (subscriber in subscribers.toList()) if (event.pubkey in subscriber.authors) subscriber.onEvent(event)
    }

    internal fun subscribe(subscriber: Subscriber) {
        asked += subscriber.authors
        subscribers += subscriber
        subscriber.authors.mapNotNull(kept::get).forEach(subscriber.onEvent)
    }

    internal fun unsubscribe(subscriber: Subscriber) {
        subscribers -= subscriber
    }
}

class FakePositionTransport(private val relays: List<FakePositionRelay>) : PositionTransport {
    private var subscriber: FakePositionRelay.Subscriber? = null
    private var isClosed = false

    override suspend fun send(event: PositionEvent, reach: PositionTransport.Reach) {
        if (isClosed) throw PositionNotTaken("the fake transport is closed")
        val refusals = relays.mapNotNull { relay ->
            try {
                relay.carry(event)
                null
            } catch (refusal: PositionNotTaken) {
                refusal
            }
        }
        val isTaken = if (reach == PositionTransport.Reach.All) refusals.isEmpty() else refusals.size < relays.size
        if (!isTaken) throw refusals.last()
    }

    override fun subscribe(authors: Set<String>, onEvent: (PositionEvent) -> Unit) {
        unsubscribe()
        if (authors.isEmpty()) return
        val asking = FakePositionRelay.Subscriber(authors, onEvent).also { subscriber = it }
        for (relay in relays) relay.subscribe(asking)
    }

    override fun close() {
        isClosed = true
        unsubscribe()
    }

    private fun unsubscribe() {
        subscriber?.let { gone -> relays.forEach { it.unsubscribe(gone) } }
        subscriber = null
    }
}

/**
 * A store in memory. Given to a second `LocationShares` it stands for a restart, and with one of its
 * [saved] lists for a phone stopped right after that save.
 */
class FakeLocationShareStore(vararg kept: Pair<String, List<OwnLocationShare>>) : LocationShareStore {
    private val shares = mutableMapOf(*kept)
    var failure: KannuError? = null

    /** Fails every save of a share, as a full disk does. An empty list can still be saved. */
    var isFull = false
    var onSave: () -> Unit = {}

    /** Every list that was saved, in order. */
    val saved = mutableListOf<List<OwnLocationShare>>()

    override fun load(accountId: String): List<OwnLocationShare> {
        failure?.let { throw it }
        return shares[accountId].orEmpty()
    }

    override fun save(accountId: String, shares: List<OwnLocationShare>) {
        failure?.let { throw it }
        if (isFull && shares.isNotEmpty()) throw KannuError.Other("the disk is full")
        this.shares[accountId] = shares
        saved += shares
        onSave()
    }
}

/** A phone that stands at [position], or finds none for null. */
class FakeLocationSource(var position: Position? = null) : LocationSource {
    override var access = LocationSource.Access.Precise
    override var isOn = true

    /** Runs before each answer. */
    var onMeasure: suspend () -> Unit = {}
    var measured = 0

    override suspend fun measure(): Position? {
        measured += 1
        onMeasure()
        return position
    }
}

/** An account's shares over the fakes, on the scope's own thread. */
fun fakeLocations(
    scope: CoroutineScope, account: Account, service: ChatService,
    source: LocationSource = FakeLocationSource(), relays: List<FakePositionRelay> = listOf(FakePositionRelay()),
    store: LocationShareStore = FakeLocationShareStore(), time: TimeSource = TimeSource.Monotonic,
    now: () -> Long = System::currentTimeMillis, wasStoppedOutside: () -> Boolean = { false },
): LocationSharesModel = LocationSharesModel(
    scope, source, time = time, now = now, wasStoppedOutside = wasStoppedOutside,
) {
    val thread = checkNotNull(scope.coroutineContext[ContinuationInterceptor])
    LocationShares.open(account, service, FakePositionTransport(relays), store, thread, now)
}

/** With the fakes' own settings, as a session makes them. */
fun fakeLocations(scope: CoroutineScope, account: Account, service: ChatService): LocationSharesModel =
    fakeLocations(scope, account, service, FakeLocationSource())
