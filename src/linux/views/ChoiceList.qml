pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T

// A titled choice of one among a few.
ColumnLayout {
    id: list

    required property string title
    // {value, name, isEnabled} each.
    required property var options
    required property var chosen

    signal picked(var value)

    spacing: 2

    // The buttons are made anew here and not by a binding, so that the keyboard stays with the
    // option it is on, or goes to the nearest one there is.
    onOptionsChanged: {
        let held = -1
        for (let i = 0; i < buttons.count; ++i)
            if (buttons.itemAt(i).activeFocus) held = i
        const value = held < 0 ? null : buttons.model[held].value
        const reason = (buttons.itemAt(held) as T.RadioButton)?.focusReason ?? Qt.OtherFocusReason
        buttons.model = options
        if (held < 0) return
        const distance = i => options[i].value === value ? -1 : Math.abs(i - held)
        const near = options.map((option, i) => i).filter(i => options[i].isEnabled)
                                                  .sort((a, b) => distance(a) - distance(b))
        if (near.length > 0) buttons.itemAt(near[0]).forceActiveFocus(reason)
    }
    Component.onCompleted: buttons.model = options

    Label {
        Layout.fillWidth: true
        text: list.title
        wrapMode: Text.Wrap
        font.bold: true
    }
    Repeater {
        id: buttons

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
                Accessible.ignored: true
            }
        }
    }
}
