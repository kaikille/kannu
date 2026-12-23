package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account

/** The account's secret key while the person looks at it, and at no other time. */
class SecretKeyModel(private val account: Account, private val service: ChatService) {
    var secretKey: String? by mutableStateOf(null)
        private set
    var error: KannuError? by mutableStateOf(null)

    /** Whether the person still wants the key when it has been read. */
    private var isWanted = false

    suspend fun show() {
        isWanted = true
        try {
            val key = service.secretKey(account)
            if (isWanted) secretKey = key
        } catch (error: KannuError) {
            this.error = error
        }
    }

    fun hide() {
        isWanted = false
        secretKey = null
    }
}
