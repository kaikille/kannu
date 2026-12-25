import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// How loud one person is heard here, with a number once it is not 100, and the button that opens
// the slider for it.
RowLayout {
    id: control

    required property string person
    required property int volume

    signal picked(int percent)

    Label {
        visible: control.volume !== 100
        text: qsTr("%1 %").arg(control.volume)
        opacity: 0.6
        font.pointSize: Application.font.pointSize * 0.9
        // The button says it with the name.
        Accessible.ignored: true
    }
    PopupButton {
        text: qsTr("Volume of %1").arg(control.person)
        icon.name: control.volume === 0 ? "audio-volume-muted"
                 : control.volume < 100 ? "audio-volume-low"
                 : control.volume === 100 ? "audio-volume-medium" : "audio-volume-high"
        // The name goes in last, since it may hold a marker itself.
        Accessible.name: qsTr("Volume of %2: %1 %").arg(control.volume).arg(control.person)

        Label {
            Layout.fillWidth: true
            text: qsTr("Volume of %1").arg(control.person)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.bold: true
        }
        RowLayout {
            Slider {
                id: slider

                Layout.fillWidth: true
                to: 200
                stepSize: 5
                snapMode: Slider.SnapAlways
                Accessible.name: qsTr("Volume of %1").arg(control.person)
                onMoved: control.picked(Math.round(value))

                Binding on value {
                    when: !slider.pressed
                    value: control.volume
                    restoreMode: Binding.RestoreNone
                }
            }
            Label {
                Layout.minimumWidth: widest.width
                text: qsTr("%1 %").arg(Math.round(slider.value))
                horizontalAlignment: Text.AlignRight

                TextMetrics {
                    id: widest

                    text: qsTr("%1 %").arg(200)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Only you hear the difference.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Button {
            text: qsTr("Back to 100 %")
            enabled: control.volume !== 100
            onClicked: {
                // It takes no keyboard itself once the volume is 100.
                slider.forceActiveFocus(focusReason)
                control.picked(100)
            }
        }
    }
}
