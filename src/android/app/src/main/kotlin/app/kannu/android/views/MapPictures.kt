package app.kannu.android.views

import android.content.Context
import java.io.File
import org.maplibre.android.MapLibre
import org.maplibre.android.log.Logger
import org.maplibre.android.module.http.HttpRequestUtil
import org.maplibre.android.offline.OfflineManager

/** Whose pictures the map shows, and what the phone keeps of them. */
object MapPictures {
    private const val SERVER = "https://tiles.openfreemap.org"
    private const val KEPT_BYTES = 50L * 1024 * 1024
    private var isReady = false

    /** Where they come from. The debug build's screenshots give a server of their own, before the first map. */
    var server = SERVER

    /** Before the first map. It fetches nothing. */
    fun prepare(context: Context) {
        if (isReady) return
        isReady = true
        MapLibre.getInstance(context.applicationContext)
        // Its log would hold the address of a picture, which says where someone is.
        Logger.setVerbosity(Logger.NONE)
        HttpRequestUtil.setLogEnabled(false)
        HttpRequestUtil.setPrintRequestUrlOnFailure(false)
        OfflineManager.getInstance(context).setMaximumAmbientCacheSize(KEPT_BYTES, null)
    }

    fun style(context: Context, isDark: Boolean): String =
        context.assets.open(if (isDark) "map/dark.json" else "map/light.json").bufferedReader()
            .use { it.readText() }.replace(SERVER, server)

    /** Takes every kept picture away, for when nobody is signed in any more. */
    fun forget(context: Context) {
        if (!File(context.filesDir, "mbgl-offline.db").exists()) return
        prepare(context)
        OfflineManager.getInstance(context).resetDatabase(null)
    }
}
