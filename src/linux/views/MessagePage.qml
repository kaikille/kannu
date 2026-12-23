pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A few sentences in the middle of the window, with the buttons that answer them.
Page {
    id: page

    required property list<string> sentences
    property bool isWorking: false
    property bool isAsking: true
    default property alias answers: buttons.data

    focus: true

    ScrolledColumn {
        anchors.fill: parent
        focus: true
        margin: 24
        maximumWidth: 480
        isCentered: true
        rowSpacing: 12

        BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            visible: page.isWorking
            running: visible
        }
        Label {
            Layout.fillWidth: true
            text: page.title
            font.bold: true
            font.pointSize: Application.font.pointSize * 1.4
            horizontalAlignment: page.isWorking ? Text.AlignHCenter : Text.AlignLeft
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.sentences

            delegate: Label {
                required property string modelData

                Layout.fillWidth: true
                text: modelData
                textFormat: Text.PlainText
                horizontalAlignment: page.isWorking ? Text.AlignHCenter : Text.AlignLeft
                wrapMode: Text.Wrap
            }
        }
        Flow {
            id: buttons

            Layout.fillWidth: !page.isWorking
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            visible: page.isAsking
            spacing: 8
        }
    }

    // It takes the place of whatever a screen reader was on.
    Component.onCompleted: {
        page.Accessible.announce([title].concat(sentences).join(" "))
        isAnnounced = true
    }
    onSentencesChanged: if (isAnnounced) page.Accessible.announce(sentences.join(" "))

    property bool isAnnounced: false
}
