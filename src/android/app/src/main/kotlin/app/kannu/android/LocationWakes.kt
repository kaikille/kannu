package app.kannu.android

import android.Manifest
import android.app.ActivityManager
import android.app.AlarmManager
import android.app.ApplicationExitInfo
import android.app.PendingIntent
import android.app.job.JobInfo
import android.app.job.JobParameters
import android.app.job.JobScheduler
import android.app.job.JobService
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.PersistableBundle
import android.os.PowerManager
import android.os.SystemClock
import androidx.compose.runtime.snapshotFlow
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat
import androidx.core.content.edit
import app.kannu.core.calls.CallLog
import app.kannu.core.viewmodels.SessionModel
import kotlin.time.Duration
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

// What wakes Kannu for its location shares, as src/docs/map.md says under "Sending while Kannu is closed".

/** Sends the next position of the shares that run, every 10 minutes whether the phone moved or not. */
class LocationAlarm : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val kannu = context.applicationContext as KannuApplication
        val locations = kannu.currentSession?.locations
        if (locations?.isActive != true) {
            // The system ended Kannu, and the alarm outlived it.
            val pending = goAsync()
            kannu.scope.launch {
                kannu.tellOfPausedShares()
                pending.finish()
            }
            return
        }
        set(context)
        val lock = kannu.stayAwake()
        kannu.scope.launch {
            val hasGoneOut = locations.wake()
            if (!hasGoneOut && locations.isActive && !intent.getBooleanExtra(IS_RETRY, false)) {
                set(kannu, RETRY, isRetry = true)
            }
            if (lock.isHeld) lock.release()
        }
    }

    companion object {
        private val INTERVAL = 10.minutes

        /** As long as two positions under one key are apart at least. */
        private val RETRY = 60.seconds
        private const val IS_RETRY = "isRetry"

        /** Takes the place of the one that was set before. */
        fun set(context: Context, after: Duration = INTERVAL, isRetry: Boolean = false) =
            context.getSystemService(AlarmManager::class.java).setAndAllowWhileIdle(
                AlarmManager.ELAPSED_REALTIME_WAKEUP,
                SystemClock.elapsedRealtime() + after.inWholeMilliseconds, intent(context, isRetry))

        fun cancel(context: Context) =
            context.getSystemService(AlarmManager::class.java).cancel(intent(context, isRetry = false))

        private fun intent(context: Context, isRetry: Boolean) = PendingIntent.getBroadcast(
            context, 0, Intent(context, LocationAlarm::class.java).putExtra(IS_RETRY, isRetry),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
    }
}

/** Until the lock is released, and for as long as a measurement and the relays may take at most. */
internal fun Context.stayAwake(): PowerManager.WakeLock = getSystemService(PowerManager::class.java)
    .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "kannu:location").apply { acquire(2.minutes.inWholeMilliseconds) }

/** After a restart of the phone or an update of Kannu, when Android allows no share to go on by itself. */
class RestartReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != Intent.ACTION_BOOT_COMPLETED && intent.action != Intent.ACTION_MY_PACKAGE_REPLACED) return
        val kannu = context.applicationContext as KannuApplication
        val pending = goAsync()
        kannu.scope.launch {
            kannu.tellOfPausedShares()
            pending.finish()
        }
    }
}

/** Tells the group and the relays of a share that has ended, once the phone has a network. */
class OwedWork : JobService() {
    private var work: Job? = null

    override fun onStartJob(params: JobParameters): Boolean {
        val kannu = application as KannuApplication
        work = kannu.scope.launch {
            val session = kannu.session(params.extras.getString(TEST_RELAY))
            session.load()
            session.locations?.wake()
            val isLeft = session.phase is SessionModel.Phase.Unavailable || session.locations?.isOwing == true
            jobFinished(params, isLeft)
        }
        return true
    }

    override fun onStopJob(params: JobParameters): Boolean {
        work?.cancel()
        return true
    }

    companion object {
        private const val JOB = 1
        private const val TEST_RELAY = "testRelay"

        /** Never at the very end of a share, which would write the phone's midnight on the relays. */
        private val DELAY = 10.minutes

        fun schedule(context: Context, testRelay: String?) {
            val job = JobInfo.Builder(JOB, ComponentName(context, OwedWork::class.java))
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                .setMinimumLatency(DELAY.inWholeMilliseconds)
                .setPersisted(true)
                .setExtras(PersistableBundle().apply { putString(TEST_RELAY, testRelay) })
                .build()
            context.getSystemService(JobScheduler::class.java).schedule(job)
        }
    }
}

/** Whether the person ended Kannu in the system's settings while it shared, which counts as their Stop. */
class SharingStops(private val context: Context) {
    private val preferences = context.getSharedPreferences("location", Context.MODE_PRIVATE)

    /** Leaves a mark that outlives this process, for [last] of the next one. */
    fun mark(isSharing: Boolean) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return
        context.getSystemService(ActivityManager::class.java)
            .setProcessStateSummary(if (isSharing) byteArrayOf(1) else null)
    }

    /** When it last happened, in milliseconds since 1970, unless it was heeded already. */
    private fun last(): Long? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return null
        val updatedAt = context.packageManager.getPackageInfo(context.packageName, 0).lastUpdateTime
        return context.getSystemService(ActivityManager::class.java)
            .getHistoricalProcessExitReasons(null, 0, 0)
            .filter { it.processStateSummary?.isNotEmpty() == true }
            .filter { it.reason == ApplicationExitInfo.REASON_USER_REQUESTED }
            // Before version 14 Android gives an update of the app that reason too.
            .filter { it.timestamp !in updatedAt - UPDATE_TIME..updatedAt + UPDATE_TIME }
            .maxOfOrNull { it.timestamp }
            ?.takeIf { it > preferences.getLong(HEEDED, 0) }
    }

    fun isStopLeft(): Boolean = last() != null

    /** True once for each. */
    fun takeStop(): Boolean {
        val stop = last() ?: return false
        preferences.edit { putLong(HEEDED, stop) }
        return true
    }

    private companion object {
        const val HEEDED = "heededStop"
        const val UPDATE_TIME = 60_000L
    }
}

private const val PAUSED_CHANNEL = "location-paused"
private const val PAUSED_NOTIFICATION = 3

/** Says that a share waits for the person's tap, when this process runs none and the phone keeps one. */
suspend fun KannuApplication.tellOfPausedShares() {
    if (currentSession?.locations?.isActive == true) return
    if (SharingStops(this).isStopLeft()) return OwedWork.schedule(this, testRelay = null)
    val now = System.currentTimeMillis()
    val shares = withContext(Dispatchers.IO) {
        try {
            shareStore().runningShares(now / 1000)
        } catch (error: Exception) {
            CallLog.note { "location shares: the kept ones were not read: ${error::class.simpleName}" }
            emptyList()
        }
    }
    if (shares.isEmpty()) return
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
        ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS)
        != PackageManager.PERMISSION_GRANTED
    ) return
    val notices = NotificationManagerCompat.from(this)
    notices.createNotificationChannel(
        NotificationChannelCompat.Builder(PAUSED_CHANNEL, NotificationManagerCompat.IMPORTANCE_DEFAULT)
            .setName(getString(R.string.share_paused_channel)).build())
    val text = getString(R.string.share_paused_notice)
    notices.notify(PAUSED_NOTIFICATION, NotificationCompat.Builder(this, PAUSED_CHANNEL)
        .setSmallIcon(R.drawable.ic_location_off)
        .setContentTitle(getString(R.string.share_paused))
        .setContentText(text)
        .setStyle(NotificationCompat.BigTextStyle().bigText(text))
        .setOnlyAlertOnce(true)
        .setContentIntent(openKannu())
        .apply {
            val ends = shares.mapNotNull { it.until }
            if (ends.size == shares.size) setTimeoutAfter(ends.max() * 1000 - now)
        }
        .build())
}

internal fun Context.cancelPausedNotice() = NotificationManagerCompat.from(this).cancel(PAUSED_NOTIFICATION)

/** Has what a share still owes the group sent later, and takes the notice away that has had its time. */
internal fun KannuApplication.followShares(session: SessionModel, testRelay: String?) {
    scope.launch {
        snapshotFlow { session.locations?.isOwing == true }.collect { if (it) OwedWork.schedule(this@followShares, testRelay) }
    }
    scope.launch {
        snapshotFlow { session.locations?.let { it.isRead && !it.isPaused } == true }
            .collect { if (it) cancelPausedNotice() }
    }
}
