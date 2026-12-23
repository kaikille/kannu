package app.kannu.core.calls

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.AudioRecordingConfiguration
import android.media.MediaRecorder
import android.os.Build
import android.os.Handler
import android.os.Looper

/**
 * Where a call's sound goes: a headset when one is connected, or else the loudspeaker, since a room
 * people drop into is used hands-free. Other apps' sound pauses while the call has the focus.
 *
 * [onHold] hears when another call takes the sound and when it gives it back, [onTaken] when another
 * app gets the microphone and when it is back. Both are called on the main thread or inside [take].
 */
internal class AudioRoute(
    context: Context, private val onHold: (Boolean) -> Unit, private val onTaken: (Boolean) -> Unit,
) {
    private val manager = context.getSystemService(AudioManager::class.java)
    private val main = Handler(Looper.getMainLooper())
    private val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
        .setAudioAttributes(
            AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
        .setAcceptsDelayedFocusGain(true)
        .setOnAudioFocusChangeListener(::focusChanged, main)
        .build()
    private val devices = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(added: Array<out AudioDeviceInfo>) = choose()
        override fun onAudioDevicesRemoved(removed: Array<out AudioDeviceInfo>) = choose()
    }
    private val recordings = object : AudioManager.AudioRecordingCallback() {
        override fun onRecordingConfigChanged(configurations: List<AudioRecordingConfiguration>) {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return
            // Android does not say whose recording each one is, only what it is for.
            val calls = configurations.filter { it.clientAudioSource == MediaRecorder.AudioSource.VOICE_COMMUNICATION }
            onTaken(calls.isNotEmpty() && calls.all { it.isClientSilenced })
        }
    }

    // Android may still deliver a call that was on its way when the route was given back.
    private var isTaken = false
    private var isOnHold = false
    private var isBluetoothStarted = false

    @Synchronized
    fun take() {
        isTaken = true
        hold(manager.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_DELAYED)
        manager.mode = AudioManager.MODE_IN_COMMUNICATION
        // Reports the devices connected now at once, which makes the first choice.
        manager.registerAudioDeviceCallback(devices, main)
        manager.registerAudioRecordingCallback(recordings, main)
    }

    @Synchronized
    fun giveBack() {
        isTaken = false
        isOnHold = false
        manager.unregisterAudioRecordingCallback(recordings)
        manager.unregisterAudioDeviceCallback(devices)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) manager.clearCommunicationDevice()
        else useOldRoute(isHeadset = true, isBluetooth = false)
        manager.mode = AudioManager.MODE_NORMAL
        manager.abandonAudioFocusRequest(focus)
    }

    @Synchronized
    private fun focusChanged(change: Int) {
        if (!isTaken) return
        when (change) {
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> hold(true)
            // Another app has the sound for good. Android would never say that it is back.
            AudioManager.AUDIOFOCUS_LOSS -> hold(false)
            AudioManager.AUDIOFOCUS_GAIN -> {
                hold(false)
                manager.mode = AudioManager.MODE_IN_COMMUNICATION
                // The other call ended the headset's connection with its own.
                if (isBluetoothStarted) useOldRoute(isHeadset = true, isBluetooth = false)
                choose()
            }
        }
    }

    private fun hold(isOnHold: Boolean) {
        if (this.isOnHold == isOnHold) return
        this.isOnHold = isOnHold
        onHold(isOnHold)
    }

    @Synchronized
    private fun choose() {
        if (!isTaken || isOnHold) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val offered = manager.availableCommunicationDevices
            firstTaken(
                preferred.mapNotNull { type -> offered.firstOrNull { it.type == type } },
                manager::setCommunicationDevice)
        } else {
            val outputs = manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).map { it.type }
            useOldRoute(
                isHeadset = outputs.any { it in headsets },
                isBluetooth = AudioDeviceInfo.TYPE_BLUETOOTH_SCO in outputs)
        }
    }

    @Suppress("DEPRECATION")
    private fun useOldRoute(isHeadset: Boolean, isBluetooth: Boolean) {
        // Android counts the starts, and each needs a stop of its own.
        if (isBluetooth != isBluetoothStarted) {
            if (isBluetooth) manager.startBluetoothSco() else manager.stopBluetoothSco()
            isBluetoothStarted = isBluetooth
        }
        manager.isBluetoothScoOn = isBluetooth
        manager.isSpeakerphoneOn = !isHeadset
    }

    companion object {
        private val headsets = listOf(
            AudioDeviceInfo.TYPE_BLUETOOTH_SCO, AudioDeviceInfo.TYPE_BLE_HEADSET, AudioDeviceInfo.TYPE_HEARING_AID,
            AudioDeviceInfo.TYPE_USB_HEADSET, AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_WIRED_HEADSET,
            AudioDeviceInfo.TYPE_WIRED_HEADPHONES)
        private val preferred = headsets + AudioDeviceInfo.TYPE_BUILTIN_SPEAKER

        /**
         * The first of [devices] that [take] accepts. One that was disconnected a moment ago is
         * refused, on Android 12 and 13 with an exception.
         */
        fun <Device> firstTaken(devices: List<Device>, take: (Device) -> Boolean): Device? = devices.firstOrNull {
            try {
                take(it)
            } catch (error: IllegalArgumentException) {
                CallLog.note { "the sound could not go to a device: $error" }
                false
            }
        }
    }
}
