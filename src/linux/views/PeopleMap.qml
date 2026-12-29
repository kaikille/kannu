pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The map with the people on it. MapGround says where everything lies; what reaches it from the
// pointer and the keyboard is here.
Rectangle {
    id: view

    required property LocationMapModel model
    readonly property MapGround ground: model.ground
    // Whose circle shows, by account id.
    property string pickedId: ""

    signal picked(string accountId)

    // The pictures are light in a dark theme too, so what stands on them has colours of its own.
    readonly property color ink: "#232629"
    readonly property color paper: "#d9ffffff"

    // What the people stand on where no picture is.
    color: ground.isPlaced ? "#f2efe9" : "transparent"
    clip: true
    activeFocusOnTab: ground.isPlaced
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Map")
    Accessible.description: qsTr(
        "Plus and minus zoom, the arrow keys move the map and 0 shows everyone.")

    Keys.onPressed: event => {
        if (!ground.isPlaced) return
        switch (event.key) {
        case Qt.Key_Plus:
        case Qt.Key_Equal:
            ground.zoomIn()
            break
        case Qt.Key_Minus:
            ground.zoomOut()
            break
        case Qt.Key_0:
            ground.fit()
            break
        case Qt.Key_Left:
            ground.step(-1, 0)
            break
        case Qt.Key_Right:
            ground.step(1, 0)
            break
        case Qt.Key_Up:
            ground.step(0, -1)
            break
        case Qt.Key_Down:
            ground.step(0, 1)
            break
        default:
            return
        }
        event.accepted = true
    }

    Binding {
        target: view.ground
        property: "viewSize"
        value: Qt.size(view.width, view.height)
    }

    MapView {
        anchors.fill: parent
        ground: view.ground
    }

    TapHandler {
        onPressedChanged: if (pressed) view.forceActiveFocus(Qt.MouseFocusReason)
        onDoubleTapped: eventPoint => view.ground.zoomBy(2, eventPoint.position)
    }
    DragHandler {
        id: dragging

        target: null
        onTranslationChanged: delta => view.ground.moveBy(Qt.point(delta.x, delta.y))
    }
    // Its translation is no use: Qt 6.12 counts a touchpad's from the window's corner.
    PinchHandler {
        target: null
        onScaleChanged: delta => view.ground.zoomBy(delta, centroid.position)
    }
    // Tells a wheel from two fingers on a touchpad as SharedScreen does.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        cursorShape: dragging.active ? Qt.ClosedHandCursor : Qt.ArrowCursor
        onWheel: event => {
            if (!view.ground.isPlaced)
                event.accepted = false
            else if (event.phase === Qt.NoScrollPhase
                     && event.device.type !== PointerDevice.TouchPad)
                view.ground.turnWheel(event.angleDelta.y, Qt.point(event.x, event.y))
            else
                view.ground.scroll(event.pixelDelta, event.angleDelta)
        }
    }

    Repeater {
        model: view.model.people
        delegate: Item {
            id: person

            required property string accountId
            required property string name
            required property bool isOwn
            required property bool hasPosition
            required property double latitude
            required property double longitude
            required property int accuracy
            readonly property bool isPicked: accountId === view.pickedId
            readonly property point place: view.ground.revision >= 0
                                           ? view.ground.at(latitude, longitude) : Qt.point(0, 0)

            visible: hasPosition && view.ground.isPlaced
            x: place.x
            y: place.y
            z: isPicked ? 1 : 0
            // The list below says the same to a screen reader.
            Accessible.ignored: true

            Rectangle {
                readonly property real reach: view.ground.revision >= 0
                                              ? view.ground.length(person.accuracy, person.latitude)
                                              : 0

                anchors.centerIn: parent
                visible: person.isPicked
                width: 2 * reach
                height: width
                radius: reach
                color: Qt.alpha(view.palette.highlight, 0.2)
                border.width: 1
                border.color: view.palette.highlight
            }
            Rectangle {
                id: mark

                anchors.centerIn: parent
                width: 16
                height: 16
                radius: 8
                color: view.palette.highlight
                border.width: 2
                border.color: "white"
            }
            Label {
                anchors.top: mark.bottom
                anchors.topMargin: 2
                anchors.horizontalCenter: mark.horizontalCenter
                width: Math.min(implicitWidth, 160)
                leftPadding: 6
                rightPadding: 6
                text: Texts.onTheMap(person.name, person.isOwn)
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.bold: person.isPicked
                color: view.ink
                background: Rectangle {
                    radius: 4
                    color: view.paper
                }

                TapHandler {
                    onTapped: view.picked(person.accountId)
                }
            }
            TapHandler {
                parent: mark
                margin: 8
                onTapped: view.picked(person.accountId)
            }
        }
    }

    Label {
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 24)
        visible: view.model.isLoaded && !view.ground.isPlaced
        text: view.model.sharingCount === 0
              ? qsTr("Nobody shares their location with this chat now. Sharing starts on a phone.")
              : qsTr("No position has come yet.")
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
    BusyIndicator {
        anchors.centerIn: parent
        visible: !view.model.isLoaded
        running: visible
    }

    Label {
        anchors.left: parent.left
        anchors.right: buttons.left
        anchors.top: parent.top
        anchors.margins: 8
        visible: view.ground.isPlaced && (view.ground.pictures?.isFailing ?? false)
        padding: 6
        text: qsTr("The map did not load. Kannu goes on trying.")
        color: view.ink
        wrapMode: Text.Wrap
        background: Rectangle {
            radius: 4
            color: view.paper
        }
    }
    Column {
        id: buttons

        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 8
        spacing: 4
        visible: view.ground.isPlaced

        component MapButton: Button {
            display: AbstractButton.IconOnly
            ToolTip.visible: hovered
            ToolTip.text: text
        }

        MapButton {
            text: qsTr("Closer")
            icon.name: "zoom-in"
            enabled: view.ground.canZoomIn
            onClicked: view.ground.zoomIn()
        }
        MapButton {
            text: qsTr("Farther")
            icon.name: "zoom-out"
            enabled: view.ground.canZoomOut
            onClicked: view.ground.zoomOut()
        }
        MapButton {
            text: qsTr("Show everyone")
            icon.name: "zoom-fit-best"
            enabled: view.ground.isMoved
            onClicked: view.ground.fit()
        }
    }

    // OpenStreetMap asks for its name on the map, always in sight.
    Rectangle {
        anchors.fill: credit
        visible: credit.visible
        color: view.paper
    }
    ColumnLayout {
        id: credit

        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: Math.min(implicitWidth, parent.width)
        visible: view.ground.isPlaced
        spacing: 0

        MapLink {
            Layout.fillWidth: true
            text: qsTr("© OpenStreetMap contributors")
            address: "https://www.openstreetmap.org/copyright"
            color: view.ink
        }
        MapLink {
            Layout.fillWidth: true
            text: qsTr("Report a map issue")
            address: "https://www.openstreetmap.org/fixthemap"
            color: view.ink
        }
    }
    Column {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 8
        visible: view.ground.isPlaced
        spacing: 2

        Label {
            leftPadding: 4
            rightPadding: 4
            text: Texts.distance(view.ground.scaleMetres)
            color: view.ink
            font.pointSize: Application.font.pointSize * 0.85
            background: Rectangle {
                color: view.paper
            }
        }
        Rectangle {
            width: view.ground.scaleWidth
            height: 4
            color: view.ink
            border.width: 1
            border.color: "white"
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: view.activeFocus
        color: "transparent"
        border.width: 2
        border.color: view.palette.highlight
    }
}
