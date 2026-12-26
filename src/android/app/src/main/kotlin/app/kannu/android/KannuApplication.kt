package app.kannu.android

import android.app.Application
import app.kannu.core.calls.KeptCallChoices
import app.kannu.core.calls.WebRtcCallEngine
import app.kannu.core.client.KannuClient
import app.kannu.core.client.KannuConfiguration
import app.kannu.core.viewmodels.SessionModel
import java.io.File
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope

/** Holds what outlives a screen: the open storage and the account's session. */
class KannuApplication : Application() {
    val scope: CoroutineScope = MainScope()

    /** Null until the first activity has asked for it. */
    var currentSession: SessionModel? = null
        private set

    override fun onCreate() {
        super.onCreate()
        KannuClient.initialize(this)
    }

    /** The one session of this process. The test relay of the first call stands. */
    fun session(testRelay: String?): SessionModel = currentSession ?: SessionModel(
        scope, { WebRtcCallEngine(this) },
        KeptCallChoices(scope, File("${KannuConfiguration.root(this, testRelay).path}.call-choices")),
    ) {
        KannuClient.open(KannuConfiguration.standard(this, testRelay))
    }.also { currentSession = it }
}
