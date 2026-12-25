import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Push to talk with its key, and the sounds of people who come and go.
ColumnLayout {
    id: switches

    required property CallChoicesModel choices

    spacing: 4

    CheckBox {
        Layout.fillWidth: true
        text: qsTr("Push to talk")
        checked: switches.choices.isPushToTalk
        onToggled: switches.choices.setPushToTalk(checked)
    }
    Label {
        Layout.fillWidth: true
        visible: switches.choices.isPushToTalk && text !== ""
        text: Texts.talkKey(switches.choices)
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pointSize: Application.font.pointSize * 0.9
    }
    TalkKeyButton {
        visible: switches.choices.isPushToTalk && switches.choices.canChooseKey
        choices: switches.choices
    }
    CheckBox {
        Layout.fillWidth: true
        text: qsTr("Sounds when people come and go")
        checked: switches.choices.hasChimes
        onToggled: switches.choices.setChimes(checked)
    }
}
