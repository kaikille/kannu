package app.kannu.core.calls

import android.util.Log
import app.kannu.core.BuildConfig

/**
 * What the voice room sent, received and dropped, for finding out why a link did not come up, and what
 * went wrong with a location share, never where anyone is.
 * Debug builds only: the lines name accounts and the moments they joined.
 */
object CallLog {
    inline fun note(line: () -> String) {
        if (BuildConfig.DEBUG) Log.i("kannu", line())
    }
}
