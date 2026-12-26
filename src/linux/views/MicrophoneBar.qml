import QtQuick
import Kannu.Models

// How loud the microphone is, from everything to the loudest a slider can ask for, and in green
// while the sound goes out.
Rectangle {
    id: bar

    required property MicrophoneModel microphone
    readonly property real filled: microphone.loudness < 0 ? 0
        : Math.max(0, Math.min(1, (100 - microphone.loudness) / 80))

    implicitHeight: 6
    radius: height / 2
    color: Qt.alpha(palette.windowText, 0.15)
    Accessible.role: Accessible.Indicator
    Accessible.name: microphone.isSending ? qsTr("The microphone's sound goes out")
                                          : qsTr("The microphone's sound does not go out")

    Rectangle {
        width: parent.width * bar.filled
        height: parent.height
        radius: parent.radius
        color: bar.microphone.isSending ? "#27ae60" : Qt.alpha(bar.palette.windowText, 0.45)
    }
}
