import QtQuick

// Once in a window: hands the keyboard on from what is hidden while it has it, such as a button
// that goes as a share ends.
Item {
    id: keeper

    readonly property Item focused: Window.activeFocusItem
    readonly property bool isLost: focused !== null && !focused.visible

    onIsLostChanged: Qt.callLater(handOn)

    function handOn() {
        if (!isLost) return
        const next = focused.nextItemInFocusChain()
        if (next && next !== focused) next.forceActiveFocus(Qt.OtherFocusReason)
    }
}
