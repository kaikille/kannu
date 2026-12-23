import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Opens the choice of a microphone and a speaker, for every room of the app.
ToolButton {
    id: button

    required property AudioDevicesModel devices
    readonly property bool isMissing: devices.missingMicrophone !== ""
                                      || devices.missingSpeaker !== ""
    readonly property real windowWidth: Window.width
    readonly property real windowHeight: Window.height

    text: qsTr("Microphone and speaker")
    display: AbstractButton.IconOnly
    icon.name: "audio-headset-symbolic"
    icon.color: isMissing ? "#f67400" : "transparent"
    down: pressed || choices.visible
    ToolTip.visible: hovered && !choices.visible
    ToolTip.text: isMissing ? Texts.missingDevices(devices.missingMicrophone,
                                                   devices.missingSpeaker) : text
    onClicked: {
        const isLow = mapToItem(null, 0, 0).y > windowHeight / 2
        choices.y = isLow ? -choices.height : height
        choices.open()
    }

    Popup {
        id: choices

        // Keeps it inside the window.
        margins: 8
        padding: 12
        width: Math.min(340, button.windowWidth - 16)
        height: Math.min(implicitHeight, button.windowHeight - 16)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: button.devices.isShown = true
        onClosed: button.devices.isShown = false
        Component.onDestruction: if (visible) button.devices.isShown = false

        contentItem: ScrollView {
            id: scroll

            contentWidth: availableWidth

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12

                AudioDeviceChoice {
                    Layout.fillWidth: true
                    title: qsTr("Microphone")
                    devices: button.devices.microphones
                    chosenId: button.devices.microphone
                    onChosen: id => button.devices.chooseMicrophone(id)
                }
                AudioDeviceChoice {
                    Layout.fillWidth: true
                    title: qsTr("Speaker")
                    devices: button.devices.speakers
                    chosenId: button.devices.speaker
                    onChosen: id => button.devices.chooseSpeaker(id)
                }
                MissingDevices {
                    Layout.fillWidth: true
                    devices: button.devices
                }
            }
        }
    }
}
