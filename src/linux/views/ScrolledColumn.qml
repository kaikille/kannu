import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A column that scrolls where its place is too low for it: to what gets the keyboard, and with the
// arrow keys that no item in it takes.
ScrollView {
    id: scroll

    default property alias items: column.data
    property alias rowSpacing: column.spacing
    property real margin: 16
    property real maximumWidth: Infinity
    property bool isCentered: false

    contentWidth: availableWidth
    contentHeight: column.implicitHeight + 2 * margin

    function step(direction) {
        const view = contentItem as Flickable
        view.contentY = Math.max(0, Math.min(view.contentHeight - view.height,
                                             view.contentY + direction * view.height / 4))
    }

    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)

    ColumnLayout {
        id: column

        x: (scroll.availableWidth - width) / 2
        y: scroll.isCentered ? Math.max(scroll.margin, (scroll.availableHeight - implicitHeight) / 2)
                             : scroll.margin
        width: Math.min(scroll.availableWidth - 2 * scroll.margin, scroll.maximumWidth)
    }
    FocusFollower {
        view: scroll.contentItem as Flickable
        content: column
    }
}
