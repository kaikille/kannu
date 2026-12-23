pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A titled choice of one among a few.
ColumnLayout {
    id: list

    required property string title
    // {value, name, isEnabled} each.
    required property var options
    required property var chosen

    signal picked(var value)

    spacing: 2

    Label {
        Layout.fillWidth: true
        text: list.title
        wrapMode: Text.Wrap
        font.bold: true
    }
    Repeater {
        model: list.options

        delegate: RadioButton {
            id: option

            required property var modelData

            Layout.fillWidth: true
            // An & in a button's text marks the key that presses it.
            text: option.modelData.name.replace(/&/g, "&&")
            Accessible.name: qsTr("%1: %2").arg(list.title).arg(option.modelData.name)
            checked: option.modelData.value === list.chosen
            enabled: option.modelData.isEnabled
            onClicked: list.picked(option.modelData.value)

            // The styles' own draws the text as markup.
            contentItem: Label {
                leftPadding: option.mirrored ? 0 : option.indicator.width + option.spacing
                rightPadding: option.mirrored ? option.indicator.width + option.spacing : 0
                text: option.modelData.name
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
                opacity: option.enabled ? 1 : 0.6
                font.underline: option.visualFocus
            }
        }
    }
}
