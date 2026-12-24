package app.kannu.testing

import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.Conversation
import app.kannu.core.models.SignInProgress
import java.time.Instant

fun testAccount(name: String) = Account(name, name, "npub1$name", name)

fun testChat(id: String, isInvitation: Boolean = false) =
    Chat(id, ChatTitle.Named(id), isInvitation, preview = null, unreadCount = 0, Instant.EPOCH)

fun testMessage(id: String, content: ChatMessage.Content = ChatMessage.Content.Text("hello")) =
    ChatMessage(id, "peer", "Peer", isOwn = false, content, Instant.EPOCH, delivery = null)

fun testConversation(
    messages: List<ChatMessage> = emptyList(), canSend: Boolean = true, hasOlder: Boolean = false,
    failure: KannuError? = null,
) = Conversation(
    ChatTitle.Named("Group"), 2, messages, isInvitation = false, canSend, canInvite = true, hasOlder, failure)

fun testSignIn(
    revision: Int = 1, isReady: Boolean = false, steps: List<SignInProgress.Step> = emptyList(),
    proposal: SignInProgress.Proposal? = null,
) = SignInProgress(
    "imported", revision.toULong(), recoveryEpoch = null, isReady, steps, proposal, otherDevices = null)
