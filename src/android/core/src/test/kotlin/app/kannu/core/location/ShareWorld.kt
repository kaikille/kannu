package app.kannu.core.location

import app.kannu.core.client.KannuError
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.FakeLocationShareStore
import app.kannu.testing.FakePositionRelay
import app.kannu.testing.FakePositionTransport
import app.kannu.testing.testAccount
import java.time.Instant
import kotlin.coroutines.ContinuationInterceptor
import kotlin.coroutines.CoroutineContext
import kotlin.time.Duration
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.async
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.yield

internal const val GROUP = "group"
internal const val OTHER = "other"

/** In seconds since 1970, as every time here. */
internal const val START = 1_767_225_600L
internal const val DAY = 24 * 3600L
internal val offline = KannuError.Other("offline")

/** The error an action ends with, or null. */
internal suspend fun errorOf(action: suspend () -> Unit): KannuError? = try {
    action()
    null
} catch (error: KannuError) {
    error
}

/** The [number]th key of a test, a fixed one. */
internal fun numberedKey(number: Int): PositionKey = PositionKey.fromSecretHex("%064x".format(null, number))!!

/** The world the devices share: a clock, a group and two relays. */
@OptIn(ExperimentalCoroutinesApi::class)
internal class ShareWorld(private val scope: TestScope) {
    /** Another world beside this one, in the same time. */
    constructor(beside: ShareWorld) : this(beside.scope)

    /** In milliseconds. */
    var now = START * 1000
    val hub = FakeGroupHub { Instant.ofEpochMilli(now) }
    val relay = FakePositionRelay()
    val secondRelay = FakePositionRelay()
    val context: CoroutineContext = scope.coroutineContext[ContinuationInterceptor]!!
    private val devices = mutableListOf<Device>()

    val seconds: Long get() = now / 1000
    fun pass(seconds: Long) {
        now += seconds * 1000
    }

    fun setRelaysRefuse(refuse: Boolean) {
        relay.refuses = refuse
        secondRelay.refuses = refuse
    }

    /** Runs what is due. */
    fun settle() = scope.runCurrent()

    /** Lets the time of the waits pass, which the devices' clocks know nothing of. */
    fun wait(time: Duration) {
        scope.advanceTimeBy(time)
        settle()
    }

    /** Begins something and runs it until it waits. */
    fun <T> begin(action: suspend () -> T): Deferred<T> = scope.async { action() }.also { settle() }

    suspend fun device(
        accountId: String, store: FakeLocationShareStore = FakeLocationShareStore(),
    ): Device = Device(accountId, store).also {
        devices += it
        it.restart()
    }

    suspend fun close() = devices.forEach { it.stop() }

    /** One device of an account: its location shares and their fakes. */
    inner class Device(val accountId: String, var store: FakeLocationShareStore) {
        /** Added to the world's clock, in milliseconds. */
        var behind = 0L
        val world get() = this@ShareWorld
        val service = FakeChatService().apply {
            for (id in listOf(GROUP, OTHER)) setMembers(id, "alice", "bob", "carol")
            clock = { Instant.ofEpochMilli(this@ShareWorld.now) }
            this@ShareWorld.hub.add(this, accountId)
        }
        private var open: LocationShares? = null
        val shares: LocationShares get() = open!!

        suspend fun stop() {
            open?.close()
            open = null
        }

        suspend fun restart() {
            stop()
            open = LocationShares.open(
                testAccount(accountId), service, FakePositionTransport(listOf(relay, secondRelay)), store,
                context, now = { this@ShareWorld.now + behind })
        }

        /** Waits for the looks that a start or a stop set off, and leaves none under way. */
        suspend fun rest() {
            restart()
            shares.follow(GROUP)
        }

        /** Delivers a notice to this device alone, as its MarmotKit would. */
        fun receive(notice: LocationShareNotice, sender: String) = push(
            GroupEvent.Payload.Message(GroupMessage(
                "message", sender, notice.kind, notice.content(), emptyList(),
                Instant.ofEpochMilli(this@ShareWorld.now))))

        fun groupChanged() = push(GroupEvent.Payload.StateChanged)
        fun left() = push(GroupEvent.Payload.Left)
        fun push(payload: GroupEvent.Payload, to: String = accountId) =
            service.pushEvent(GroupEvent(to, GROUP, payload))

        /** As [push], from inside a call: goes on once what follows the group's events has it. */
        suspend fun leaveAndHeed() {
            left()
            repeat(5) { yield() }
        }

        suspend fun sharer(id: String): LocationShares.Sharer? {
            settle()
            return shares.sharers(GROUP).find { it.accountId == id }
        }

        suspend fun position(id: String): Position? = sharer(id)?.position
        suspend fun latitude(id: String): Double? = position(id)?.latitude
        suspend fun ownEnds(): List<Pair<String, Long?>> = shares.own().map { it.groupId to it.until }

        fun here(latitude: Double = 1.5) = Position(latitude, 2.5, 5, this@ShareWorld.seconds)

        /** What became of the position in the group, or null when it went to nobody there. */
        suspend fun send(latitude: Double = 1.5): LocationShares.Outcome? = shares.send(here(latitude))[GROUP]

        fun sent(): List<LocationShareNotice> =
            service.sentEvents.mapNotNull { LocationShareNotice.parse(it.kind, it.content) }

        fun announced(): List<LocationShareNotice.On> = sent().filterIsInstance<LocationShareNotice.On>()
        val kept: List<OwnLocationShare> get() = store.load(accountId)
    }
}

/** Runs a test in a world of its own. */
internal fun runInWorld(test: suspend ShareWorld.() -> Unit) = runTest {
    val world = ShareWorld(this)
    try {
        world.test()
    } finally {
        world.close()
    }
}

/** A share as another member's 4840 names it, whose events a test makes itself. */
internal data class Announced(
    val number: Int, val share: String = "a1000000000000000000000000000001", val key: String = "7".repeat(64),
) {
    val author: PositionKey = numberedKey(number)

    /** [at] is in milliseconds. */
    fun on(at: Long = START * 1000, until: Long? = null) =
        LocationShareNotice.On(share, at, author.publicKey, key, until)

    fun event(latitude: Double, createdAt: Long): PositionEvent =
        PositionEvent.make(Position(latitude, 2.5, 5, createdAt), author, key, createdAt)!!

    fun closing(createdAt: Long): PositionEvent = PositionEvent.make(null, author, key, createdAt)!!
}

/** Alice shares with a group whose map Bob has open. */
internal fun sharing(test: suspend ShareWorld.(alice: ShareWorld.Device, bob: ShareWorld.Device) -> Unit) =
    runInWorld {
        val alice = device("alice")
        val bob = device("bob")
        bob.shares.follow(GROUP)
        bob.shares.openMap(GROUP)
        test(alice, bob)
    }

/** Sends a position, waits a minute and changes the group, so that the next one needs a new key. */
internal suspend fun ShareWorld.shareUntilAKeyIsDue(
    alice: ShareWorld.Device, bob: ShareWorld.Device,
): LocationShareNotice.On {
    alice.shares.start(GROUP)
    check(alice.send(1.0) == LocationShares.Outcome.Sent)
    check(bob.latitude("alice") == 1.0)
    pass(60)
    alice.service.setDeviceCount(GROUP, "bob", 2)
    return alice.announced()[0]
}

/** What an event holds, or null for one that is not under the keys a 4840 named. */
internal fun PositionEvent.under(notice: LocationShareNotice.On): OpenedPosition? =
    if (pubkey == notice.author) open(notice.key) else null

internal fun PositionEvent.closes(notice: LocationShareNotice.On): Boolean = under(notice) == OpenedPosition(null)
