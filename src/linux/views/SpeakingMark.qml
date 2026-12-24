pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Three bars, shown while someone speaks. They keep their place while hidden, so nothing beside
// them moves, and a change of opacity tells a screen reader nothing.
Row {
    id: mark

    required property bool isSpeaking
    readonly property real tall: Math.round(Application.font.pointSize * 1.2)

    height: tall
    spacing: 2
    opacity: isSpeaking ? 1 : 0
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Speaking")

    // For the colour its text has here.
    Label {
        id: words

        visible: false
    }
    Repeater {
        model: [0.5, 1, 0.7]

        Rectangle {
            required property real modelData

            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: Math.round(mark.tall * modelData)
            radius: 1.5
            color: words.color.hslLightness > 0.5 ? "#2ecc71" : "#1b7f43"
        }
    }
}
