import QtQuick
import QtQuick.Controls
import Kannu.Models

// Opens the desktop's own settings for the keys.
Button {
    required property CallChoicesModel choices

    text: choices.hasMuteKeys ? qsTr("Choose the keys")
          : choices.key === Kannu.TalkKey.None ? qsTr("Choose a key") : qsTr("Change the key")
    icon.name: "configure-shortcuts"
    onClicked: choices.chooseKey()
}
