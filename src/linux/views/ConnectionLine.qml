import QtQuick
import QtQuick.Controls
import Kannu.Models

// Said in the chat list and in the open chat while no relay can be reached.
Label {
    required property SessionModel session

    visible: session.connection !== null && session.connection.isLost
    text: qsTr("No connection to a relay. Messages do not go out or come in.")
    wrapMode: Text.Wrap
    opacity: 0.7
    font.pointSize: Application.font.pointSize * 0.9
}
