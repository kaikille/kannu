package app.kannu.core.models

import java.time.Instant

/**
 * Something that happened in a group, as `ChatService.groupEvents` delivers it. Chat text, the
 * voice room's events and later location updates all arrive as [Payload.Message].
 */
data class GroupEvent(val accountId: String, val groupId: String, val payload: Payload) {
    sealed interface Payload {
        data class Message(val message: GroupMessage) : Payload
        data object Joined : Payload
        data object StateChanged : Payload

        /** This device is in the group no more: a member took it out, or its account left. */
        data object Left : Payload
    }
}

/**
 * A decrypted event from a group member. Kind 9 is chat text; any other kind is one the app
 * defined and sent with `ChatService.sendGroupEvent`.
 */
data class GroupMessage(
    val id: String,
    val senderId: String,
    val kind: Int,
    val content: String,
    val tags: List<List<String>>,
    val sentAt: Instant,
) {
    companion object {
        const val CHAT_KIND = 9
    }
}
