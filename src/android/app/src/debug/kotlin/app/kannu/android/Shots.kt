package app.kannu.android

import android.graphics.Color
import android.graphics.Paint
import android.view.Surface
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import app.kannu.android.views.ChatsView
import app.kannu.android.views.ConversationView
import app.kannu.android.views.FullScreen
import app.kannu.android.views.InviteView
import app.kannu.android.views.LocalNetworkReason
import app.kannu.android.views.LocationDenied
import app.kannu.android.views.LocationMapView
import app.kannu.android.views.MembersView
import app.kannu.android.views.NewGroupView
import app.kannu.android.views.ProfileView
import app.kannu.android.views.RootView
import app.kannu.android.views.ShareDuration
import app.kannu.android.views.ShareReason
import app.kannu.android.views.SignOutDialog
import app.kannu.android.views.SoundSettings
import app.kannu.android.views.VolumeDialog
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallChoices
import app.kannu.core.calls.CallDevice
import app.kannu.core.calls.CallDevices
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.CallSound
import app.kannu.core.calls.ScreenSize
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationSource
import app.kannu.core.location.Position
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignInProgress.Action
import app.kannu.core.models.SignInProgress.Problem
import app.kannu.core.models.SignInProgress.Status
import app.kannu.core.models.SignInProgress.StepKind
import app.kannu.core.models.SignOutResult
import app.kannu.core.viewmodels.ConnectionModel
import app.kannu.core.viewmodels.ConversationModel
import app.kannu.core.viewmodels.LocationMapModel
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.SessionModel
import app.kannu.core.viewmodels.SignOutModel
import app.kannu.core.viewmodels.VoiceRoomModel
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.FakeLocationSource
import app.kannu.testing.FakePositionRelay
import app.kannu.testing.fakeLocations
import app.kannu.testing.testSignIn
import java.time.Duration
import java.time.Instant
import kotlin.time.Duration.Companion.milliseconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

// The npubs of NIP-19's own examples.
private val sam = Account(
    "5a3e", "5a3e", "npub10elfcs4fr0l0r8af98jlmgdh9c8tcxjvz9qkw038js35mp4dma8qzvjptg", "Sam")

private fun minutesAgo(minutes: Long) = Instant.now() - Duration.ofMinutes(minutes)

private fun text(id: String, sender: String, body: String, minutes: Long) = ChatMessage(
    id, sender, sender, isOwn = false, ChatMessage.Content.Text(body), minutesAgo(minutes), delivery = null)

private fun own(id: String, body: String, minutes: Long, delivery: ChatMessage.Delivery) = ChatMessage(
    id, sam.id, sam.displayName, isOwn = true, ChatMessage.Content.Text(body), minutesAgo(minutes), delivery)

private fun added(actor: String, subject: String) = ChatMessage.Content.System(
    ChatMessage.SystemEvent(ChatMessage.SystemEvent.Kind.MemberAdded, actor, subject, groupName = null))

private val hiking = Conversation(
    ChatTitle.Named("Hiking club"), 4,
    listOf(
        text("m1", "Mia", "", 300).copy(content = added("Mia", "Leo")),
        text("m2", "Mia", "Is everyone in for Saturday?", 90),
        own("m3", "Yes! Which trail?", 80, ChatMessage.Delivery.Sent),
        text(
            "m4", "Leo",
            "The Nuuksio loop, about 11 km. Bring something warm: it was below zero there last weekend and " +
                "the lake shore path is icy in the mornings.", 60),
        text("m5", "Leo", "", 40).copy(content = ChatMessage.Content.Deleted),
        text("m6", "Mia", "Saturday at 9 at the station?", 10),
        own("m7", "Works for me", 5, ChatMessage.Delivery.Pending),
        own("m8", "I can bring the thermos too", 2, ChatMessage.Delivery.Failed),
    ),
    isInvitation = false, canSend = true, canInvite = true,
)

private val chats = listOf(
    Chat(
        "hiking", ChatTitle.Named("Hiking club"), isInvitation = false,
        Chat.Preview("Mia", isOwn = false, ChatMessage.Content.Text("Saturday at 9 at the station?"), minutesAgo(10)),
        unreadCount = 2, minutesAgo(10)),
    Chat(
        "family", ChatTitle.Named("Family"), isInvitation = false,
        Chat.Preview("Sam", isOwn = true, ChatMessage.Content.Text("I'll bring the cake."), minutesAgo(26 * 60)),
        unreadCount = 0, minutesAgo(26 * 60)),
    Chat(
        "unnamed", ChatTitle.UnnamedGroup(3), isInvitation = false,
        Chat.Preview(null, isOwn = false, added("Leo", "Mia"), minutesAgo(4 * 24 * 60)),
        unreadCount = 0, minutesAgo(4 * 24 * 60)),
    Chat(
        "books", ChatTitle.Named("Book circle"), isInvitation = true, preview = null, unreadCount = 0,
        minutesAgo(30)),
)

private fun signedIn(chats: List<Chat> = app.kannu.android.chats) = FakeChatService().apply {
    storedAccounts = listOf(sam)
    chatFeed.tryEmit(chats)
    conversationFeed.tryEmit(hiking)
    groupMembers = mapOf(
        "hiking" to listOf(
            GroupMember(sam.id, "Sam"), GroupMember("mia", "Mia"), GroupMember("leo", "Leo"),
            GroupMember("noor", "Noor")))
}

/**
 * The hiking club over one made-up relay, where [sharers] share. Nobody is really where it says.
 */
private class Hikers(vararg sharers: Pair<String, Position>) {
    // The map counts nobody whose device is not in the group.
    val service = signedIn().apply {
        changeRoster("hiking") { copy(devices = groupMembers.getValue("hiking").associate { it.id to 1 }) }
    }
    val source = FakeLocationSource(at(60.1699, 24.9384, accuracy = 12))
    private val hub = FakeGroupHub().apply { add(service, sam.id) }
    private val relay = FakePositionRelay()
    private val sharers = sharers.toList()

    fun locations(scope: CoroutineScope, account: Account, service: ChatService): LocationSharesModel {
        val own = fakeLocations(scope, account, service, source, listOf(relay))
        scope.launch {
            // The hub keeps no event, so nothing would tell of a share begun before this phone listens.
            own.goOn()
            for ((name, position) in sharers) {
                val friend = FakeChatService()
                friend.groupMembers = this@Hikers.service.groupMembers
                hub.add(friend, name)
                fakeLocations(
                    scope, Account(name, name, sam.npub, name), friend, FakeLocationSource(position), listOf(relay),
                ).start("hiking", if (name == "mia") inAnHour() else null)
            }
        }
        return own
    }
}

private fun at(latitude: Double, longitude: Double, accuracy: Long, minutesAgo: Long = 0) =
    Position(latitude, longitude, accuracy, minutesAgo(minutesAgo).epochSecond)

private fun inAnHour() = Instant.now().epochSecond + 3600

private val friends = arrayOf(
    "mia" to at(60.1712, 24.9414, accuracy = 25), "leo" to at(60.1650, 24.9690, accuracy = 80, minutesAgo = 12))

@Composable
private fun OpenMap(hikers: Hikers, script: suspend LocationSharesModel.() -> Unit = {}) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val locations = remember { hikers.locations(application.scope, sam, hikers.service) }
    LaunchedEffect(locations) { locations.script() }
    LocationMapView(
        remember { LocationMapModel(sam, "hiking", hikers.service, locations) }, "Hiking club", canShare = true) {}
}

/** Shares with the hiking club, and with the family too when [isWithFamily]. */
private suspend fun LocationSharesModel.share(isWithFamily: Boolean = false) {
    start("hiking", inAnHour())
    snapshotFlow { own.size }.first { it == 1 }
    if (!isWithFamily) return
    start("family", null)
    snapshotFlow { own.size }.first { it == 2 }
}

private fun steps(vararg last: SignInProgress.Step) = listOf(
    SignInProgress.Step(StepKind.Profile, Status.Passed, emptyList(), emptyList()),
    SignInProgress.Step(StepKind.Follows, Status.Skipped, emptyList(), emptyList()),
) + last

private val problems = testSignIn(
    steps = steps(
        SignInProgress.Step(
            StepKind.Relays, Status.NeedsInput, listOf(Action.Retry, Action.UseRecommendedRelays),
            listOf(Problem.Missing)),
        SignInProgress.Step(
            StepKind.InboxRelays, Status.Failed, listOf(Action.Retry, Action.ContinueWithout),
            listOf(Problem.Unreachable)),
        SignInProgress.Step(StepKind.KeyPackage, Status.Pending, emptyList(), emptyList())),
    proposal = SignInProgress.Proposal(StepKind.Relays, listOf("wss://relay.primal.net"), isInconclusive = true))

private val notice = testSignIn(
    steps = steps(
        SignInProgress.Step(StepKind.Relays, Status.Passed, emptyList(), emptyList()),
        SignInProgress.Step(StepKind.InboxRelays, Status.Passed, emptyList(), emptyList()),
        SignInProgress.Step(StepKind.DeviceNotice, Status.NeedsInput, listOf(Action.ContinueAnyway), emptyList()),
        SignInProgress.Step(StepKind.KeyPackage, Status.Checking, emptyList(), emptyList())),
).copy(otherDevices = SignInProgress.OtherDevices.Possible)

@Composable
private fun Root(
    service: FakeChatService, makeEngine: () -> FakeCallEngine = ::FakeCallEngine,
    makeLocations: (CoroutineScope, Account, ChatService) -> LocationSharesModel = ::fakeLocations,
    afterLoading: suspend (SessionModel) -> Unit = {},
) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val session = remember { SessionModel(application.scope, makeEngine, makeLocations) { service } }
    LaunchedEffect(session) {
        session.load()
        afterLoading(session)
    }
    RootView(session)
}

private class RoomScript(val engine: FakeCallEngine, private val service: FakeChatService) {
    /** The links that bring speech. Any other that is connected brings no sound, as a muted person's does. */
    val speaking = mutableSetOf<String>()
    private val sessions = mutableMapOf<String, String>()

    fun receive(signal: CallSignal, account: String, groupId: String = "hiking") {
        val session = sessions.getOrPut(account) { CallSignal.randomId() }
        val message = GroupMessage(
            account + signal.kind, account, signal.kind, signal.content(session), emptyList(), Instant.now())
        service.groupEvents.tryEmit(GroupEvent(sam.id, groupId, GroupEvent.Payload.Message(message)))
    }

    suspend fun carrySound(): Nothing {
        var signs = 0L
        while (true) {
            signs += 1
            engine.offered.forEach {
                engine.sounds[it] =
                    if (it in speaking) CallSound(packets = signs, signs, loudness = 20) else CallSound(0, signs, null)
            }
            delay(50)
        }
    }

    fun shareAScreen() {
        engine.draw = ::drawPage
        engine.emit(ScreenSize(1470, 956), engine.offered[0])
    }
}

/**
 * Every state a person can be in: one speaks and is played quietly, one's link failed, one is being
 * connected, and the account's other device is deafened, all with the microphone here muted.
 */
private suspend fun VoiceRoomModel.fill(
    script: RoomScript, others: List<String> = listOf("leo", "mia", "noor", sam.id),
) {
    join("hiking")
    others.forEach {
        script.receive(CallSignal.Join, it)
        delay(50)
    }
    while (script.engine.offered.size < others.size) delay(50)
    script.engine.emit(CallLinkState.Connected, script.engine.offered[0])
    script.engine.emit(CallLinkState.Failed, script.engine.offered[1])
    script.speaking += script.engine.offered[0]
    setVolume(others[0], 30)
    if (sam.id in others) {
        script.engine.emit(CallLinkState.Connected, script.engine.offered[others.indexOf(sam.id)])
        script.receive(CallSignal.Here(isDeafened = true, number = 1), sam.id)
    }
    setMuted(true)
}

private val phones = CallDevices(
    listOf(
        CallDevice(1, CallDevice.Kind.Speaker, null), CallDevice(2, CallDevice.Kind.Earpiece, null),
        CallDevice(3, CallDevice.Kind.Bluetooth, "WH-1000XM5")),
    current = CallDevice(3, CallDevice.Kind.Bluetooth, "WH-1000XM5"))

/** A room in which the first member shares a screen of the size a laptop has. */
private suspend fun VoiceRoomModel.fillWithAScreen(script: RoomScript) {
    fill(script)
    script.shareAScreen()
}

private fun drawPage(surface: Surface) {
    val canvas = surface.lockHardwareCanvas()
    val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    canvas.drawColor(Color.WHITE)
    paint.color = Color.rgb(40, 60, 110)
    canvas.drawRect(0f, 0f, canvas.width.toFloat(), canvas.height * 0.12f, paint)
    paint.textSize = canvas.height * 0.07f
    canvas.drawText("Route for Saturday", canvas.width * 0.06f, canvas.height * 0.3f, paint)
    paint.color = Color.LTGRAY
    for (line in 0..4) {
        val top = canvas.height * (0.42f + line * 0.1f)
        canvas.drawRect(canvas.width * 0.06f, top, canvas.width * 0.94f, top + canvas.height * 0.04f, paint)
    }
    surface.unlockCanvasAndPost(canvas)
}

@Composable
private fun rememberRoom(
    service: FakeChatService, script: suspend VoiceRoomModel.(RoomScript) -> Unit,
): VoiceRoomModel {
    val application = LocalContext.current.applicationContext as KannuApplication
    val engine = remember { FakeCallEngine() }
    val voiceRoom = remember { VoiceRoomModel(sam, service, engine, application.scope) }
    LaunchedEffect(voiceRoom) {
        launch { voiceRoom.observe() }
        // The last of the flows it reads.
        engine.audioState.subscriptionCount.first { it > 0 }
        val room = RoomScript(engine, service)
        launch { room.carrySound() }
        voiceRoom.script(room)
    }
    return voiceRoom
}

@Composable
private fun rememberConversation(service: FakeChatService): ConversationModel {
    val application = LocalContext.current.applicationContext as KannuApplication
    return remember { ConversationModel(sam, "hiking", service, application.scope) }
}

@Composable
private fun OpenChat(
    service: FakeChatService, isConnectionLost: Boolean = false, hikers: Hikers? = null,
    script: suspend VoiceRoomModel.(RoomScript) -> Unit = {},
) = ConversationView(
    rememberConversation(service), service, rememberRoom(service, script), rememberLocations(service, hikers),
    isConnectionLost) {}

@Composable
private fun rememberLocations(service: FakeChatService, hikers: Hikers?): LocationSharesModel {
    val application = LocalContext.current.applicationContext as KannuApplication
    return remember {
        (hikers?.locations(application.scope, sam, service) ?: fakeLocations(application.scope, sam, service))
            .also { it.follow(listOf("hiking")) }
    }
}

/** From nowhere, the message field is the last stop. */
private fun FocusManager.focusTheField() = moveFocus(FocusDirection.Previous)

@Composable
private fun SigningIn(progress: SignInProgress) = Root(FakeChatService().apply {
    storedAccounts = listOf(sam)
    pending = progress
    signInResults = List(9) { progress }
})

@Composable
private fun SignedIn(
    service: FakeChatService, afterLoading: suspend (SessionModel) -> Unit = {},
    view: @Composable (SessionModel, SessionModel.Phase.Ready) -> Unit,
) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val session = remember { SessionModel(application.scope, ::FakeCallEngine, ::fakeLocations) { service } }
    LaunchedEffect(session) {
        session.load()
        afterLoading(session)
    }
    (session.phase as? SessionModel.Phase.Ready)?.let { view(session, it) }
}

@Composable
private fun Profile(service: FakeChatService, afterLoading: suspend (SessionModel) -> Unit = {}) =
    SignedIn(service, afterLoading) { session, ready ->
        ProfileView(session, ready, { id -> (chats.find { it.id == id }?.title as? ChatTitle.Named)?.name }) {}
    }

val shots: Map<String, @Composable () -> Unit> = mapOf(
    "loading" to { Root(FakeChatService().apply { beforeAnswering = { awaitCancellation() } }) },
    "storage-busy" to { Root(FakeChatService().apply { failure = KannuError.StorageBusy }) },
    "account-unreadable" to { Root(FakeChatService().apply { failure = KannuError.AccountUnreadable }) },
    "welcome" to { Root(FakeChatService()) },
    "sign-in-problems" to { SigningIn(problems) },
    "sign-in-notice" to { SigningIn(notice) },
    "chats" to { Root(signedIn()) },
    "chats-publishing" to { Root(signedIn().apply { setupStates = listOf(AccountSetupState.Publishing) }) },
    "chats-empty" to { Root(signedIn(chats = emptyList())) },
    "error" to { Root(signedIn()) { it.error = KannuError.Other("the relay closed the connection") } },
    "chats-failing" to {
        Root(signedIn().apply { chatListFailure = KannuError.Other("the relay closed the connection") })
    },
    "chats-offline" to {
        SignedIn(signedIn().apply { hasRelay = false }) { session, ready ->
            // The app itself waits 15 seconds.
            val connection = remember { ConnectionModel(ready.service, interval = 100.milliseconds) }
            ChatsView(session, ready.copy(connection = connection))
        }
    },
    "conversation" to { OpenChat(signedIn()) },
    "conversation-offline" to { OpenChat(signedIn(), isConnectionLost = true) },
    "conversation-keyboard" to {
        val focus = LocalFocusManager.current
        OpenChat(signedIn()) {
            delay(500)
            focus.focusTheField()
        }
    },
    "room-empty" to { OpenChat(signedIn()) { join("hiking") } },
    "room" to { OpenChat(signedIn()) { fill(it) } },
    "room-screen" to { OpenChat(signedIn()) { fillWithAScreen(it) } },
    "room-screen-keyboard" to {
        val focus = LocalFocusManager.current
        OpenChat(signedIn()) {
            fill(it, listOf("leo", "mia"))
            it.shareAScreen()
            focus.focusTheField()
        }
    },
    "room-screen-full" to {
        val voiceRoom = rememberRoom(signedIn()) { fillWithAScreen(it) }
        voiceRoom.shownSharer?.let { FullScreen(voiceRoom, it) {} }
    },
    "room-on-hold" to {
        OpenChat(signedIn()) {
            fill(it)
            it.engine.audioState.value = CallAudioState.OnHold
        }
    },
    "room-microphone-failed" to {
        OpenChat(signedIn()) {
            fill(it)
            it.engine.audioState.value = CallAudioState.MicrophoneFailed
        }
    },
    "room-elsewhere" to {
        OpenChat(signedIn()) {
            join("family")
            it.receive(CallSignal.Join, "mia")
            it.receive(CallSignal.Join, "leo")
        }
    },
    "room-deafened" to {
        OpenChat(signedIn()) {
            fill(it)
            setMuted(false)
            setDeafened(true)
        }
    },
    "room-speaking" to {
        OpenChat(signedIn()) {
            fill(it, listOf("leo", "mia"))
            it.speaking += it.engine.offered[1]
            it.engine.emit(CallLinkState.Connected, it.engine.offered[1])
            setMuted(false)
            it.engine.loudness = 20
        }
    },
    "room-volume" to {
        val voiceRoom = rememberRoom(signedIn()) { fill(it) }
        voiceRoom.participants.firstOrNull { it.volume != CallChoices.NORMAL_VOLUME }?.let {
            VolumeDialog(voiceRoom, it) {}
        }
    },
    "room-sound" to {
        val voiceRoom = rememberRoom(signedIn()) {
            it.engine.devices.value = phones
            join("hiking")
        }
        SoundSettings(voiceRoom) {}
    },
    "room-chats" to {
        val engine = remember { FakeCallEngine() }
        val service = remember { signedIn() }
        Root(service, { engine }) {
            val voiceRoom = (it.phase as SessionModel.Phase.Ready).voiceRoom
            val room = RoomScript(engine, service)
            RoomScript(engine, service).receive(CallSignal.Join, "noor", "family")
            coroutineScope {
                launch { room.carrySound() }
                voiceRoom.fill(room)
            }
        }
    },
    "local-network" to { LocalNetworkReason({}, {}, {}) },
    "microphone-denied" to {
        Root(signedIn()) { (it.phase as SessionModel.Phase.Ready).voiceRoom.error = KannuError.MicrophoneDenied }
    },
    "conversation-closed" to {
        val service = signedIn()
        service.conversationFeed.tryEmit(hiking.copy(canSend = false, canInvite = false))
        OpenChat(service)
    },
    "new-group" to { NewGroupView(sam, signedIn(), {}) {} },
    "invite" to { InviteView(sam, "hiking", signedIn()) {} },
    "members" to { MembersView(sam, "hiking", signedIn()) {} },
    "your-key" to { Profile(signedIn()) },
    "your-key-sharing" to { Profile(signedIn()) { it.locations!!.share(isWithFamily = true) } },
    "chats-sharing" to { Root(signedIn()) { it.locations!!.share() } },
    "chats-sharing-paused" to {
        Root(signedIn()) {
            it.locations!!.share(isWithFamily = true)
            it.locations!!.pause()
        }
    },
    "chats-share-ended" to {
        val service = signedIn()
        Root(service) {
            it.locations!!.share()
            service.sendFailure = KannuError.Other("the relay closed the connection")
            it.locations!!.stop("hiking")
        }
    },
    "conversation-map-count" to {
        val hikers = remember { Hikers(*friends) }
        OpenChat(hikers.service, hikers = hikers)
    },
    "map" to { OpenMap(remember { Hikers(*friends) }) },
    "map-nobody" to { OpenMap(remember { Hikers().apply { source.access = LocationSource.Access.None } }) },
    "map-sharing" to { OpenMap(remember { Hikers(*friends) }) { share() } },
    "map-sharing-rough" to {
        OpenMap(remember { Hikers(*friends).apply { source.access = LocationSource.Access.Rough } }) { share() }
    },
    "map-location-off" to {
        OpenMap(remember { Hikers(*friends).apply { source.isOn = false } }) { share() }
    },
    "map-share-waiting" to {
        OpenMap(remember { Hikers(*friends).apply { service.silentGroups += "hiking" } }) {
            start("hiking", inAnHour())
        }
    },
    "map-share-paused" to {
        OpenMap(remember { Hikers(*friends) }) {
            share()
            pause()
        }
    },
    "share-reason" to { ShareReason({}, {}) },
    "share-how-long" to { ShareDuration("Hiking club", {}, {}) },
    "share-denied" to { LocationDenied(R.string.share_denied) {} },
    "map-denied" to { LocationDenied(R.string.map_denied) {} },
    "signing-out" to {
        val service = signedIn()
        Root(service) {
            service.beforeAnswering = { awaitCancellation() }
            it.signOut()
        }
    },
    "sign-out" to { SignOutQuestion(OnlyAdminChats(emptyList(), isComplete = true)) },
    "sign-out-only-admin" to {
        SignOutQuestion(
            OnlyAdminChats(listOf(ChatTitle.Named("Hiking club"), ChatTitle.UnnamedGroup(3)), isComplete = false))
    },
    "sign-out-incomplete" to {
        Root(FakeChatService().apply {
            unreadSignOut = SignOutResult(
                groupsNotLeft = 2, groupsOfOtherDevice = 1, isKeyPackageLeft = true, areDevicesNotReached = true,
                isRemoved = false)
        })
    },
    "sign-out-interrupted" to {
        Root(FakeChatService().apply { unreadSignOut = SignOutResult.interrupted.copy(isRemoved = true) })
    },
    "sign-out-unfinished" to { Root(signedIn().apply { unreadSignOut = SignOutResult.interrupted }) },
)

@Composable
private fun SignOutQuestion(chats: OnlyAdminChats) {
    val service = signedIn()
    service.onlyAdminChats = chats
    Profile(service)
    SignOutDialog(remember { SignOutModel(sam, service) }, {}, {}, {})
}
