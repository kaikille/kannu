pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

Page {
    id: page

    required property SessionModel session
    property string selectedChatId: ""
    readonly property ChatListModel list: session.chatList()

    SplitView {
        anchors.fill: parent

        Page {
            SplitView.preferredWidth: 320
            SplitView.minimumWidth: 240

            header: ToolBar {
                RowLayout {
                    anchors.fill: parent
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        text: qsTr("Chats")
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    ToolButton {
                        text: qsTr("Your key")
                        icon.name: "user-identity"
                        onClicked: profileDialog.open()
                    }
                    ToolButton {
                        text: qsTr("New group")
                        icon.name: "document-new"
                        onClicked: newGroupDialog.open()
                    }
                }
            }

            ChatListView {
                anchors.fill: parent
                session: page.session
                listModel: page.list
                currentChatId: page.selectedChatId
                onChatSelected: chatId => page.selectedChatId = chatId
            }

            // The room this device is in, whichever chat is open: its voice room, else its
            // guest room.
            footer: ToolBar {
                id: roomBar

                readonly property VoiceRoomModel voice: page.session.voiceRoom
                readonly property GuestRoomsModel guests: page.session.guestRooms
                readonly property bool isInVoiceRoom: voice !== null && voice.joinedGroupId !== ""
                readonly property string groupId: isInVoiceRoom ? voice.joinedGroupId
                                                                : guests ? guests.joinedGroupId : ""
                readonly property var title: page.list.titles[groupId]

                position: ToolBar.Footer
                visible: groupId !== ""

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 4
                    anchors.rightMargin: 4

                    ToolButton {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: roomBar.title
                              ? Texts.title(roomBar.title.titleKind, roomBar.title.titleName,
                                            roomBar.title.titleMemberCount)
                              : roomBar.isInVoiceRoom ? qsTr("Voice room") : qsTr("Guest room")
                        icon.name: roomBar.isInVoiceRoom ? "call-start" : "group"
                        onClicked: page.selectedChatId = roomBar.groupId
                    }
                    Loader {
                        active: roomBar.isInVoiceRoom
                        visible: active

                        sourceComponent: VoiceRoomControls {
                            voice: roomBar.voice
                            devices: page.session.audioDevices
                        }
                    }
                    Loader {
                        active: !roomBar.isInVoiceRoom && roomBar.groupId !== ""
                        visible: active

                        sourceComponent: GuestRoomControls {
                            guests: roomBar.guests
                            devices: page.session.audioDevices
                        }
                    }
                }
            }
        }

        Item {
            SplitView.fillWidth: true
            SplitView.minimumWidth: 280

            // One view and one model per chat: picking another chat makes both anew.
            Repeater {
                model: page.selectedChatId === "" ? [] : [page.selectedChatId]
                // The wrapper keeps the view's own model property apart from the one a
                // Repeater gives its delegate.
                delegate: Item {
                    id: chat

                    required property string modelData

                    anchors.fill: parent

                    ConversationView {
                        anchors.fill: parent
                        session: page.session
                        model: page.session.conversation(chat.modelData)
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: page.selectedChatId === ""
                text: qsTr("Pick a chat")
                opacity: 0.6
            }
        }
    }

    Dialog {
        id: newGroupDialog

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 480)
        height: Math.min(parent.height - 48, 560)
        modal: true
        padding: 0

        contentItem: Loader {
            active: newGroupDialog.visible
            sourceComponent: NewGroupView {
                model: page.session.newGroup()
                onCancelled: newGroupDialog.close()
                onFinished: groupId => {
                    page.selectedChatId = groupId
                    newGroupDialog.close()
                }
            }
        }
    }

    Dialog {
        id: profileDialog

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 440)
        height: Math.min(parent.height - 48, 400)
        modal: true
        padding: 0

        contentItem: Loader {
            active: profileDialog.visible
            sourceComponent: ProfileView {
                session: page.session
                onDone: profileDialog.close()
            }
        }
    }

    ErrorDialog {
        model: page.list
    }

    ErrorDialog {
        model: page.session.voiceRoom
    }

    ErrorDialog {
        model: page.session.guestRooms
    }

    Component.onCompleted: page.list.observe()
}
