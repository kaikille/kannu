pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The question before the account goes from this device, also where it makes room for another key.
Page {
    id: page

    required property SignOutModel model
    required property SecretKeyModel secretKey
    property bool isForOtherKey: false

    signal cancelled()
    signal confirmed()

    Keys.forwardTo: [scroll]

    Connections {
        target: page.model
        function onOtherKeyAccepted() {
            page.confirmed()
        }
        function onErrorChanged() {
            if (page.model.error === Kannu.ErrorCode.None) return
            otherKey.selectAll()
            otherKey.forceActiveFocus(Qt.OtherFocusReason)
            refused.Accessible.announce(refused.text)
        }
    }

    header: ToolBar {
        Label {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            text: page.isForOtherKey ? qsTr("Use another key")
                                     : qsTr("Sign out of this device?")
            font.bold: true
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }

    ScrolledColumn {
        id: scroll

        anchors.fill: parent
        focus: page.isForOtherKey
        rowSpacing: 12

        Label {
            Layout.fillWidth: true
            text: page.isForOtherKey
                ? qsTr("Kannu has one key at a time. This device leaves your chats and loses your messages and the key it has now, which may be the only copy. Then it signs in with the other key. To come back to these chats you need a saved copy of the key it has now and a new invitation to each chat. The others may still see you in a chat afterwards.")
                : qsTr("This device leaves your chats and loses your messages and your secret key, which may be the only copy. Then Kannu makes a new key. To come back you need a saved copy of the key it has now and a new invitation to each chat. The others may still see you in a chat afterwards.")
            wrapMode: Text.Wrap
        }
        TextField {
            id: otherKey

            Layout.fillWidth: true
            visible: page.isForOtherKey
            focus: page.isForOtherKey
            echoMode: TextInput.Password
            placeholderText: qsTr("The other secret key (nsec1...)")
            onTextEdited: page.model.clearError()
            onAccepted: if (confirm.enabled) confirm.clicked()
        }
        Label {
            id: refused

            Layout.fillWidth: true
            visible: page.model.error !== Kannu.ErrorCode.None
            text: Texts.error(page.model.error, page.model.errorDetail)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.bold: true
        }
        RowLayout {
            visible: !page.model.isChecked

            BusyIndicator {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                running: visible
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Checking your chats")
                elide: Text.ElideRight
                opacity: 0.7
            }
        }
        Label {
            Layout.fillWidth: true
            visible: page.model.onlyAdminOf.length > 0
            text: qsTr("You are the only admin of these chats, so this device cannot leave them. Their members still see you there, and nobody can invite or remove people in them any more, unless another device of yours is there too:")
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.model.onlyAdminOf

            delegate: Label {
                required property var modelData

                Layout.fillWidth: true
                Layout.leftMargin: 12
                text: Texts.title(modelData.titleKind, modelData.titleName,
                                  modelData.titleMemberCount)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.bold: true
            }
        }
        Label {
            Layout.fillWidth: true
            visible: page.model.isChecked && !page.model.isComplete
            text: qsTr("Kannu could not check in every chat whether you are its only admin. Such a chat would stay without an admin anyone can act as.")
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: Texts.signOutDuration
            wrapMode: Text.Wrap
        }
        SecretKeySection {
            Layout.fillWidth: true
            model: page.secretKey
        }
    }

    footer: ToolBar {
        focus: !page.isForOtherKey
        position: ToolBar.Footer

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8

            Item {
                Layout.fillWidth: true
            }
            Button {
                focus: true
                text: qsTr("Cancel")
                onClicked: page.cancelled()
            }
            Button {
                id: confirm

                enabled: page.model.isChecked
                         && (!page.isForOtherKey
                             || (otherKey.text !== "" && !page.model.isCheckingKey))
                text: page.isForOtherKey ? qsTr("Use this key") : qsTr("Sign out")
                onClicked: {
                    if (page.isForOtherKey) page.model.checkOtherKey(otherKey.text)
                    else page.confirmed()
                }
            }
        }
    }
}
