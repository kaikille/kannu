package app.kannu.core.viewmodels

import androidx.compose.runtime.mutableStateMapOf
import app.kannu.core.client.ChatService
import app.kannu.core.models.Account
import kotlinx.coroutines.CoroutineScope

/** The chats opened since the account was, so a message that fails after its chat was left is not lost. */
class ConversationModels(
    private val account: Account, private val service: ChatService, private val scope: CoroutineScope,
) {
    private val models = mutableStateMapOf<String, ConversationModel>()

    /** A chat with an error nobody has read, open or not. */
    val failed: ConversationModel? get() = models.values.firstOrNull { it.error != null }

    fun of(groupId: String): ConversationModel =
        models.getOrPut(groupId) { ConversationModel(account, groupId, service, scope) }
}
