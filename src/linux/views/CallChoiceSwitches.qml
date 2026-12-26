import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Push to talk with its key, the keys for mute and deafen, and the sounds of people who come and go.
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
        visible: switches.choices.isPushToTalk && !switches.choices.hasMuteKeys
                 && switches.choices.canChooseKey
        choices: switches.choices
    }
    CheckBox {
        Layout.fillWidth: true
        text: qsTr("Keys for mute and deafen outside Kannu")
        checked: switches.choices.hasMuteKeys
        onToggled: switches.choices.setMuteKeys(checked)
    }
    Label {
        Layout.fillWidth: true
        text: Texts.muteKeys(switches.choices)
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pointSize: Application.font.pointSize * 0.9
    }
    // One button for all the keys, since the desktop's settings show them together.
    TalkKeyButton {
        visible: switches.choices.hasMuteKeys && switches.choices.canChooseKey
        choices: switches.choices
    }
    CheckBox {
        Layout.fillWidth: true
        text: qsTr("Sounds when people come and go")
        checked: switches.choices.hasChimes
        onToggled: switches.choices.setChimes(checked)
    }
}
