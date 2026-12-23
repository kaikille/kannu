package app.kannu.android

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.views.KannuTheme
import app.kannu.android.views.RootView
import app.kannu.core.client.KannuConfiguration
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val application = application as KannuApplication
        val testRelay = if (BuildConfig.DEBUG) intent.getStringExtra(KannuConfiguration.TEST_RELAY_EXTRA) else null
        val session = application.session(testRelay)
        setContent {
            KannuTheme { RootView(session) }
            LifecycleEventEffect(Lifecycle.Event.ON_START) {
                application.scope.launch {
                    session.load()
                    session.becameActive()
                }
            }
        }
    }
}
