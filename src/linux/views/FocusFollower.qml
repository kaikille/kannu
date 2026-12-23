import QtQuick

// Scrolls a view to whatever in content gets the keyboard.
Item {
    id: follower

    required property Flickable view
    required property Item content
    // Whether a view with a follower of its own can be in this one. That one scrolls first.
    property bool isOuter: false
    readonly property Item focused: Window.activeFocusItem

    function follow() {
        let within = focused
        while (within && within !== content) within = within.parent
        if (!within) return
        const top = focused.mapToItem(view.contentItem, 0, 0).y
        const wanted = Math.min(top, Math.max(view.contentY, top + focused.height - view.height))
        view.contentY = Math.max(0, Math.min(wanted, view.contentHeight - view.height))
    }

    onFocusedChanged: isOuter ? Qt.callLater(follow) : follow()

    // What has the keyboard moves as rows above it come and go.
    Connections {
        target: follower.view
        function onContentHeightChanged() { Qt.callLater(follower.follow) }
        function onHeightChanged() { Qt.callLater(follower.follow) }
    }
}
