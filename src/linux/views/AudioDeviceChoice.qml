import QtQuick

// One choice among the system's microphones or its speakers.
ChoiceList {
    // {id, name, isMissing} each, the system's default with an empty id.
    required property var devices

    options: devices.map(device => ({
        value: device.id,
        name: Texts.audioDevice(device),
        isEnabled: !device.isMissing
    }))
}
