import QtQuick
import QtQuick.Controls

// A line under the map that leads to a web page.
AbstractButton {
    id: link

    required property string address
    required property color color

    Accessible.role: Accessible.Link
    padding: 2
    onClicked: Qt.openUrlExternally(address)

    contentItem: Label {
        text: link.text
        color: link.color
        font.pointSize: Application.font.pointSize * 0.85
        font.underline: link.hovered || link.visualFocus
        elide: Text.ElideRight
    }
    background: Rectangle {
        color: "transparent"
        border.width: link.visualFocus ? 1 : 0
        border.color: link.palette.highlight
    }
    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }
}
