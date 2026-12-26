pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Mute, deafen, the devices, leave and end, wherever the guest room the device is in is shown.
RowLayout {
    id: controls

    required property GuestRoomsModel guests
    // Null where the devices cannot be picked.
    property AudioDevicesModel devices: null
    property CallChoicesModel choices: null

    MuteButton {
        isMuted: controls.guests.isMuted
        isDeafened: controls.guests.isDeafened
        talking: controls.guests.talking
        onPicked: muted => controls.guests.setMuted(muted)
    }
    DeafenButton {
        isDeafened: controls.guests.isDeafened
        onPicked: deafened => controls.guests.setDeafened(deafened)
    }
    Loader {
        active: controls.devices !== null
        visible: active

        sourceComponent: AudioDevicesButton {
            devices: controls.devices
            choices: controls.choices
        }
    }
    LeavingButton {
        guests: controls.guests
        ending: qsTr("End the room")
        text: qsTr("Leave")
        icon.name: "call-stop"
        onConfirmed: controls.guests.leave()
    }
    Button {
        text: qsTr("End")
        icon.name: "process-stop"
        ToolTip.visible: hovered
        ToolTip.text: qsTr("End the room for everyone")
        onClicked: controls.guests.end()
    }
}
