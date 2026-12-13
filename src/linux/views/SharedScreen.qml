import QtQuick
import Kannu.Models

// The screen a device in the room shares, under the voice room's bar, as SharedScreen in
// ScreenView.swift has it on the Mac.
Rectangle {
    id: shared

    required property VoiceRoomModel voice

    color: "black"
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Shared screen")

    ScreenView {
        anchors.fill: parent
        feed: shared.voice.screen
    }
}
