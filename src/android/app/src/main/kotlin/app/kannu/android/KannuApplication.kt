package app.kannu.android

import android.app.Application
import app.kannu.core.client.KannuClient
import app.kannu.core.client.KannuConfiguration
import app.kannu.core.viewmodels.SessionModel
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope

/** Holds what outlives a screen: the open storage and the account's session. */
class KannuApplication : Application() {
    val scope: CoroutineScope = MainScope()
    private var session: SessionModel? = null

    override fun onCreate() {
        super.onCreate()
        KannuClient.initialize(this)
    }

    /** The one session of this process. The test relay of the first call stands. */
    fun session(testRelay: String?): SessionModel = session ?: SessionModel(scope) {
        KannuClient.open(KannuConfiguration.standard(this, testRelay))
    }.also { session = it }
}
