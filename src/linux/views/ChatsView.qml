pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

Page {
    id: page

    required property SessionModel session
    property string selectedChatId: ""
    // In a narrow window the list and the chat take turns.
    readonly property bool isNarrow: width < 640
    property bool showsList: true
    // The chat whose map is open, or empty.
    property string mapChatId: ""
    readonly property bool showsMap: mapChatId !== ""
    // Whether the map takes the chat's place, for want of room beside it.
    readonly property bool isMapAlone: width < 900
    readonly property ChatListModel list: session.chatList()
    // Whether buttons for mute and deafen are on the screen: in a room, and in a chat, whose voice
    // room can be joined.
    readonly property bool showsMute: (session.voiceRoom?.joinedGroupId ?? "") !== ""
                                      || (session.guestRooms?.joinedGroupId ?? "") !== ""
                                      || (selectedChatId !== "" && !(isNarrow && showsList))

    function open(chatId) {
        if (chatId !== selectedChatId) mapChatId = ""
        selectedChatId = chatId
        showsList = false
    }
    function showList() {
        showsList = true
        chatList.takeKeyboard(selectedChatId)
    }

    SplitView {
        anchors.fill: parent

        Page {
            visible: !page.isNarrow || page.showsList
            SplitView.preferredWidth: 320
            SplitView.minimumWidth: 240

            header: ColumnLayout {
                spacing: 0

                ToolBar {
                    Layout.fillWidth: true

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
                ConnectionLine {
                    Layout.fillWidth: true
                    Layout.margins: 10
                    session: page.session
                }
            }

            ChatListView {
                id: chatList

                anchors.fill: parent
                session: page.session
                listModel: page.list
                currentChatId: page.selectedChatId
                onChatSelected: chatId => page.open(chatId)
            }

            footer: RoomBar {
                session: page.session
                list: page.list
                onChatWanted: chatId => page.open(chatId)
            }
        }

        Page {
            visible: (!page.isNarrow || !page.showsList) && !(page.showsMap && page.isMapAlone)
            SplitView.fillWidth: true
            SplitView.minimumWidth: 280

            // Beside the list, the list's own bar shows the room.
            footer: RoomBar {
                session: page.session
                list: page.list
                visible: page.isNarrow && groupId !== "" && groupId !== page.selectedChatId
                onChatWanted: chatId => page.open(chatId)
            }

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
                        hasBack: page.isNarrow
                        onBack: page.showList()
                        isMapOpen: page.mapChatId === chat.modelData
                        onMapToggled: page.mapChatId = isMapOpen ? "" : chat.modelData
                        // It keeps its place as the window gets narrow.
                        onActiveFocusChanged: if (activeFocus) page.showsList = false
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

        Item {
            visible: page.showsMap && (!page.isNarrow || !page.showsList)
            SplitView.fillWidth: page.isMapAlone
            SplitView.preferredWidth: 360
            SplitView.minimumWidth: 240

            // One panel and one model per opening, as for the chat.
            Repeater {
                model: page.showsMap ? [page.mapChatId] : []
                delegate: Item {
                    id: opened

                    required property string modelData

                    anchors.fill: parent

                    MapPanel {
                        anchors.fill: parent
                        model: page.session.map(opened.modelData)
                        hasBack: page.isMapAlone
                        onClosed: page.mapChatId = ""
                    }
                }
            }
        }
    }

    Shortcut {
        readonly property bool isOnMap: page.showsMap && page.isMapAlone

        sequences: [StandardKey.Back, StandardKey.Cancel]
        enabled: (page.isNarrow || isOnMap) && !(page.isNarrow && page.showsList)
        onActivated: isOnMap ? page.mapChatId = "" : page.showList()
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
                    newGroupDialog.close()
                    page.open(groupId)
                }
            }
        }
    }

    Dialog {
        id: profileDialog

        property bool isSigningOut: false

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 440)
        height: Math.min(parent.height - 48, 560)
        modal: true
        padding: 0
        onAboutToShow: isSigningOut = false
        // Each dialog opens once the one before it is gone: it hands the keyboard back as it
        // closes, to nowhere if that was a closing dialog.
        onClosed: if (isSigningOut) signOutDialog.open()

        function leadToSignOut(isForOtherKey) {
            signOutDialog.isForOtherKey = isForOtherKey
            isSigningOut = true
            close()
        }

        contentItem: Loader {
            active: profileDialog.visible
            sourceComponent: ProfileView {
                session: page.session
                onDone: profileDialog.close()
                onSignOutWanted: profileDialog.leadToSignOut(false)
                onOtherKeyWanted: profileDialog.leadToSignOut(true)
            }
        }
    }

    Dialog {
        id: signOutDialog

        property bool isForOtherKey: false
        property bool isConfirmed: false
        // A key can be accepted after the person has cancelled.
        property bool isClosing: false

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 480)
        height: Math.min(parent.height - 48, 560)
        modal: true
        focus: true
        padding: 0
        onAboutToShow: isConfirmed = isClosing = false
        onAboutToHide: isClosing = true
        onClosed: {
            if (!isConfirmed) return
            if (isForOtherKey) page.session.useOtherKey()
            else page.session.signOut()
        }

        contentItem: Loader {
            active: signOutDialog.visible
            focus: true
            sourceComponent: SignOutView {
                focus: true
                model: page.session.signOutQuestion()
                secretKey: page.session.secretKey()
                isForOtherKey: signOutDialog.isForOtherKey
                onCancelled: signOutDialog.close()
                onConfirmed: {
                    if (signOutDialog.isClosing) return
                    signOutDialog.isConfirmed = true
                    signOutDialog.close()
                }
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
