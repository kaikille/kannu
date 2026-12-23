import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The account's secret key, shown from the press that asks for it until this section goes.
ColumnLayout {
    id: section

    required property SecretKeyModel model

    spacing: 8

    Label {
        text: qsTr("Secret key")
        font.bold: true
    }
    Label {
        Layout.fillWidth: true
        text: qsTr("Whoever has this key can read your chats and write in your name. Kannu keeps the only copy unless you save one, such as in a password manager.")
        wrapMode: Text.Wrap
        opacity: 0.7
        font.pointSize: Application.font.pointSize * 0.9
    }
    Button {
        id: show

        visible: !shown.visible
        text: qsTr("Show secret key")
        icon.name: "view-visible"
        onClicked: section.model.show()
    }
    // Not to be selected: a selection is copied without the mark that keeps a secret out of the
    // clipboard's history.
    Label {
        id: shown

        Layout.fillWidth: true
        visible: text !== ""
        text: section.model ? section.model.secretKey : ""
        textFormat: Text.PlainText
        wrapMode: Text.WrapAnywhere
        font.family: "monospace"
    }
    // Above the buttons, so that it is in sight with the one that was pressed.
    Label {
        id: copied

        Layout.fillWidth: true
        visible: section.model !== null && section.model.isCopied
        text: qsTr("Copied. Paste it somewhere safe before you close Kannu, then copy something else.")
        wrapMode: Text.Wrap
    }
    RowLayout {
        visible: shown.visible

        Button {
            id: copy

            text: qsTr("Copy")
            icon.name: "edit-copy"
            Accessible.name: qsTr("Copy secret key")
            onClicked: {
                section.model.copy()
                copied.Accessible.announce(copied.text)
            }
        }
        Button {
            text: qsTr("Hide")
            icon.name: "view-hidden"
            Accessible.name: qsTr("Hide secret key")
            onClicked: {
                section.model.hide()
                show.forceActiveFocus(Qt.OtherFocusReason)
            }
        }
    }

    ErrorDialog {
        model: section.model
    }

    Component.onDestruction: if (section.model) section.model.hide()
}
