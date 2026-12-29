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
    // Whether the chat's map is open.
    property bool isMapOpen: false
    // Whether a dialog or a menu has the keyboard. The window's KeyboardKeeper hands it on once
    // that closes.
    readonly property bool isBehindPopup: {
        let within = Window.activeFocusItem
        while (within && within !== Overlay.overlay) within = within.parent
        return within !== null
    }

    signal back()
    // The map is to open, or to close.
    signal mapToggled()

    // What had the keyboard went with the map.
    onIsMapOpenChanged: {
        if (!isMapOpen) Qt.callLater(() => mapButton.forceActiveFocus(Qt.OtherFocusReason))
    }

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
                    id: mapButton

                    readonly property int sharing: page.session.locations?.counts[page.model.groupId]
                                                   ?? 0

                    visible: page.session.locations !== null && page.model.isLoaded
                             && !page.model.isInvitation
                    text: sharing > 0 ? qsTr("Map (%1)").arg(sharing) : qsTr("Map")
                    icon.name: "mark-location"
                    checked: page.isMapOpen
                    Accessible.name: sharing > 0 ? qsTr("Map, %1 sharing their location").arg(sharing)
                                                 : qsTr("Map")
                    onClicked: page.mapToggled()
                }
                ToolButton {
                    text: qsTr("Invite")
                    icon.name: "list-add-user"
                    enabled: page.model.canInvite
                    onClicked: inviteDialog.open()
                }
            }
        }
        ConnectionLine {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            session: page.session
        }
        // They leave the messages 120 px: a shared screen gets lower first, and past that they
        // scroll.
        ScrollView {
            id: rooms

            readonly property real space: Math.max(0, page.height - y - composer.height - 120)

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
                        canJoinRoom: page.model.canJoinRoom
                        guests: page.session.guestRooms
                        devices: page.session.audioDevices
                        choices: page.session.callChoices
                    }
                }
                Loader {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(
                        width * 9 / 16, 360,
                        Math.max(140, rooms.space - voiceBar.implicitHeight
                                      - guestBar.implicitHeight))
                    active: page.session.voiceRoom !== null && page.session.voiceRoom.isWatching
                            && page.session.voiceRoom.screenPlace === Kannu.ScreenPlace.Room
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
                        canJoinRoom: page.model.canJoinRoom
                        voice: page.session.voiceRoom
                        devices: page.session.audioDevices
                        choices: page.session.callChoices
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
            implicitHeight: messages.endSpace
        }
        ScrollBar.vertical: ScrollBar {
            id: scrollBar
        }

        readonly property real endSpace: 12
        readonly property real newestEnd: originY + contentHeight - endSpace
        readonly property bool showsNewest: contentY + height >= newestEnd

        // Twice, since the list limits a jump by the length it reckons with rows of average height
        // until it has made the newest one, so the first ends short of a tall one.
        function goToEnd() {
            positionViewAtEnd()
            positionViewAtEnd()
            willGoToEnd = false
        }
        // The end stays in view where the newest message was, as another one comes, one gets
        // taller, the lines wrap anew or the rooms above grow. Whoever reads older messages keeps
        // their place.
        property real earlierHeight: 0
        property bool willGoToEnd: false
        function followEnd() {
            if (count === 0 || contentY + earlierHeight >= newestEnd) {
                willGoToEnd = true
                Qt.callLater(messages.goToEnd)
            }
            earlierHeight = height
        }
        // The list keeps its contentY when it loses the message at its top edge, which leads far
        // down the chat after a tall one, or to its end. Its reader goes on with the next message.
        function passOver(first, last) {
            const top = indexAt(0, contentY)
            if (top >= first && top <= last && last + 1 < count)
                positionViewAtIndex(last + 1, ListView.Beginning)
        }
        // What the list puts in front of a message that is at its top edge pushes that one down.
        // Its reader stays with it, also as the date above it comes or goes.
        property string topId: ""
        property int topIndex: -1
        property real topOffset: 0
        function markPlace() {
            topIndex = indexAt(0, contentY)
            if (topIndex < 0) topIndex = Math.max(indexAt(0, contentY + spacing), 0)
            const item = itemAtIndex(topIndex)
            topId = item && !showsNewest ? page.model.messages.idAt(topIndex) : ""
            if (item) topOffset = contentY - placeOf(item)
        }
        function keepPlace() {
            if (topId === "") return
            const index = page.model.messages.indexOf(topId)
            if (index < 0 || index === topIndex) return
            forceLayout()
            if (!itemAtIndex(index)) positionViewAtIndex(index, ListView.Beginning)
            const place = placeOf(itemAtIndex(index)) + topOffset
            if (contentY !== place) contentY = place
        }
        function placeOf(item) {
            return item.y + item.dayHeight
        }
        // Scrolls no further than it takes to show what got the keyboard.
        function reveal(item) {
            const top = item.mapToItem(contentItem, 0, 0).y
            const place = Math.min(top, Math.max(contentY, top + item.height - height))
            if (contentY !== place) contentY = place
        }
        // Reaching the first message reads older ones, once each time it comes into view. A chat
        // that opens is laid out from its first message before it goes to the end.
        property string firstSeen: ""
        function lookForFirst() {
            if (willGoToEnd) return
            const item = itemAtIndex(0)
            const isSeen = item && item.y + item.height > contentY
            const seen = isSeen ? page.model.messages.idAt(0) : ""
            if (seen === firstSeen) return
            firstSeen = seen
            if (seen !== "") page.model.loadOlder()
        }
        Binding {
            target: page.model
            property: "isMoving"
            value: messages.moving || scrollBar.pressed
        }
        onHeightChanged: followEnd()
        onWidthChanged: followEnd()
        Connections {
            target: page.model.messages
            function onUpdating() { messages.markPlace() }
            function onUpdated() { messages.keepPlace() }
            function onRowsAboutToBeInserted() { messages.followEnd() }
            function onRowsAboutToBeRemoved(parent, first, last) {
                messages.followEnd()
                messages.passOver(first, last)
            }
            function onModelAboutToBeReset() { messages.followEnd() }
            function onDataChanged() { messages.followEnd() }
        }
        // Only the newest message is marked as read, once a frame showed it: the list is laid out
        // also in a window nobody sees. The chat list can stand in the chat's place, with this
        // chat still there behind it.
        Connections {
            target: page.Window.window
            function onFrameSwapped() {
                if (!page.visible) return
                messages.lookForFirst()
                if (messages.showsNewest && messages.itemAtIndex(messages.count - 1))
                    page.model.endAppeared()
            }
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
            required property bool startsDay
            required property int delivery

            readonly property bool isSystem: contentKind === Kannu.ContentKind.System
            readonly property string shown: Texts.content(contentKind, text, systemKind,
                                                          actorName, subjectName, groupName)

            readonly property real dayHeight: startsDay ? dayLine.implicitHeight : 0

            width: ListView.view.width
            implicitHeight: dayHeight
                            + (isSystem ? systemLine.implicitHeight : bubble.implicitHeight)

            Label {
                id: dayLine

                x: 16
                width: parent.width - 32
                bottomPadding: 8
                visible: message.startsDay
                text: Texts.date(message.sentAt)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pointSize: Application.font.pointSize * 0.9
                font.bold: true
                Accessible.role: Accessible.Heading
            }

            Label {
                id: systemLine

                x: 16
                y: message.dayHeight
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
                y: message.dayHeight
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
                        onLinkActivated: link => Qt.openUrlExternally(link)

                        MessageLinks {
                            id: found

                            document: body.textDocument
                            // Half the colour of the text, since a link's own is too pale on a
                            // bubble.
                            color: Qt.tint(body.palette.link, Qt.alpha(body.color, 0.5))
                        }
                        HoverHandler {
                            cursorShape: body.linkAt(point.position.x, point.position.y) !== ""
                                         ? Qt.PointingHandCursor : Qt.IBeamCursor
                        }
                        // The mouse has the text's own links, the keyboard and a screen reader
                        // these.
                        Repeater {
                            model: found.links

                            Item {
                                id: link

                                required property messageLink modelData
                                required property int index
                                readonly property rect area: found.areas[index]

                                function open() { Qt.openUrlExternally(modelData.address) }

                                x: area.x
                                y: area.y
                                width: area.width
                                height: area.height
                                activeFocusOnTab: true
                                // The one with the keyboard is selected, letter for letter.
                                onActiveFocusChanged: {
                                    if (!activeFocus) return body.deselect()
                                    body.select(modelData.start,
                                                modelData.start + modelData.text.length)
                                    messages.reveal(link)
                                }
                                Keys.onReturnPressed: open()
                                Keys.onEnterPressed: open()
                                Accessible.role: Accessible.Link
                                Accessible.name: modelData.text
                                Accessible.focusable: true
                                Accessible.onPressAction: open()
                            }
                        }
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
                    Button {
                        id: notSent

                        visible: message.delivery === Kannu.Delivery.Failed
                                 || message.delivery === Kannu.Delivery.Lost
                        flat: true
                        down: pressed || choices.visible
                        padding: 4
                        // Not the button's text, which Plasma's style draws under the label.
                        Accessible.name: words.text
                        contentItem: Label {
                            id: words

                            text: Texts.delivery(message.delivery)
                            color: "#da4453"
                            font.pointSize: Application.font.pointSize * 0.8
                            verticalAlignment: Text.AlignVCenter
                        }
                        onClicked: choices.popup(notSent, 0, notSent.height)
                        onVisibleChanged: if (!visible) choices.close()

                        Menu {
                            id: choices

                            onAboutToShow: {
                                again.enabled = page.model.canSendAgain(message.messageId)
                                remove.enabled = page.model.canDiscard(message.messageId)
                            }

                            MenuItem {
                                id: again

                                text: qsTr("Send again")
                                icon.name: "view-refresh"
                                onTriggered: {
                                    messages.goToEnd()
                                    page.model.sendAgain(message.messageId)
                                }
                            }
                            MenuItem {
                                text: qsTr("Copy")
                                icon.name: "edit-copy"
                                enabled: message.contentKind === Kannu.ContentKind.Text
                                onTriggered: page.model.copy(message.messageId)
                            }
                            MenuItem {
                                id: remove

                                visible: message.delivery === Kannu.Delivery.Failed
                                height: visible ? implicitHeight : 0
                                text: qsTr("Delete")
                                icon.name: "edit-delete"
                                onTriggered: page.model.discard(message.messageId)
                            }
                        }
                    }
                }
            }
        }
    }

    BusyIndicator {
        anchors.centerIn: parent
        visible: !page.model.isLoaded
        running: visible
    }

    footer: ToolBar {
        id: composer

        function send() {
            if (!page.model.canSend) return
            messages.goToEnd()
            page.model.send()
        }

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
                onAccepted: composer.send()
            }
            Button {
                text: qsTr("Send")
                icon.name: "document-send"
                enabled: page.model.canSend
                onClicked: composer.send()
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

    Component.onCompleted: {
        page.model.observe()
        page.session.locations?.follow(page.model.groupId)
    }
}
