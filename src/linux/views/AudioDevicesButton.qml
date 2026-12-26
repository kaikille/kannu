pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Kannu.Models

// Opens the choice of a microphone and a speaker, of when the others hear this person, of the keys
// and of the sounds, for every room of the app, and the test of the microphone.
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
    onIsOpenChanged: show(isOpen)
    Component.onDestruction: if (isOpen) show(false)

    function show(isShown) {
        devices.isShown = isShown
        if (choices?.microphone) choices.microphone.isShown = isShown
    }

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
