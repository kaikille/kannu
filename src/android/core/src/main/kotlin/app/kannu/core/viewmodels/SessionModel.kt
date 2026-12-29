package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.calls.CallEngine
import app.kannu.core.calls.CallLog
import app.kannu.core.calls.KeptCallChoices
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
    private val makeEngine: () -> CallEngine,
    private val makeLocations: (CoroutineScope, Account, ChatService) -> LocationSharesModel,
    private val callChoices: KeptCallChoices = KeptCallChoices(scope),
    private val setupPollInterval: Duration = 1.seconds,
    /** Deletes what the app keeps of an account beside the storage. It runs when there is no account. */
    private val forget: () -> Unit = {},
    private val makeService: suspend () -> ChatService,
) {
    sealed interface Phase {
        data object Loading : Phase

        /** The storage could not be opened. */
        data class Unavailable(val error: KannuError) : Phase
        data object Welcome : Phase
        data class SigningIn(val model: SignInModel) : Phase
        data class Ready(
            val account: Account, val service: ChatService, val voiceRoom: VoiceRoomModel,
            val conversations: ConversationModels, val connection: ConnectionModel,
            val locations: LocationSharesModel,
        ) : Phase

        /** Shown alone: a group made meanwhile would be neither left nor named. */
        data object SigningOut : Phase
    }

    var phase: Phase by mutableStateOf(Phase.Loading)
        private set

    /** The account's room, also while it signs out, until the device has left it. */
    var voiceRoom: VoiceRoomModel? by mutableStateOf(null)
        private set

    /** The account's location shares, also while it signs out. */
    var locations: LocationSharesModel? by mutableStateOf(null)
        private set

    /** Null once the account's relay lists and KeyPackage are published. */
    var pendingSetup: AccountSetupState? by mutableStateOf(null)
        private set
    var isWorking by mutableStateOf(false)
        private set

    /** What signing out could not do, until [signOutWasRead]. */
    var incompleteSignOut: SignOutResult? by mutableStateOf(null)
        private set

    /** True when an earlier sign-out stopped before the account was gone, until [signOutWasRead]. */
    var isSignOutUnfinished by mutableStateOf(false)
        private set
    var error: KannuError? by mutableStateOf(null)

    private var service: ChatService? = null
    private var isLoading = false

    /** True while a storage is closed to be opened again, which a second opening would find busy. */
    private var isReopening = false

    /** What the last sign-out returned, for when its mark could not be written or read again. */
    private var signOutResult: SignOutResult? = null

    /** True when a sign-out was read about while no storage was open to take its mark away. */
    private var wasReadWhileClosed = false
    private var setupWatch: Job? = null
    private var roomWatch: Job? = null

    suspend fun load() {
        if (!isReopening) open()
    }

    private suspend fun open() {
        if (service != null || isLoading) return
        isLoading = true
        if (phase is Phase.Unavailable) phase = Phase.Loading
        var opened: ChatService? = null
        try {
            opened = makeService()
            opened.start()
            showFirstAccount(opened)
            showUnreadSignOut(opened)
            service = opened
        } catch (error: Exception) {
            // An open service holds the storage's lock, and the next try would find it busy.
            withContext(NonCancellable) {
                leaveAccount()
                opened?.let { close(it) }
            }
            if (error is CancellationException) throw error
            phase = Phase.Unavailable(KannuError.of(error))
        } finally {
            isLoading = false
        }
    }

    /** Opening the storage again erases what an account that is gone left in it. */
    private suspend fun reopen(service: ChatService) {
        isReopening = true
        try {
            this.service = null
            close(service)
            open()
        } finally {
            isReopening = false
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
        val ready = phase as? Phase.Ready ?: return@work
        phase = Phase.SigningOut
        isSignOutUnfinished = false
        signOutResult = null
        try {
            // The service calls these on a thread of its own.
            val main = scope.coroutineContext.minusKey(Job)
            signOutResult = service.signOut(
                ready.account, leaveRooms = { withContext(main) { ready.voiceRoom.leave() } },
                endShares = { withContext(main) { ready.locations.endAll() } })
        } catch (error: KannuError) {
            this.error = error
            if (isListed(ready.account, service)) {
                // The shares may have ended for good on the way.
                ready.locations.close()
                phase = ready.copy(locations = makeLocations(scope, ready.account, service).also { locations = it })
                return@work
            }
        }
        // Also a room whose join was on its way when the account went.
        ready.voiceRoom.leave()
        leaveAccount()
        reopen(service)
        if (phase is Phase.Unavailable) incompleteSignOut = signOutResult?.takeUnless { it.isComplete }
    }

    /** Drops what [enter] set up. */
    private suspend fun leaveAccount() {
        voiceRoom = null
        locations?.close()
        locations = null
        roomWatch?.cancel()
        setupWatch?.cancel()
        pendingSetup = null
    }

    private suspend fun isListed(account: Account, service: ChatService): Boolean = try {
        service.accounts().any { it.id == account.id }
    } catch (_: KannuError) {
        false
    }

    /** Says what an earlier sign-out left behind, also one that ended with the app. */
    private suspend fun showUnreadSignOut(service: ChatService) {
        val wasRead = wasReadWhileClosed
        wasReadWhileClosed = false
        val unread = service.unreadSignOut() ?: signOutResult ?: return
        signOutResult = null
        isSignOutUnfinished = phase is Phase.Ready && !unread.isRemoved
        incompleteSignOut = unread.takeIf { phase == Phase.Welcome && !it.isComplete && !wasRead }
        if (!isSignOutUnfinished && incompleteSignOut == null) service.signOutWasRead()
    }

    suspend fun signOutWasRead() {
        isSignOutUnfinished = false
        incompleteSignOut = null
        val service = service
        if (service == null) wasReadWhileClosed = true else service.signOutWasRead()
    }

    suspend fun becameActive() {
        service?.connectivityRestored()
    }

    private suspend fun showFirstAccount(service: ChatService) {
        val account = service.accounts().firstOrNull()
        if (account == null) {
            // They name accounts, and a new account's calls begin with none of them.
            callChoices.forget()
            forget()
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
            if (service.accounts().isNotEmpty()) return showFirstAccount(service)
        } catch (error: KannuError) {
            CallLog.note { "the account of a sign-in could not be read: $error" }
        }
        phase = Phase.Loading
        reopen(service)
    }

    private fun enter(account: Account, service: ChatService) {
        val voiceRoom = VoiceRoomModel(account, service, makeEngine(), scope, callChoices)
        roomWatch?.cancel()
        roomWatch = scope.launch { voiceRoom.observe() }
        this.voiceRoom = voiceRoom
        val locations = makeLocations(scope, account, service)
        this.locations = locations
        phase = Phase.Ready(
            account, service, voiceRoom, ConversationModels(account, service, scope), ConnectionModel(service),
            locations)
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
