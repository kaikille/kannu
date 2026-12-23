package app.kannu.android

import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import app.kannu.android.views.ConversationView
import app.kannu.android.views.InviteView
import app.kannu.android.views.LocalNetworkReason
import app.kannu.android.views.MembersView
import app.kannu.android.views.NewGroupView
import app.kannu.android.views.ProfileView
import app.kannu.android.views.RootView
import app.kannu.android.views.SignOutDialog
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallSignal
import app.kannu.core.client.KannuError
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
import app.kannu.core.viewmodels.ConversationModel
import app.kannu.core.viewmodels.SessionModel
import app.kannu.core.viewmodels.SignOutModel
import app.kannu.core.viewmodels.VoiceRoomModel
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.FakeChatService
import app.kannu.testing.testSignIn
import java.time.Duration
import java.time.Instant
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.yield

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
private fun Root(service: FakeChatService, afterLoading: suspend (SessionModel) -> Unit = {}) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val session = remember { SessionModel(application.scope, ::FakeCallEngine) { service } }
    LaunchedEffect(session) {
        session.load()
        afterLoading(session)
    }
    RootView(session)
}

private class RoomScript(val engine: FakeCallEngine, private val service: FakeChatService) {
    fun receive(signal: CallSignal, account: String) {
        val message = GroupMessage(
            account + signal.kind, account, signal.kind, signal.content(CallSignal.randomId()), emptyList(), Instant.now())
        service.groupEvents.tryEmit(GroupEvent(sam.id, "hiking", GroupEvent.Payload.Message(message)))
    }
}

/** Every state a link can be in, and the account's other device, with the microphone muted. */
private suspend fun VoiceRoomModel.fill(script: RoomScript) {
    join("hiking")
    listOf("leo", "mia", "noor", sam.id).forEach {
        script.receive(CallSignal.Join, it)
        delay(50)
    }
    script.engine.emit(CallLinkState.Connected, script.engine.offered[0])
    script.engine.emit(CallLinkState.Failed, script.engine.offered[1])
    setMuted(true)
}

@Composable
private fun OpenChat(service: FakeChatService, script: suspend VoiceRoomModel.(RoomScript) -> Unit = {}) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val engine = remember { FakeCallEngine() }
    val voiceRoom = remember { VoiceRoomModel(sam, service, engine, application.scope) }
    LaunchedEffect(voiceRoom) {
        launch { voiceRoom.observe() }
        yield()
        voiceRoom.script(RoomScript(engine, service))
    }
    ConversationView(remember { ConversationModel(sam, "hiking", service) }, service, voiceRoom) {}
}

@Composable
private fun SigningIn(progress: SignInProgress) = Root(FakeChatService().apply {
    storedAccounts = listOf(sam)
    pending = progress
    signInResults = List(9) { progress }
})

@Composable
private fun Profile(service: FakeChatService, afterLoading: suspend (SessionModel) -> Unit = {}) {
    val application = LocalContext.current.applicationContext as KannuApplication
    val session = remember { SessionModel(application.scope, ::FakeCallEngine) { service } }
    LaunchedEffect(session) {
        session.load()
        afterLoading(session)
    }
    (session.phase as? SessionModel.Phase.Ready)?.let { ProfileView(session, it) {} }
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
    "conversation" to { OpenChat(signedIn()) },
    "room-empty" to { OpenChat(signedIn()) { join("hiking") } },
    "room" to { OpenChat(signedIn()) { fill(it) } },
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
    "room-chats" to { Root(signedIn()) { (it.phase as SessionModel.Phase.Ready).voiceRoom.join("hiking") } },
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
