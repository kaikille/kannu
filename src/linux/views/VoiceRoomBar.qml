pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Kannu.Models

// The group's voice room, above its messages.
ToolBar {
    id: bar

    required property VoiceRoomModel voice
    required property string groupId
    required property bool canJoinRoom
    // The guest rooms, whose room joining this one leaves. Null without them.
    property GuestRoomsModel guests: null
    property AudioDevicesModel devices: null
    // The volumes and push to talk. Null without them.
    property CallChoicesModel choices: null
    readonly property bool isHere: voice.joinedGroupId === groupId
    // Whether this device is in no room at all. In one, the room's own controls have the buttons.
    readonly property bool isOut: voice.joinedGroupId === "" && (guests?.joinedGroupId ?? "") === ""
    readonly property var seen: voice.seen[groupId] ?? []

    position: ToolBar.Header
    // The desktop style gives a tool bar room for a 40 px row; this one is as tall as its lines.
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    padding: 8
    leftPadding: 12
    rightPadding: 12

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 4

        TitleRow {
            Layout.fillWidth: true
            heading: title
            actions: buttons

            Label {
                id: title

                Layout.fillWidth: true
                text: qsTr("Voice room")
                font.bold: true
            }
            RowLayout {
                id: buttons

                Layout.alignment: Qt.AlignRight

                VoiceRoomControls {
                    visible: bar.isHere
                    voice: bar.voice
                    devices: bar.devices
                    choices: bar.choices
                }
                MuteButton {
                    visible: bar.isOut
                    isMuted: bar.voice.isMuted
                    isDeafened: bar.voice.isDeafened
                    talking: Kannu.Talking.Open
                    onPicked: muted => bar.voice.setMuted(muted)
                }
                DeafenButton {
                    visible: bar.isOut
                    isDeafened: bar.voice.isDeafened
                    onPicked: deafened => bar.voice.setDeafened(deafened)
                }
                Loader {
                    active: bar.isOut && bar.devices !== null
                    visible: active

                    sourceComponent: AudioDevicesButton {
                        devices: bar.devices
                        choices: bar.choices
                    }
                }
                LeavingButton {
                    visible: !bar.isHere
                    guests: bar.guests
                    ending: qsTr("End the room and join")
                    text: qsTr("Join")
                    icon.name: "call-start"
                    highlighted: true
                    enabled: bar.canJoinRoom && !bar.voice.isOpeningRoom
                    onConfirmed: bar.voice.join(bar.groupId)
                }
            }
        }

        Loader {
            Layout.fillWidth: true
            active: bar.isHere && bar.devices !== null
            visible: ((item as MissingDevices)?.text ?? "") !== ""

            sourceComponent: MissingDevices {
                devices: bar.devices
            }
        }
        Loader {
            Layout.fillWidth: true
            active: bar.isHere && bar.choices !== null && bar.choices.isPushToTalk
            visible: active

            sourceComponent: TalkingLine {
                choices: bar.choices
                talking: bar.voice.talking
                isMuted: bar.voice.isMuted
                isDeafened: bar.voice.isDeafened
            }
        }
        Label {
            visible: bar.isHere && bar.voice.participants.count === 0
            text: qsTr("Nobody else is here yet.")
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        PeopleList {
            Layout.fillWidth: true
            visible: bar.isHere && bar.voice.participants.count > 0
            people: bar.isHere ? bar.voice.participants : null

            row: RowLayout {
                id: participant

                required property string accountId
                required property string sessionId
                required property string name
                required property bool isOwnAccount
                required property int link
                required property bool isSharingScreen
                required property bool isWatched
                required property bool isConnectingAgain
                required property bool isSpeaking
                required property bool isMuted
                required property bool isDeafened
                required property int volume
                readonly property bool hasFailed: link === Kannu.LinkState.Failed
                                                  && !isConnectingAgain

                Layout.fillWidth: true

                Label {
                    id: name

                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.ceil(implicitWidth)
                    text: Texts.participant(participant.name, participant.isOwnAccount)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                SpeakingMark {
                    Layout.fillWidth: true
                    isSpeaking: participant.isSpeaking
                }
                Button {
                    visible: participant.isSharingScreen || participant.isWatched
                    text: participant.isWatched ? qsTr("Stop watching") : qsTr("Watch screen")
                    Accessible.name: (participant.isWatched ? qsTr("Stop watching the screen of %1")
                                                            : qsTr("Watch the screen of %1"))
                                     .arg(name.text)
                    onClicked: {
                        if (participant.isWatched)
                            bar.voice.stopWatching()
                        else
                            bar.voice.watchScreen(participant.accountId, participant.sessionId)
                    }
                }
                Label {
                    text: Texts.link(participant.link, participant.isConnectingAgain,
                                     participant.isMuted, participant.isDeafened)
                    color: participant.hasFailed ? "#da4453" : name.color
                    opacity: participant.hasFailed ? 1 : 0.6
                    font.pointSize: Application.font.pointSize * 0.9
                }
                VolumeControl {
                    visible: bar.choices !== null
                    person: name.text
                    volume: participant.volume
                    onPicked: percent => bar.choices.setVolume(participant.accountId, percent)
                }
            }
        }
        Loader {
            Layout.fillWidth: true
            active: bar.isHere && bar.voice.isWatching
                    && bar.voice.screenPlace !== Kannu.ScreenPlace.Room
            visible: active

            sourceComponent: RowLayout {
                Label {
                    Layout.fillWidth: true
                    text: (bar.voice.screenPlace === Kannu.ScreenPlace.FullScreen
                           ? qsTr("The screen of %1 is shown on the full screen.")
                           : qsTr("The screen of %1 is shown in its own window."))
                          .arg(Texts.participant(bar.voice.watchedParticipant.name,
                                                 bar.voice.watchedParticipant.isOwnAccount))
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    opacity: 0.6
                    font.pointSize: Application.font.pointSize * 0.9
                }
                Button {
                    text: qsTr("Show it here")
                    onClicked: bar.voice.showScreenInRoom()
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !bar.isHere && bar.seen.length > 0
            text: Texts.inTheRoom(bar.seen)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Label {
            Layout.fillWidth: true
            visible: !bar.isHere && bar.voice.joinedGroupId !== ""
            text: qsTr("Joining here leaves the voice room you are in.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
        Label {
            Layout.fillWidth: true
            visible: !bar.isHere && bar.guests !== null && bar.guests.joinedGroupId !== ""
            text: qsTr("Joining here leaves the guest room you are in.")
            wrapMode: Text.Wrap
            opacity: 0.6
            font.pointSize: Application.font.pointSize * 0.9
        }
    }
}
