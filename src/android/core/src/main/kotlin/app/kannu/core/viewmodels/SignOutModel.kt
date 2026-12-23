package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallLog
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.OnlyAdminChats

/** The question before signing out. [SessionModel.signOut] does it. */
class SignOutModel(private val account: Account, private val service: ChatService) {
    /** Null until the chats are checked, and until then there is nothing to say yes to. */
    var onlyAdminChats: OnlyAdminChats? by mutableStateOf(null)
        private set

    suspend fun check() {
        onlyAdminChats = try {
            service.onlyAdminChats(account)
        } catch (error: KannuError) {
            CallLog.note { "the chats could not be checked before signing out: $error" }
            OnlyAdminChats(titles = emptyList(), isComplete = false)
        }
    }
}
