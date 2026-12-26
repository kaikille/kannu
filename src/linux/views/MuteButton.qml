import QtQuick
import QtQuick.Controls
import Kannu.Models

// Mute, whose icon also shows whether the others hear this person while push to talk is on.
ToolButton {
    id: button

    required property bool isMuted
    // Which closes the microphone too, so that unmuting has to end both.
    required property bool isDeafened
    required property int talking
    readonly property bool isClosed: isMuted || isDeafened

    signal picked(bool muted)

    text: isClosed ? qsTr("Unmute") : qsTr("Mute")
    display: AbstractButton.IconOnly
    icon.name: isClosed ? "microphone-sensitivity-muted"
             : talking === Kannu.Talking.Closed ? "microphone-sensitivity-low"
             : talking === Kannu.Talking.Held ? "microphone-sensitivity-high"
             : "audio-input-microphone"
    icon.color: isClosed ? "#da4453" : talking === Kannu.Talking.Held ? "#27ae60" : "transparent"
    ToolTip.visible: hovered
    ToolTip.text: qsTr("%1 (Ctrl+Shift+M)").arg(text)
    onClicked: picked(!isClosed)
}
