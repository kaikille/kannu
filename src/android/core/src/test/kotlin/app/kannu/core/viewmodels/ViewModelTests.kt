@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.viewmodels

import androidx.compose.runtime.snapshots.Snapshot
import app.kannu.core.calls.CallChoices
import app.kannu.core.calls.CallSignal
import app.kannu.core.calls.KeptCallChoices
import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShareNotice
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.FakeChatService
import app.kannu.testing.FakeGroupHub
import app.kannu.testing.fakeLocations
import app.kannu.testing.testAccount
import app.kannu.testing.testChat
import app.kannu.testing.testConversation
import app.kannu.testing.testMessage
import app.kannu.testing.testSignIn
import java.time.Instant
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SessionModelTests {
    private fun TestScope.session(service: FakeChatService) =
        SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) { service }

    private val SessionModel.readyAccount get() = (phase as SessionModel.Phase.Ready).account.id

    @Test fun aDeviceWithNoAccountShowsTheWelcomeScreen() = runTest {
        val model = session(FakeChatService())
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
    }

    @Test fun aStorageRootAnotherProcessHoldsIsReported() = runTest {
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) { throw KannuError.StorageBusy }
        model.load()
        assertEquals(SessionModel.Phase.Unavailable(KannuError.StorageBusy), model.phase)
    }

    /** Opens a service that [breaks] the first time, and none beside one that is still open. */
    private fun TestScope.reopening(breaks: FakeChatService.() -> Unit): SessionModel {
        val opened = mutableListOf<FakeChatService>()
        return SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            if (opened.any { !it.isClosed }) throw KannuError.StorageBusy
            FakeChatService().also {
                if (opened.isEmpty()) it.breaks()
                opened += it
            }
        }
    }

    @Test fun aStartThatFailedLetsTheNextTryOpenTheStorage() = runTest {
        val model = reopening { failure = KannuError.Other("no") }
        model.load()
        assertEquals(SessionModel.Phase.Unavailable(KannuError.Other("no")), model.phase)
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
    }

    @Test fun accountsThatCouldNotBeReadAreReadByTheNextTry() = runTest {
        val model = reopening { accountsFailure = KannuError.Other("no") }
        model.load()
        assertEquals(SessionModel.Phase.Unavailable(KannuError.Other("no")), model.phase)
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
    }

    @Test fun creatingAnAccountEntersTheChatsAndWatchesPublication() = runTest {
        val service = FakeChatService()
        service.setupStates = listOf(
            AccountSetupState.LocalReady, AccountSetupState.Publishing, AccountSetupState.NetworkReady)
        val model = session(service)
        model.load()
        model.createAccount()
        assertEquals("created", model.readyAccount)
        runCurrent()
        assertEquals(AccountSetupState.LocalReady, model.pendingSetup)
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertEquals(AccountSetupState.Publishing, model.pendingSetup)
        advanceTimeBy(1.seconds)
        assertNull(model.pendingSetup)
    }

    @Test fun anExistingAccountOpensWithoutTheWelcomeScreen() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        assertEquals("alice", model.readyAccount)
    }

    @Test fun anUnfinishedSignInResumesAfterARestart() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("imported"))
        service.pending = testSignIn()
        val model = session(service)
        model.load()
        assertTrue(model.phase is SessionModel.Phase.SigningIn)
    }

    @Test fun aBadSecretKeyStaysOnTheWelcomeScreenWithAnError() = runTest {
        val model = session(FakeChatService())
        model.load()
        model.signIn("npub1abc")
        assertEquals(KannuError.InvalidSecretKey, model.error)
        assertEquals(SessionModel.Phase.Welcome, model.phase)
    }

    @Test fun aFinishedSignInEntersTheChats() = runTest {
        val service = FakeChatService()
        service.signInResults = listOf(testSignIn(1), testSignIn(2, isReady = true))
        val model = session(service)
        model.load()
        model.signIn("nsec1abc")
        val signIn = (model.phase as SessionModel.Phase.SigningIn).model
        service.storedAccounts = listOf(testAccount("imported"))
        backgroundScope.launch { signIn.run() }
        runCurrent()
        assertEquals("imported", model.readyAccount)
    }

    @Test fun signingOutRemovesTheAccountAndShowsTheWelcomeScreen() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        model.signOut()
        assertEquals(listOf("alice"), service.signedOut)
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertNull(model.incompleteSignOut)
    }

    @Test fun signingOutLeavesTheVoiceRoomFirst() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val engine = FakeCallEngine()
        val model = SessionModel(backgroundScope, { engine }, ::fakeLocations) { service }
        model.load()
        val voiceRoom = (model.phase as SessionModel.Phase.Ready).voiceRoom
        service.setMembers("group", "alice")
        voiceRoom.join("group")
        assertEquals(1, engine.startCount)
        var leftBeforeTheAccount = false
        service.beforeSigningOut = {
            leftBeforeTheAccount = service.sentEvents.last().kind == CallSignal.LEAVE_KIND && engine.stopCount == 1
        }
        model.signOut()
        assertTrue(leftBeforeTheAccount)
        assertNull(voiceRoom.joinedGroupId)
    }

    private fun TestScope.sharing(service: FakeChatService, forget: () -> Unit = {}): SessionModel {
        service.setMembers("group", "alice", "bob")
        FakeGroupHub().add(service, "alice")
        return SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations, forget = forget) { service }
    }

    private fun TestScope.startSharing(model: SessionModel): LocationSharesModel {
        val locations = (model.phase as SessionModel.Phase.Ready).locations
        locations.start("group", null)
        runCurrent()
        assertEquals(1, locations.own.size)
        return locations
    }

    @Test fun signingOutEndsTheLocationSharesFirst() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = sharing(service)
        model.load()
        startSharing(model)
        var endedBeforeTheAccount = false
        service.beforeSigningOut = {
            endedBeforeTheAccount = service.sentEvents.last().kind == LocationShareNotice.OFF_KIND
        }
        model.signOut()
        assertTrue(endedBeforeTheAccount)
        assertNull(model.locations)
        assertNull(model.incompleteSignOut)
    }

    @Test fun aSignOutSaysWhenAChatWasNotToldThatTheShareEnded() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = sharing(service)
        model.load()
        startSharing(model)
        service.sendFailure = KannuError.Other("offline")
        model.signOut()
        assertEquals(SignOutResult(isSharingUntold = true), model.incompleteSignOut)
    }

    @Test fun aSignOutThatDoesNotBeginLeavesTheShares() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = sharing(service)
        model.load()
        startSharing(model)
        service.failure = KannuError.StorageNotWritable
        model.signOut()
        service.failure = null
        val locations = (model.phase as SessionModel.Phase.Ready).locations
        assertEquals(locations, model.locations)
        locations.start("group", null)
        runCurrent()
        assertEquals("a share can be started again", 1, locations.own.size)
    }

    @Test fun whatIsKeptBesideTheStorageGoesWithTheAccount() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        var forgotten = 0
        val model = sharing(service, forget = { forgotten += 1 })
        model.load()
        assertEquals(0, forgotten)
        model.signOut()
        assertEquals(1, forgotten)
    }

    /** They name the accounts of the people this one called with. */
    @Test fun theChoicesForCallsEndWithTheAccount() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val choices = KeptCallChoices(backgroundScope)
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations, choices) { service }
        choices.change { it.withVolume("bob", 40).withMuted(true) }
        model.load()
        val voiceRoom = (model.phase as SessionModel.Phase.Ready).voiceRoom
        assertTrue(voiceRoom.isMuted)
        assertEquals(40, choices.value.volume("bob"))
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(CallChoices(), choices.value)
    }

    @Test fun aSignOutThatDoesNotBeginChangesNothingInTheVoiceRoom() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        service.setMembers("group", "alice")
        val voiceRoom = (model.phase as SessionModel.Phase.Ready).voiceRoom
        voiceRoom.join("group")
        val onTheWay = mutableListOf<Pair<SessionModel.Phase, VoiceRoomModel?>>()
        service.beforeAnswering = { onTheWay += model.phase to model.voiceRoom }
        service.failure = KannuError.StorageNotWritable
        model.signOut()
        assertEquals(KannuError.StorageNotWritable, model.error)
        assertEquals(listOf(SessionModel.Phase.SigningOut to voiceRoom), onTheWay)
        assertEquals("alice", model.readyAccount)
        assertEquals(voiceRoom, model.voiceRoom)
        assertEquals("group", voiceRoom.joinedGroupId)
    }

    @Test fun aSignOutKeepsTheVoiceRoomUntilTheOthersKnow() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        service.setMembers("group", "alice")
        val voiceRoom = (model.phase as SessionModel.Phase.Ready).voiceRoom
        voiceRoom.join("group")
        val whileLeaving = mutableListOf<VoiceRoomModel?>()
        service.beforeSending = { whileLeaving += model.voiceRoom }
        val whileClosing = mutableListOf<VoiceRoomModel?>()
        service.beforeClosing = { whileClosing += model.voiceRoom }
        model.signOut()
        assertEquals(listOf<VoiceRoomModel?>(voiceRoom), whileLeaving)
        assertEquals(listOf<VoiceRoomModel?>(null), whileClosing)
        assertNull(model.voiceRoom)
    }

    /** As the app would be ended while it tells the others of the leave. */
    @Test fun aSignOutCutOffWhileItLeavesTheRoomIsAskedAboutAtTheNextStart() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        service.setMembers("group", "alice")
        (model.phase as SessionModel.Phase.Ready).voiceRoom.join("group")
        service.beforeSending = { awaitCancellation() }
        backgroundScope.launch { model.signOut() }
        runCurrent()
        assertEquals(SessionModel.Phase.SigningOut, model.phase)
        assertTrue(service.signedOut.isEmpty())

        val next = session(service)
        next.load()
        assertEquals("alice", next.readyAccount)
        assertTrue(next.isSignOutUnfinished)
    }

    @Test fun aSignOutThatCouldNotLeaveAChatSaysSo() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        service.signOutResult = SignOutResult(groupsNotLeft = 2)
        val model = session(service)
        model.load()
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(2, model.incompleteSignOut?.groupsNotLeft)
        model.signOutWasRead()
        assertNull(model.incompleteSignOut)
        assertNull(service.unreadSignOut)
    }

    @Test fun everythingASignOutLeavesBehindIsSaidByItself() = runTest {
        val results = listOf(
            SignOutResult(groupsNotLeft = 1), SignOutResult(groupsOfOtherDevice = 1),
            SignOutResult(isKeyPackageLeft = true), SignOutResult(areDevicesNotReached = true),
            SignOutResult(isRemoved = false), SignOutResult(areGroupsUnsure = true),
            SignOutResult(isSharingUntold = true))
        for (result in results) {
            val service = FakeChatService()
            service.storedAccounts = listOf(testAccount("alice"))
            service.signOutResult = result
            val model = session(service)
            model.load()
            model.signOut()
            assertEquals(result, model.incompleteSignOut)
        }
    }

    @Test fun nothingElseIsShownWhileSigningOut() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        var shown: SessionModel.Phase? = null
        service.beforeSigningOut = { shown = model.phase }
        model.signOut()
        assertEquals(SessionModel.Phase.SigningOut, shown)
    }

    @Test fun aSignOutOpensTheStorageAgain() = runTest {
        val opened = mutableListOf<FakeChatService>()
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            if (opened.any { !it.isClosed }) throw KannuError.StorageBusy
            FakeChatService().also {
                if (opened.isEmpty()) it.storedAccounts = listOf(testAccount("alice"))
                opened += it
            }
        }
        model.load()
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertNull(model.incompleteSignOut)
        model.createAccount()
        assertEquals("created", model.readyAccount)
        assertEquals(listOf(true, false), opened.map { it.isClosed })
    }

    @Test fun aSignOutIsReportedAlsoWhenTheStorageDoesNotCloseOrOpenAfterIt() = runTest {
        val services = mutableListOf(FakeChatService())
        services[0].storedAccounts = listOf(testAccount("alice"))
        services[0].signOutResult = SignOutResult(isKeyPackageLeft = true)
        services[0].closeFailure = KannuError.Other("not closed")
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            services.removeFirstOrNull() ?: throw KannuError.StorageBusy
        }
        model.load()
        model.signOut()
        assertEquals(SessionModel.Phase.Unavailable(KannuError.StorageBusy), model.phase)
        assertEquals(SignOutResult(isKeyPackageLeft = true), model.incompleteSignOut)
    }

    @Test fun comingBackWhileASignOutClosesTheStorageDoesNotOpenIt() = runTest {
        val opened = mutableListOf<FakeChatService>()
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            if (opened.any { !it.isClosed }) throw KannuError.StorageBusy
            FakeChatService().also {
                if (opened.isEmpty()) it.storedAccounts = listOf(testAccount("alice"))
                it.beforeClosing = { delay(1.seconds) }
                opened += it
            }
        }
        model.load()
        backgroundScope.launch { model.signOut() }
        runCurrent()
        model.load()
        assertEquals(SessionModel.Phase.SigningOut, model.phase)
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(2, opened.size)
    }

    @Test fun aNoticeReadWhileTheStorageIsClosedDoesNotComeBack() = runTest {
        val first = FakeChatService()
        first.storedAccounts = listOf(testAccount("alice"))
        first.signOutResult = SignOutResult(groupsNotLeft = 1)
        val second = FakeChatService()
        second.unreadSignOut = first.signOutResult
        second.signOutResult = SignOutResult(groupsNotLeft = 2)
        val services = mutableListOf<FakeChatService?>(first, null, second, null, null)
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            services.removeAt(0) ?: throw KannuError.StorageBusy
        }
        model.load()
        model.signOut()
        assertEquals(1, model.incompleteSignOut?.groupsNotLeft)
        model.signOutWasRead()
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertNull(model.incompleteSignOut)
        assertNull(second.unreadSignOut)
        // The next sign-out is told of again.
        model.createAccount()
        model.signOut()
        assertEquals(2, model.incompleteSignOut?.groupsNotLeft)
    }

    @Test fun aSignOutWhoseMarkWasNotWrittenIsToldAllTheSame() = runTest {
        val first = FakeChatService()
        first.storedAccounts = listOf(testAccount("alice"))
        first.signOutResult = SignOutResult(groupsNotLeft = 1)
        val services = mutableListOf(first, FakeChatService())
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) { services.removeAt(0) }
        model.load()
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(1, model.incompleteSignOut?.groupsNotLeft)
    }

    @Test fun aCancelledSignInOpensTheStorageAgain() = runTest {
        val opened = mutableListOf<FakeChatService>()
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            if (opened.any { !it.isClosed }) throw KannuError.StorageBusy
            FakeChatService().also {
                it.signInResults = listOf(testSignIn(1))
                opened += it
            }
        }
        model.load()
        model.signIn("nsec1abc")
        (model.phase as SessionModel.Phase.SigningIn).model.cancel()
        runCurrent()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(listOf(true, false), opened.map { it.isClosed })
    }

    @Test fun aSignInWhoseAccountCannotBeReadDoesNotEndOnTheWelcomeScreen() = runTest {
        val first = FakeChatService()
        first.signInResults = listOf(testSignIn(1, isReady = true))
        val services = mutableListOf(first)
        val model = SessionModel(backgroundScope, ::FakeCallEngine, ::fakeLocations) {
            services.removeFirstOrNull() ?: throw KannuError.AccountUnreadable
        }
        model.load()
        model.signIn("nsec1abc")
        first.accountsFailure = KannuError.AccountUnreadable
        val signIn = (model.phase as SessionModel.Phase.SigningIn).model
        signIn.cancel()
        runCurrent()
        assertTrue(first.isClosed)
        assertEquals(SessionModel.Phase.Unavailable(KannuError.AccountUnreadable), model.phase)
    }

    @Test fun aSignOutThatFailedKeepsTheAccount() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        service.failure = KannuError.Other("offline")
        model.signOut()
        assertEquals("alice", model.readyAccount)
        assertEquals(KannuError.Other("offline"), model.error)
        assertFalse(model.isWorking)
        assertFalse(service.isClosed)
    }

    @Test fun aSignOutThatFailedOnceTheAccountWasGoneLeavesItsScreens() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        val model = session(service)
        model.load()
        service.beforeSigningOut = {
            service.storedAccounts = emptyList()
            service.unreadSignOut = SignOutResult(areGroupsUnsure = true)
            throw KannuError.Other("offline")
        }
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(KannuError.Other("offline"), model.error)
        assertEquals(true, model.incompleteSignOut?.areGroupsUnsure)
    }

    @Test fun aSignOutTheAppDidNotSurviveIsSaidAtTheNextStart() = runTest {
        val service = FakeChatService()
        service.unreadSignOut = SignOutResult(areGroupsUnsure = true)
        val model = session(service)
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(SignOutResult(areGroupsUnsure = true), model.incompleteSignOut)
        assertFalse(model.isSignOutUnfinished)
    }

    @Test fun aSignOutThatStoppedBeforeTheAccountWasGoneCanBeFinished() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        service.unreadSignOut = SignOutResult.interrupted
        val model = session(service)
        model.load()
        assertEquals("alice", model.readyAccount)
        assertTrue(model.isSignOutUnfinished)
        assertNull(model.incompleteSignOut)
        model.signOut()
        assertEquals(listOf("alice"), service.signedOut)
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertFalse(model.isSignOutUnfinished)
    }

    @Test fun stayingSignedInEndsTheQuestion() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        service.unreadSignOut = SignOutResult.interrupted
        val model = session(service)
        model.load()
        model.signOutWasRead()
        assertFalse(model.isSignOutUnfinished)
        assertNull(service.unreadSignOut)
        assertEquals("alice", model.readyAccount)
    }

    /** The mark of a finished sign-out that could not be deleted before a new account was made. */
    @Test fun aNewAccountIsNotAskedToFinishAnOldSignOut() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("new"))
        service.unreadSignOut = SignOutResult(groupsNotLeft = 1)
        val model = session(service)
        model.load()
        assertFalse(model.isSignOutUnfinished)
        assertNull(model.incompleteSignOut)
        assertNull(service.unreadSignOut)
    }
}

class SignInModelTests {
    private val noticeStep = SignInProgress.Step(
        SignInProgress.StepKind.DeviceNotice, SignInProgress.Status.NeedsInput,
        actions = listOf(SignInProgress.Action.ContinueAnyway), problems = emptyList())

    @Test fun theChecksStopAtTheDeviceNoticeAndGoOnAfterTheAnswer() = runTest {
        val service = FakeChatService()
        service.signInResults = listOf(
            testSignIn(2, steps = listOf(noticeStep)), testSignIn(3), testSignIn(4, isReady = true))
        val model = SignInModel(testSignIn(1), service)
        var finished = false
        model.onFinished = { finished = true }
        backgroundScope.launch { model.run() }
        runCurrent()
        assertEquals(2uL, model.progress.revision)
        assertTrue(model.progress.needsUser)
        assertFalse(finished)
        model.perform(SignInCommand.AcknowledgeDeviceNotice)
        assertEquals(listOf<SignInCommand>(SignInCommand.AcknowledgeDeviceNotice), service.commands)
        assertTrue(model.progress.isReady)
        assertTrue(finished)
    }

    @Test fun anOlderUpdateDoesNotReplaceANewerOne() = runTest {
        val service = FakeChatService()
        service.signInResults = listOf(testSignIn(5, steps = listOf(noticeStep)))
        val model = SignInModel(testSignIn(1), service)
        backgroundScope.launch { model.run() }
        runCurrent()
        assertEquals(5uL, model.progress.revision)
        service.signInFeed.emit(testSignIn(3))
        runCurrent()
        assertEquals(5uL, model.progress.revision)
        service.signInFeed.emit(testSignIn(6, steps = listOf(noticeStep)))
        runCurrent()
        assertEquals(6uL, model.progress.revision)
    }

    @Test fun cancellingRemovesTheAccountAndEndsTheSignIn() = runTest {
        val service = FakeChatService()
        val model = SignInModel(testSignIn(), service)
        var finished = false
        model.onFinished = { finished = true }
        model.cancel()
        assertEquals(listOf("imported"), service.cancelledSignIns)
        assertTrue(finished)
    }
}

class ChatListModelTests {
    @Test fun invitationsAreKeptApartFromChats() = runTest {
        val service = FakeChatService()
        val model = ChatListModel(testAccount("me"), service)
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertFalse(model.isLoaded)
        service.chatFeed.emit(listOf(testChat("a"), testChat("b", isInvitation = true), testChat("c")))
        runCurrent()
        assertTrue(model.isLoaded)
        assertEquals(listOf("a", "c"), model.chats.map { it.id })
        assertEquals(listOf("b"), model.invitations.map { it.id })
    }

    @Test fun aListMarmotKitIsStillPreparingIsTriedAgain() = runTest {
        val service = FakeChatService()
        service.notReadyCount = 2
        val model = ChatListModel(testAccount("me"), service)
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertEquals(0, service.chatFeed.subscriptionCount.value)
        advanceTimeBy(2.seconds + 1.milliseconds)
        assertEquals(1, service.chatFeed.subscriptionCount.value)
        assertNull(model.error)
    }

    @Test fun aListThatBreaksIsTriedAgainAndInterruptsNothing() = runTest {
        val service = FakeChatService()
        service.chatListFailure = KannuError.Other("no")
        service.chatFeed.emit(listOf(testChat("a")))
        val model = ChatListModel(testAccount("me"), service)
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertEquals(KannuError.Other("no"), model.listError)
        assertNull(model.error)
        assertEquals(listOf("a"), model.chats.map { it.id })
        service.chatListFailure = null
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertNull(model.listError)
        assertEquals(1, service.chatFeed.subscriptionCount.value)
    }

    @Test fun acceptingAndDecliningReachTheService() = runTest {
        val service = FakeChatService()
        val model = ChatListModel(testAccount("me"), service)
        model.accept(testChat("g1", isInvitation = true))
        model.decline(testChat("g2", isInvitation = true))
        assertEquals(listOf("g1"), service.accepted)
        assertEquals(listOf("g2"), service.declined)
        assertNull(model.answering)
    }

    /** A share from before the person was taken out must not go on to those who are in the group now. */
    @Test fun whatHasToEndDoesSoBeforeAnInvitationIsAccepted() = runTest {
        val service = FakeChatService()
        val order = mutableListOf<String>()
        val model = ChatListModel(testAccount("me"), service, beforeAccepting = {
            order += "$it, accepted: ${service.accepted}"
        })
        model.accept(testChat("g1", isInvitation = true))
        model.decline(testChat("g2", isInvitation = true))
        assertEquals(listOf("g1, accepted: []"), order)
        assertEquals(listOf("g1"), service.accepted)
    }

    @Test fun aRefusedAnswerIsShown() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no")
        val model = ChatListModel(testAccount("me"), service)
        model.accept(testChat("g1", isInvitation = true))
        assertEquals(KannuError.Other("no"), model.error)
        assertNull(model.answering)
    }
}

class ConnectionModelTests {
    private val service = FakeChatService()
    private var slept = Duration.ZERO

    private fun TestScope.connection() =
        ConnectionModel(service, clock = { testScheduler.currentTime.milliseconds + slept })

    private fun TestScope.observing(model: ConnectionModel): Job = backgroundScope.launch { model.observe() }

    /** Lets the model look once for each of [found], 5 seconds apart. */
    private fun TestScope.look(vararg found: Boolean) = found.forEach {
        service.hasRelay = it
        runCurrent()
        advanceTimeBy(5.seconds)
    }

    @Test fun onlyALossThatLastsIsSaidAndTheFirstRelayEndsIt() = runTest {
        val model = connection()
        observing(model)
        look(false, false, false)
        assertFalse(model.isLost)
        look(true, false, false, false)
        assertFalse(model.isLost)
        look(false)
        assertTrue(model.isLost)
        look(false)
        assertTrue(model.isLost)
        look(true)
        assertFalse(model.isLost)
    }

    @Test fun aDeviceThatSleptStartsTheCountAgain() = runTest {
        val model = connection()
        observing(model)
        look(false, false, false)
        slept += 60.seconds
        look(false, false, false)
        assertFalse(model.isLost)
        look(false)
        assertTrue(model.isLost)
    }

    @Test fun aLossThatIsSaidStaysAfterASleepUntilARelayIsThere() = runTest {
        val model = connection()
        observing(model)
        look(false, false, false, false)
        slept += 60.seconds
        repeat(3) {
            look(false)
            assertTrue(model.isLost)
        }
        look(true)
        assertFalse(model.isLost)
    }

    @Test fun aReturnToTheScreenCountsAsASleep() = runTest {
        val model = connection()
        val shown = observing(model)
        look(false, false, false)
        shown.cancel()
        val shownAgain = observing(model)
        look(false, false, false)
        assertFalse(model.isLost)
        look(false)
        assertTrue(model.isLost)
        shownAgain.cancel()
        observing(model)
        look(false)
        assertTrue(model.isLost)
        look(true)
        assertFalse(model.isLost)
    }

    @Test fun aLookThatFailsFindsNoRelay() = runTest {
        val model = connection()
        observing(model)
        service.failure = KannuError.Other("no")
        look(true, true, true, true)
        assertTrue(model.isLost)
    }
}

class ConversationModelTests {
    private fun TestScope.observing(service: FakeChatService): ConversationModel {
        val model = ConversationModel(testAccount("me"), "g1", service, this)
        backgroundScope.launch { model.observe() }
        runCurrent()
        return model
    }

    @Test fun sendingTrimsTheDraftAndClearsIt() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val model = observing(service)
        model.draft = "  moi  \n"
        assertTrue(model.canSend)
        model.send()
        assertEquals(listOf("moi"), service.sentTexts)
        assertEquals("", model.draft)
    }

    @Test fun theVoiceRoomIsJoinedOnlyWhereTheAccountCanWrite() = runTest {
        val service = FakeChatService()
        val model = observing(service)
        assertFalse(model.canJoinRoom)
        // What MarmotKit says until it has loaded the group.
        service.conversationFeed.emit(testConversation(canSend = false))
        runCurrent()
        assertFalse(model.canJoinRoom)
        service.conversationFeed.emit(testConversation())
        runCurrent()
        assertTrue(model.canJoinRoom)
        service.conversationFeed.emit(testConversation(canSend = false))
        runCurrent()
        assertFalse(model.canJoinRoom)
    }

    @Test fun nothingIsSentBeforeMarmotKitAllowsIt() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation(canSend = false))
        val model = observing(service)
        model.draft = "moi"
        assertFalse(model.canSend)
        model.send()
        assertTrue(service.sentTexts.isEmpty())
        assertEquals("moi", model.draft)
    }

    @Test fun aFailedSendPutsTheTextBack() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val model = observing(service)
        service.failure = KannuError.Other("offline")
        model.draft = "moi"
        model.send()
        assertEquals("moi", model.draft)
        assertEquals(KannuError.Other("offline"), model.error)
    }

    @Test fun aFailedSendKeepsWhatWasTypedMeanwhile() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val model = observing(service)
        service.beforeAnswering = { model.draft = "hei" }
        service.failure = KannuError.Other("offline")
        model.draft = "moi"
        model.send()
        assertEquals("moi\nhei", model.draft)
    }

    @Test fun aMessageThatFailsAfterItsChatWasClosedIsNotLost() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val chats = ConversationModels(testAccount("me"), service, this)
        val opened = backgroundScope.launch { chats.of("g1").observe() }
        runCurrent()
        opened.cancel()
        service.failure = KannuError.Other("offline")
        chats.of("g1").draft = "moi"
        chats.of("g1").send()
        chats.of("g2").draft = ""
        assertEquals("g1", chats.failed?.groupId)
        assertEquals("moi", chats.of("g1").draft)
        chats.failed?.closeError()
        assertNull(chats.failed)
    }

    @Test fun aChatThatBrokeIsFollowedAgainOnceTheErrorIsRead() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no")
        val model = observing(service)
        assertEquals(KannuError.Other("no"), model.error)
        service.failure = null
        model.closeError()
        Snapshot.sendApplyNotifications()
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertEquals(1, service.conversationFeed.subscriptionCount.value)
    }

    // Older messages

    private fun texts(count: Int) = List(count) { testMessage("t$it") }

    @Test fun aChatThatOpensOnVoiceRoomEventsReadsBackToAScreenfulOfMessages() = runTest {
        val service = FakeChatService()
        service.olderPages = listOf(0, 0, 25, 15, 60)
        service.conversationFeed.emit(testConversation(texts(3), hasOlder = true))
        observing(service)
        assertEquals(4, service.olderReads)
    }

    @Test fun aFullScreenReadsOlderMessagesOnlyWhenAskedAndStopsAtTheFirst() = runTest {
        val service = FakeChatService()
        service.olderPages = listOf(10, 5)
        val opened = testConversation(texts(ConversationModel.SCREENFUL), hasOlder = true)
        service.conversationFeed.emit(opened)
        val model = observing(service)
        assertEquals(0, service.olderReads)
        model.loadOlder()
        model.loadOlder()
        runCurrent()
        // The two pages, and the read that finds nothing older.
        assertEquals(3, service.olderReads)
        service.conversationFeed.emit(opened.copy(hasOlder = false))
        runCurrent()
        model.loadOlder()
        runCurrent()
        assertEquals(3, service.olderReads)
    }

    @Test fun messagesThatCannotBeReadAreSaidOnceUntilTheyCan() = runTest {
        val service = FakeChatService()
        val model = observing(service)
        for (count in 1..2) {
            service.conversationFeed.emit(testConversation(texts(count), failure = KannuError.Other("busy")))
            runCurrent()
            assertEquals(KannuError.Other("busy"), model.error)
            model.closeError()
            // The window moves on and they still cannot be read.
            service.conversationFeed.emit(testConversation(texts(count + 5), failure = KannuError.Other("busy")))
            runCurrent()
            assertEquals(count + 5, model.conversation?.messages?.size)
            assertNull(model.error)
            service.conversationFeed.emit(testConversation())
            runCurrent()
        }
    }

    @Test fun olderMessagesThatFailTooAreNotSaidAgain() = runTest {
        val service = FakeChatService()
        service.olderFailure = KannuError.Other("busy")
        service.conversationFeed.emit(
            testConversation(texts(50), hasOlder = true, failure = KannuError.Other("busy")))
        val model = observing(service)
        assertEquals(KannuError.Other("busy"), model.error)
        model.closeError()
        model.loadOlder()
        runCurrent()
        assertEquals(1, service.olderReads)
        assertNull(model.error)
    }

    @Test fun olderMessagesThatFailAreSaidOnceUntilTheyCanBeRead() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation(texts(50), hasOlder = true))
        val model = observing(service)
        repeat(2) {
            service.olderFailure = KannuError.Other("busy")
            model.loadOlder()
            runCurrent()
            assertEquals(KannuError.Other("busy"), model.error)
            model.closeError()
            model.loadOlder()
            runCurrent()
            assertNull(model.error)
            service.olderFailure = null
            model.loadOlder()
            runCurrent()
        }
        assertEquals(6, service.olderReads)
    }

    @Test fun aChatThatIsLeftReadsNoFurtherAndSaysTheFailureAgainOnceOpened() = runTest {
        val service = FakeChatService()
        service.olderPages = List(100) { 0 }
        service.beforeAnswering = { delay(1.seconds) }
        service.conversationFeed.emit(testConversation(hasOlder = true, failure = KannuError.Other("busy")))
        val model = ConversationModel(testAccount("me"), "g1", service, this)
        repeat(2) {
            val opened = backgroundScope.launch { model.observe() }
            advanceTimeBy(2.seconds + 1.milliseconds)
            assertEquals(3 * (it + 1), service.olderReads)
            assertEquals(KannuError.Other("busy"), model.error)
            model.closeError()
            assertEquals(it, service.left.size)
            opened.cancel()
            advanceTimeBy(5.seconds)
            assertEquals(3 * (it + 1), service.olderReads)
        }
        assertEquals(listOf("g1", "g1"), service.left)
    }

    // Messages that did not go out

    private fun notSent(delivery: ChatMessage.Delivery = ChatMessage.Delivery.Failed, text: String = "moi") =
        testMessage("m1", ChatMessage.Content.Text(text)).copy(isOwn = true, delivery = delivery)

    /** A chat whose one message did not go out. */
    private suspend fun TestScope.observing(service: FakeChatService, message: ChatMessage): ConversationModel {
        service.conversationFeed.emit(testConversation(listOf(message)))
        return observing(service)
    }

    @Test fun theStoredDraftIsThereInFrontOfWhatWasTypedMeanwhile() = runTest {
        val service = FakeChatService()
        service.drafts["g1"] = "moi"
        val model = ConversationModel(testAccount("me"), "g1", service, this)
        model.draft = "hei"
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertEquals("moi\nhei", model.draft)
        assertEquals("moi\nhei", service.drafts["g1"])
    }

    @Test fun theDraftIsStoredOnceNothingWasTypedForAPause() = runTest {
        val service = FakeChatService()
        val model = observing(service)
        model.draft = "m"
        advanceTimeBy(400.milliseconds)
        model.draft = "mo"
        advanceTimeBy(499.milliseconds)
        assertTrue(service.writes.isEmpty())
        advanceTimeBy(2.milliseconds)
        assertEquals(listOf("stored mo"), service.writes)
    }

    @Test fun theDraftIsStoredAsTheChatIsLeft() = runTest {
        val service = FakeChatService()
        val model = observing(service)
        model.draft = "moi"
        model.leave()
        assertEquals("moi", service.drafts["g1"])
    }

    @Test fun aDraftThatCouldNotBeReadIsNotStoredOver() = runTest {
        val service = FakeChatService()
        service.drafts["g1"] = "moi"
        service.draftFailure = KannuError.NotReady
        val model = observing(service)
        model.draft = "hei"
        advanceTimeBy(1.seconds)
        service.draftFailure = null
        model.draft = "hei!"
        advanceTimeBy(1.seconds)
        assertEquals("moi", service.drafts["g1"])
        model.leave()
        assertEquals("moi\nhei!", service.drafts["g1"])
    }

    @Test fun aTextOnItsWayIsInTheStoredDraftUntilItIsSent() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val model = observing(service)
        service.beforeAnswering = {
            model.draft = "hei"
            model.leave()
            assertEquals("moi\nhei", service.drafts["g1"])
        }
        model.draft = "moi"
        model.send()
        assertEquals("hei", service.drafts["g1"])
    }

    @Test fun textsThatWereNotSentComeBackInTheOrderTheyWereWritten() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation())
        val model = observing(service)
        service.failure = KannuError.Other("offline")
        val slower = CompletableDeferred<Unit>()
        service.beforeAnswering = { slower.await() }
        model.draft = "yksi"
        launch { model.send() }
        runCurrent()
        model.draft = "kaksi"
        val faster = CompletableDeferred<Unit>()
        service.beforeAnswering = { faster.await() }
        launch { model.send() }
        runCurrent()
        model.draft = "kolme"
        slower.complete(Unit)
        runCurrent()
        assertEquals("kolme", model.draft)
        faster.complete(Unit)
        runCurrent()
        assertEquals("yksi\nkaksi\nkolme", model.draft)
    }

    @Test fun errorsAreShownOneAfterTheOtherAndTheSameOneOnce() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        service.failure = KannuError.Other("offline")
        service.discardFailure = KannuError.NotReady
        repeat(2) {
            model.draft = "hei"
            model.send()
            model.discard(notSent())
        }
        assertEquals(KannuError.Other("offline"), model.error)
        model.closeError()
        assertEquals(KannuError.NotReady, model.error)
        model.closeError()
        assertNull(model.error)
    }

    @Test fun onlyATextThatDidNotGoOutCanBeSentAgain() = runTest {
        val model = observing(FakeChatService(), notSent())
        assertTrue(model.canSendAgain(notSent()))
        assertTrue(model.canSendAgain(notSent(ChatMessage.Delivery.Lost)))
        assertFalse(model.canSendAgain(notSent(ChatMessage.Delivery.Pending)))
        assertFalse(model.canSendAgain(notSent(ChatMessage.Delivery.Sent)))
        assertFalse(model.canSendAgain(testMessage("m2")))
        assertTrue(model.canDiscard(notSent()))
        assertFalse(model.canDiscard(notSent(ChatMessage.Delivery.Lost)))
    }

    @Test fun nothingIsSentAgainWhereTheAccountMayNotWrite() = runTest {
        val service = FakeChatService()
        service.conversationFeed.emit(testConversation(listOf(notSent()), canSend = false))
        val model = observing(service)
        assertFalse(model.canSendAgain(notSent()))
        model.sendAgain(notSent())
        assertTrue(service.writes.isEmpty())
    }

    @Test fun aFailedMessageIsStoredThenTakenAwayThenSent() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        model.draft = "hei"
        service.beforeAnswering = {
            assertFalse(model.canSendAgain(notSent()))
            assertFalse(model.canDiscard(notSent()))
        }
        model.sendAgain(notSent())
        assertEquals(listOf("stored moi\nhei", "discarded m1", "sent moi", "stored hei"), service.writes)
        assertEquals("hei", model.draft)
        assertTrue(model.canSendAgain(notSent()))
    }

    @Test fun aFailedMessageStaysWhereItsTextCannotBeStored() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        service.draftFailure = KannuError.Other("full")
        model.sendAgain(notSent())
        assertTrue(service.writes.isEmpty())
        assertEquals("", model.draft)
        assertEquals(KannuError.Other("full"), model.error)
    }

    @Test fun aFailedMessageStaysWhileMarmotMayStillPublishIt() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        service.discardFailure = KannuError.NotReady
        model.sendAgain(notSent())
        assertTrue(service.sentTexts.isEmpty())
        assertEquals("", model.draft)
        assertEquals("", service.drafts["g1"])
        assertEquals(KannuError.NotReady, model.error)
    }

    @Test fun theTextIsInTheFieldWhereTakingTheMessageAwayMayHaveWorked() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        service.discardFailure = KannuError.Other("too late")
        model.sendAgain(notSent())
        assertTrue(service.sentTexts.isEmpty())
        assertEquals("moi", model.draft)
        assertEquals("moi", service.drafts["g1"])
    }

    @Test fun aMessageThatWentOutAfterAllIsNotSentTwice() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        service.isDiscarded = false
        model.sendAgain(notSent())
        assertTrue(service.sentTexts.isEmpty())
        assertEquals("", model.draft)
        assertNull(model.error)
    }

    @Test fun theTextIsInTheFieldWhereSendingItAgainFails() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        model.draft = "hei"
        service.failure = KannuError.Other("offline")
        model.sendAgain(notSent())
        assertEquals("moi\nhei", model.draft)
        assertEquals("moi\nhei", service.drafts["g1"])
        assertEquals(KannuError.Other("offline"), model.error)
    }

    @Test fun aLostMessageStaysAndIsSentAgainOnceForEachTimeTheChatIsOpened() = runTest {
        val service = FakeChatService()
        val lost = notSent(ChatMessage.Delivery.Lost)
        service.conversationFeed.emit(testConversation(listOf(lost)))
        val chats = ConversationModels(testAccount("me"), service, this)
        val opened = backgroundScope.launch { chats.of("g1").observe() }
        runCurrent()
        service.failure = KannuError.Other("offline")
        chats.of("g1").sendAgain(lost)
        assertEquals("", chats.of("g1").draft)
        service.failure = null
        assertTrue(chats.of("g1").canSendAgain(lost))
        chats.of("g1").sendAgain(lost)
        assertEquals(listOf("sent moi"), service.writes)
        assertFalse(chats.of("g1").canSendAgain(lost))
        opened.cancel()
        backgroundScope.launch { chats.of("g1").observe() }
        runCurrent()
        assertTrue(chats.of("g1").canSendAgain(lost))
    }

    @Test fun aFailedMessageIsDeletedAndTheRefusalIsShown() = runTest {
        val service = FakeChatService()
        val model = observing(service, notSent())
        model.discard(notSent(ChatMessage.Delivery.Lost))
        assertTrue(service.writes.isEmpty())
        model.discard(notSent())
        assertEquals(listOf("discarded m1"), service.writes)
        service.discardFailure = KannuError.NotReady
        model.discard(notSent())
        assertEquals(KannuError.NotReady, model.error)
    }

    @Test fun onlyTheNewestTextMessageMovesTheReadMarker() = runTest {
        val service = FakeChatService()
        val old = testMessage("m1")
        val newest = testMessage("m2")
        service.conversationFeed.emit(testConversation(listOf(old, newest)))
        val model = observing(service)
        model.appeared(old)
        model.appeared(newest)
        model.appeared(newest)
        assertEquals(listOf("m2"), service.readMarks)
    }
}

class GroupModelTests {
    @Test fun aKeyIsAddedOnceAndNeverYourOwn() = runTest {
        val entry = MemberEntry(testAccount("me"), FakeChatService())
        entry.reference = "hello"
        assertFalse(entry.add())
        assertEquals(MemberEntry.Problem.NotAKey, entry.problem)
        entry.reference = "npub1me"
        assertFalse(entry.add())
        assertEquals(MemberEntry.Problem.IsYourself, entry.problem)
        entry.reference = " npub1bob "
        assertTrue(entry.add())
        assertEquals("", entry.reference)
        assertNull(entry.problem)
        entry.reference = "npub1bob"
        assertFalse(entry.add())
        assertEquals(MemberEntry.Problem.AlreadyListed, entry.problem)
        assertEquals(listOf("bob"), entry.members.map { it.id })
        entry.remove(entry.members.first())
        assertTrue(entry.members.isEmpty())
    }

    @Test fun creatingAGroupAddsTheKeyStillInTheField() = runTest {
        val service = FakeChatService()
        val model = NewGroupModel(testAccount("me"), service)
        assertFalse(model.canCreate)
        model.name = " Sauna "
        model.entry.reference = "npub1bob"
        model.create()
        val (name, members) = service.createdGroups.single()
        assertEquals("Sauna", name)
        assertEquals(listOf("bob"), members.map { it.id })
        assertEquals("group-1", model.createdGroupId)
        assertTrue(model.notAdded.isEmpty())
    }

    @Test fun aTypoInTheFieldStopsTheCreation() = runTest {
        val service = FakeChatService()
        val model = NewGroupModel(testAccount("me"), service)
        model.name = "Sauna"
        model.entry.reference = "bob"
        model.create()
        assertTrue(service.createdGroups.isEmpty())
        assertEquals(MemberEntry.Problem.NotAKey, model.entry.problem)
        assertFalse(model.isCreating)
    }

    @Test fun noGroupIsCreatedWhenNobodyNamedCanBeAdded() = runTest {
        val service = FakeChatService()
        service.memberOutcomes = listOf(MemberOutcome.Status.NotReachable)
        val model = NewGroupModel(testAccount("me"), service)
        model.name = "Sauna"
        model.entry.reference = "npub1bob"
        model.create()
        assertNull(model.createdGroupId)
        assertEquals(listOf(MemberOutcome("bob", MemberOutcome.Status.NotReachable)), model.notAdded)
    }

    @Test fun anInvitationReportsWhoCouldNotBeAdded() = runTest {
        val service = FakeChatService()
        service.memberOutcomes = listOf(MemberOutcome.Status.Added, MemberOutcome.Status.NeedsAppUpdate)
        val model = InviteModel(testAccount("me"), "g1", service)
        assertFalse(model.canInvite)
        model.entry.reference = "npub1bob"
        model.entry.add()
        model.entry.reference = "npub1carol"
        model.invite()
        assertEquals(listOf("bob", "carol"), service.invited.single().map { it.id })
        assertEquals(listOf(MemberOutcome("carol", MemberOutcome.Status.NeedsAppUpdate)), model.notAdded)
        assertFalse(model.isDone)
    }
}

class MembersModelTests {
    private fun change(accountId: String = "me", groupId: String = "g1") =
        GroupEvent(accountId, groupId, GroupEvent.Payload.StateChanged)

    private fun TestScope.observing(service: FakeChatService): MembersModel {
        val model = MembersModel(testAccount("me"), "g1", service)
        backgroundScope.launch { model.observe() }
        runCurrent()
        return model
    }

    @Test fun membersAreListedByNameWhateverItsCase() = runTest {
        val service = FakeChatService()
        service.groupMembers = mapOf(
            "g1" to listOf(GroupMember("1", "carol"), GroupMember("2", "Bob"), GroupMember("3", "alice")))
        val model = MembersModel(testAccount("me"), "g1", service)
        assertNull(model.members)
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertEquals(listOf("alice", "Bob", "carol"), model.members?.map { it.displayName })
    }

    @Test fun onlyAChangeOfThisGroupReadsTheListAgain() = runTest {
        val service = FakeChatService()
        service.setMembers("g1", "me")
        val model = observing(service)
        service.setMembers("g1", "me", "bob")
        val message = GroupMessage("m1", "bob", GroupMessage.CHAT_KIND, "moi", emptyList(), Instant.EPOCH)
        service.groupEvents.emit(GroupEvent("me", "g1", GroupEvent.Payload.Message(message)))
        service.groupEvents.emit(change(groupId = "g2"))
        service.groupEvents.emit(change(accountId = "other"))
        runCurrent()
        assertEquals(listOf("me"), model.members?.map { it.id })
        service.groupEvents.emit(change())
        runCurrent()
        assertEquals(listOf("bob", "me"), model.members?.map { it.id })
    }

    @Test fun aListThatCannotBeReadAgainStaysAndTheErrorIsShown() = runTest {
        val service = FakeChatService()
        service.setMembers("g1", "me")
        val model = observing(service)
        service.failure = KannuError.Other("closed")
        service.groupEvents.emit(change())
        runCurrent()
        assertEquals(listOf("me"), model.members?.map { it.id })
        assertEquals(KannuError.Other("closed"), model.error)
    }

    @Test fun aListThatNeverCameIsReadOnceTheErrorIsRead() = runTest {
        val service = FakeChatService()
        service.setMembers("g1", "me")
        service.failure = KannuError.Other("no")
        val model = observing(service)
        assertNull(model.members)
        service.failure = null
        model.error = null
        Snapshot.sendApplyNotifications()
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertEquals(listOf("me"), model.members?.map { it.id })
    }
}

class SecretKeyModelTests {
    @Test fun theKeyIsHeldOnlyWhileItIsShown() = runTest {
        val model = SecretKeyModel(testAccount("me"), FakeChatService())
        assertNull(model.secretKey)
        model.show()
        assertEquals("nsec1me", model.secretKey)
        model.hide()
        assertNull(model.secretKey)
    }

    @Test fun aKeyThatArrivesAfterItWasHiddenIsNotShown() = runTest {
        val service = FakeChatService()
        service.beforeAnswering = { delay(1.seconds) }
        val model = SecretKeyModel(testAccount("me"), service)
        backgroundScope.launch { model.show() }
        runCurrent()
        // The app went to the background while MarmotKit read the key.
        model.hide()
        advanceTimeBy(2.seconds)
        assertNull(model.secretKey)
    }

    @Test fun aKeyThatCannotBeReadIsAnError() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no key")
        val model = SecretKeyModel(testAccount("me"), service)
        model.show()
        assertNull(model.secretKey)
        assertEquals(KannuError.Other("no key"), model.error)
    }
}

class SignOutModelTests {
    @Test fun theQuestionNamesTheChatsWhoseOnlyAdminLeaves() = runTest {
        val service = FakeChatService()
        service.onlyAdminChats = OnlyAdminChats(listOf(ChatTitle.Named("Family")), isComplete = true)
        val model = SignOutModel(testAccount("alice"), service)
        assertNull(model.onlyAdminChats)
        model.check()
        assertEquals(service.onlyAdminChats, model.onlyAdminChats)
    }

    @Test fun chatsThatCouldNotBeCheckedDoNotStopASignOut() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("broken")
        val model = SignOutModel(testAccount("alice"), service)
        model.check()
        assertEquals(OnlyAdminChats(emptyList(), isComplete = false), model.onlyAdminChats)
    }
}
