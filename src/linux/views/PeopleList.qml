import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The people in a room, a row each: at most four rows and a half high, and scrolled past that, so
// that a full room leaves the messages in view.
Item {
    id: list

    property alias people: rows.model
    property alias row: rows.delegate
    readonly property bool isScrolled: column.implicitHeight > height + 0.5

    implicitHeight: rows.count > 4 ? Math.ceil(column.implicitHeight / rows.count * 4.5)
                                   : column.implicitHeight
    activeFocusOnTab: isScrolled
    Accessible.role: Accessible.List
    Accessible.name: qsTr("People in the room")

    Keys.onPressed: event => {
        const step = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1 : 0
        if (step === 0 || !isScrolled) return
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height,
                                             flick.contentY + step * flick.height / 4))
        event.accepted = true
    }

    FocusFollower {
        id: follower

        view: flick
        content: column
    }
    Flickable {
        id: flick

        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: column.implicitHeight
        ScrollBar.vertical: ScrollBar {
            id: bar

            policy: list.isScrolled ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }

        ColumnLayout {
            id: column

            width: flick.width - (list.isScrolled ? bar.width + 8 : 0)
            spacing: 4

            Repeater {
                id: rows

                // The keyboard goes on from a person who leaves.
                onItemRemoved: (index, item) => {
                    const isTheirs = within => {
                        while (within && within !== item) within = within.parent
                        return within !== null
                    }
                    if (!isTheirs(follower.focused)) return
                    let next = follower.focused
                    do next = next.nextItemInFocusChain()
                    while (next !== follower.focused && isTheirs(next))
                    next.forceActiveFocus(Qt.OtherFocusReason)
                }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: list.activeFocus
        color: "transparent"
        border.width: 1
        border.color: list.palette.highlight
    }
}
