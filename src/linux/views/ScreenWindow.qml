import QtQuick
import Kannu.Models

// The watched screen in a window of its own or on the full screen, while the room goes on in the
// main window.
Window {
    id: window

    required property VoiceRoomModel voice

    // A window like any other, which the main one neither covers nor takes along.
    transientParent: null
    width: 960
    height: 540
    minimumWidth: 320
    minimumHeight: 180
    color: "black"
    title: shared.name
    visibility: shared.isFullScreen ? Window.FullScreen : Window.Windowed
    onClosing: voice.showScreenInRoom()

    SharedScreen {
        id: shared

        anchors.fill: parent
        focus: true
        voice: window.voice
    }
    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: shared.isFullScreen
        onActivated: window.voice.switchFullScreen()
    }
    Shortcut {
        sequence: "Ctrl+Shift+M"
        autoRepeat: false
        onActivated: window.voice.switchMute()
    }
    Shortcut {
        sequence: "Ctrl+Shift+D"
        autoRepeat: false
        onActivated: window.voice.switchDeafen()
    }
}
