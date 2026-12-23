package app.kannu.core.client

import app.kannu.core.Collected
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.TestRoots
import app.kannu.core.accountDirectories
import app.kannu.core.filesHolding
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.Conversation
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMessage
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import app.kannu.core.openMarmot
import app.kannu.core.viewmodels.VoiceRoomModel
import app.kannu.core.waitUntil
import app.kannu.testing.FakeCallEngine
import app.kannu.testing.MemorySecretStore
import java.io.File
import java.time.Instant
import kotlin.time.Duration.Companion.seconds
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

        val aliceChats = Collected(alice.chats(aliceAccount), scope)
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
        // Before he answers, which MarmotKit takes for having read the chat.
        readTheNewest(bob, bobAccount, bobChats, bobView)
        // MarmotKit orders the messages of one second by their ids, so an answer in the second of
        // Alice's own message could stand before it, which counts as read.
        val askedAt = bobView.last!!.messages.last { !it.isOwn }.sentAt.epochSecond
        waitUntil("the next second") { Instant.now().epochSecond > askedAt }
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

        readTheNewest(alice, aliceAccount, aliceChats, aliceView)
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
        assertEquals(SignOutResult(), result)
        waitUntil("Alice's group is without Bob") {
            alice.members(groupId, aliceAccount).map { it.id } == listOf(aliceAccount.id)
        }
        log.stage("Bob signed out and left the group")

        assertEquals(OnlyAdminChats(emptyList(), isComplete = true), alice.onlyAdminChats(aliceAccount))
        assertEquals(SignOutResult(), alice.signOut(aliceAccount))
        log.stage("Alice signed out of a group she was alone in")
    }

    /** The first message anyone else wrote in a chat counts as unread until it is marked. */
    private suspend fun readTheNewest(
        client: KannuClient, account: Account, chats: Collected<List<Chat>>, view: Collected<Conversation>,
    ) {
        val message = view.last!!.messages.last { !it.isOwn }
        fun unread() = chats.last.orEmpty().single().unreadCount
        waitUntil("one message is unread", found = ::unread) { unread() == 1 }
        client.markRead(message.id, chats.last!!.single().id, account)
        waitUntil("nothing is unread", found = ::unread) { unread() == 0 }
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

        assertEquals(SignOutResult(groupsNotLeft = 1), alice.signOut(aliceAccount))
        assertEquals(setOf(aliceAccount.id, bobAccount.id), bob.members(groupId, bobAccount).map { it.id }.toSet())
        alice.close()
        bob.close()
    }

    @Test fun anotherDeviceWithTheKeyKeepsTheAccountInTheChat() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val phone = open("phone")
        val account = phone.createAccount()
        waitUntil("the account is published") { phone.setupState(account) == AccountSetupState.NetworkReady }
        val tablet = open("tablet")
        signIn(tablet, phone.secretKey(account))
        waitUntil("the second device is published") { tablet.setupState(account) == AccountSetupState.NetworkReady }

        val bobStore = MemorySecretStore()
        val bobRoot = roots.configuration("bob", TestDevice.relay!!)
        val bob = KannuClient.open(bobRoot, bobStore).also { it.start() }
        val bobAccount = bob.createAccount()
        waitUntil("Bob is published") { bob.setupState(bobAccount) == AccountSetupState.NetworkReady }
        val creation = bob.createGroup("Kannu relay test", listOf(bob.resolveMember(account.npub)), bobAccount)
        val groupId = creation.groupId!!
        for (device in listOf(phone, tablet)) {
            waitUntil("a device is invited") { device.chats(account).first().any { it.id == groupId } }
            device.acceptInvitation(groupId, account)
        }
        bob.close()

        // Kannu has no way to make an admin, and MarmotKit reports this case for an admin alone.
        val marmot = openMarmot(bobRoot, bobStore)
        marmot.start()
        val details = marmot.groupDetails(bobAccount.reference, groupId)
        assertEquals(2u, details.members.single { it.memberIdHex == account.id }.deviceCount)
        marmot.promoteAdmin(bobAccount.reference, groupId, account.id)
        log.stage("both devices are in the group and the account is an admin")

        val result = phone.signOut(account)
        assertEquals(SignOutResult(groupsOfOtherDevice = 1), result)
        assertTrue(tablet.members(groupId, account).any { it.id == account.id })
        marmot.shutdownAndClose()
        phone.close()
        tablet.close()
    }

    @Test fun aMemberTakenOutOfTheGroupIsOutOfItsVoiceRoom() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val aliceStore = MemorySecretStore()
        val aliceRoot = roots.configuration("alice", TestDevice.relay!!)
        val alice = KannuClient.open(aliceRoot, aliceStore).also { it.start() }
        val bob = open("bob")
        val carol = open("carol")
        val aliceAccount = alice.createAccount()
        val bobAccount = bob.createAccount()
        val carolAccount = carol.createAccount()
        for ((device, account) in listOf(alice to aliceAccount, bob to bobAccount, carol to carolAccount)) {
            waitUntil("an account is published") { device.setupState(account) == AccountSetupState.NetworkReady }
        }
        val invitees = listOf(bobAccount, carolAccount).map { alice.resolveMember(it.npub) }
        val groupId = alice.createGroup("Kannu relay test", invitees, aliceAccount).groupId!!
        for ((device, account) in listOf(bob to bobAccount, carol to carolAccount)) {
            waitUntil("a member is invited") { device.chats(account).first().any { it.id == groupId } }
            device.acceptInvitation(groupId, account)
        }
        alice.close()

        coroutineScope {
            val bobEngine = FakeCallEngine()
            val carolEngine = FakeCallEngine()
            val bobRoom = VoiceRoomModel(bobAccount, bob, bobEngine, this)
            val carolRoom = VoiceRoomModel(carolAccount, carol, carolEngine, this)
            for (room in listOf(bobRoom, carolRoom)) {
                launch(start = CoroutineStart.UNDISPATCHED) { room.observe() }
                room.join(groupId)
            }
            waitUntil("one device has the other's answer") {
                bobEngine.accepted.isNotEmpty() || carolEngine.accepted.isNotEmpty()
            }
            assertEquals(listOf(carolAccount.id), bobRoom.participants.map { it.id.accountId })
            assertEquals(listOf(bobAccount.id), carolRoom.participants.map { it.id.accountId })
            log.stage("Bob and Carol are in the voice room")

            // Kannu has no way to take a member out.
            val marmot = openMarmot(aliceRoot, aliceStore)
            marmot.start()
            marmot.removeMembers(aliceAccount.reference, groupId, listOf(bobAccount.id))
            log.stage("Alice took Bob out of the group")
            fun state() = "Carol linked to ${carolRoom.participants.size}, " +
                "Bob in the room: ${bobRoom.joinedGroupId != null}, his engine stopped: ${bobEngine.stopCount}"
            waitUntil("Bob is out of the room on both devices", 20.seconds, ::state) {
                carolRoom.participants.isEmpty() && bobRoom.joinedGroupId == null && bobEngine.stopCount == 1
            }
            assertTrue(carolEngine.closed.isNotEmpty())
            assertEquals(groupId, carolRoom.joinedGroupId)
            assertEquals(0, carolEngine.stopCount)
            assertEquals(
                setOf(aliceAccount.id, carolAccount.id), bob.members(groupId, bobAccount).map { it.id }.toSet())

            bobRoom.join(groupId)
            assertNull(bobRoom.joinedGroupId)
            assertEquals(2, bobEngine.stopCount)
            log.stage("Bob cannot join again: ${bobRoom.error}")
            marmot.shutdownAndClose()
            coroutineContext.cancelChildren()
        }
        bob.close()
        carol.close()
    }

    @Test fun aDisbandedGroupsVoiceRoomEnds() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val aliceStore = MemorySecretStore()
        val aliceRoot = roots.configuration("alice", TestDevice.relay!!)
        val alice = KannuClient.open(aliceRoot, aliceStore).also { it.start() }
        val bob = open("bob")
        val aliceAccount = alice.createAccount()
        val bobAccount = bob.createAccount()
        waitUntil("both accounts are published") {
            alice.setupState(aliceAccount) == AccountSetupState.NetworkReady &&
                bob.setupState(bobAccount) == AccountSetupState.NetworkReady
        }
        val invitee = alice.resolveMember(bobAccount.npub)
        val groupId = alice.createGroup("Kannu relay test", listOf(invitee), aliceAccount).groupId!!
        waitUntil("Bob is invited") { bob.chats(bobAccount).first().any { it.id == groupId } }
        bob.acceptInvitation(groupId, bobAccount)
        alice.close()

        coroutineScope {
            val engine = FakeCallEngine()
            val room = VoiceRoomModel(bobAccount, bob, engine, this)
            launch(start = CoroutineStart.UNDISPATCHED) { room.observe() }
            val chat = Collected(bob.conversation(groupId, bobAccount), this)
            room.join(groupId)
            assertEquals(groupId, room.joinedGroupId)
            waitUntil("Bob may send") { chat.last?.canSend == true }

            // Kannu has no way to disband a group.
            val marmot = openMarmot(aliceRoot, aliceStore)
            marmot.start()
            marmot.enableGroupDisbanding(aliceAccount.reference, groupId)
            marmot.disbandGroup(aliceAccount.reference, groupId)
            log.stage("Alice asked to disband the group")
            waitUntil("Bob is out of the room", 30.seconds) { room.joinedGroupId == null && engine.stopCount == 1 }
            waitUntil("Bob may not send", 10.seconds) { chat.last?.canSend == false }
            log.stage("the members are still ${bob.members(groupId, bobAccount).size}")

            room.join(groupId)
            assertNull(room.joinedGroupId)
            log.stage("Bob cannot join again: ${room.error}")
            marmot.shutdownAndClose()
            coroutineContext.cancelChildren()
        }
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
        val configuration = roots.configuration("cancelled", TestDevice.relay!!)
        val cancelled = KannuClient.open(configuration, store)
        cancelled.start()
        assertEquals(account.id, cancelled.beginSignIn(nsec).accountId)
        assertTrue(store.hasSecretForAccountId(account.id))
        cancelled.continueSignIn(account.id)
        cancelled.cancelSignIn(account.id)
        assertTrue(cancelled.accounts().isEmpty())
        assertFalse(store.hasSecretForAccountId(account.id))
        cancelled.close()
        assertEquals(emptyList<String>(), configuration.accountDirectories)
        val names = arrayOf(account.id, account.npub, account.displayName)
        assertTrue("the checks left nothing, so this test proves nothing", configuration.filesHolding(*names).isNotEmpty())
        KannuClient.open(configuration, store).close()
        assertEquals(emptyList<File>(), configuration.filesHolding(*names))
        log.stage("a cancelled sign-in left no account, no key and no name")

        val second = open("second")
        assertTrue(SignInCommand.AcknowledgeDeviceNotice in signIn(second, nsec))
        assertEquals(listOf(account.id), second.accounts().map { it.id })
        assertNull(second.pendingSignIn(account.id))
        second.close()
    }

    /** Signs in with what a person would answer, and returns the answers. */
    private suspend fun signIn(client: KannuClient, nsec: String): List<SignInCommand> {
        var progress = client.beginSignIn(nsec)
        val answers = mutableListOf<SignInCommand>()
        while (!progress.isReady && answers.size < 12) {
            progress = client.continueSignIn(progress.accountId)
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
            progress = client.performSignIn(answer, progress)
        }
        assertTrue(progress.isReady)
        return answers
    }
}
