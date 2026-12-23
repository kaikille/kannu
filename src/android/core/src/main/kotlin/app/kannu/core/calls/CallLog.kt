package app.kannu.core.calls

import android.util.Log
import app.kannu.core.BuildConfig

/**
 * What the voice room sent, received and dropped, for finding out why a link did not come up.
 * Debug builds only: the lines name accounts and the moments they joined.
 */
internal object CallLog {
    inline fun note(line: () -> String) {
        if (BuildConfig.DEBUG) Log.i("kannu", line())
    }
}
