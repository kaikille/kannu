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

            Layout.fillWidth: true
            text: Texts.audioDevice(device.modelData)
            checked: device.modelData.id === choice.chosenId
            enabled: !device.modelData.isMissing
            onClicked: choice.chosen(device.modelData.id)
        }
    }
}
