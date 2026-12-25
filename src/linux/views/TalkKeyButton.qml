import QtQuick
import QtQuick.Controls
import Kannu.Models

// Opens the desktop's own settings for the push-to-talk key.
Button {
    required property CallChoicesModel choices

    text: choices.key === Kannu.TalkKey.None ? qsTr("Choose a key") : qsTr("Change the key")
    icon.name: "configure-shortcuts"
    onClicked: choices.chooseKey()
}
