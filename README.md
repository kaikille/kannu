<p align="center">
  <img src="src/assets/readme-banner.png" width="600" alt="kannu: everything with your friends, in one app, with encrypted chat, a voice room, screen sharing and guest rooms">
</p>

Chat and groups run on [Marmot](https://github.com/marmot-protocol/marmot), calls go
[device to device](src/docs/design.md#relays-and-direct-connections) on WebRTC, encrypted end to
end. People outside the group join a guest room's call from the guests' page,
[https://kaikille.github.io/kannu/](https://kaikille.github.io/kannu/).

| Platform | Built with | State |
| --- | --- | --- |
| Linux | C++, Qt 6 and QML | chat, the voice room, screen sharing, guest rooms and the map of who shares their location |
| Mac and iPhone | Swift and SwiftUI | chat, the voice room, screen sharing from the Mac, guest rooms and the map of who shares their location, shared from the iPhone. Sharing was tried from an iPhone to the Mac, and not yet while Kannu is closed |
| Windows | C++ and WinUI 3 | chat, the voice room, screen sharing and guest rooms, tried in a virtual machine: [test installer](https://github.com/kaikille/kannu/releases) |
| Android | Kotlin and Compose | chat, the voice room and watching a shared screen, tried in an emulator |

[Design](src/docs/design.md) and [its web pages](https://kaikille.github.io/kannu/specs/),
[building](src/CLAUDE.md#layout), [setup](src/docs/development.md) and
[installing](src/installing.md). Code AGPL-3.0-or-later with exceptions for
[app stores](LICENSE-APP-STORE-EXCEPTION) and
[Microsoft's libraries](LICENSE-WINDOWS-EXCEPTION), the rest CC BY-SA 4.0.
