import QtQuick
import QtQuick.Controls

// Deafened, a person hears nobody and nobody hears them.
ToolButton {
    id: button

    required property bool isDeafened

    signal picked(bool deafened)

    text: isDeafened ? qsTr("Undeafen") : qsTr("Deafen")
    display: AbstractButton.IconOnly
    icon.name: isDeafened ? "audio-volume-muted" : "audio-volume-high"
    icon.color: isDeafened ? "#da4453" : "transparent"
    ToolTip.visible: hovered
    ToolTip.text: isDeafened ? qsTr("Hear the others again (Ctrl+Shift+D)")
                             : qsTr("Hear nobody, and nobody hears you (Ctrl+Shift+D)")
    onClicked: picked(!isDeafened)
}
