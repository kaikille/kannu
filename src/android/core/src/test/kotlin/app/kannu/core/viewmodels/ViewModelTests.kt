@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.viewmodels

import androidx.compose.runtime.snapshots.Snapshot
import app.kannu.core.client.KannuError
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.testing.FakeChatService
import app.kannu.testing.testAccount
import app.kannu.testing.testChat
import app.kannu.testing.testConversation
import app.kannu.testing.testMessage
import app.kannu.testing.testSignIn
import java.time.Instant
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.ExperimentalCoroutinesApi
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
    private fun TestScope.session(service: FakeChatService) = SessionModel(backgroundScope) { service }

    private val SessionModel.readyAccount get() = (phase as SessionModel.Phase.Ready).account.id

    @Test fun aDeviceWithNoAccountShowsTheWelcomeScreen() = runTest {
        val model = session(FakeChatService())
        model.load()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
    }

    @Test fun aStorageRootAnotherProcessHoldsIsReported() = runTest {
        val model = SessionModel(backgroundScope) { throw KannuError.StorageBusy }
        model.load()
        assertEquals(SessionModel.Phase.Unavailable(KannuError.StorageBusy), model.phase)
    }

    /** Opens a service that [breaks] the first time, and none beside one that is still open. */
    private fun TestScope.reopening(breaks: FakeChatService.() -> Unit): SessionModel {
        val opened = mutableListOf<FakeChatService>()
        return SessionModel(backgroundScope) {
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

    @Test fun aSignOutThatCouldNotLeaveAChatSaysSo() = runTest {
        val service = FakeChatService()
        service.storedAccounts = listOf(testAccount("alice"))
        service.signOutResult = SignOutResult(
            groupsNotLeft = 2, isKeyPackageLeft = false, areDevicesNotReached = false, isRemoved = true)
        val model = session(service)
        model.load()
        model.signOut()
        assertEquals(SessionModel.Phase.Welcome, model.phase)
        assertEquals(2, model.incompleteSignOut?.groupsNotLeft)
    }

    @Test fun aSignOutThatErasedTheStorageOpensANewOne() = runTest {
        val opened = mutableListOf<FakeChatService>()
        val model = SessionModel(backgroundScope) {
            if (opened.any { !it.isClosed }) throw KannuError.StorageBusy
            FakeChatService().also {
                if (opened.isEmpty()) it.storedAccounts = listOf(testAccount("alice"))
                it.signOutResult = it.signOutResult.copy(isStorageClosed = true)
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

    @Test fun aListThatBrokeIsFollowedAgainOnceTheErrorIsRead() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no")
        val model = ChatListModel(testAccount("me"), service)
        backgroundScope.launch { model.observe() }
        runCurrent()
        assertEquals(KannuError.Other("no"), model.error)
        service.failure = null
        advanceTimeBy(1.minutes)
        assertEquals(0, service.chatFeed.subscriptionCount.value)
        model.error = null
        Snapshot.sendApplyNotifications()
        advanceTimeBy(1.seconds + 1.milliseconds)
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

    @Test fun aRefusedAnswerIsShown() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no")
        val model = ChatListModel(testAccount("me"), service)
        model.accept(testChat("g1", isInvitation = true))
        assertEquals(KannuError.Other("no"), model.error)
        assertNull(model.answering)
    }
}

class ConversationModelTests {
    private fun TestScope.observing(service: FakeChatService): ConversationModel {
        val model = ConversationModel(testAccount("me"), "g1", service)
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

    @Test fun aChatThatBrokeIsFollowedAgainOnceTheErrorIsRead() = runTest {
        val service = FakeChatService()
        service.failure = KannuError.Other("no")
        val model = observing(service)
        assertEquals(KannuError.Other("no"), model.error)
        service.failure = null
        model.error = null
        Snapshot.sendApplyNotifications()
        advanceTimeBy(1.seconds + 1.milliseconds)
        assertEquals(1, service.conversationFeed.subscriptionCount.value)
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
