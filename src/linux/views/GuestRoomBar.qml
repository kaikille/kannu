pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The group's guest room, under its voice room: a room people outside the group join from a
// link.
ToolBar {
    id: bar

    required property GuestRoomsModel guests
    required property string groupId
    // Whether this device is in a voice room, which making or joining a guest room leaves.
    property bool isInVoiceRoom: false
    property AudioDevicesModel devices: null
    readonly property bool isHere: guests.joinedGroupId === groupId
    readonly property string link: guests.links[groupId] ?? ""

    position: ToolBar.Header
    // The desktop style gives a tool bar room for a 40 px row; this one is as tall as its lines.
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    padding: 8
    leftPadding: 12
    rightPadding: 12

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 4

        RowLayout {
            Label {
                Layout.fillWidth: true
                text: qsTr("Guest room")
                font.bold: true
            }
            GuestRoomControls {
                visible: bar.isHere
                guests: bar.guests
                devices: bar.devices
            }
            Button {
                visible: !bar.isHere && bar.link !== ""
                text: qsTr("Join")
                icon.name: "call-start"
                highlighted: true
                enabled: !bar.guests.isWorking
                onClicked: bar.guests.join(bar.groupId)
            }
            Button {
                visible: !bar.isHere && bar.link === ""
                text: qsTr("Make a guest room")
                icon.name: "list-add"
                enabled: !bar.guests.isWorking
                onClicked: bar.guests.make(bar.groupId)
            }
        }

        Loader {
            Layout.fillWidth: true
            active: bar.isHere && bar.devices !== null
            visible: ((item as MissingDevices)?.text ?? "") !== ""

            sourceComponent: MissingDevices {
                devices: bar.devices
            }
        }
        RowLayout {
            visible: bar.link !== ""

            TextField {
                id: linkField

                Layout.fillWidth: true
                text: bar.link
                readOnly: true
                selectByMouse: true
                font.family: "monospace"
            }
            ToolButton {
                text: qsTr("Copy link")
                display: AbstractButton.IconOnly
                icon.name: "edit-copy"
                ToolTip.visible: hovered
                ToolTip.text: text
                onClicked: {
                    linkField.selectAll()
                    linkField.copy()
                    linkField.deselect()
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: bar.isHere
            text: qsTr("Whoever has the link can join until the room is ended.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Label {
            visible: bar.isHere && bar.guests.participants.count === 0
            text: qsTr("Nobody else is here yet.")
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Repeater {
            model: bar.isHere ? bar.guests.participants : null

            delegate: RowLayout {
                id: participant

                required property string deviceKey
                required property string name
                required property bool isHost
                required property int link
                required property bool isSilenced

                Layout.fillWidth: true

                Label {
                    id: name

                    Layout.fillWidth: true
                    text: Texts.guest(participant.name, participant.isHost)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                Label {
                    visible: participant.isHost
                    text: qsTr("Member of the group")
                    opacity: 0.6
                    font.pointSize: Application.font.pointSize * 0.9
                }
                Label {
                    text: Texts.link(participant.link)
                    color: participant.link === Kannu.LinkState.Failed ? "#da4453" : name.color
                    opacity: participant.link === Kannu.LinkState.Failed ? 1 : 0.6
                    font.pointSize: Application.font.pointSize * 0.9
                }
                ToolButton {
                    visible: !participant.isHost
                    text: participant.isSilenced ? qsTr("Unmute guest") : qsTr("Mute guest")
                    display: AbstractButton.IconOnly
                    icon.name: participant.isSilenced ? "audio-volume-muted" : "audio-volume-high"
                    icon.color: participant.isSilenced ? "#da4453" : "transparent"
                    ToolTip.visible: hovered
                    ToolTip.text: text
                    onClicked: bar.guests.setSilenced(participant.deviceKey, !participant.isSilenced)
                }
                ToolButton {
                    visible: !participant.isHost
                    text: qsTr("Remove guest")
                    display: AbstractButton.IconOnly
                    icon.name: "list-remove-user"
                    ToolTip.visible: hovered
                    ToolTip.text: text
                    onClicked: bar.guests.remove(participant.deviceKey)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !bar.isHere && bar.guests.joinedGroupId !== ""
            text: qsTr("Joining here leaves the guest room you are in.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Label {
            Layout.fillWidth: true
            visible: !bar.isHere && bar.guests.joinedGroupId === "" && bar.isInVoiceRoom
            text: qsTr("Joining here leaves the voice room you are in.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
    }
}
