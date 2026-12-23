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
    onClicked: {
        if (choices.visible) {
            choices.close()
            return
        }
        const isLow = mapToItem(null, 0, 0).y > windowHeight / 2
        choices.y = isLow ? -choices.height : height
        choices.open()
    }

    ToolTip {
        id: hint

        visible: button.hovered && !choices.visible
        width: Math.min(implicitWidth, 300)
        text: button.isMissing ? Texts.missingDevices(button.devices.missingMicrophone,
                                                      button.devices.missingSpeaker) : button.text
        contentItem: Label {
            text: hint.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    Popup {
        id: choices

        // Keeps it inside the window.
        margins: 8
        padding: 12
        width: Math.min(340, button.windowWidth - 16)
        height: Math.min(implicitHeight, button.windowHeight - 16)
        // Without it the keyboard stays with what is behind the popup.
        focus: true
        // A press on the button is left to its click, which closes the popup.
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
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
