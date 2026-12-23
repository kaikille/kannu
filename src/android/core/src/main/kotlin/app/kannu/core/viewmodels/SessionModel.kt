package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallLog
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.SignInProgress
import app.kannu.core.models.SignOutResult
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * What the app shows first: nothing yet, the welcome screen, the checks on an existing key, or the
 * chats of the account on this device.
 *
 * The view models are Compose snapshot state that the main thread alone changes. [scope] runs on
 * the main thread and lives as long as the app.
 */
class SessionModel(
    private val scope: CoroutineScope,
    private val setupPollInterval: Duration = 1.seconds,
    private val makeService: suspend () -> ChatService,
) {
    sealed interface Phase {
        data object Loading : Phase

        /** The storage could not be opened. */
        data class Unavailable(val error: KannuError) : Phase
        data object Welcome : Phase
        data class SigningIn(val model: SignInModel) : Phase
        data class Ready(val account: Account, val service: ChatService) : Phase
    }

    var phase: Phase by mutableStateOf(Phase.Loading)
        private set

    /** Null once the account's relay lists and KeyPackage are published. */
    var pendingSetup: AccountSetupState? by mutableStateOf(null)
        private set
    var isWorking by mutableStateOf(false)
        private set

    /** What signing out could not do, until the person has read it. */
    var incompleteSignOut: SignOutResult? by mutableStateOf(null)
    var error: KannuError? by mutableStateOf(null)

    private var service: ChatService? = null
    private var isLoading = false
    private var setupWatch: Job? = null

    suspend fun load() {
        if (service != null || isLoading) return
        isLoading = true
        var opened: ChatService? = null
        try {
            opened = makeService()
            opened.start()
            showFirstAccount(opened)
            service = opened
        } catch (error: Exception) {
            // An open service holds the storage's lock, and the next try would find it busy.
            withContext(NonCancellable) { opened?.let { close(it) } }
            if (error is CancellationException) throw error
            phase = Phase.Unavailable(KannuError.of(error))
        } finally {
            isLoading = false
        }
    }

    private suspend fun close(service: ChatService) {
        try {
            service.close()
        } catch (error: KannuError) {
            CallLog.note { "the storage did not close: $error" }
        }
    }

    suspend fun createAccount() = work { service -> enter(service.createAccount(), service) }

    suspend fun signIn(secretKey: String) = work { service ->
        showSignIn(service.beginSignIn(secretKey), service)
    }

    /** Leaves the account's chats and removes it from this device. It can take a minute. */
    suspend fun signOut() = work { service ->
        val account = (phase as? Phase.Ready)?.account ?: return@work
        val result = service.signOut(account)
        setupWatch?.cancel()
        pendingSetup = null
        if (!result.isComplete) incompleteSignOut = result
        if (!result.isStorageClosed) return@work showFirstAccount(service)
        this.service = null
        phase = Phase.Loading
        load()
    }

    suspend fun becameActive() {
        service?.connectivityRestored()
    }

    private suspend fun showFirstAccount(service: ChatService) {
        val account = service.accounts().firstOrNull()
        if (account == null) {
            phase = Phase.Welcome
            return
        }
        val progress = service.pendingSignIn(account.id)
        if (progress == null) enter(account, service) else showSignIn(progress, service)
    }

    private fun showSignIn(progress: SignInProgress, service: ChatService) {
        val model = SignInModel(progress, service)
        model.onFinished = { scope.launch { signInEnded(service) } }
        phase = Phase.SigningIn(model)
    }

    private suspend fun signInEnded(service: ChatService) {
        try {
            showFirstAccount(service)
        } catch (error: KannuError) {
            this.error = error
            phase = Phase.Welcome
        }
    }

    private fun enter(account: Account, service: ChatService) {
        phase = Phase.Ready(account, service)
        CallLog.note { "signed in as ${account.npub}" }
        setupWatch?.cancel()
        setupWatch = scope.launch { watchSetup(account, service) }
    }

    private suspend fun watchSetup(account: Account, service: ChatService) {
        while (true) {
            val state = try {
                service.setupState(account)
            } catch (_: KannuError) {
                return
            }
            CallLog.note { "account setup is $state" }
            pendingSetup = state.takeIf { it != AccountSetupState.NetworkReady }
            if (state == AccountSetupState.NetworkReady || state == AccountSetupState.RecoveryRequired) return
            delay(setupPollInterval)
        }
    }

    private suspend fun work(body: suspend (ChatService) -> Unit) {
        val service = service ?: return
        if (isWorking) return
        isWorking = true
        try {
            body(service)
        } catch (error: Exception) {
            if (error is CancellationException) throw error
            this.error = KannuError.of(error)
        } finally {
            isWorking = false
        }
    }
}
