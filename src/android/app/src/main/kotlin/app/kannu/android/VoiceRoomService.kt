package app.kannu.android

import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder
import androidx.annotation.StringRes
import androidx.compose.runtime.snapshotFlow
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import app.kannu.android.views.text
import app.kannu.core.viewmodels.SessionModel
import app.kannu.core.viewmodels.VoiceRoomModel
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.takeWhile
import kotlinx.coroutines.launch

/**
 * Keeps the microphone while Kannu is not on screen, and shows that it is on. It holds nothing of
 * the call: it starts beside a join and stops itself once the device is in no room.
 */
class VoiceRoomService : Service() {
    private var watch: Job? = null

    private val kannu get() = application as KannuApplication
    private val room: VoiceRoomModel?
        get() = (kannu.currentSession?.phase as? SessionModel.Phase.Ready)?.voiceRoom

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // Android ends the app if a service it was asked to start in the foreground does not get there.
        ServiceCompat.startForeground(
            this, NOTIFICATION, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE)
        if (intent?.action == LEAVE) leave()
        if (watch == null) watch = kannu.scope.launch {
            snapshotFlow { room?.status }
                .takeWhile { it != null }
                .collect { getSystemService(NotificationManager::class.java).notify(NOTIFICATION, notification()) }
            stopSelf()
        }
        return START_NOT_STICKY
    }

    /** Someone swiped Kannu away from the recent apps. */
    override fun onTaskRemoved(rootIntent: Intent?) = leave()

    override fun onDestroy() {
        watch?.cancel()
    }

    private fun leave() {
        kannu.scope.launch { room?.leave() }
    }

    private fun notification() = NotificationCompat.Builder(this, CHANNEL)
        .setSmallIcon(R.drawable.ic_mic)
        .setContentTitle(getString(R.string.room))
        .setContentText(getString(room?.status ?: R.string.room_leaving))
        .setCategory(NotificationCompat.CATEGORY_CALL)
        .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
        .setOngoing(true)
        .setContentIntent(PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE))
        .addAction(R.drawable.ic_call_end, getString(R.string.room_leave), PendingIntent.getService(
            this, 0, Intent(this, VoiceRoomService::class.java).setAction(LEAVE), PendingIntent.FLAG_IMMUTABLE))
        .build()

    /** What the notification says, or null once the device is in no room. */
    @get:StringRes
    private val VoiceRoomModel.status: Int?
        get() = when {
            isJoining -> R.string.room_joining
            joinedGroupId != null -> audioState.text ?: when {
                isMuted -> R.string.room_muted
                participants.isEmpty() -> R.string.room_empty
                else -> R.string.room_microphone_on
            }
            isLeaving -> R.string.room_leaving
            else -> null
        }

    companion object {
        private const val CHANNEL = "voice-room"
        private const val NOTIFICATION = 1
        private const val LEAVE = "app.kannu.android.LEAVE_VOICE_ROOM"

        /**
         * Call it from a view, with the microphone allowed and right before the join: Android
         * refuses the microphone to a service that starts any other way.
         */
        fun start(context: Context) {
            NotificationManagerCompat.from(context).createNotificationChannel(
                NotificationChannelCompat.Builder(CHANNEL, NotificationManagerCompat.IMPORTANCE_LOW)
                    .setName(context.getString(R.string.room)).build())
            ContextCompat.startForegroundService(context, Intent(context, VoiceRoomService::class.java))
        }
    }
}
