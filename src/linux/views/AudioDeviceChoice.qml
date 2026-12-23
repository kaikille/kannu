pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One choice among the system's microphones or its speakers.
ColumnLayout {
    id: choice

    required property string title
    // {id, name, isMissing} each, the system's default with an empty id.
    required property var devices
    required property string chosenId

    signal chosen(string id)

    spacing: 2

    Label {
        text: choice.title
        font.bold: true
    }
    Repeater {
        model: choice.devices

        delegate: RadioButton {
            id: device

            required property var modelData
            readonly property string name: Texts.audioDevice(device.modelData)

            Layout.fillWidth: true
            // An & in a button's text marks the key that presses it.
            text: name.replace(/&/g, "&&")
            Accessible.name: qsTr("%1: %2").arg(choice.title).arg(name)
            checked: device.modelData.id === choice.chosenId
            enabled: !device.modelData.isMissing
            onClicked: choice.chosen(device.modelData.id)

            // The styles' own draws the text as markup.
            contentItem: Label {
                leftPadding: device.mirrored ? 0 : device.indicator.width + device.spacing
                rightPadding: device.mirrored ? device.indicator.width + device.spacing : 0
                text: device.name
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
                opacity: device.enabled ? 1 : 0.6
                font.underline: device.visualFocus
            }
        }
    }
}
