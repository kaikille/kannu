package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch

/**
 * Shows MarmotKit's checks on an existing key and passes on the user's answers. MarmotKit
 * publishes nothing for the key before the user approves it.
 */
class SignInModel(progress: SignInProgress, private val service: ChatService) {
    var progress by mutableStateOf(progress)
        private set
    var isWorking by mutableStateOf(false)
        private set
    var error: KannuError? by mutableStateOf(null)

    internal var onFinished: (() -> Unit)? = null
    private var hasFinished = false

    /** Follows the checks until the view goes away. */
    suspend fun run() = coroutineScope {
        launch { observe() }
        launch { resume() }
        Unit
    }

    suspend fun perform(command: SignInCommand) {
        if (isWorking) return
        isWorking = true
        try {
            install(service.performSignIn(command, progress))
        } catch (error: KannuError) {
            this.error = error
            return
        } finally {
            isWorking = false
        }
        if (!progress.needsUser) resume()
    }

    suspend fun cancel() = work {
        service.cancelSignIn(progress.accountId)
        finish()
    }

    private suspend fun observe() {
        try {
            service.signInUpdates(progress.accountId).collect(::install)
        } catch (_: KannuError) {
            // The checks' own calls report what went wrong.
        }
    }

    private suspend fun resume() {
        if (progress.isReady) return
        work { install(service.continueSignIn(progress.accountId)) }
    }

    private suspend fun work(body: suspend () -> Unit) {
        if (isWorking) return
        isWorking = true
        try {
            body()
        } catch (error: KannuError) {
            this.error = error
        } finally {
            isWorking = false
        }
    }

    private fun install(update: SignInProgress) {
        if (update.revision < progress.revision) return
        progress = update
        if (update.isReady) finish()
    }

    private fun finish() {
        if (hasFinished) return
        hasFinished = true
        onFinished?.invoke()
    }
}
