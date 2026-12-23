package app.kannu.android

import android.os.Bundle
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import app.kannu.android.views.KannuTheme

/**
 * Shows one screen over the fake chat service with sample data, named by the extra `screen`, so
 * `run.sh shots` can picture it without an account or a network. Without the extra it logs the names.
 */
class ShotActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val screen = shots[intent.getStringExtra("screen")]
        if (screen == null) {
            shots.keys.forEach { Log.i("kannu-shot", it) }
            finish()
            return
        }
        enableEdgeToEdge()
        setContent { KannuTheme { screen() } }
    }
}
