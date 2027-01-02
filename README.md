<p align="center">
  <img src="src/assets/screenshot.png" width="838" alt="Kannu in a browser: a chat called Voice with three people in its voice room, each in a tile with their name, and the buttons to mute, deafen and leave under them">
</p>

Kannu is everything with your friends, in one app. Chat and groups run on
[Marmot](https://github.com/marmot-protocol/marmot), and calls go
[device to device](src/docs/design.md#relays-and-direct-connections) on WebRTC, all encrypted end
to end.

| Platform | Built with | State |
| --- | --- | --- |
| Linux | C++, Qt 6 and QML | chat, the voice room and screen sharing |
| Mac and iPhone | Swift and SwiftUI | chat, the voice room and screen sharing from the Mac |
| Windows | C++ and WinUI 3 | chat, the voice room and screen sharing, tried in a virtual machine: [test installer](https://github.com/kaikille/kannu/releases) |
| Web | HTML, CSS and JavaScript | chat and the voice room, at [https://kannu.taitoakaikille.fi](https://kannu.taitoakaikille.fi) |
| Android | Kotlin and Compose | chat, the voice room and watching a shared screen, tried in an emulator |

[Design](src/docs/design.md) and [its web pages](https://kaikille.github.io/kannu/specs/),
[building](src/CLAUDE.md#layout), [setup](src/docs/development.md) and
[installing](src/installing.md). Code AGPL-3.0-or-later with exceptions for
[app stores](LICENSE-APP-STORE-EXCEPTION) and
[Microsoft's libraries](LICENSE-WINDOWS-EXCEPTION), the rest CC BY-SA 4.0.
