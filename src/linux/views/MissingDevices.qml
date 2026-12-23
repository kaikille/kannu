import QtQuick
import QtQuick.Controls
import Kannu.Models

// Says what a call goes without, and where the system's default stands in for a picked device that
// is gone or does not open.
Label {
    required property AudioDevicesModel devices

    visible: text !== ""
    text: devices ? Texts.replacedDevices(devices) : ""
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
    font.pointSize: Application.font.pointSize * 0.9
}
