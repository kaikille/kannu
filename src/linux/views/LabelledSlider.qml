import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A slider with what it stands at beside it. picked comes as the person moves it.
RowLayout {
    id: row

    // For a screen reader.
    required property string name
    required property real chosen
    // The words for a value.
    required property var label
    property alias from: slider.from
    property alias to: slider.to
    property alias stepSize: slider.stepSize
    readonly property real sliderWidth: slider.width
    // How far the ends of its scale are from its own.
    readonly property real inset: slider.leftPadding + (slider.handle?.width ?? 0) / 2

    signal picked(real value)

    function takeKeyboard(reason) {
        slider.forceActiveFocus(reason)
    }

    Slider {
        id: slider

        Layout.fillWidth: true
        stepSize: 1
        snapMode: Slider.SnapAlways
        Accessible.name: row.name
        onMoved: row.picked(Math.round(value))

        Binding on value {
            when: !slider.pressed
            value: row.chosen
            restoreMode: Binding.RestoreNone
        }
    }
    Label {
        Layout.minimumWidth: Math.max(first.width, last.width)
        text: row.label(Math.round(slider.value))
        horizontalAlignment: Text.AlignRight

        TextMetrics {
            id: first

            text: row.label(slider.from)
        }
        TextMetrics {
            id: last

            text: row.label(slider.to)
        }
    }
}
