pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The people in a group's voice room, a line each, under the group in the list of chats. In the room
// this device is in, with what they do there.
ColumnLayout {
    id: people

    required property VoiceRoomModel voice
    required property string groupId
    // On the row of the open chat, whose colour leaves dimmed text hard to read.
    property bool isHighlighted: false
    readonly property bool isHere: voice.joinedGroupId === groupId
    readonly property var seen: voice.seen[groupId] ?? []
    readonly property int indent: 12
    readonly property bool isEmpty: !isHere && seen.length === 0
    // For a screen reader, which reads a row of the list by one name.
    readonly property string spoken: isEmpty ? "" : isHere ? Texts.inTheRoomWithYou(voice.others)
                                                           : Texts.inTheRoom(seen)

    spacing: 0

    component Person: RowLayout {
        id: person

        required property string text
        property bool isSpeaking: false
        property bool isMuted: false
        property bool isDeafened: false

        Layout.fillWidth: true
        Layout.leftMargin: people.indent

        Label {
            Layout.fillWidth: true
            Layout.maximumWidth: Math.ceil(implicitWidth)
            text: person.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pointSize: Application.font.pointSize * 0.9
        }
        SpeakingMark {
            Layout.fillWidth: true
            isSpeaking: person.isSpeaking
        }
        Label {
            visible: text !== ""
            text: person.isDeafened ? qsTr("Deafened") : person.isMuted ? qsTr("Muted") : ""
            opacity: people.isHighlighted ? 1 : 0.7
            font.pointSize: Application.font.pointSize * 0.85
        }
    }

    Loader {
        Layout.fillWidth: true
        Layout.leftMargin: people.indent
        active: people.isHere
        visible: active

        sourceComponent: Person {
            text: qsTr("You")
            isSpeaking: people.voice.isSpeaking
            isMuted: people.voice.isMuted
            isDeafened: people.voice.isDeafened
        }
    }
    Repeater {
        model: people.isHere ? people.voice.participants : null

        delegate: Person {
            required property string name
            required property bool isOwnAccount
            required isSpeaking
            required isMuted
            required isDeafened

            text: Texts.participant(name, isOwnAccount)
        }
    }
    Repeater {
        model: people.isHere ? [] : people.seen

        delegate: Person {
            required property var modelData

            text: Texts.participant(modelData.name, modelData.isOwnAccount)
        }
    }
}
