import QtQuick
import QtQuick.Layouts
import Kannu.Models

// Opens the choice of a microphone and a speaker, for every room of the app.
PopupButton {
    id: button

    required property AudioDevicesModel devices
    readonly property bool isMissing: devices.missingMicrophone !== ""
                                      || devices.missingSpeaker !== ""

    text: qsTr("Microphone and speaker")
    hint: isMissing ? Texts.missingDevices(devices.missingMicrophone, devices.missingSpeaker) : text
    icon.name: "audio-headset-symbolic"
    icon.color: isMissing ? "#f67400" : "transparent"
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
}
