package app.kannu.android

import android.os.Bundle
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import app.kannu.android.views.KannuTheme
import app.kannu.android.views.MapPictures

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
        // Whoever serves pictures on this port sees the map with them. No screen asks a public server.
        MapPictures.server = "http://127.0.0.1:7778"
        enableEdgeToEdge()
        setContent { KannuTheme { screen() } }
    }
}
