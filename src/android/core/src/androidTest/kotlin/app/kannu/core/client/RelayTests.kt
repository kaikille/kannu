package app.kannu.core.client

import app.kannu.core.Collected
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.TestRoots
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.waitUntil
import app.kannu.testing.MemorySecretStore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.cancelChildren
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeNotNull
import org.junit.Test

/**
 * Throwaway accounts over the relay [TestDevice.relay] names, skipped without one. Their keys stay
 * in memory, and they publish MarmotKit's generated pseudonym as their only profile data.
 */
class RelayTests {
    private val roots = TestRoots()
    private val log = StageLog()

    @After fun removeStorage() = roots.remove()

    private suspend fun open(name: String) =
        KannuClient.open(roots.configuration(name, TestDevice.relay!!), MemorySecretStore()).also { it.start() }

    @Test fun twoAccountsChatInAGroup() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val alice = open("alice")
        val bob = open("bob")
        try {
            coroutineScope {
                chat(alice, bob, this)
                coroutineContext.cancelChildren()
            }
        } finally {
            alice.close()
            bob.close()
        }
    }

    private suspend fun chat(alice: KannuClient, bob: KannuClient, scope: CoroutineScope) {
        val aliceAccount = alice.createAccount()
        val bobAccount = bob.createAccount()
        waitUntil("Alice's account is published") {
            alice.setupState(aliceAccount) == AccountSetupState.NetworkReady
        }
        waitUntil("Bob's account is published") { bob.setupState(bobAccount) == AccountSetupState.NetworkReady }
        log.stage("both accounts published their relay lists and KeyPackage")

        val bobChats = Collected(bob.chats(bobAccount), scope)
        val bobEvents = Collected(bob.groupEvents, scope)
        val groupId = alice.createGroup("Kannu relay test", emptyList(), aliceAccount).groupId!!
        assertEquals(OnlyAdminChats(emptyList(), isComplete = true), alice.onlyAdminChats(aliceAccount))
        val invitee = alice.resolveMember(bobAccount.npub)
        assertEquals(bobAccount.id, invitee.id)
        assertEquals(
            listOf(MemberOutcome(bobAccount.id, MemberOutcome.Status.Added)),
            alice.invite(listOf(invitee), groupId, aliceAccount))
        waitUntil("Bob sees the invitation") {
            bobChats.last.orEmpty().any { it.id == groupId && it.isInvitation }
        }
        bob.acceptInvitation(groupId, bobAccount)
        waitUntil("Bob's chat list shows the group as joined") {
            bobChats.last.orEmpty().any { it.id == groupId && !it.isInvitation }
        }
        log.stage("Bob accepted Alice's invitation")

        val aliceView = Collected(alice.conversation(groupId, aliceAccount), scope)
        val bobView = Collected(bob.conversation(groupId, bobAccount), scope)
        waitUntil("both may send") { aliceView.last?.canSend == true && bobView.last?.canSend == true }
        alice.sendText("Moi Bob", groupId, aliceAccount)
        waitUntil("Bob reads Alice's message") {
            bobView.last?.messages.orEmpty().any {
                it.content == ChatMessage.Content.Text("Moi Bob") && it.senderId == aliceAccount.id && !it.isOwn
            }
        }
        bob.sendText("Moi Alice", groupId, bobAccount)
        waitUntil("Alice reads Bob's message") {
            aliceView.last?.messages.orEmpty().any {
                it.content == ChatMessage.Content.Text("Moi Alice") && it.senderId == bobAccount.id && !it.isOwn
            }
        }
        waitUntil("Alice's own message is marked sent") {
            aliceView.last?.messages.orEmpty().any {
                it.content == ChatMessage.Content.Text("Moi Bob") && it.delivery == ChatMessage.Delivery.Sent
            }
        }
        waitUntil("Bob's chat list previews the newest message") {
            bobChats.last.orEmpty().any { it.preview?.content == ChatMessage.Content.Text("Moi Alice") }
        }
        log.stage("a text went each way")

        alice.sendGroupEvent(4242, """{"probe":true}""", listOf(listOf("t", "kannu-test")), groupId, aliceAccount)
        waitUntil("Bob's event stream delivers the app-defined event") {
            messages(bobEvents).any {
                it.kind == 4242 && it.content == """{"probe":true}""" && it.senderId == aliceAccount.id &&
                    listOf("t", "kannu-test") in it.tags
            }
        }
        assertTrue(messages(bobEvents).any { it.kind == GroupMessage.CHAT_KIND && it.content == "Moi Bob" })
        assertFalse(bobView.last!!.messages.any { it.content == ChatMessage.Content.Text("""{"probe":true}""") })
        assertEquals(setOf(aliceAccount.id, bobAccount.id), bob.members(groupId, bobAccount).map { it.id }.toSet())
        log.stage("an app-defined event reached Bob's stream and not his chat")

        assertEquals(
            OnlyAdminChats(listOf(ChatTitle.Named("Kannu relay test")), isComplete = true),
            alice.onlyAdminChats(aliceAccount))
        assertEquals(OnlyAdminChats(emptyList(), isComplete = true), bob.onlyAdminChats(bobAccount))

        val result = bob.signOut(bobAccount)
        assertEquals(0, result.groupsNotLeft)
        assertTrue(result.isRemoved)
        waitUntil("Alice's group is without Bob") {
            alice.members(groupId, aliceAccount).map { it.id } == listOf(aliceAccount.id)
        }
        log.stage("Bob signed out and left the group")
    }

    @Test fun aGroupKeepsTheOnlyAdminWhoSignedOut() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val alice = open("alice")
        val bob = open("bob")
        val aliceAccount = alice.createAccount()
        val bobAccount = bob.createAccount()
        waitUntil("both accounts are published") {
            alice.setupState(aliceAccount) == AccountSetupState.NetworkReady &&
                bob.setupState(bobAccount) == AccountSetupState.NetworkReady
        }
        val creation = alice.createGroup("Kannu relay test", listOf(alice.resolveMember(bobAccount.npub)), aliceAccount)
        val groupId = creation.groupId!!
        waitUntil("Bob is invited") { bob.chats(bobAccount).first().any { it.id == groupId } }
        bob.acceptInvitation(groupId, bobAccount)

        val result = alice.signOut(aliceAccount)
        assertEquals(1, result.groupsNotLeft)
        assertTrue(result.isRemoved)
        assertEquals(setOf(aliceAccount.id, bobAccount.id), bob.members(groupId, bobAccount).map { it.id }.toSet())
        alice.close()
        bob.close()
    }

    @Test fun aGroupIsMadeAlsoWhenItsScreenGoesAway() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val alice = open("alice")
        val account = alice.createAccount()
        waitUntil("the account is published") { alice.setupState(account) == AccountSetupState.NetworkReady }
        val screen = launch(start = CoroutineStart.UNDISPATCHED) {
            alice.createGroup("Kannu relay test", emptyList(), account)
        }
        screen.cancelAndJoin()
        waitUntil("the group is there") { alice.chats(account).first().isNotEmpty() }
        alice.close()
    }

    private fun messages(events: Collected<GroupEvent>): List<GroupMessage> =
        events.all.mapNotNull { (it.payload as? GroupEvent.Payload.Message)?.message }

    @Test fun anExistingKeySignsInAndACancelledSignInLeavesNothing() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val first = open("first")
        val account = first.createAccount()
        waitUntil("the account is published") { first.setupState(account) == AccountSetupState.NetworkReady }
        val nsec = first.secretKey(account)
        first.close()
        log.stage("a throwaway key exists on the relay")

        val store = MemorySecretStore()
        val cancelled = KannuClient.open(roots.configuration("cancelled", TestDevice.relay!!), store)
        cancelled.start()
        assertEquals(account.id, cancelled.beginSignIn(nsec).accountId)
        assertTrue(store.hasSecretForAccountId(account.id))
        cancelled.cancelSignIn(account.id)
        assertTrue(cancelled.accounts().isEmpty())
        assertFalse(store.hasSecretForAccountId(account.id))
        cancelled.close()
        log.stage("a cancelled sign-in left no account and no key")

        val second = open("second")
        var progress = second.beginSignIn(nsec)
        val answers = mutableListOf<SignInCommand>()
        while (!progress.isReady && answers.size < 12) {
            progress = second.continueSignIn(progress.accountId)
            val step = progress.steps.firstOrNull {
                it.status == SignInProgress.Status.NeedsInput || it.status == SignInProgress.Status.Failed
            } ?: continue
            val answer = when {
                SignInProgress.Action.ContinueAnyway in step.actions -> SignInCommand.AcknowledgeDeviceNotice
                SignInProgress.Action.ContinueWithout in step.actions -> SignInCommand.ContinueWithout(step.kind)
                else -> SignInCommand.Retry(step.kind)
            }
            log.stage("stopped at ${step.kind}, ${step.status}, answered $answer")
            answers += answer
            progress = second.performSignIn(answer, progress)
        }
        assertTrue(progress.isReady)
        assertTrue(SignInCommand.AcknowledgeDeviceNotice in answers)
        assertEquals(listOf(account.id), second.accounts().map { it.id })
        assertNull(second.pendingSignIn(account.id))
        second.close()
    }
}
