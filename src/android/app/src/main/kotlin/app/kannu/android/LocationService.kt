package app.kannu.android

import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder
import androidx.compose.runtime.snapshotFlow
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import app.kannu.android.views.shareEnd
import app.kannu.android.views.text
import app.kannu.core.calls.CallLog
import app.kannu.core.viewmodels.ChatListModel
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.SessionModel
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.takeWhile
import kotlinx.coroutines.launch

/**
 * Keeps the phone's location while Kannu is not on the screen, and shows with whom it is shared. It holds
 * nothing of the shares: it starts beside one and stops itself once none runs. [LocationAlarm] sends the
 * positions meanwhile.
 */
class LocationService : Service() {
    private var watch: Job? = null
    private var latestStart = 0
    private var chats: ChatListModel? = null

    private val kannu get() = application as KannuApplication
    private val locations: LocationSharesModel? get() = kannu.currentSession?.locations

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        latestStart = startId
        try {
            ServiceCompat.startForeground(
                this, NOTIFICATION, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION)
        } catch (error: RuntimeException) {
            // Kannu left the screen before Android got here.
            CallLog.note { "location service: refused: ${error::class.simpleName}" }
            locations?.pause()
            stopSelf(startId)
            return START_NOT_STICKY
        }
        if (intent?.action == STOP) kannu.scope.launch { locations?.stopAll() }
        if (watch?.isActive != true) watch = kannu.scope.launch { run() }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        watch?.cancel()
        LocationAlarm.cancel(this)
        SharingStops(this).mark(isSharing = false)
    }

    private suspend fun CoroutineScope.run() {
        // The first position goes out also when the screen turns off right after the tap.
        stayAwake()
        SharingStops(this@LocationService).mark(isSharing = true)
        LocationAlarm.set(this@LocationService)
        cancelPausedNotice()
        val titles = launch {
            val ready = kannu.currentSession?.phase as? SessionModel.Phase.Ready ?: return@launch
            chats = ChatListModel(ready.account, ready.service)
            chats?.observe()
        }
        snapshotFlow { lines().takeIf { locations?.isActive == true } }.takeWhile { it != null }.collectLatest {
            while (true) {
                getSystemService(NotificationManager::class.java).notify(NOTIFICATION, notification())
                val now = System.currentTimeMillis()
                val end = locations?.own?.mapNotNull { it.until }?.map { it * 1000 }?.filter { it > now }?.minOrNull()
                    ?: break
                delay(end - now)
            }
        }
        titles.cancel()
        // Not when another share was started meanwhile, whose start this service has yet to hear of.
        stopSelf(latestStart)
    }

    /** With whom and until when, a line for each share whose time has not passed. */
    private fun lines(): List<String> {
        val locations = locations ?: return emptyList()
        val now = System.currentTimeMillis() / 1000
        val running = locations.own.filter { share -> share.until.let { it == null || it > now } }
        return running.map { getString(R.string.share_line, title(it.groupId), shareEnd(it.until)) } +
            listOfNotNull(locations.start?.let { getString(R.string.share_line_starting, title(it.groupId)) })
    }

    private fun title(groupId: String): String =
        chats?.chats?.firstOrNull { it.id == groupId }?.title?.text(resources) ?: getString(R.string.share_a_chat)

    private fun notification() = lines().let { lines ->
        // The phone tells the relays of a passed end at its next alarm, and until then the service stays.
        val text = lines.ifEmpty { listOf(getString(R.string.share_over)) }.joinToString("\n")
        NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_location_on)
            .setContentTitle(getString(R.string.share_title))
            .setContentText(text)
            .setStyle(NotificationCompat.BigTextStyle().bigText(text))
            .setCategory(NotificationCompat.CATEGORY_LOCATION_SHARING)
            .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(openKannu())
            .apply {
                if (lines.isNotEmpty()) addAction(
                    R.drawable.ic_location_off,
                    getString(if (lines.size > 1) R.string.share_stop_all else R.string.share_stop),
                    PendingIntent.getService(
                        this@LocationService, 0,
                        Intent(this@LocationService, LocationService::class.java).setAction(STOP),
                        PendingIntent.FLAG_IMMUTABLE))
            }
            .build()
    }

    companion object {
        private const val CHANNEL = "location"
        private const val NOTIFICATION = 2
        private const val STOP = "app.kannu.android.STOP_SHARING"

        /**
         * Starts a share with [begin], or goes on with the paused ones. Call it from a view and with the
         * location allowed: Android refuses the location to a service that starts any other way.
         */
        fun start(context: Context, locations: LocationSharesModel, begin: suspend LocationSharesModel.() -> Unit) {
            val kannu = context.applicationContext as KannuApplication
            kannu.scope.launch {
                locations.begin()
                if (!locations.isActive) return@launch
                NotificationManagerCompat.from(kannu).createNotificationChannel(
                    NotificationChannelCompat.Builder(CHANNEL, NotificationManagerCompat.IMPORTANCE_LOW)
                        .setName(kannu.getString(R.string.share_title)).build())
                try {
                    ContextCompat.startForegroundService(kannu, Intent(kannu, LocationService::class.java))
                } catch (error: IllegalStateException) {
                    CallLog.note { "location service: not started: ${error::class.simpleName}" }
                    locations.pause()
                }
            }
        }
    }
}

internal fun Context.openKannu(): PendingIntent = PendingIntent.getActivity(
    this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
