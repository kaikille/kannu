package app.kannu.core.models

import app.kannu.core.client.KannuError
import java.time.Instant

sealed interface ChatTitle {
    data class Named(val name: String) : ChatTitle
    data class UnnamedGroup(val memberCount: Int?) : ChatTitle
    data object Unavailable : ChatTitle
}

data class Chat(
    /** The MLS group id in hex. */
    val id: String,
    val title: ChatTitle,
    /** True until the invited account accepts or declines. */
    val isInvitation: Boolean,
    val preview: Preview?,
    val unreadCount: Int,
    val lastActivity: Instant,
    /** What was written in the chat and not sent. */
    val draft: String? = null,
) {
    data class Preview(
        val senderName: String?,
        val isOwn: Boolean,
        val content: ChatMessage.Content,
        val sentAt: Instant,
    )
}

data class ChatMessage(
    val id: String,
    val senderId: String,
    val senderName: String,
    val isOwn: Boolean,
    val content: Content,
    val sentAt: Instant,
    /** Null for messages other people sent. */
    val delivery: Delivery?,
) {
    sealed interface Content {
        data class Text(val text: String) : Content
        data class System(val event: SystemEvent) : Content
        data object Deleted : Content
    }

    data class SystemEvent(
        val kind: Kind,
        val actorName: String?,
        val subjectName: String?,
        val groupName: String?,
    ) {
        enum class Kind { MemberAdded, MemberRemoved, MemberLeft, GroupRenamed, Other }
    }

    enum class Delivery {
        /** Accepted on this device, not yet stored by a relay. */
        Pending,

        /** A relay stored it. Says nothing about who has read it. */
        Sent,

        /** No relay is known to have taken it. */
        Failed,

        /** The group went on without it, so the others cannot read it. */
        Lost,
    }
}

/** One open chat as MarmotKit prepared it: every update replaces the whole value. */
data class Conversation(
    val title: ChatTitle,
    val memberCount: Int?,
    val messages: List<ChatMessage>,
    val isInvitation: Boolean,
    /** False until MarmotKit has caught up with the group, and after leaving it. */
    val canSend: Boolean,
    val canInvite: Boolean,
    /** Whether there are rows from before [messages], which may all be ones no view draws. */
    val hasOlder: Boolean = false,
    /** Why some of the older messages may be missing. */
    val failure: KannuError? = null,
)
