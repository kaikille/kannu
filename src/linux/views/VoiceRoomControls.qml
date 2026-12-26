pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Mute, deafen, the devices, share and leave, wherever the room the device is in is shown.
RowLayout {
    id: controls

    required property VoiceRoomModel voice
    // Null where the devices cannot be picked.
    property AudioDevicesModel devices: null
    property CallChoicesModel choices: null

    SpeakingMark {
        isSpeaking: controls.voice.isSpeaking
        Accessible.name: qsTr("You are speaking")
    }
    MuteButton {
        isMuted: controls.voice.isMuted
        isDeafened: controls.voice.isDeafened
        talking: controls.voice.talking
        onPicked: muted => controls.voice.setMuted(muted)
    }
    DeafenButton {
        isDeafened: controls.voice.isDeafened
        onPicked: deafened => controls.voice.setDeafened(deafened)
    }
    Loader {
        active: controls.devices !== null
        visible: active

        sourceComponent: AudioDevicesButton {
            devices: controls.devices
            choices: controls.choices
        }
    }
    ToolButton {
        visible: controls.voice.canShareScreen
        text: controls.voice.isSharingScreen ? qsTr("Stop sharing") : qsTr("Share screen")
        display: AbstractButton.IconOnly
        icon.name: "monitor-symbolic"
        icon.color: controls.voice.isSharingScreen ? "#27ae60" : "transparent"
        ToolTip.visible: hovered
        ToolTip.text: text
        onClicked: {
            if (controls.voice.isSharingScreen)
                controls.voice.stopScreenShare()
            else
                controls.voice.startScreenShare()
        }
    }
    ShareSettingsButton {
        visible: controls.voice.isSharingScreen
        voice: controls.voice
    }
    Button {
        text: qsTr("Leave")
        icon.name: "call-stop"
        onClicked: controls.voice.leave()
    }
}
