import QtQuick
import QtQuick.Controls
import Kannu.Models

// The screen a device in the room shares, under the voice room's bar. ScreenZoom says where the
// picture lies; what reaches it from the pointer and the keyboard is here.
Rectangle {
    id: shared

    required property VoiceRoomModel voice

    color: "black"
    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: voice.showsScreen
                     ? qsTr("Screen of %1").arg(Texts.participant(voice.shownParticipant.name,
                                                                  voice.shownParticipant.isOwnAccount))
                     : qsTr("Shared screen")
    Accessible.description: qsTr("Plus and minus zoom, the arrow keys move the picture and 0 shows all of it.")

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Plus:
        case Qt.Key_Equal:
            zoom.zoomIn()
            break
        case Qt.Key_Minus:
            zoom.zoomOut()
            break
        case Qt.Key_0:
            zoom.showWhole()
            break
        case Qt.Key_Left:
            zoom.step(-1, 0)
            break
        case Qt.Key_Right:
            zoom.step(1, 0)
            break
        case Qt.Key_Up:
            zoom.step(0, -1)
            break
        case Qt.Key_Down:
            zoom.step(0, 1)
            break
        default:
            return
        }
        event.accepted = true
    }

    ScreenZoom {
        id: zoom

        viewSize: Qt.size(shared.width, shared.height)
        pictureSize: shared.voice.screen.pictureSize
    }
    ScreenView {
        anchors.fill: parent
        clip: true
        feed: shared.voice.screen
        pictureRect: zoom.pictureRect
    }

    TapHandler {
        onPressedChanged: if (pressed) shared.forceActiveFocus(Qt.MouseFocusReason)
    }
    DragHandler {
        target: null
        enabled: zoom.isZoomed
        cursorShape: Qt.ClosedHandCursor
        onTranslationChanged: delta => zoom.moveBy(Qt.point(delta.x, delta.y))
    }
    // Its translation is no use: Qt 6.12 counts a touchpad's from the window's corner.
    PinchHandler {
        target: null
        onScaleChanged: delta => zoom.zoomBy(delta, centroid.position)
    }
    // Two fingers on a touchpad scroll with a phase on Wayland, where the device is called a
    // mouse, and without one on X11. A WheelHandler cannot leave a single event to the view around
    // this one.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            if (event.phase === Qt.NoScrollPhase && event.device.type !== PointerDevice.TouchPad)
                zoom.turnWheel(event.angleDelta.y, Qt.point(event.x, event.y))
            else if (zoom.isZoomed)
                zoom.scroll(event.pixelDelta, event.angleDelta)
            else
                event.accepted = false
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: shared.activeFocus
        color: "transparent"
        border.width: 2
        border.color: shared.palette.highlight
    }
    Button {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 8
        visible: zoom.isZoomed
        text: qsTr("Whole picture")
        icon.name: "zoom-fit-best"
        // It hides, and the keyboard would stay on it.
        onClicked: {
            shared.forceActiveFocus(Qt.OtherFocusReason)
            zoom.showWhole()
        }
    }
}
