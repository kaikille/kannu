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
    // Whether a room can be made here.
    required property bool canJoinRoom
    // The group's voice room, which making or joining a guest room leaves.
    required property VoiceRoomModel voice
    property AudioDevicesModel devices: null
    // Push to talk. Null without it.
    property CallChoicesModel choices: null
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

        TitleRow {
            Layout.fillWidth: true
            heading: title
            actions: buttons

            Label {
                id: title

                Layout.fillWidth: true
                text: qsTr("Guest room")
                font.bold: true
            }
            RowLayout {
                id: buttons

                Layout.alignment: Qt.AlignRight

                GuestRoomControls {
                    visible: bar.isHere
                    guests: bar.guests
                    devices: bar.devices
                    choices: bar.choices
                }
                LeavingButton {
                    visible: !bar.isHere && bar.link !== ""
                    guests: bar.guests
                    ending: qsTr("End the room and join")
                    text: qsTr("Join")
                    icon.name: "call-start"
                    highlighted: true
                    enabled: !bar.voice.isOpeningRoom
                    onConfirmed: bar.guests.join(bar.groupId)
                }
                LeavingButton {
                    visible: !bar.isHere && bar.link === ""
                    guests: bar.guests
                    ending: qsTr("End the room and make one")
                    text: qsTr("Make a guest room")
                    icon.name: "list-add"
                    enabled: bar.canJoinRoom && !bar.voice.isOpeningRoom
                    onConfirmed: bar.guests.make(bar.groupId)
                }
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
        Loader {
            Layout.fillWidth: true
            active: bar.isHere && bar.choices !== null && bar.choices.isPushToTalk
            visible: active

            sourceComponent: TalkingLine {
                choices: bar.choices
                talking: bar.guests.talking
                isMuted: bar.guests.isMuted
                isDeafened: bar.guests.isDeafened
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
        PeopleList {
            Layout.fillWidth: true
            visible: bar.isHere && bar.guests.participants.count > 0
            people: bar.isHere ? bar.guests.participants : null

            row: RowLayout {
                id: participant

                required property string deviceKey
                required property string name
                required property bool isHost
                required property int link
                required property bool isSilenced
                required property int volume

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
                    text: Texts.link(participant.link, false, false, false)
                    color: participant.link === Kannu.LinkState.Failed ? "#da4453" : name.color
                    opacity: participant.link === Kannu.LinkState.Failed ? 1 : 0.6
                    font.pointSize: Application.font.pointSize * 0.9
                }
                VolumeControl {
                    person: name.text
                    volume: participant.volume
                    onPicked: percent => bar.guests.setVolume(participant.deviceKey, percent)
                }
                ToolButton {
                    visible: !participant.isHost
                    text: participant.isSilenced ? qsTr("Unmute guest") : qsTr("Mute guest")
                    Accessible.name: (participant.isSilenced ? qsTr("Unmute %1") : qsTr("Mute %1")).arg(name.text)
                    display: AbstractButton.IconOnly
                    icon.name: participant.isSilenced ? "microphone-sensitivity-muted"
                                                      : "audio-input-microphone"
                    icon.color: participant.isSilenced ? "#da4453" : "transparent"
                    ToolTip.visible: hovered
                    ToolTip.text: text
                    onClicked: bar.guests.setSilenced(participant.deviceKey, !participant.isSilenced)
                }
                ToolButton {
                    visible: !participant.isHost
                    text: qsTr("Remove guest")
                    Accessible.name: qsTr("Remove %1").arg(name.text)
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
            visible: !bar.isHere && bar.guests.joinedGroupId === "" && bar.voice.joinedGroupId !== ""
            text: qsTr("Joining here leaves the voice room you are in.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
    }
}
