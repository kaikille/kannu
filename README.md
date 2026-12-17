<p align="center">
  <img src="src/assets/readme-banner.png" width="600" alt="kannu: one private space for a small group, with encrypted chat, a voice room, screen sharing and a live map">
</p>

Chat and groups run on [Marmot](https://github.com/marmot-protocol/marmot), calls go device to
device on WebRTC, encrypted end to end. People outside the group join a guest room's call from
the guests' page, [https://kaikille.github.io/kannu/](https://kaikille.github.io/kannu/).

| Platform | Built with | State |
| --- | --- | --- |
| Linux | C++, Qt 6 and QML | chat, the voice room, screen sharing and guest rooms |
| Mac and iPhone | Swift and SwiftUI | chat, the voice room, screen sharing from the Mac and guest rooms |
| Windows | C++ and WinUI 3 | chat and the voice room, built but not started yet |
| Android | Kotlin and Compose | not started |

[Design](src/docs/design.md), [what goes through relays and what goes device to
device](src/docs/design.md#relays-and-direct-connections), [building](src/CLAUDE.md), [setup](src/docs/development.md) and
[installing](src/installing.md). Code AGPL-3.0-or-later with an
[app store exception](LICENSE-APP-STORE-EXCEPTION), the rest CC BY-SA 4.0.
