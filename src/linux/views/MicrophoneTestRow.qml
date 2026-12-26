import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The test in which a person hears their microphone as the others in a call would.
ColumnLayout {
    id: row

    required property MicrophoneModel microphone
    readonly property bool isRunning: microphone.test !== Kannu.MicrophoneTest.Off

    spacing: 4

    Button {
        text: row.isRunning ? qsTr("Stop the test") : qsTr("Test the microphone")
        icon.name: row.isRunning ? "media-playback-stop" : "audio-input-microphone"
        onClicked: {
            if (row.isRunning)
                row.microphone.stopTest()
            else
                row.microphone.startTest()
        }
    }
    Label {
        id: status

        Layout.fillWidth: true
        // Of two lines, so that nothing moves as the test goes on.
        Layout.preferredHeight: Math.max(implicitHeight, 2 * metrics.lineSpacing)
        text: Texts.microphoneTest(row.microphone)
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pointSize: Application.font.pointSize * 0.9
        Accessible.role: Accessible.StaticText
        Accessible.name: text

        FontMetrics {
            id: metrics

            font: status.font
        }
    }
}
