import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Mute, leave and end, wherever the guest room the device is in is shown.
RowLayout {
    id: controls

    required property GuestRoomsModel guests

    ToolButton {
        text: controls.guests.isMuted ? qsTr("Unmute") : qsTr("Mute")
        display: AbstractButton.IconOnly
        icon.name: controls.guests.isMuted ? "microphone-sensitivity-muted"
                                           : "audio-input-microphone"
        icon.color: controls.guests.isMuted ? "#da4453" : "transparent"
        ToolTip.visible: hovered
        ToolTip.text: text
        onClicked: controls.guests.setMuted(!controls.guests.isMuted)
    }
    Button {
        text: qsTr("Leave")
        icon.name: "call-stop"
        onClicked: controls.guests.leave()
    }
    Button {
        text: qsTr("End")
        icon.name: "process-stop"
        ToolTip.visible: hovered
        ToolTip.text: qsTr("End the room for everyone")
        onClicked: controls.guests.end()
    }
}
