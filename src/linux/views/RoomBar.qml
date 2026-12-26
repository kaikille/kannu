pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The room this device is in, whichever chat is open: its voice room, else its guest room.
ToolBar {
    id: bar

    required property SessionModel session
    required property ChatListModel list
    readonly property VoiceRoomModel voice: session.voiceRoom
    readonly property GuestRoomsModel guests: session.guestRooms
    readonly property bool isInVoiceRoom: voice !== null && voice.joinedGroupId !== ""
    readonly property string groupId: isInVoiceRoom ? voice.joinedGroupId
                                                    : guests ? guests.joinedGroupId : ""
    readonly property var chat: list.titles[groupId]
    readonly property string kind: isInVoiceRoom ? qsTr("Voice room") : qsTr("Guest room")
    readonly property int connection: isInVoiceRoom ? voice.connection
                                      : guests ? guests.connection : Kannu.RoomConnection.Alone

    signal chatWanted(string chatId)

    position: ToolBar.Footer
    visible: groupId !== ""
    // The desktop style gives a tool bar room for a 40 px row; this one is as tall as its lines.
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    leftPadding: 4
    rightPadding: 12

    TitleRow {
        anchors.left: parent.left
        anchors.right: parent.right
        heading: chatButton
        actions: controls

        ItemDelegate {
            id: chatButton

            Layout.fillWidth: true
            Layout.minimumWidth: 0
            padding: 4
            leftPadding: 8
            rightPadding: 8
            focusPolicy: Qt.StrongFocus
            Accessible.name: name.visible ? qsTr("%1: %2").arg(bar.kind).arg(name.text) : bar.kind
            Accessible.description: Texts.call(bar.connection)
            onClicked: bar.chatWanted(bar.groupId)

            contentItem: ColumnLayout {
                spacing: 0

                Label {
                    id: name

                    Layout.fillWidth: true
                    visible: text !== ""
                    text: bar.chat ? Texts.title(bar.chat.titleKind, bar.chat.titleName,
                                                 bar.chat.titleMemberCount) : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                Label {
                    id: stateLine

                    Layout.fillWidth: true
                    text: qsTr("%1: %2").arg(bar.kind).arg(Texts.call(bar.connection))
                    elide: Text.ElideRight
                    color: bar.connection === Kannu.RoomConnection.Incomplete ? "#da4453" : name.color
                    opacity: bar.connection === Kannu.RoomConnection.Incomplete ? 1 : 0.6
                    font.pointSize: Application.font.pointSize * 0.85
                }
                Loader {
                    Layout.fillWidth: true
                    active: bar.groupId !== "" && bar.session.callChoices !== null
                            && bar.session.callChoices.isPushToTalk
                    visible: active

                    sourceComponent: HeardLabel {
                        talking: bar.isInVoiceRoom ? bar.voice.talking : bar.guests.talking
                        closedText: Texts.closedMicrophoneInShort(
                            bar.session.callChoices,
                            bar.isInVoiceRoom ? bar.voice.isMuted : bar.guests.isMuted,
                            bar.isInVoiceRoom ? bar.voice.isDeafened : bar.guests.isDeafened)
                        heardText: qsTr("The others hear you")
                        wrapMode: Text.NoWrap
                        pointSize: stateLine.font.pointSize
                    }
                }
            }
        }
        RowLayout {
            id: controls

            Layout.alignment: Qt.AlignRight

            Loader {
                active: bar.isInVoiceRoom
                visible: active

                sourceComponent: VoiceRoomControls {
                    voice: bar.voice
                    devices: bar.session.audioDevices
                    choices: bar.session.callChoices
                }
            }
            Loader {
                active: !bar.isInVoiceRoom && bar.groupId !== ""
                visible: active

                sourceComponent: GuestRoomControls {
                    guests: bar.guests
                    devices: bar.session.audioDevices
                    choices: bar.session.callChoices
                }
            }
        }
    }
}
