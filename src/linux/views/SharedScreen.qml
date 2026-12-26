import QtQuick
import QtQuick.Controls
import Kannu.Models

// The screen the person watches: under the voice room's bar, in a window of its own or on the full
// screen. ScreenZoom says where the picture lies; what reaches it from the pointer and the keyboard
// is here.
Rectangle {
    id: shared

    required property VoiceRoomModel voice
    readonly property bool isFullScreen: voice.screenPlace === Kannu.ScreenPlace.FullScreen
    readonly property string name: voice.isWatching
                                   ? qsTr("Screen of %1").arg(Texts.participant(
                                                                  voice.watchedParticipant.name,
                                                                  voice.watchedParticipant.isOwnAccount))
                                   : qsTr("Shared screen")
    // Whether the buttons show: for a moment after the pointer or a key was used, and as long as
    // the keyboard is on one.
    property bool isAwake: false

    function wake() {
        isAwake = true
        sleep.restart()
    }

    color: "black"
    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: name
    Accessible.description: qsTr("Plus and minus zoom, the arrow keys move the picture and 0 shows all of it.")

    onActiveFocusChanged: if (activeFocus) wake()
    Keys.onPressed: event => {
        wake()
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

    Timer {
        id: sleep

        interval: 3000
        onTriggered: shared.isAwake = false
    }
    HoverHandler {
        // The point changes with every picture, also while the pointer rests.
        readonly property point position: point.position

        onPositionChanged: shared.wake()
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
    Label {
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 24)
        visible: !shared.voice.isWatchedScreenOn
        text: qsTr("No picture comes right now.")
        color: "white"
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    TapHandler {
        onPressedChanged: if (pressed) shared.forceActiveFocus(Qt.MouseFocusReason)
        onDoubleTapped: shared.voice.switchFullScreen()
    }
    DragHandler {
        id: dragging

        target: null
        enabled: zoom.isZoomed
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
        // Its own arrow would lie over the shape that a handler sets.
        cursorShape: {
            if (dragging.active) return Qt.ClosedHandCursor
            return shared.isFullScreen && !shared.isAwake ? Qt.BlankCursor : Qt.ArrowCursor
        }
        onWheel: event => {
            shared.wake()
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
    Row {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 8
        spacing: 4
        visible: shared.isAwake || whole.activeFocus || full.activeFocus || own.activeFocus

        Button {
            id: whole

            visible: zoom.isZoomed
            text: qsTr("Whole picture")
            icon.name: "zoom-fit-best"
            // It hides, and the keyboard would stay on it.
            onClicked: {
                shared.forceActiveFocus(Qt.OtherFocusReason)
                zoom.showWhole()
            }
        }
        Button {
            id: own

            visible: !shared.isFullScreen
            text: shared.voice.screenPlace === Kannu.ScreenPlace.Room ? qsTr("Show in its own window")
                                                                      : qsTr("Show in the room")
            display: AbstractButton.IconOnly
            icon.name: shared.voice.screenPlace === Kannu.ScreenPlace.Room ? "window-new"
                                                                           : "window-restore-pip"
            ToolTip.visible: hovered
            ToolTip.text: text
            onClicked: {
                if (shared.voice.screenPlace === Kannu.ScreenPlace.Room)
                    shared.voice.showScreenInOwnWindow()
                else
                    shared.voice.showScreenInRoom()
            }
        }
        Button {
            id: full

            text: shared.isFullScreen ? qsTr("Leave the full screen") : qsTr("Full screen")
            display: AbstractButton.IconOnly
            icon.name: shared.isFullScreen ? "view-restore" : "view-fullscreen"
            ToolTip.visible: hovered
            ToolTip.text: text
            // The keyboard would hold the buttons on the full screen.
            onClicked: {
                shared.forceActiveFocus(Qt.OtherFocusReason)
                shared.voice.switchFullScreen()
            }
        }
    }
}
