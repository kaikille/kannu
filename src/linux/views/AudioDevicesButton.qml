pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Kannu.Models

// Opens the choice of a microphone and a speaker, of push to talk, of the keys and of the sounds of
// people who come and go, for every room of the app.
PopupButton {
    id: button

    required property AudioDevicesModel devices
    // Null where only the devices can be picked.
    property CallChoicesModel choices: null
    readonly property string replaced: Texts.replacedDevices(devices)

    text: choices ? qsTr("Microphone, speaker and push to talk") : qsTr("Microphone and speaker")
    hint: replaced || text
    icon.name: "audio-headset-symbolic"
    icon.color: replaced !== "" ? "#f67400" : "transparent"
    onIsOpenChanged: devices.isShown = isOpen
    Component.onDestruction: if (isOpen) devices.isShown = false

    AudioDeviceChoice {
        Layout.fillWidth: true
        title: qsTr("Microphone")
        devices: button.devices.microphones
        chosen: button.devices.microphone
        onPicked: id => button.devices.chooseMicrophone(id)
    }
    AudioDeviceChoice {
        Layout.fillWidth: true
        title: qsTr("Speaker")
        devices: button.devices.speakers
        chosen: button.devices.speaker
        onPicked: id => button.devices.chooseSpeaker(id)
    }
    MissingDevices {
        Layout.fillWidth: true
        devices: button.devices
    }
    Loader {
        Layout.fillWidth: true
        active: button.choices !== null
        visible: active

        sourceComponent: CallChoiceSwitches {
            choices: button.choices
        }
    }
}
