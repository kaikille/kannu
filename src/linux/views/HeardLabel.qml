import QtQuick
import QtQuick.Controls
import Kannu.Models

// Whether the others in the room hear this person while push to talk is on. It is as large as the
// larger of its two texts, so that the key moves nothing, and a change of opacity tells a screen
// reader nothing.
Item {
    id: label

    required property int talking
    required property string closedText
    property string heardText: qsTr("The others hear you.")
    property int wrapMode: Text.Wrap
    property real pointSize: Application.font.pointSize * 0.9

    implicitWidth: Math.max(closed.implicitWidth, heard.implicitWidth)
    implicitHeight: Math.max(closed.implicitHeight, heard.implicitHeight)

    Label {
        id: closed

        width: parent.width
        opacity: label.talking === Kannu.Talking.Closed ? 1 : 0
        text: label.closedText
        textFormat: Text.PlainText
        wrapMode: label.wrapMode
        elide: Text.ElideRight
        font.pointSize: label.pointSize
    }
    Label {
        id: heard

        width: parent.width
        opacity: 1 - closed.opacity
        text: label.heardText
        wrapMode: label.wrapMode
        elide: Text.ElideRight
        font.bold: true
        font.pointSize: label.pointSize
    }
}
