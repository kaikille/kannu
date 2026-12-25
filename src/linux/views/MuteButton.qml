import QtQuick
import QtQuick.Controls
import Kannu.Models

// Mute, whose icon also shows whether the others hear this person while push to talk is on.
ToolButton {
    id: button

    required property bool isMuted
    required property int talking

    signal picked(bool muted)

    text: isMuted ? qsTr("Unmute") : qsTr("Mute")
    display: AbstractButton.IconOnly
    icon.name: isMuted ? "microphone-sensitivity-muted"
             : talking === Kannu.Talking.Closed ? "microphone-sensitivity-low"
             : talking === Kannu.Talking.Held ? "microphone-sensitivity-high"
             : "audio-input-microphone"
    icon.color: isMuted ? "#da4453" : talking === Kannu.Talking.Held ? "#27ae60" : "transparent"
    ToolTip.visible: hovered
    ToolTip.text: text
    onClicked: picked(!isMuted)
}
