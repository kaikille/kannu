package app.kannu.core.viewmodels

import androidx.compose.runtime.mutableStateMapOf
import app.kannu.core.client.ChatService
import app.kannu.core.models.Account

/**
 * The chats opened so far. Each keeps its draft, and a message that fails after its chat was closed
 * still has a model to say so.
 */
class ConversationModels(
    private val account: Account, private val service: ChatService, drafts: Map<String, String> = emptyMap(),
) {
    private val models = mutableStateMapOf<String, ConversationModel>()

    init {
        for ((groupId, draft) in drafts) of(groupId).draft = draft
    }

    val drafts: Map<String, String> get() = models.mapValues { it.value.draft }.filterValues(String::isNotEmpty)

    /** A chat with an error nobody has read, open or not. */
    val failed: ConversationModel? get() = models.values.firstOrNull { it.error != null }

    fun of(groupId: String): ConversationModel =
        models.getOrPut(groupId) { ConversationModel(account, groupId, service) }
}
