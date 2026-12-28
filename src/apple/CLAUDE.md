# The Mac and iPhone app

The Swift and SwiftUI app for Mac and iPhone. The rules and specs that every app shares are in
[src/CLAUDE.md](../CLAUDE.md).

## Layout

- `project.yml`: the XcodeGen spec. `Kannu.xcodeproj` is generated from it, git-ignored and
  never edited.
- `Kannu/`: the app target, SwiftUI views only, one set for both platforms. Every text a person
  reads is in `Localizable.xcstrings`, and the texts of the system's permission questions in
  `InfoPlist.xcstrings`. `Kannu-macOS.entitlements` is the Mac sandbox, `Kannu-iOS.plist` the
  Info.plist keys Xcode cannot generate from `project.yml`. Of the live map, `LiveMapButton.swift`
  opens it, `PeopleMap.swift` is the map with the people on it and `MapCanvas.swift` the ground, the
  one file that imports MapLibre. Around them stand `LiveMapView.swift` and `SharingViews.swift` on
  the iPhone and `LiveMapPanel.swift` on the Mac. `MapStyles/` holds the map's two styles and the
  licences to name with them. `PrivacyInfo.xcprivacy` names each API the app uses that Apple wants a
  reason for, such as `UserDefaults`: one more goes in there with the code that uses it.
- `KannuCore/`: a local Swift package with everything that is not a view. `Client/` holds
  `KannuClient`, the one object that talks to MarmotKit, behind the `ChatService` protocol;
  `Calls/` the voice room's events, `WebRTCCallEngine`, the one file that imports WebRTC,
  behind the `CallEngine` protocol, and `SystemScreenSource`, the Mac's screen capture, behind
  `ScreenSource`, `TalkGate` and `SpeechFinder`, which decide what of the microphone goes out,
  `CallSound`, what both rooms' engines read of the person's choices, `Chimes`, the sounds of a call
  and when each comes, `SystemAudioDevices` behind
  `AudioDeviceSource` and `SystemTalkKeySource` behind `TalkKeySource`; `GuestRooms/` a guest room's code, keys and events, `GuestRoomCrypto`, the
  one file that imports secp256k1, and `RelayGuestRoomTransport`, which talks to the room's
  relays, behind `GuestRoomTransport`; `LiveMap/` the live map's events, `LocationShares` with its rules,
  `RelayPositionTransport` behind `PositionTransport`, `PositionSender`, which decides when a position
  goes, and `SystemPhoneLocation`, the one file that imports Core Location, behind `PhoneLocation`;
  `Models/` what the views show; `ViewModels/` one model
  per screen, `VoiceRoomModel` with the room's rules among them, `GuestRoomModel` with a guest
  room's rules, `GuestRoomsModel` with what a group knows of its guest room and `CallChoicesModel`
  with the person's choices for the sound of calls. Its tests need
  no host app and open no window.
- `KannuCore/Sources/KannuPeer/`: `kannu-peer`, one person in a call without a window, for
  [src/call-lab](../call-lab/CLAUDE.md). `KannuCore/Sources/KannuTesting/` holds the
  `MemorySecretStore` that it shares with the tests. Neither is a part of the app.
- `KannuCore/Sources/KannuMapLibre/`: a product that hands the app MapLibre, one archive for the
  iPhone and one for the Mac. Only the app links it, so no test loads MapLibre.
- `KannuCore/Sources/MarmotKit/`: MarmotKit's generated Swift, its privacy manifest and MDK's
  MIT licence, copied from a MarmotKit release. Never edited by hand: `scripts/sync-marmotkit.sh`
  replaces them.
- `KannuCore/Sources/SpeechDetector/`: WebRTC's own speech detector, which `SpeechFinder` asks. In
  `webrtc/` are WebRTC's files with their licences, never edited by hand:
  `scripts/sync-speech-detector.sh` replaces them. Kannu's own are `SpeechDetector.cc`, the way to
  it from Swift, and `stand-ins/`, for the few headers of Abseil and WebRTC that would bring in much
  more.
- `scripts/`: `draw-icon.swift` draws the app icon, `sync-marmotkit.sh` moves to another
  MarmotKit release, `make-map-styles.sh` makes the map's styles from OpenFreeMap's,
  `sync-speech-detector.sh` copies WebRTC's speech detector.
  `mend-maplibre.sh` is a step of every Mac build, since MapLibre's release does not start there as
  it is: "MapLibre on the Mac" in `src/docs/map.md`. XcodeGen copies it into the project, so
  generate the project again after an edit of it.

## Building and testing

What a person sets up once, signing above all, is in
[src/docs/development.md](../docs/development.md). The commands below need none of it. All run from
the repository root.

Generate the project after cloning and after every edit to `src/apple/project.yml`:

```bash
xcodegen generate --spec src/apple/project.yml
```

Build the Mac app, unsigned:

```bash
set -o pipefail && xcodebuild -project src/apple/Kannu.xcodeproj \
  -scheme Kannu-macOS -destination 'platform=macOS,arch=arm64' \
  -derivedDataPath src/apple/build CODE_SIGNING_ALLOWED=NO build | xcbeautify
```

Build the Mac app signed and install it. `src/apple/.team-id` comes from
`src/docs/development.md`. Quit a running Kannu first:

```bash
set -o pipefail && xcodebuild -project src/apple/Kannu.xcodeproj \
  -scheme Kannu-macOS -destination 'platform=macOS,arch=arm64' \
  -derivedDataPath src/apple/build -allowProvisioningUpdates \
  DEVELOPMENT_TEAM="$(cat src/apple/.team-id)" build | xcbeautify
```

```bash
ditto src/apple/build/Build/Products/Debug/Kannu.app /Applications/Kannu.app
```

Build the iPhone app signed and install it on the iPhone in `src/apple/.device-id`.
`src/apple/.asc-key` names the team's App Store Connect key file on its first line and the issuer
id on its second:

```bash
p8="$(sed -n 1p src/apple/.asc-key)" && p8="${p8/#\~/$HOME}" && \
  set -o pipefail && \
  xcodebuild -project src/apple/Kannu.xcodeproj -scheme Kannu-iOS \
  -destination "platform=iOS,id=$(cat src/apple/.device-id)" \
  -derivedDataPath src/apple/build -allowProvisioningUpdates \
  -authenticationKeyPath "$p8" \
  -authenticationKeyID "$(basename "$p8" .p8 | sed 's/^AuthKey_//')" \
  -authenticationKeyIssuerID "$(sed -n 2p src/apple/.asc-key)" \
  DEVELOPMENT_TEAM="$(cat src/apple/.team-id)" build | xcbeautify
```

```bash
xcrun devicectl device install app --device "$(cat src/apple/.device-id)" \
  src/apple/build/Build/Products/Debug-iphoneos/Kannu.app
```

Build the iPhone app for the simulator:

```bash
set -o pipefail && xcodebuild -project src/apple/Kannu.xcodeproj \
  -scheme Kannu-iOS -destination 'generic/platform=iOS Simulator' \
  -derivedDataPath src/apple/build CODE_SIGNING_ALLOWED=NO ARCHS=arm64 build | \
  xcbeautify
```

That build shows that the app compiles, but it cannot hold an account: unsigned, it has no
keychain, and creating a key fails with "A required entitlement is not present". To use the app in
the simulator, build it signed to run locally, which needs no account and no profile, for one that
`xcrun simctl list devices available` lists:

```bash
set -o pipefail && xcodebuild -project src/apple/Kannu.xcodeproj \
  -scheme Kannu-iOS -destination 'platform=iOS Simulator,name=iPhone 17' \
  -derivedDataPath src/apple/build \
  DEVELOPMENT_TEAM="$(cat src/apple/.team-id)" build | xcbeautify
```

Unit tests, the verify command. They run on the Mac, use no network and no keychain:

```bash
swift test --package-path src/apple/KannuCore
```

The same tests on the iPhone simulator. The simulator boots without a window and shuts down after:

```bash
set -o pipefail && xcodebuild -project src/apple/Kannu.xcodeproj \
  -scheme Kannu-iOS -destination 'platform=iOS Simulator,name=iPhone 17' \
  -derivedDataPath src/apple/build CODE_SIGNING_ALLOWED=NO test | xcbeautify
```

The relay tests create throwaway accounts on the public relays in
`KannuConfiguration.defaultRelays`, chat between two of them, link the two in the group's voice
room and sign one in a second time. Two more link a host and a guest in a guest room, and two
members in a guest room their group was told of; with no `KANNU_TEST_RELAYS` those send the
room's events to `KannuConfiguration.defaultGuestRelays`. Three more join one group and its voice
room, and one of them is removed from the group. They run only with `KANNU_RELAY_TESTS=1`:

```bash
KANNU_RELAY_TESTS=1 swift test --package-path src/apple/KannuCore \
  --filter RelayIntegrationTests
```

A relay joins `defaultRelays` only after this test passed on it alone: most public relays do not
carry an invitation, and `src/docs/design.md` lists the ones tried. To try relays, name them in
`KANNU_TEST_RELAYS`, separated by commas:

```bash
KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=wss://relay.primal.net \
  swift test --package-path src/apple/KannuCore \
  --filter RelayIntegrationTests/twoAccountsChatInAGroup
```

The same tests run against a relay on the Mac itself, which no public relay's slow day stops:
nostr-rs-relay in a Docker container, reachable only from the Mac. Create it once:

```bash
docker run -d --name kannu-test-relay -p 127.0.0.1:7777:8080 \
  scsibug/nostr-rs-relay
```

Start it and run the tests. MarmotKit takes `ws://` only at 127.0.0.1 or localhost, where the
tests set `KannuConfiguration.allowsLoopbackRelays`; `src/docs/design.md` has the rule:

```bash
docker start kannu-test-relay && sleep 4 && \
  KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  swift test --package-path src/apple/KannuCore \
  --filter RelayIntegrationTests
```

`ChatRelayTests` test the chat against such a relay and send hundreds of events, so they are skipped
unless `KANNU_TEST_RELAYS` names relays on this device alone:

```bash
KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  swift test --package-path src/apple/KannuCore --filter ChatRelayTests
```

The live map's relay test does not run on that relay, which leaves some of Marmot's requests without
an answer, so that no location share starts. It needs strfry, the program of Kannu's real relays. A
share goes from one throwaway account to another, with a place nobody is at:

```bash
docker run -d --rm --init --name kannu-test-strfry \
  -p 127.0.0.1:7781:7777 --tmpfs /app/strfry-db \
  -v "$PWD/src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" \
  dockurr/strfry:1.1.3 && sleep 4 && \
  KANNU_MAP_TESTS=1 KANNU_RELAY_TESTS=1 \
  KANNU_TEST_RELAYS=ws://127.0.0.1:7781 \
  swift test --package-path src/apple/KannuCore \
  --filter RelayIntegrationTests/aShareReachesTheOtherMemberAndEnds
```

Remove it afterwards:

```bash
docker rm -f kannu-test-strfry
```

Started with `-KannuTestRelay`, a debug build of either app uses only the relay named there, and
keeps the accounts it makes there apart from the app's normal ones. In a booted simulator:

```bash
xcrun simctl launch booted app.kannu.ios -KannuTestRelay ws://127.0.0.1:7777
```

The Mac app the same way. It opens a window:

```bash
open -n /Applications/Kannu.app --args -KannuTestRelay ws://127.0.0.1:7777
```

A voice room with the simulator's app needs macOS's microphone question for the simulator
answered first. Left unanswered, the simulator's app is ended 10 seconds after it joins, which
puts a crash report on the screen. In a test that shares the screen, choose Kannu's own window
with the picker's button for it right after the picker comes up: on 2026-12-10 the picker closed
with the whole display chosen 8 seconds after it came up, though nobody clicked.

The relay tests run on a simulator too, which gets its environment through `TEST_RUNNER_`:

```bash
set -o pipefail && TEST_RUNNER_KANNU_RELAY_TESTS=1 \
  TEST_RUNNER_KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  xcodebuild -project src/apple/Kannu.xcodeproj -scheme Kannu-iOS \
  -destination 'platform=iOS Simulator,name=iPhone 17' \
  -derivedDataPath src/apple/build CODE_SIGNING_ALLOWED=NO test \
  -only-testing:KannuCoreTests/RelayIntegrationTests | xcbeautify
```

Stop the relay afterwards:

```bash
docker stop kannu-test-relay
```

- Always pass `-derivedDataPath src/apple/build`, so the paths below stay valid.
- A debug build logs what its voice room sent, received and dropped, what MarmotKit answered
  each send, and each group's joins, epoch changes and faults, through `CallLog`. On the Mac
  the lines are in the system log:

  ```bash
  /usr/bin/log show --last 10m --predicate 'subsystem == "app.kannu"' \
    --style compact
  ```

  On the iPhone they are in a file, fetched while the phone is unlocked:

  ```bash
  xcrun devicectl device copy from --device "$(cat src/apple/.device-id)" \
    --domain-type appDataContainer --domain-identifier app.kannu.ios \
    --source Library/Caches/voice.log --destination src/apple/build/voice.log
  ```
- The simulator and the Mac do not show every fault of an iPhone: the storage root under `/var`,
  a link there, failed only on the phone. A change to where the app keeps its files, to the
  keychain or to signing is checked on the iPhone before it is called working.
- Never launch the app or run its tests in a way that opens a window. View models are tested in
  `KannuCore` against `FakeChatService`; a view holds no logic worth a test.
- Every test passes `KannuClient` a `MemorySecretStore`. Without one MarmotKit uses the keychain,
  and on the Mac that puts a password dialog on the screen for an unsigned build.
- Every test passes `WebRTCCallEngine` the options `audio: .silent`, `loopbackOnly: true`, no
  STUN server and as `screen` nil or a `GeneratedScreenSource`, as `WebRTCCallEngineTests.options`
  does. A test that needs sound gives `audio: .made`, which fills in the microphone's. Two engines
  that stand for two devices need a `CallSound` each, which those options make anew every time. With
  the default options a test opens the microphone, which asks for permission where
  none is given yet, tells a STUN server the machine's address, and on the Mac brings up the
  system's screen sharing picker.
- The first resolve after a clone, and again the first Xcode build, downloads the WebRTC
  framework: 687 MB each, 2.1 GB unpacked, into `src/apple/KannuCore/.build` and
  `src/apple/build`. MapLibre's two archives are 281 MB more.
- After a change to a text in a view, build the Mac app and the iPhone app for the simulator, then
  bring the string catalog up to date from both, since it loses the texts of a build left out:

  ```bash
  xcrun xcstringstool sync src/apple/Kannu/Localizable.xcstrings --stringsdata \
    src/apple/build/Build/Intermediates.noindex/Kannu.build/Debug/Kannu-macOS.build/Objects-normal/arm64/*.stringsdata \
    src/apple/build/Build/Intermediates.noindex/Kannu.build/Debug-iphonesimulator/Kannu-iOS.build/Objects-normal/arm64/*.stringsdata
  ```

- Text a person reads is written in the views, as a `Text`, a `LocalizedStringKey` or a label, so
  the catalog picks it up. `KannuCore` returns typed values, never sentences.
- The icon is drawn by a script. Change the script, then run it:

  ```bash
  swift src/apple/scripts/draw-icon.swift
  ```

- The README's banner and the social preview card are drawn from the icon by a script too. Run
  it after the icon, the name or the description changes. GitHub shows the card from its own
  copy, uploaded in the repository's settings:

  ```bash
  swift src/assets/make-images.swift
  ```

- MarmotKit's binaries for iPhone and Mac, its generated Swift, its privacy manifest and MDK's
  licence come from one release. Move all five together:

  ```bash
  src/apple/scripts/sync-marmotkit.sh 0.21.0
  ```

  Read MarmotKit's guides at the tag of that release, never on `master`.
- On Mac and iPhone nothing in Kannu links `sqlite3` or a static library that needs it: MarmotKit
  holds an encrypted SQLite under the same names, and a second one can switch the chat database's
  encryption off without an error.
- MapLibre is pinned in `src/apple/KannuCore/Package.swift` by address and checksum, one archive for
  each platform. On the Mac its view differs from the iPhone's, which `MapCanvas.swift` says where
  it matters, so a new release is tried on both.
- WebRTC is pinned in `src/apple/KannuCore/Package.swift` by version and checksum. To move it, take
  both from the `Package.swift` of the new release of `livekit/webrtc-xcframework`. Move the speech
  detector to the commit that release is built from too: the script's first lines say where that
  commit stands, and it goes into the script, which then copies the files:

  ```bash
  src/apple/scripts/sync-speech-detector.sh
  ```

- `swift-secp256k1` is pinned there at exactly 0.25.1, by its tag. It is the package's one
  dependency fetched as source, and `src/apple/KannuCore/Package.resolved` holds its revision.
