package app.kannu.android

import android.app.Application
import app.kannu.android.views.MapPictures
import app.kannu.core.calls.KeptCallChoices
import app.kannu.core.calls.WebRtcCallEngine
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuClient
import app.kannu.core.client.KannuConfiguration
import app.kannu.core.location.EncryptedShareStore
import app.kannu.core.location.LocationShares
import app.kannu.core.location.RelayPositionTransport
import app.kannu.core.location.SystemLocationSource
import app.kannu.core.models.Account
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.SessionModel
import java.io.File
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope

/** Holds what outlives a screen: the open storage and the account's session. */
class KannuApplication : Application() {
    val scope: CoroutineScope = MainScope()

    /** Null until the first activity, or work that was left, has asked for it. */
    var currentSession: SessionModel? = null
        private set

    override fun onCreate() {
        super.onCreate()
        KannuClient.initialize(this)
    }

    /** The one session of this process. The test relay of the first call stands. */
    fun session(testRelay: String?): SessionModel = currentSession ?: SessionModel(
        scope, { WebRtcCallEngine(this) },
        { scope, account, service -> locations(scope, account, service, testRelay) },
        KeptCallChoices(scope, File("${KannuConfiguration.root(this, testRelay).path}.call-choices")),
        forget = {
            shareDirectory(testRelay).deleteRecursively()
            MapPictures.forget(this)
        },
    ) {
        KannuClient.open(KannuConfiguration.standard(this, testRelay))
    }.also {
        currentSession = it
        followShares(it, testRelay)
    }

    private fun locations(scope: CoroutineScope, account: Account, service: ChatService, testRelay: String?) =
        LocationSharesModel(
            scope, SystemLocationSource(this), wasStoppedOutside = { SharingStops(this).takeStop() },
        ) {
            val relays = KannuConfiguration.standard(this, testRelay).positionRelays
            LocationShares.open(account, service, RelayPositionTransport(relays), shareStore(testRelay))
        }

    private fun shareDirectory(testRelay: String?) =
        File("${KannuConfiguration.root(this, testRelay).path}.location-shares")

    /** The shares of this phone's account, also while no session is open. */
    fun shareStore(testRelay: String? = null): EncryptedShareStore = EncryptedShareStore.inKeyStore(
        shareDirectory(testRelay),
        KannuConfiguration.KEYCHAIN_SERVICE + (if (testRelay == null) "" else ".test") + ".location-shares")
}
