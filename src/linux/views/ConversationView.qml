pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

Page {
    id: page

    required property SessionModel session
    required property ConversationModel model
    // Whether the chat list is behind this one, and back() returns to it.
    property bool hasBack: false
    readonly property bool hasTurn: hasBack && visible
    // Whether a dialog or a menu has the keyboard. The window's KeyboardKeeper hands it on once
    // that closes.
    readonly property bool isBehindPopup: {
        let within = Window.activeFocusItem
        while (within && within !== Overlay.overlay) within = within.parent
        return within !== null
    }

    signal back()

    // The chat takes the list's place.
    onHasTurnChanged: {
        if (hasTurn && !activeFocus && !isBehindPopup)
            field.forceActiveFocus(Qt.OtherFocusReason)
    }

    header: ColumnLayout {
        spacing: 0

        ToolBar {
            id: titleBar

            Layout.fillWidth: true

            RowLayout {
                anchors.fill: parent

                ToolButton {
                    visible: page.hasBack
                    text: qsTr("Back")
                    icon.name: "go-previous"
                    onClicked: page.back()
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: page.hasBack ? 0 : 12
                    text: page.model.isLoaded
                          ? Texts.title(page.model.titleKind, page.model.titleName,
                                        page.model.titleMemberCount)
                          : ""
                    textFormat: Text.PlainText
                    font.bold: true
                    elide: Text.ElideRight
                }
                ToolButton {
                    text: qsTr("Invite")
                    icon.name: "list-add-user"
                    enabled: page.model.canInvite
                    onClicked: inviteDialog.open()
                }
            }
        }
        // They leave the messages 120 px: a shared screen gets lower first, and past that they
        // scroll.
        ScrollView {
            id: rooms

            readonly property real space: Math.max(0, page.height - titleBar.height
                                                      - composer.height - 120)

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(bars.implicitHeight, space)
            contentWidth: availableWidth
            contentHeight: bars.implicitHeight

            ColumnLayout {
                id: bars

                width: rooms.availableWidth
                spacing: 0

                Loader {
                    id: voiceBar

                    Layout.fillWidth: true
                    active: page.session.voiceRoom !== null && page.model.isLoaded
                            && !page.model.isInvitation
                    visible: active

                    sourceComponent: VoiceRoomBar {
                        voice: page.session.voiceRoom
                        groupId: page.model.groupId
                        guests: page.session.guestRooms
                        devices: page.session.audioDevices
                    }
                }
                Loader {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(
                        width * 9 / 16, 360,
                        Math.max(140, rooms.space - voiceBar.implicitHeight
                                      - guestBar.implicitHeight))
                    active: page.session.voiceRoom !== null && page.session.voiceRoom.showsScreen
                            && page.session.voiceRoom.joinedGroupId === page.model.groupId
                    visible: active

                    sourceComponent: SharedScreen {
                        voice: page.session.voiceRoom
                    }
                }
                Loader {
                    id: guestBar

                    Layout.fillWidth: true
                    active: page.session.guestRooms !== null && page.model.isLoaded
                            && !page.model.isInvitation
                    visible: active

                    sourceComponent: GuestRoomBar {
                        guests: page.session.guestRooms
                        groupId: page.model.groupId
                        voice: page.session.voiceRoom
                        devices: page.session.audioDevices
                    }
                }
            }
            FocusFollower {
                view: rooms.contentItem as Flickable
                content: bars
                isOuter: true
            }
        }
    }

    ListView {
        id: messages

        anchors.fill: parent
        clip: true
        model: page.model.messages
        spacing: 8
        topMargin: 12
        footer: Item {
            implicitHeight: 12
        }
        ScrollBar.vertical: ScrollBar {}
        onCountChanged: Qt.callLater(messages.positionViewAtEnd)

        // The newest message stays in view while the rooms above it grow.
        property real earlierHeight: 0
        onHeightChanged: {
            if (contentY + earlierHeight >= originY + contentHeight - 1)
                Qt.callLater(messages.positionViewAtEnd)
            earlierHeight = height
        }

        delegate: Item {
            id: message

            required property string messageId
            required property string senderName
            required property bool isOwn
            required property int contentKind
            required property string text
            required property int systemKind
            required property string actorName
            required property string subjectName
            required property string groupName
            required property var sentAt
            required property int delivery

            readonly property bool isSystem: contentKind === Kannu.ContentKind.System
            readonly property string shown: Texts.content(contentKind, text, systemKind,
                                                          actorName, subjectName, groupName)

            width: ListView.view.width
            implicitHeight: isSystem ? systemLine.implicitHeight : bubble.implicitHeight

            Label {
                id: systemLine

                x: 16
                width: parent.width - 32
                visible: message.isSystem
                text: message.shown
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pointSize: Application.font.pointSize * 0.9
            }

            ColumnLayout {
                id: bubble

                x: message.isOwn ? parent.width - width - 16 : 16
                width: Math.min(implicitWidth, parent.width * 0.75)
                visible: !message.isSystem
                spacing: 2

                Label {
                    Layout.alignment: Qt.AlignLeft
                    visible: !message.isOwn
                    text: message.senderName
                    textFormat: Text.PlainText
                    opacity: 0.6
                    font.pointSize: Application.font.pointSize * 0.85
                }
                Rectangle {
                    Layout.alignment: message.isOwn ? Qt.AlignRight : Qt.AlignLeft
                    Layout.maximumWidth: message.width * 0.75
                    // A wrapping TextArea reports its wrapped width, so the unwrapped width
                    // comes from a Text that is never shown.
                    implicitWidth: Math.ceil(natural.implicitWidth) + 25
                    implicitHeight: body.implicitHeight + 16
                    radius: 14
                    color: message.isOwn
                           ? Qt.rgba(page.palette.highlight.r, page.palette.highlight.g,
                                     page.palette.highlight.b, 0.25)
                           : Qt.rgba(0.5, 0.5, 0.5, 0.15)

                    Text {
                        id: natural

                        visible: false
                        text: message.shown
                        textFormat: Text.PlainText
                        font: body.font
                    }
                    TextArea {
                        id: body

                        x: 12
                        y: 8
                        width: parent.width - 24
                        leftPadding: 0
                        rightPadding: 0
                        topPadding: 0
                        bottomPadding: 0
                        background: null
                        text: message.shown
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        readOnly: true
                        selectByMouse: true
                        font.italic: message.contentKind === Kannu.ContentKind.Deleted
                    }
                }
                RowLayout {
                    Layout.alignment: message.isOwn ? Qt.AlignRight : Qt.AlignLeft
                    spacing: 6
                    Label {
                        text: Texts.time(message.sentAt)
                        opacity: 0.6
                        font.pointSize: Application.font.pointSize * 0.8
                    }
                    Label {
                        visible: message.delivery === Kannu.Delivery.Pending
                                 || message.delivery === Kannu.Delivery.Sent
                        text: Texts.delivery(message.delivery)
                        opacity: 0.6
                        font.pointSize: Application.font.pointSize * 0.8
                    }
                    Label {
                        visible: message.delivery === Kannu.Delivery.Failed
                        text: Texts.delivery(message.delivery)
                        color: "#da4453"
                        font.pointSize: Application.font.pointSize * 0.8
                    }
                }
            }

            // The chat list can stand in the chat's place, with this chat still there behind it.
            readonly property bool isInSight: page.visible
            onIsInSightChanged: if (isInSight) page.model.appeared(messageId)
            Component.onCompleted: if (isInSight) page.model.appeared(messageId)
        }
    }

    BusyIndicator {
        anchors.centerIn: parent
        visible: !page.model.isLoaded
        running: visible
    }

    footer: ToolBar {
        id: composer

        position: ToolBar.Footer

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8

            TextField {
                id: field

                Layout.fillWidth: true
                placeholderText: qsTr("Message")
                enabled: page.model.isLoaded && !page.model.isInvitation
                text: page.model.draft
                onTextEdited: page.model.draft = text
                onAccepted: page.model.send()
            }
            Button {
                text: qsTr("Send")
                icon.name: "document-send"
                enabled: page.model.canSend
                onClicked: page.model.send()
            }
        }
    }

    Dialog {
        id: inviteDialog

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 480)
        height: Math.min(parent.height - 48, 480)
        modal: true
        padding: 0

        contentItem: Loader {
            active: inviteDialog.visible
            sourceComponent: InviteView {
                model: page.session.invite(page.model.groupId)
                onClosed: inviteDialog.close()
            }
        }
    }

    ErrorDialog {
        model: page.model
    }

    Component.onCompleted: page.model.observe()
}
