import QtQuick
import QtQuick.Layouts
import Kannu.Models

// Says whether the others in the room hear this person while push to talk is on, and if not, why.
RowLayout {
    id: line

    required property CallChoicesModel choices
    required property int talking
    required property bool isMuted
    required property bool isDeafened

    HeardLabel {
        Layout.fillWidth: true
        talking: line.talking
        closedText: Texts.closedMicrophone(line.choices, line.isMuted, line.isDeafened)
    }
    TalkKeyButton {
        visible: line.choices.key === Kannu.TalkKey.None && line.choices.canChooseKey
        choices: line.choices
    }
}
