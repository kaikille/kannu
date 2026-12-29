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

/** Who is in a group, as one look at what is stored here has it. */
data class GroupRoster(
    /**
     * The account can be there without this device, on another one. False too until the person accepts
     * the invitation, a new one after a removal as well.
     */
    val isThisDeviceIn: Boolean = false,
    /** Rises with every device that comes or goes, and at other changes of the group's keys. */
    val epoch: ULong = 0u,
    /** The accounts with the number of devices of each. */
    val devices: Map<String, Int> = emptyMap(),
    /**
     * An admin ended the group for everyone, which other Marmot apps can. This device is not in it
     * then, and nothing can be sent to it.
     */
    val isDisbanded: Boolean = false,
)

/**
 * A group's event as MarmotKit keeps it. [isPublished] is false for one of this device's own that
 * MarmotKit has not handed to the group yet.
 */
data class StoredGroupEvent(val message: GroupMessage, val isPublished: Boolean = true)
