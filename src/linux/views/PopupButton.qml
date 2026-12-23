import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A tool button that opens choices beside it, at whichever end of the window it stands.
ToolButton {
    id: button

    default property alias choices: column.data
    property string hint: text
    readonly property bool isOpen: popup.visible
    readonly property real windowWidth: Window.width
    readonly property real windowHeight: Window.height

    display: AbstractButton.IconOnly
    down: pressed || popup.visible
    onClicked: {
        if (popup.visible) {
            popup.close()
            return
        }
        popup.buttonTop = mapToItem(null, 0, 0).y
        popup.open()
    }

    ToolTip {
        id: tip

        visible: button.hovered && !popup.visible
        width: Math.min(implicitWidth, 300)
        text: button.hint
        contentItem: Label {
            text: tip.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    Popup {
        id: popup

        property real buttonTop: 0
        readonly property bool opensUp: buttonTop > button.windowHeight / 2
        readonly property real space: opensUp
            ? buttonTop : button.windowHeight - buttonTop - button.height

        // Bound, since the height is known only after the first layout, and never over the button,
        // whose second click would land on a choice.
        y: opensUp ? -height : button.height
        // Keeps it inside the window.
        margins: 8
        padding: 12
        width: Math.min(340, button.windowWidth - 16)
        height: Math.min(implicitHeight, space - 8)
        // Without it the keyboard stays with what is behind the popup.
        focus: true
        // A press on the button is left to its click, which closes the popup.
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

        contentItem: ScrollView {
            id: scroll

            contentWidth: availableWidth

            ColumnLayout {
                id: column

                width: scroll.availableWidth
                spacing: 12
            }
        }
    }
}
