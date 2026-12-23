import QtQuick
import QtQuick.Controls
import Kannu.Models

// Says that the system's default stands in for a picked device that is gone.
Label {
    required property AudioDevicesModel devices

    visible: text !== ""
    text: devices ? Texts.missingDevices(devices.missingMicrophone, devices.missingSpeaker) : ""
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
    font.pointSize: Application.font.pointSize * 0.9
}
