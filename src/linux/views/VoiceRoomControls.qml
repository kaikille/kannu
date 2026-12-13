import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Mute, share and leave, wherever the room the device is in is shown.
RowLayout {
    id: controls

    required property VoiceRoomModel voice

    ToolButton {
        text: controls.voice.isMuted ? qsTr("Unmute") : qsTr("Mute")
        display: AbstractButton.IconOnly
        icon.name: controls.voice.isMuted ? "microphone-sensitivity-muted"
                                          : "audio-input-microphone"
        icon.color: controls.voice.isMuted ? "#da4453" : "transparent"
        ToolTip.visible: hovered
        ToolTip.text: text
        onClicked: controls.voice.setMuted(!controls.voice.isMuted)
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
    Button {
        text: qsTr("Leave")
        icon.name: "call-stop"
        onClicked: controls.voice.leave()
    }
}
