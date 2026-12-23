import QtQuick
import QtQuick.Layouts
import Kannu.Models

// Opens the choice of how this device's screen is sent.
PopupButton {
    id: button

    required property VoiceRoomModel voice

    text: qsTr("How your screen is sent")
    icon.name: "configure-symbolic"

    ChoiceList {
        Layout.fillWidth: true
        title: qsTr("Quality of your screen")
        options: [Kannu.ShareQuality.Lighter, Kannu.ShareQuality.Normal, Kannu.ShareQuality.Higher]
                 .map(quality => ({value: quality, name: Texts.shareQuality(quality), isEnabled: true}))
        chosen: button.voice.shareQuality
        onPicked: quality => button.voice.setShareQuality(quality)
    }
    ChoiceList {
        Layout.fillWidth: true
        title: qsTr("When this computer or a connection is too slow, keep")
        options: [Kannu.SharePriority.Movement, Kannu.SharePriority.Sharpness]
                 .map(priority => ({value: priority, name: Texts.sharePriority(priority), isEnabled: true}))
        chosen: button.voice.sharePriority
        onPicked: priority => button.voice.setSharePriority(priority)
    }
}
