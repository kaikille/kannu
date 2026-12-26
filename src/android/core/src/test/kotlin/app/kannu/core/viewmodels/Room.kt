@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.viewmodels

import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallPeer
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.KeptCallChoices
import app.kannu.core.calls.ScreenSize
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.FakeChatService
import app.kannu.testing.testAccount
import java.time.Instant
import java.util.UUID
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.toJavaDuration
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import org.junit.Assert.assertEquals

internal const val GROUP = "group"
internal val bob = CallPeer("bob", "00000000000000b0")
internal val carol = CallPeer("carol", "00000000000000c0")

/**
 * One account's voice room model with its fakes. Events are delivered as the account's own
 * MarmotKit would deliver them, and everything they start has ended when [receive] returns.
 */
internal class Room(
    private val test: TestScope, account: String = "alice", val choices: KeptCallChoices = KeptCallChoices(test.backgroundScope),
) {
    val service = FakeChatService()
    val engine = FakeCallEngine()
    private val began = Instant.ofEpochSecond(1_800_000_000)
    private val now get() = began + (test.testScheduler.currentTime.milliseconds + paused).toJavaDuration()

    /** The time the app did not run, which the test's own clock knows nothing of. */
    private var paused = Duration.ZERO

    // Sessions and links in a known order: the first is the device's session.
    private var nextId = if (account == "alice") 0xa0 else 0xc5
    val me = CallPeer(account, "%016x".format(nextId))
    val model = VoiceRoomModel(
        testAccount(account), service, engine, test.backgroundScope, choices, now = { now },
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

    /** The app runs on for a while. */
    fun wait(time: Duration) {
        test.advanceTimeBy(time)
        test.runCurrent()
    }

    fun emit(state: CallLinkState, link: String) {
        engine.emit(state, link)
        test.runCurrent()
    }

    /** Has a device join and its link connect, and returns the engine's name for the link. */
    fun linkedTo(peer: CallPeer): String {
        receive(CallSignal.Join, peer)
        return engine.offered.last().also {
            emit(CallLinkState.Connected, it)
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
