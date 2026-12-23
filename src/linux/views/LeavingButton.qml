pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// A button whose action leaves the guest room the device is in. It asks first when that ends the
// room.
Button {
    id: button

    // Null without guest rooms.
    required property GuestRoomsModel guests
    // What the question's own button says, with all that follows.
    required property string ending
    readonly property bool endsRoom: guests !== null && guests.leavingEndsRoom

    signal confirmed()

    onClicked: {
        if (endsRoom)
            question.open()
        else
            confirmed()
    }
    // As when another member of the group joins.
    onEndsRoomChanged: if (!endsRoom) question.close()
    // As when the account is removed from the group it was to join a room in.
    onEnabledChanged: if (!enabled) question.close()

    Dialog {
        id: question

        property bool isConfirmed: false

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 48 : 360, 440)
        modal: true
        focus: true
        title: qsTr("End the guest room?")
        onAboutToShow: {
            isConfirmed = false
            // The question remembers the button that closed it last.
            cancel.focus = true
        }
        onClosed: if (isConfirmed) button.confirmed()

        contentItem: ColumnLayout {
            spacing: 16

            Label {
                Layout.fillWidth: true
                text: qsTr("Kannu sees no other member of the group in the guest room you are in. Leaving ends it: its guests are put out and its link stops working.")
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight

                Button {
                    id: cancel

                    focus: true
                    text: qsTr("Cancel")
                    onClicked: question.close()
                }
                Button {
                    text: button.ending
                    onClicked: {
                        question.isConfirmed = true
                        question.close()
                    }
                }
            }
        }
    }
}
