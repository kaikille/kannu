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
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * Where a call's sound goes: the device the person picked, or else a headset when one is connected,
 * or else the loudspeaker, since a room people drop into is used hands-free. A pick ends with the
 * room or with its device. Other apps' sound pauses while the call has the focus.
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
    private val changes = object : AudioDeviceCallback() {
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
    private var picked: CallDevice? = null
    private val chosen = MutableStateFlow(CallDevices())
    val devices: StateFlow<CallDevices> = chosen.asStateFlow()

    @Synchronized
    fun pick(device: CallDevice?) {
        if (!isTaken) return
        picked = device
        choose()
    }

    @Synchronized
    fun take() {
        isTaken = true
        hold(manager.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_DELAYED)
        manager.mode = AudioManager.MODE_IN_COMMUNICATION
        // Reports the devices connected now at once, which makes the first choice.
        manager.registerAudioDeviceCallback(changes, main)
        manager.registerAudioRecordingCallback(recordings, main)
    }

    @Synchronized
    fun giveBack() {
        isTaken = false
        isOnHold = false
        picked = null
        chosen.value = CallDevices()
        manager.unregisterAudioRecordingCallback(recordings)
        manager.unregisterAudioDeviceCallback(changes)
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
            val offered = manager.availableCommunicationDevices.associateBy { it.id }
            take(listed(offered.values)) { device ->
                offered[device.id]?.let(manager::setCommunicationDevice) == true
            }
        } else {
            val outputs = listed(manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).asList())
            // The old way knows the loudspeaker, Bluetooth, and whatever else there is: a cable's
            // headset, or without one the earpiece.
            val hasCable = outputs.any { it.kind == CallDevice.Kind.Wired }
            take(outputs.filter { !hasCable || it.kind != CallDevice.Kind.Earpiece }) { device ->
                useOldRoute(
                    isHeadset = device.kind != CallDevice.Kind.Speaker,
                    isBluetooth = device.kind == CallDevice.Kind.Bluetooth)
                true
            }
        }
    }

    private fun take(all: List<CallDevice>, take: (CallDevice) -> Boolean) {
        val current = firstTaken(inOrder(all, picked), take)
        if (current != picked) picked = null
        chosen.value = CallDevices(all, current, isPicked = current != null && picked != null)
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
        /** What a call can go over, in the order Kannu prefers them. */
        private val kinds = linkedMapOf(
            AudioDeviceInfo.TYPE_BLUETOOTH_SCO to CallDevice.Kind.Bluetooth,
            AudioDeviceInfo.TYPE_BLE_HEADSET to CallDevice.Kind.Bluetooth,
            AudioDeviceInfo.TYPE_HEARING_AID to CallDevice.Kind.Bluetooth,
            AudioDeviceInfo.TYPE_USB_HEADSET to CallDevice.Kind.Wired,
            AudioDeviceInfo.TYPE_USB_DEVICE to CallDevice.Kind.Wired,
            AudioDeviceInfo.TYPE_WIRED_HEADSET to CallDevice.Kind.Wired,
            AudioDeviceInfo.TYPE_WIRED_HEADPHONES to CallDevice.Kind.Wired,
            AudioDeviceInfo.TYPE_BUILTIN_SPEAKER to CallDevice.Kind.Speaker,
            AudioDeviceInfo.TYPE_BUILTIN_EARPIECE to CallDevice.Kind.Earpiece)
        private val order = kinds.keys.toList()

        private fun listed(devices: Collection<AudioDeviceInfo>): List<CallDevice> =
            devices.filter { it.type in kinds }.sortedBy { order.indexOf(it.type) }.map {
                // Android gives what is built in, and what hangs on a plain cable, the phone's own name.
                val name = it.productName?.toString()?.takeIf { name -> name.isNotBlank() && name != Build.MODEL }
                val kind = kinds.getValue(it.type)
                val isNamed = kind == CallDevice.Kind.Bluetooth || it.type in usb
                CallDevice(it.id, kind, name.takeIf { isNamed })
            }

        private val usb = setOf(AudioDeviceInfo.TYPE_USB_HEADSET, AudioDeviceInfo.TYPE_USB_DEVICE)

        /**
         * The devices to try, the first first: the picked one while it is there, then a headset, the
         * loudspeaker and the earpiece. [all] is in that order.
         */
        fun inOrder(all: List<CallDevice>, picked: CallDevice?): List<CallDevice> =
            if (picked == null || picked !in all) all else listOf(picked) + (all - picked)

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
