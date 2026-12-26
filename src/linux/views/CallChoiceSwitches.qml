pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// When the others hear this person, how the microphone sounds, the keys for mute and deafen, and the
// sounds of people who come and go.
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
    Label {
        Layout.fillWidth: true
        visible: switches.choices.isPushToTalk
        text: qsTr("After you let go, the others hear you for")
        wrapMode: Text.Wrap
    }
    LabelledSlider {
        Layout.fillWidth: true
        visible: switches.choices.isPushToTalk
        name: qsTr("How long the others hear you after you let go of the key")
        to: 2000
        stepSize: 100
        chosen: switches.choices.releaseDelay
        label: value => Texts.seconds(value)
        onPicked: value => switches.choices.setReleaseDelay(value)
    }
    CheckBox {
        Layout.fillWidth: true
        visible: switches.choices.isPushToTalk
        text: qsTr("Sound when the key goes down")
        checked: switches.choices.hasKeyDownSound
        onToggled: switches.choices.setKeyDownSound(checked)
    }
    CheckBox {
        Layout.fillWidth: true
        visible: switches.choices.isPushToTalk
        text: qsTr("Sound when the key comes up")
        checked: switches.choices.hasKeyUpSound
        onToggled: switches.choices.setKeyUpSound(checked)
    }
    CheckBox {
        Layout.fillWidth: true
        visible: !switches.choices.isPushToTalk
        text: qsTr("Find speech automatically")
        checked: switches.choices.findsSpeech
        onToggled: switches.choices.setFindsSpeech(checked)
    }
    Label {
        Layout.fillWidth: true
        visible: !switches.choices.isPushToTalk
        text: Texts.whatIsSent(switches.choices)
        wrapMode: Text.Wrap
        font.pointSize: Application.font.pointSize * 0.9
    }
    LabelledSlider {
        id: quietest

        Layout.fillWidth: true
        visible: !switches.choices.isPushToTalk && !switches.choices.findsSpeech
        name: qsTr("How loud a sound has to be to go out")
        from: -100
        to: -20
        chosen: -switches.choices.quietest
        label: value => qsTr("%1 dB").arg(value.toLocaleString(Qt.locale(), "f", 0))
        onPicked: value => switches.choices.setQuietest(-value)
    }
    Loader {
        Layout.fillWidth: true
        // Below the slider's groove, from one end of it to the other.
        Layout.leftMargin: quietest.inset
        Layout.rightMargin: quietest.visible ? quietest.width - quietest.sliderWidth + quietest.inset
                                             : quietest.inset
        active: switches.choices.microphone !== null
        visible: active
        // It keeps its place while there is nothing to show, so that a test moves no button.
        opacity: (switches.choices.microphone?.loudness ?? -1) >= 0 ? 1 : 0

        sourceComponent: MicrophoneBar {
            microphone: switches.choices.microphone
        }
    }
    CheckBox {
        Layout.fillWidth: true
        text: qsTr("Noise suppression")
        checked: switches.choices.suppressesNoise
        onToggled: switches.choices.setSuppressesNoise(checked)
    }
    Loader {
        Layout.fillWidth: true
        active: switches.choices.microphone !== null
        visible: active

        sourceComponent: MicrophoneTestRow {
            microphone: switches.choices.microphone
        }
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
