pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// Who shares their location with a chat, on the map and in a list. This computer shares none.
Page {
    id: panel

    required property LocationMapModel model
    // Whether the chat is behind this one, and closing returns to it.
    property bool hasBack: false

    signal closed()

    // Shows the person's circle, and with isFromList the place too.
    function pick(accountId, isFromList) {
        map.pickedId = accountId
        const index = model.people.indexOf(accountId)
        if (!isFromList && index >= 0) {
            people.currentIndex = index
            people.positionViewAtIndex(index, ListView.Contain)
        }
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent

            ToolButton {
                visible: panel.hasBack
                text: qsTr("Back")
                icon.name: "go-previous"
                onClicked: panel.closed()
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: panel.hasBack ? 0 : 12
                text: qsTr("Map")
                font.bold: true
                elide: Text.ElideRight
            }
            ToolButton {
                visible: !panel.hasBack
                text: qsTr("Close the map")
                display: AbstractButton.IconOnly
                icon.name: "window-close"
                ToolTip.visible: hovered
                ToolTip.text: text
                onClicked: panel.closed()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            visible: !(panel.model.ground.pictures?.isExplained ?? true)
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: qsTr(
                    "The map comes from OpenStreetMap's server, which sees the area you look at.")
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTr("OK")
                onClicked: panel.model.ground.pictures.explain()
            }
        }

        PeopleMap {
            id: map

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            model: panel.model
            onPicked: accountId => panel.pick(accountId, false)
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            visible: panel.model.isOwnSharing
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: qsTr("Your phone shares your location with this chat.")
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTr("Stop")
                onClicked: panel.model.stop()
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.margins: 10
            visible: text !== ""
            text: Texts.stoppedShare(panel.model.stopped)
            wrapMode: Text.Wrap
        }

        ListView {
            id: people

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, panel.height * 0.4)
            clip: true
            // One stop on the way through the window, with the arrow keys going from row to row.
            activeFocusOnTab: count > 0
            Accessible.role: Accessible.List
            Accessible.name: qsTr("People in the chat")
            model: panel.model.people
            ScrollBar.vertical: ScrollBar {}

            delegate: ItemDelegate {
                id: row

                required property int index
                required property string accountId
                required property string name
                required property bool isOwn
                required property bool isSharing
                required property var until
                required property bool hasPosition
                required property double latitude
                required property double longitude
                required property double age
                required property bool isSilent
                readonly property string spoken: Texts.sharedLocation(isSharing, hasPosition,
                                                                      isSilent, age, until)

                width: people.width
                highlighted: hasPosition && accountId === map.pickedId
                Accessible.name: qsTr("%1. %2").arg(Texts.onTheMap(name, isOwn)).arg(spoken)
                onClicked: {
                    people.currentIndex = index
                    if (!hasPosition) return
                    panel.pick(accountId, true)
                    panel.model.ground.show(latitude, longitude)
                }
                // The arrow keys give no reason, and the row would not show that it has the
                // keyboard.
                onActiveFocusChanged: {
                    if (activeFocus && focusReason === Qt.OtherFocusReason)
                        focusReason = Qt.TabFocusReason
                }

                contentItem: ColumnLayout {
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: Texts.onTheMap(row.name, row.isOwn)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        opacity: row.isSharing ? 1 : 0.7
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.spoken
                        elide: Text.ElideRight
                        opacity: row.highlighted ? 1 : 0.7
                        font.pointSize: Application.font.pointSize * 0.9
                    }
                }
            }
        }
    }

    ErrorDialog {
        model: panel.model
    }

    Component.onCompleted: if (hasBack) map.forceActiveFocus(Qt.OtherFocusReason)
    Component.onDestruction: if (model) model.close()
}
