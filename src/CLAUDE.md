# Kannu

Everything with your friends, in one app: encrypted chat on Marmot, a voice room, screen sharing and
a live map. [src/docs/design.md](docs/design.md) holds every decision with its source, and a decision
changes there first, then in the code. Eight parts of it have files of their own beside it. All of it
is too long to read whole: before any work here, list the headings with `grep -n '^#' src/docs/*.md`,
then read Decisions, Order of work and the sections on the part in hand, its bullets under Open
included. A prompt that hands work here to another session names those sections too, never the whole
file. GitHub shows a Markdown file of 366 KB and not one of 438 KB (2026-12-23), so a file here
stays under 350 KB.

## Working here

Akira decides what Kannu does, and the docs quote their words. What needs a yes first:

| What | Whose yes |
| --- | --- |
| Publishing the guests' page, `src/guest-page/publish.sh`, which changes what every guest gets | Akira's, before each publish |
| Publishing the specs' pages, `src/spec-pages/publish.sh`, which changes what others see | Akira's, before each publish |
| The guests' page test in Chrome, with `KANNU_PAGE_BROWSER` | Akira's, before the run |
| Starting an app, which opens a window and in a voice room the microphone | Only when asked to |
| Giving out a Windows test installer | None once its tests in Windows have passed: Akira, 2026-12-24, "yes always". A trial installer is never given out |

Not decided: whether someone else who runs a session can say yes in Akira's place. Until Akira says
so, the yes is Akira's.

- No test opens a window, the microphone, the machine's keyring or a permission question. The
  sections on each app below say how its tests keep to that.
- A decision is written with who made it and the day. Akira's are quoted as typed, with the question
  they answer. Claude's own say "Claude", and "not put to Akira" where Akira has not seen them. What
  was not tried is said too, as "Not checked" or "Not run".
- What each app has so far is said in two places: in a word in the table of `README.md`, and in full
  where `src/docs/` describes that app or part. Nothing else repeats it, this file included. A mark
  such as "Not built" beside a plan in `src/docs/` goes when the thing is built.
- A statement that stops being true is replaced where it stands, not answered by a newer one further
  down. The same fact often stands in more than one place, so a change that builds, tries, publishes
  or drops something looks for the others before its commit. With the thing's name in place of
  `real picker`:

  ```bash
  grep -rnEi 'real picker' README.md src/CLAUDE.md src/installing.md src/docs | cut -c1-240
  ```

  What a test showed on a day stays as it was, under a heading that says so, such as What the Linux
  tests showed. When a later test shows something else, the rule or table above it changes too.
- Which machine builds what is in [Order of work](docs/design.md#order-of-work).
- A commit's subject says what the change does, as an order: "Keep a guest room's link readable after
  a theme change". The body says why, what was tested and what was not. Then come the prompts that led
  to it, as typed, with the number each has in its session and the question it answers. A reply that
  the prompt needs to make sense follows as `Reply:`, and what is about something else is left out
  with a note in square brackets. The repository is public, so read them for private things first:

  ```
  Prompts behind this commit, as given to Claude Code
  (model claude-opus-5-6, effort xhigh):

  34. (answer to: Shall I fix the slow join to the voice room next?)
  > yes
  ```

## Layout

The root holds only `README.md`, the licences and `.claude/CLAUDE.md`, so GitHub shows the README
first. That file is one line that loads this one: a Claude Code session started at the root would
otherwise have none of this until it reads a file under `src/`. Everything else goes under `src/`,
`.gitignore`, build output and local keys included. Paths here and in the docs are given from the
root.

- `LICENSE`, `LICENSE-APP-STORE-EXCEPTION`, `LICENSE-WINDOWS-EXCEPTION` and `LICENSE-PROSE`: the
  licence texts, see [Rules](#rules).
- `src/CLAUDE.md`: this file. `src/installing.md`: what installing Kannu puts where and how each
  part comes out again.
- `src/docs/`: `design.md`, the decisions, the order of work, what is still open and every part
  without a file of its own; `windows.md`, how the Windows app is built and what its tests showed;
  `android.md`, `guest-rooms.md`, `map.md`, `feed.md`, `status.md`, `money.md` and `members.md`, the
  spec of each of those parts, each file with its sources; `development.md`, what a person sets up
  once.
- `src/assets/`: the README's banner, the repository's social preview card and
  `make-images.swift`, which draws both.
- `src/apple/`: the Swift and SwiftUI app for Mac and iPhone.
  - `project.yml`: the XcodeGen spec. `Kannu.xcodeproj` is generated from it, git-ignored and
    never edited.
  - `Kannu/`: the app target, SwiftUI views only, one set for both platforms. Every text a person
    reads is in `Localizable.xcstrings`, and the texts of the system's permission questions in
    `InfoPlist.xcstrings`. `Kannu-macOS.entitlements` is the Mac sandbox, `Kannu-iOS.plist` the
    Info.plist keys Xcode cannot generate from `project.yml`.
  - `KannuCore/`: a local Swift package with everything that is not a view. `Client/` holds
    `KannuClient`, the one object that talks to MarmotKit, behind the `ChatService` protocol;
    `Calls/` the voice room's events, `WebRTCCallEngine`, the one file that imports WebRTC,
    behind the `CallEngine` protocol, and `SystemScreenSource`, the Mac's screen capture, behind
    `ScreenSource`; `GuestRooms/` a guest room's code, keys and events, `GuestRoomCrypto`, the
    one file that imports secp256k1, and `RelayGuestRoomTransport`, which talks to the room's
    relays, behind `GuestRoomTransport`; `Models/` what the views show; `ViewModels/` one model
    per screen, `VoiceRoomModel` with the room's rules among them, `GuestRoomModel` with a guest
    room's rules and `GuestRoomsModel` with what a group knows of its guest room. Its tests need
    no host app and open no window.
  - `KannuCore/Sources/MarmotKit/`: MarmotKit's generated Swift, its privacy manifest and MDK's
    MIT licence, copied from a MarmotKit release. Never edited by hand: `scripts/sync-marmotkit.sh`
    replaces them.
  - `scripts/`: `draw-icon.swift` draws the app icon, `sync-marmotkit.sh` moves to another
    MarmotKit release.
- `src/linux/`: the C++ app for Linux on Qt 6, built with CMake: the library, the view models and
  the views.
  - `CMakeLists.txt`: the build. It downloads Marmot C, WebRTC and the source of libsecp256k1
    into `src/linux/build/deps` and checks each archive against the SHA-256 it names.
  - `webrtc/`: `libkannu_webrtc.so`, a CMake project of its own built with clang, which seals
    WebRTC behind the C functions of `include/kannu_webrtc.h`; `src/` the engine, `screen.cc`
    with what sends and receives a screen's pictures, `portal_screen_source.cc` with the
    desktop portal's picker and capture, `chosen_devices.h`, which finds the picked microphone
    and speaker each time WebRTC opens one, `stream_watch.h`, which tells it when a side last ran,
    `pulse_devices.cc`, which asks PulseAudio for their stable names, `own_loudness.h`, which
    measures the sound the device sends, `sound_processing.h`, which sets how late an echo is still
    found and turns noise suppression on and off, `speech_finder.h`, which tells speech from other
    sound, `talk_gate.h` with when a person's sound goes out, by that or by the push-to-talk key,
    `pause_clock.h` for the time a pause takes, `say_back.h`, which plays a person their own words
    in the test of the microphone, `call_mixer.h`, which plays each person at their volume with the
    sounds of `chimes.h`, and the silent audio device the tests use; `tests/` the rules of
    `chosen_devices.h`, that measure, that processing, that sound, what reaches the VP8 encoder and
    what a share gives each watcher's encoder, in programs without GoogleTest.
  - `core/`: `kannu_core`, everything that is not a view. `include/kannu/` holds the models,
    `ChatService` and `KannuClient`, the one class that calls Marmot C, `CallEngine` and
    `WebRTCCallEngine`, the classes that call `libkannu_webrtc.so` with `PortalScreenSource` behind
    `ScreenSource`, `AudioDevices` with the picked microphone and speaker and the rules for one that
    is gone, `CallChoices` with mute, deafen, the volumes, push to talk, when speech goes out, noise
    suppression and the sounds, `MicrophoneTest`, which runs an engine linked to itself,
    `message_text.h` with the links in a message's text and the rows that begin a day, `CallSignal`
    and `VoiceRoom` with the room's rules, `room_connection.h` with how a call is in one word,
    `screen_place.h` and `PictureZoom` with where a watched screen is shown and which part of it; a
    guest room's code, keys and events in `GuestRoom` and `GuestSignal`, its rules in
    `GuestRoomCall` over `GuestRoomTransport`, and what a group knows of its guest room in
    `GuestRooms`; the live map's events in `LocationShareNotice` and `PositionEvent`, and its rules
    in `LocationShares` over `PositionTransport` and `LocationShareStore`; `src/guest_room.cpp` is
    the one file that includes secp256k1, and `src/mapping.cpp` turns Marmot C's records into the
    models; `testing/` the fake `ChatService`, the fake `CallEngine`, the fake `GuestRoomTransport`,
    the fake `PositionTransport`, the fake `LocationShareStore`, the fake `AudioDeviceSource` and
    `GeneratedScreenSource`, which the tests and the pictures use; `tests/` the GoogleTest tests,
    `relay_tests.cpp` and `location_relay_tests.cpp` among them, `relay_test_support.h` with what
    the relay tests share, and `silent_relay.h`, a proxy on this machine that keeps a connection
    open and lets nothing back.
  - `models/`: `kannu_models`, the QML module `Kannu.Models`, one QObject view model per screen
    over `ChatService`, giving typed values only, `VoiceRoomModel` with its `ScreenFeed` and
    `GuestRoomsModel` among them, `CallChoicesModel`, which keeps `CallChoices` in a file, its
    `MicrophoneModel` with how loud the microphone is and its test,
    `PortalTalkKey`, which asks the desktop for the push-to-talk key and those that mute and deafen,
    and `RelayGuestRoomTransport`, which talks to a guest room's relays over Qt WebSockets.
    `sign_out_models.h` holds the question before signing out, which also checks the key to use in
    its place, and what could not be done, and `room_calls.h` the room calls under way, which
    signing out and closing the app wait for.
    `tests/` holds the model tests, those of the key over a D-Bus daemon of their own,
    `guest_relay_tests.cpp`, the guest room's relay tests, and `view_shots.cpp`.
  - `views/`: `kannu_views`, the QML module `Kannu.Views`. `Texts.qml` holds the words for every
    typed value; `Main.qml` is the window, `ScreenWindow.qml` the one for a watched screen, and
    `ChatsView.qml` puts the chat list and the chat side by side or, in a narrow window, in turns.
    Two of its types are C++: `src/screen_view.cpp` is `ScreenView`, which draws a shared screen,
    and `src/message_links.cpp` is `MessageLinks`, which marks the web addresses in a message.
    `tests/` drives the views by keyboard, mouse and touchpad in a window of the offscreen platform,
    `app_window.h` with the whole app over the fake service among them and `rooms_window.h` with its
    rooms over fakes, and ctest runs most in both Fusion and `org.kde.desktop`.
  - `app/`: `main.cpp` of the `kannu` executable, which wires in the real `KannuClient` and
    `WebRTCCallEngine`, and `app.kannu.desktop.in`, the desktop entry the install writes.
- `src/guest-page/`: the guests' page of a guest room, HTML, CSS and JavaScript modules written
  by hand, with no framework and no build step; `src/docs/guest-rooms.md`, under The guests' page,
  names what each file holds. `tests/` holds its tests, which Node runs, with `fakes.mjs` and
  `rooms.mjs`, which they share, and `drive.mjs`, which runs the page as a guest for the Linux
  relay test. `publish.sh` puts the page on GitHub Pages.
- `src/spec-pages/`: the program, in Rust, that makes web pages of `src/docs/`, where a click on
  a link opens the spec behind it under the text. `src/specs.rs` splits the Markdown into levels,
  one for each file and heading, and `src/page.rs` writes a page for each. `site/specs.js` opens
  one level inside another and `site/specs.css` is their look. `images/draw.sh` draws the
  icons and the picture that a shared link shows. `tests/` holds the program's tests, which cargo
  runs, and `clicks.html`, which clicks through the pages in a browser, with `serve.mjs`, which
  serves both. `publish.sh` puts the pages on GitHub Pages.
- `src/windows/`: the Windows app on WinUI 3 in C++. `CMakeLists.txt` builds, with Visual Studio's
  compiler, `kannu_core` from `src/linux/core` with Windows' own cryptography, the call engine from
  `src/linux/webrtc` as `kannu_webrtc.dll`, the view models, the tests, the app's icon and the MSIX
  package's logos, and writes `kannu-app.props`, which tells the app's project where they are.
  `build-marmot-c.sh` builds Marmot C for Windows on Linux, in Docker, since MDK's releases
  hold none.
  - `models/`: `kannu_win_models`, one view model per screen over `ChatService` in plain C++ without
    Qt, giving typed values only, `VoiceRoomModel` over the library's `VoiceRoom`, with the
    `ScreenFeed` of the watched screen, and `GuestRoomsModel` among them, `AudioDevicesModel` with
    the picked microphone and speaker, kept in a file beside the storage, `CallChoicesModel` with
    mute, deafen, the volumes, push to talk, when speech goes out, noise suppression and the sounds,
    kept the same way, its `MicrophoneModel` with how loud the microphone is and its test, and
    `TalkKeys` with the keys for a game, whose events the app's `RawTalkKeySource` gives it;
    `include/kannu/win/view_model.h` holds the `Dispatcher` they run their work through, `rows.h`
    the lists that report which rows changed and the steps from one order of rows to another, and
    `room_calls.h` counts the calls to a room that are on their way, which a closing app waits for.
    `RelayGuestRoomTransport` talks to a guest room's relays through `RelaySocket`, which
    `win_http_relay_socket.cpp` implements with WinHTTP. `tests/` holds their tests, with
    `test_dispatcher.h`, the tests' `Dispatcher`, and `memory_relay.h`, a relay in memory.
  - `app/`: `Kannu.vcxproj`, the MSBuild project of `Kannu.exe`, with its packages pinned in
    `packages.config`, `Package.appxmanifest`, the MSIX package's manifest, and the views, built in
    C++ with no XAML page: `window.cpp` the window, which wires in the real `KannuClient` and
    `WebRTCCallEngine`, one `*-view.cpp` per screen, `voice-room-bar.cpp` the voice room's bar and
    controls, `microphone-choices.cpp` the part of its menu on when the others hear the person,
    `guest-room-bar.cpp` a guest room's, `room-people.cpp` the people of a room under its
    chat in the list, `shared-screen.cpp` a watched screen, `screen-window.cpp` its own window,
    `screen-capture.cpp` what this device shares, `sign-out-views.cpp` what signing out shows,
    `dialogs.cpp` the dialogs, `texts.cpp` the words for every typed value, `ui.cpp` what the views
    share, and `dispatcher.cpp` the `Dispatcher` on WinUI's `DispatcherQueue`. `App.xaml` loads
    WinUI's styles and holds Kannu's own, every colour of a view among them, since a colour set in
    C++ does not follow a change of Windows' theme.
  - `tools/`: `make-icon.cpp`, which packs the Mac app's icon pictures into `kannu.ico`, and
    `scale-picture.cpp`, which scales its 512-pixel picture to the MSIX package's logos.
  - `installer/`: the test version's installer. `collect.ps1` packs the built app and its licence
    texts on Windows, and `build-installer.sh` makes the setup of them on Linux, in Docker, from
    `kannu.nsi` and `terms.txt`, its first page, with the licences of Marmot C that
    `marmot-licences.sh` gathers.
- `src/android/`: the Kotlin and Compose app. It builds in a container: `container/run.sh` without
  an argument lists its commands, and
  [Building and testing the Android app](#building-and-testing-the-android-app) has them in order.
  - `marmotkit/`: MarmotKit's Kotlin and libraries, unpacked from its release by the build.
  - `core/`: everything that is not a view, with the names of `KannuCore`: `client/` with
    `KannuClient` behind `ChatService`, `models/`, `calls/` and `viewmodels/`, and the unit tests.
    Its voice room is `calls/CallSignal.kt` for the events, `calls/CallEngine.kt`, which
    `calls/WebRtcCallEngine.kt` implements as the one file that imports WebRTC,
    `calls/RemoteDescription.kt` for what is taken out of another device's description before
    WebRTC gets it, `calls/AudioRoute.kt` for the devices a call can go over and for sound another
    app takes, `calls/Loudness.kt` for how loud a sound is, `calls/ChimePlayer.kt` for the sounds
    when people come and go, `calls/CallChoices.kt` with mute, deafen, the volumes and those sounds,
    kept in a file, and `viewmodels/VoiceRoomModel.kt` for the rules, with
    `viewmodels/PauseWatch.kt`, which tells it that the app did not run for a while,
    `viewmodels/SoundWatch.kt` for who speaks and who is muted, and `viewmodels/Chimes.kt` for when
    a sound is due. `client/SignOutMark.kt` keeps what a
    sign-out left undone, and `client/StorageFiles.kt` tells from MarmotKit's files whether an
    account is there.
    `src/androidTest/` holds the tests against the real MarmotKit, the test relay and the real
    WebRTC, which `container/run.sh test` runs in the emulator.
  - `testing/`: `FakeChatService`, `FakeCallEngine`, `MemorySecretStore` and the values the tests
    share.
  - `app/`: the Compose views, `KannuApplication`, which holds the session, `VoiceRoomService`,
    which keeps the microphone while Kannu is not on screen, and the resources. `src/debug/` holds
    `ShotActivity`, which shows any screen over the fakes for the pictures.
  - `scripts/`: `draw-icon.java` draws the icon from the Mac app's, and `take-shots.sh` takes the
    pictures inside the emulator's container.

## Building and testing the Apple app

What a person sets up once, signing above all, is in
[src/docs/development.md](docs/development.md). The commands below need none of it. All run from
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

A debug build of either app uses that relay alone when it is started with `-KannuTestRelay`,
and keeps the accounts it makes there apart from the app's normal ones. In a booted simulator:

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
  does. With the default options a test opens the microphone, which asks for permission where
  none is given yet, tells a STUN server the machine's address, and on the Mac brings up the
  system's screen sharing picker.
- The first resolve after a clone, and again the first Xcode build, downloads the WebRTC
  framework: 687 MB each, 2.1 GB unpacked, into `src/apple/KannuCore/.build` and
  `src/apple/build`.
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
- Marmot's own catch-up says OK on a connection that is open and silent. So a position, which may go
  out only when nobody was taken out of the group meanwhile, waits for the steps of the spec's
  "Proof that a relay answered", `ChatService::catchUp` in `kannu_core`.
- Group events have one way in and one way out: `ChatService.groupEvents()` and
  `ChatService.sendGroupEvent`. The voice room's events go through them, and a location share's
  start and end. The feed's posts and statuses do not, since they need a token and every change
  of a row.
  The chat view skips every event kind it does not draw.
- The voice room's event kinds, fields and rules, and the rules of screen sharing, are a spec in
  `src/docs/design.md` that Linux, Windows and Android implement too. Change it there first, then in
  `CallSignal`, `VoiceRoomModel` and `WebRTCCallEngine`, and on Linux in `CallSignal`, `VoiceRoom`
  and `webrtc/src/call_engine.cc`.
- What is a link in a message, and above which messages a date stands, are rules of
  `src/docs/design.md`, under The chat. Change them there first, then in `MessageLinks.swift`,
  `Conversation.dayStarts` and `MessageTextTests`, and for Linux and Windows in `message_text.h` of
  `kannu_core` and its tests.
- A guest room's code, events and rules are a spec in `src/docs/guest-rooms.md` that the guests'
  page, Linux and Windows implement too. Change it there first, then in `GuestRooms/`,
  `GuestRoomModel` and `GuestRoomsModel`, and on Linux in `GuestSignal`, `GuestRoomCall` and
  `GuestRooms`, and on the page in `signal.js` and `room.js`. Windows takes the rules from Linux's
  `kannu_core` and has its own `RelayGuestRoomTransport` and `GuestRoomsModel` in
  `src/windows/models`, which change with Linux's. A test of its rules uses `FakeCallEngine` and
  `FakeGuestRoomTransport`, and a room for a test comes from fixed values, as
  `GuestRoomCryptoTests.hosted` does, on Linux `core/tests/guest_test_rooms.h` and on the page
  `src/guest-page/tests/rooms.mjs`: deriving one takes 600000 rounds.
- The live map's events and rules are a spec in `src/docs/map.md` that every platform implements
  too. Change it there first, then in `LocationShareNotice`, `PositionEvent` and `LocationShares`
  of `kannu_core`, and in each app that has them. A member's position never travels as a group
  event, and no log names a position, a share's keys, a map picture's address or a place someone
  tapped, searched for or proposed. The map and the file of places are a spec there too, under
  "Drawing the map" and "Places on the map".
- On Mac and iPhone nothing in Kannu links `sqlite3` or a static library that needs it: MarmotKit
  holds an encrypted SQLite under the same names, and a second one can switch the chat database's
  encryption off without an error.
- The feed's events and rules are a spec in `src/docs/feed.md` that every platform implements too.
  Change them there first. No log holds a post or its id.
- The status's event and rules are a spec in `src/docs/status.md` that every platform implements
  too, with the feed's rules on what a row says of a send. Change them there first. No log holds a
  status.
- The events, states and order before a payment of money between friends are a spec in
  `src/docs/money.md` that every platform is to implement too. Change them there first. Kannu holds
  no friend's money and runs no mint. No log holds a bill, a sum, a payment address or a phone
  number.
- WebRTC is pinned in `src/apple/KannuCore/Package.swift` by version and checksum. To move it, take
  both from the `Package.swift` of the new release of `livekit/webrtc-xcframework`.
- `swift-secp256k1` is pinned there at exactly 0.25.1, by its tag. It is the package's one
  dependency fetched as source, and `src/apple/KannuCore/Package.resolved` holds its revision.

## Building and testing the Linux app

The packages it needs, which a person installs once, are in
[src/docs/development.md](docs/development.md#linux). clang builds only `libkannu_webrtc.so`,
which also links `glib2`, `mesa`'s gbm and `libdrm`, found through `pkgconf`, for screen
sharing, and reads `libpulse`'s headers. The commands run from the repository root. Configure
once; the first time downloads Marmot C 0.21.0, 233 MB, WebRTC, 156 MB, 520 MB of headers
unpacked, and the source of libsecp256k1 0.7.1, 2 MB, which the build compiles in. Add
`-DKANNU_BUILD_APP=OFF` to build the library and its tests without Qt:

```bash
cmake -S src/linux -B src/linux/build -G Ninja
```

Build:

```bash
cmake --build src/linux/build
```

Unit tests of the library, the view models and the views, the verify command. They open no window,
keyring, microphone or network:

```bash
ctest --test-dir src/linux/build
```

The voice room's tests alone: its rules against the fake engine, its events, and real WebRTC
engines linking inside the test process over loopback:

```bash
ctest --test-dir src/linux/build -R 'VoiceRoom|CallSignal|WebRTCCallEngine'
```

The guest room's tests alone: its keys and events, its rules against the fake engine and the
fake transport, the group's side, and `RelayGuestRoomTransport` against a WebSocket server on
127.0.0.1 inside the test process:

```bash
ctest --test-dir src/linux/build -R 'Guest'
```

What the sealed WebRTC library exports, which is the `kannu_call_*` functions and nothing else:

```bash
nm -D --defined-only src/linux/build/kannu_webrtc/libkannu_webrtc.so
```

The relay test makes two throwaway accounts on the relays in `Configuration::defaultRelays()`, keeps
their keys in memory, chats between them in a group, links the two in the group's voice room and
shares a generated screen there, with engines that use the silent device and loopback addresses.
Three more link a host and a guest in a guest room, a host and the guests' page as its guest, and
two members in a guest room their group was told of; with no `KANNU_TEST_RELAYS` those send the
room's events to `Configuration::defaultGuestRelays()`. One counts a third account's messages as
unread for two that never opened the chat. Eight more are the live map's, whose made-up positions go
to a fake and to no relay. One shares in a group, one asks a quiet group's relay again and again,
and one ends a share at a new invitation. Four take a member out: while the sender's connection is
open and silent, while no new one is made, after a change of the sender's own waited for the relay,
and while the relay's information document comes late. One uses a relay that Marmot refuses to ask
anew. The last five need `KANNU_TEST_RELAYS` to start with a relay at `ws://127.0.0.1` and are
skipped without one. Its information document has to state a `max_limit`. One more sends a message to
a relay that refuses it and is skipped without `KANNU_TEST_REFUSING_RELAY`, below. They run only with
`KANNU_RELAY_TESTS=1`, and `KANNU_TEST_RELAYS` names other relays, separated by commas:

```bash
KANNU_RELAY_TESTS=1 ctest --test-dir src/linux/build -R RelayIntegration -V
```

A relay on this machine is taken as `ws://` at 127.0.0.1 or localhost, where the test turns on
`Configuration::allowsLoopbackRelays`; `src/docs/design.md` has the rule. The test relay is
strfry, the program of the relays Kannu uses, in a container of rootless Docker, which
[src/docs/development.md](docs/development.md) sets up, reachable only from this machine. Time
nothing on nostr-rs-relay: after some starts Marmot holds new messages back for about 30 seconds
there, as [A test relay on the Mac](docs/design.md#a-test-relay-on-the-mac) says. Start the relay
and run the tests:

```bash
docker run -d --rm --init --name kannu-test-relay \
  -p 127.0.0.1:7777:7777 --tmpfs /app/strfry-db \
  -v "$PWD/src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" \
  dockurr/strfry:1.1.3 && sleep 4 && \
  KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  ctest --test-dir src/linux/build -R RelayIntegration -V
```

Remove it afterwards, with the throwaway accounts it holds:

```bash
docker rm -f kannu-test-relay
```

The test of a refused message needs that relay and a second one beside it, which refuses messages:
nostr-rs-relay, whose settings can refuse a kind of event. Its `refusing.toml`:

```toml
[database]
data_directory = "/usr/src/app/db"
[network]
port = 8080
address = "0.0.0.0"
[limits]
event_kind_blacklist = [445]
```

```bash
docker run -d --rm --init --name kannu-test-relay-refusing \
  -p 127.0.0.1:7778:8080 \
  -v "$PWD/refusing.toml:/usr/src/app/config.toml:ro" \
  scsibug/nostr-rs-relay && sleep 4 && \
  KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  KANNU_TEST_REFUSING_RELAY=ws://127.0.0.1:7778 \
  ctest --test-dir src/linux/build -R Refused -V
```

A relay on another machine is reached that way through an SSH tunnel, such as one to the Pi's
relay, left running while the test runs. The Pi's relay stores only what its member list lets
in, see [The Pi relay](docs/design.md#the-pi-relay):

```bash
ssh -N -L 7777:127.0.0.1:7777 raspi5
```

```bash
KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  ctest --test-dir src/linux/build -R RelayIntegration -V
```

Check the QML views:

```bash
cmake --build src/linux/build --target kannu_views_qmllint
```

Draw every screen over the fake service with sample data, offscreen, as PNGs in
`src/linux/build/view-shots`. It uses the style Plasma gives the app, `org.kde.desktop`; set
`QT_QUICK_CONTROLS_STYLE` to see another, such as Fusion:

```bash
src/linux/build/kannu_view_shots src/linux/build/view-shots
```

A size after the folder draws the window at it, 960x640 without one. A narrow window shows the
chat list and the chat in turns:

```bash
src/linux/build/kannu_view_shots src/linux/build/view-shots 360x640
```

The pictures take the colours of `~/.config/kdeglobals`, so they are dark on a dark desktop. For
the other scheme, run it with `HOME` set to a folder whose `.config/kdeglobals` is a copy of
`/usr/share/color-schemes/BreezeDark.colors` or `BreezeLight.colors`.

Start the app. It opens a window, keeps account keys in the desktop's keyring and its data under
`~/.local/share/kannu/marmot`, and a join of a voice room opens the microphone, so a session
starts it only when asked to:

```bash
src/linux/build/kannu
```

A build configured without `-DCMAKE_BUILD_TYPE=Release`, as above, uses one relay alone when
started with `--test-relay`, and keeps the accounts it makes there under
`~/.local/share/kannu/marmot-test` and the keyring service `app.kannu.test`, apart from the
app's normal ones. It opens a window too:

```bash
src/linux/build/kannu --test-relay ws://127.0.0.1:7777
```

Install the app on this machine: a Release build, kept apart in `src/linux/build-release`,
installed under `~/.local` with its two libraries, its desktop entry and its icon, which
[src/installing.md](installing.md) lists. Configure once:

```bash
cmake -S src/linux -B src/linux/build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DKANNU_BUILD_TESTS=OFF \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local"
```

After every change to the Linux app, build it and install it again. Quit a running Kannu first:

```bash
cmake --build src/linux/build-release && cmake --install src/linux/build-release
```

- Run the tests through ctest: it points the session bus at a socket that does not exist, so a
  test that reached for the keyring would fail instead of touching it, and sets
  `QT_QPA_PLATFORM=offscreen` for the tests of the models and the views. Every test passes
  `KannuClient` a `MemorySecretStore` as well.
- Every test passes `WebRTCCallEngine` options with `audio` set to `silent`, `loopbackOnly` true,
  `stunServers` empty and as `screen` null or a `GeneratedScreenSource`, as `testOptions()` in
  `webrtc_call_engine_tests.cpp` does. With the defaults a test opens the microphone and the
  speakers, tells a STUN server the machine's address, and a share brings up the desktop's
  screen picker. A test of the room's rules uses the fake engine. The engine tests need the
  loopback interface up: inside `unshare -rn` run `ip link set lo up` first. One test differs:
  `noDeviceStaysOpenAfterACallEndedAsItsLinkIsMade` names a STUN server on 127.0.0.1 that never
  answers, so that the link's making lasts.
- The views hold no logic beyond bindings and calls into the view models, and every text a person
  reads goes through `qsTr`. Text other people wrote is shown with `textFormat: Text.PlainText`.
  `ScreenView` is C++ only because QML has no item that draws pictures handed over in memory, and
  `MessageLinks` only because QML cannot give one stretch of a plain text a look of its own. Neither
  holds a rule.
- Marmot C is pinned in `src/linux/CMakeLists.txt` by version and checksum, both from its
  release. It moves together with MarmotKit, to the same MDK release.
- `KannuClient::setLog` receives what Marmot answered each group event sent, each group's joins
  and state changes, and Marmot's faults. The relay test prints them.
- WebRTC is pinned in `src/linux/CMakeLists.txt` by LiveKit's release and the SHA-256 GitHub
  lists for `webrtc-linux-x64-release.zip`. It links only into `libkannu_webrtc.so`, which hides
  every symbol but its C functions, so WebRTC's libc++ never meets the system's libstdc++ that Qt
  and the app use. Only C types cross `kannu_webrtc.h`. `src/docs/design.md`, under The Linux
  build, says why.
- libsecp256k1 is pinned in `src/linux/CMakeLists.txt` by its release and the SHA-256 of the
  source archive of its tag, and built into `kannu_core` with only the modules guest rooms use.
  Nothing of it is installed on the system.

## Building and testing the Windows app

It builds on Windows with the compiler, CMake and Ninja of Visual Studio, which a person installs
once as [src/docs/development.md](docs/development.md#windows) says. CMake builds `kannu_core`,
`kannu_webrtc.dll`, the view models, the Linux library's tests, the view models' tests, the app's
icon and the package's logos, then MSBuild builds the app.

Marmot C for Windows comes first, built on Linux with Docker, since MDK's releases hold none.
It puts what the build reads in `src/windows/build/deps/marmot-c-windows-0.21.0`, which goes to
the same folder of the Windows checkout:

```bash
src/windows/build-marmot-c.sh
```

The rest runs on Windows, in PowerShell from the repository root. Open Visual Studio's developer
shell for x64 in each new window:

```powershell
& "${env:ProgramFiles}\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" `
  -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
```

Configure once; the first time downloads LiveKit's WebRTC for Windows, 114 MB, the source of
libsecp256k1 and GoogleTest. Release is the one build type tried:

```powershell
cmake -S src/windows -B src/windows/build/msvc -G Ninja `
  -DCMAKE_BUILD_TYPE=Release
```

Build:

```powershell
cmake --build src/windows/build/msvc
```

The tests, the verify command. They are the Linux library's tests and keep its rules above:
every `KannuClient` gets a `MemorySecretStore` and every `WebRTCCallEngine` the test options, so
none opens a window, the microphone or the network. The view models' tests run against
`FakeChatService` and, for the rooms, the fake `CallEngine`, and the guest rooms' transport
against a relay in memory. The WinHTTP socket's tests open a server of their own on loopback. The
engine's own tests run too, but for the choice of devices, whose tests need PulseAudio:

```powershell
ctest --test-dir src/windows/build/msvc
```

The library's relay tests run there as on Linux, over the public relays, once `KANNU_RELAY_TESTS` is
set in the window. Those that need `silent_relay.h` are not built there, and the live map's were
never run there: they need a relay 5 ms or more away, which the public ones are. The chat test, with
the voice room and a shared screen, passed there on 2026-12-17:

```powershell
$env:KANNU_RELAY_TESTS = '1'
```

```powershell
ctest --test-dir src/windows/build/msvc `
  -R RelayIntegration.twoAccountsChatInAGroup -V
```

What the sealed engine exports, which is the `kannu_call_*` functions but the desktop portal's,
and nothing else:

```powershell
dumpbin /exports src/windows/build/msvc/bin/kannu_webrtc.dll
```

The app is an MSBuild project, built after CMake, whose build writes the paths the project
reads. Its NuGet packages come first, and the first restore downloads 290 MB of them into
`src/windows/build/packages`:

```powershell
msbuild src/windows/app/Kannu.vcxproj -t:restore -p:RestorePackagesConfig=true
```

Build it:

```powershell
msbuild src/windows/app/Kannu.vcxproj -p:Configuration=Release -p:Platform=x64
```

It puts `Kannu.exe` in `src/windows/build/app/bin`, with every DLL it needs that Windows does not
have, the Visual C++ runtime among them, 156 MB without its debug symbols, so the folder runs as it
is. Start it there. It opens a window and keeps account keys in Windows' Credential Manager and its
data under `%LOCALAPPDATA%\kannu`, so a session starts it only when asked to:

```powershell
src/windows/build/app/bin/Kannu.exe
```

A build that takes a relay to use, for trying the app with no public relay. It goes in
`src/windows/build/app-test-relay`, is never given out, and cannot be packed as MSIX:

```powershell
msbuild src/windows/app/Kannu.vcxproj -p:Configuration=Release -p:Platform=x64 `
  -p:KannuTestRelay=true
```

`--test-relay` sends the chat and the guest rooms to that relay alone and asks no STUN server:

```powershell
src/windows/build/app-test-relay/bin/Kannu.exe --test-relay ws://127.0.0.1:7777
```

The test version's installer takes the Release build of the app. On Windows, pack that build and
the licence texts its packages came with:

```powershell
src/windows/installer/collect.ps1 src/windows/build/installer-input.tar
```

Then on Linux, with that file copied to the same place and `src/windows/build/marmot-c` as
`build-marmot-c.sh` left it, make `Kannu-windows-test-installer-<date>-<commit>.exe` in
`src/windows/build/installer`. It is made only of sources that a commit on the public main branch
holds, and names that commit. Nobody signs it. One whose tests in Windows have passed goes on the
[releases page](https://github.com/kaikille/kannu/releases) as a pre-release without asking Akira:

```bash
src/windows/installer/build-installer.sh src/windows/build/installer-input.tar
```

Of any other build, make `Kannu-windows-trial-installer-<date>-<time>.exe`, for a test on one's own
machine alone:

```bash
src/windows/installer/build-installer.sh --trial \
  src/windows/build/installer-input.tar
```

The same app packed as MSIX for the Microsoft Store, unsigned, since the Store signs what it
certifies. It goes in `src/windows/build/package`, built from `src/windows/build/app-package`:

```powershell
msbuild src/windows/app/Kannu.vcxproj -p:Configuration=Release -p:Platform=x64 `
  -p:KannuPackage=true
```

Windows installs a package only once it is signed by a certificate it trusts, so a test signs it
with one of its own: [The package for the Store](docs/windows.md#the-package-for-the-store) says how
it was tried. `Add-AppxPackage` over SSH is refused with access denied, so the install runs in the
desktop's session.

- Sources copied into Windows with `tar` are unpacked with `tar -xmf`, which gives each file the
  time of the copy. On 2026-12-16 a plain `tar -xf` there gave the files times older than their
  last build, and Ninja rebuilt none of them.
- `KannuClient.aRootReachedThroughALinkIsRefused` is skipped on Windows, where Marmot C opens a
  root behind a link.
- WebRTC on Windows needs Winsock started by the program, which the engine does: without it no
  socket opens and an offer carries no candidates.
- Windows' clock has to be right. The relays refuse events dated ahead, Marmot reports each
  refusal as `transport`, and an account made then stayed unpublished in a test, also after a
  restart. Windows in the container keeps UTC as its time zone for that, see
  [The Windows app](docs/windows.md).

## Building and testing the Android app

It builds and runs in containers from one image, which a person builds once as
[src/docs/development.md](docs/development.md#android) says. The commands run from the repository
root. Build the app and the instrumented tests; the first time downloads Gradle, the libraries,
MarmotKit's archive and WebRTC:

```bash
src/android/container/run.sh gradle assembleDebug :core:assembleDebugAndroidTest
```

Unit tests of the library, the view models and the voice room's rules, the verify command. They
run on the JVM against the fakes, with no emulator, network or microphone:

```bash
src/android/container/run.sh gradle testDebugUnitTest
```

Start the emulator, which has no window, no sound and no network but its own loopback, and the
test relay beside it:

```bash
src/android/container/run.sh start
```

The instrumented tests of the last build, against the real MarmotKit over that relay and the real
WebRTC over loopback, with a silent audio device. The command fails when a test fails and when the
app crashes:

```bash
src/android/container/run.sh test
```

Pictures of every screen over the fakes, light, dark, at the largest font and with the phone on its
side, each with the view tree TalkBack reads beside it, in about 18 minutes. The command replaces
the folders of its last run and fails when a screen crashed, shows nothing of Kannu or lacks the
keyboard it should have. Look at them after a change to a view:

```bash
src/android/container/run.sh shots src/android/build/shots
```

Start the app itself on the test relay, with a storage and keys of its own:

```bash
src/android/container/run.sh adb shell am start -W \
  -n app.kannu.android/.MainActivity --es KannuTestRelay ws://127.0.0.1:7777
```

Stop the emulator and the relay, which hold 3 GB of memory:

```bash
src/android/container/run.sh stop
```

- Every download is checked against `gradle/verification-metadata.xml`. After a change of a
  version, write the new checksums with the command below, compare those of MarmotKit and WebRTC
  with the digests on their GitHub releases, and read the file's diff:

  ```bash
  src/android/container/run.sh gradle --write-verification-metadata sha256 \
    assembleDebug testDebugUnitTest :core:assembleDebugAndroidTest
  ```

- A view starts what a person asked for with `rememberCommands()`, never with
  `rememberCoroutineScope()`, whose coroutines end with the screen. In `KannuClient` a call that
  changes something takes `command`, one that only reads takes `mapped`.
- Every test's `WebRtcCallEngine` takes the options of `WebRtcCallEngineTests`: silent, loopback
  only, no STUN server but one that never answers on 127.0.0.1. Three differ:
  `withoutThePermissionTheMicrophoneIsDenied` names the microphone and never opens it, and
  `theFirstOfferOfACallHoldsAnAddress` and `anOfferRightAfterTheStartHoldsAnAddress` gather the
  emulator's own addresses and link to nobody. The device that shares in `SharedScreenTests` is
  plain WebRTC, as silent and as local. A test's `KannuClient` takes a `MemorySecretStore`, apart
  from `KeyStoreTests`, which is about the real one.
- `am instrument` exits 0 whatever the tests did, so run them through `run.sh test`.
- A new screen, or a state of one, gets an entry in `Shots.kt`.

## Testing the guests' page

The page's tests, its verify command, run in Node 26 from the repository root, with no network
and no browser:

```bash
node --test src/guest-page/tests/
```

The Linux relay test `aGuestOnThePageTalksWithAHost` runs the page's own code as the guest of a
Linux host through `src/guest-page/tests/drive.mjs`, in Node with an engine that has no WebRTC,
so it checks what crosses the relays and not the link or its sound. It runs with the relay tests
above and needs `node` on the `PATH`.

With `KANNU_PAGE_BROWSER` naming Chrome, the same test runs the page in headless Chrome instead,
served from 127.0.0.1, with Chrome's fake microphone, no STUN server and a profile deleted after
the run, and checks the link and its sound too. `KANNU_PAGE_SHOTS` names a folder for the two
screens at 1440 by 730, `entry.png` and `room.png`. Chrome starts a program of its own, so a
session asks Akira before this run:

```bash
docker run -d --rm --init --name kannu-test-relay \
  -p 127.0.0.1:7777:8080 scsibug/nostr-rs-relay && sleep 4 && \
  KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  KANNU_PAGE_BROWSER=/usr/bin/google-chrome-stable \
  KANNU_PAGE_SHOTS="$PWD/src/linux/build/page-shots" \
  ctest --test-dir src/linux/build -R aGuestOnThePage -V
```

GitHub Pages serves the page at https://kaikille.github.io/kannu/ from the branch `gh-pages`.
Publish it after a change to the page is pushed to `main`, which changes what every guest gets,
so a session asks Akira before each publish. The script puts the page's files at `HEAD`, or at
the commit it is given, on that branch and pushes it, and GitHub's "pages build and deployment"
run then serves them, in 33 seconds on 2026-12-16:

```bash
src/guest-page/publish.sh
```

- A test of the page's rules uses `FakeEngine` and `FakeRelay` of `tests/fakes.mjs`.
- The page's text is in `TEXTS` of `main.js` and in `index.html`, and names from the room are
  set with `textContent`, never as HTML.
- Never open the page in a browser with a window or a real microphone in a test.

## Making the specs' pages

The program's tests and lints, its verify command, run from the repository root:

```bash
cargo test --manifest-path src/spec-pages/Cargo.toml && \
  cargo clippy --manifest-path src/spec-pages/Cargo.toml --all-targets -- -D warnings
```

This makes the pages of the specs as they stand in the checkout and serves them at
http://127.0.0.1:4817/kannu/specs/. It stops at a link to a heading or a spec that is not there,
so it also checks the links after a change to a spec. A diagram shows as its text here, since only
`publish.sh` downloads Mermaid, which draws it:

```bash
pages=$(mktemp -d)/pages && \
  cargo run --manifest-path src/spec-pages/Cargo.toml -- src/docs "$pages" \
  --start design.md --name "Kannu's specs" \
  --address https://kaikille.github.io/kannu/specs/ \
  --source https://github.com/kaikille/kannu/blob/main/src/docs/ && \
  node src/spec-pages/tests/serve.mjs "$pages"
```

While that runs, http://127.0.0.1:4817/clicks.html opens every page at a phone's width and clicks
each link to another level, and with `?width=1440` at a laptop's. Run both after a change to
`site/`: each ends with "0 problems. Done." in about 10 seconds, in a tab that stays in front.

The pages are for https://kaikille.github.io/kannu/specs/, in `specs/` on the branch `gh-pages`
beside the guests' page, and each of the two publish scripts leaves the other's files as they are.
They are not published yet (2026-12-26). Like the guests' page, they change what others see, so a
session asks Akira before each publish. The script takes the specs and the program at `HEAD`, or
at the commit it is given, once that is on `main`:

```bash
src/spec-pages/publish.sh
```

## Rules

- Native only: "no flutter. native only" (Akira, 2026-12-05). Each platform's app uses that
  platform's own toolkit. No cross-platform UI toolkit, no web view shell. A page that a browser
  runs is allowed, for guest rooms and for a web version of Kannu (Akira, 2026-12-14): HTML, CSS
  and JavaScript written by hand, which no native app shows inside itself.
- Chat, groups and identity come from MDK's MarmotKit, the same version on every platform. Voice
  and screen sharing run device to device on WebRTC, with no call server.
- No message, call or position that Kannu sends through a relay or straight to another device is
  readable by anyone but the group: messages and call signalling travel inside the Marmot group, a
  member's position in an event only a key handed out in the group opens, and a call's sound over
  links whose certificates the group vouched for. A guest reads the guest room they were let into,
  and nothing of the group. Public by design are an account's profile, relay lists and KeyPackage.
  What the map tells others, once an app has it, is in the spec's "The live map" and nowhere else:
  the server of its pictures sees which area is on the screen, the host of the file of places sees
  that a device has Kannu, and the maps app a person opens for directions, or a place's website or
  phone, gets that one position, visit or call. Two more are planned. One is by Akira's words of
  2026-12-23, "everyone also", the answer to whether only the group should see the feed's posts:
  what a person posts in the public feed is open to anyone, under a key of its own and never the
  Kannu account's. It comes after the group's feed, whose posts stay inside the rule, and nothing
  of a group ever goes there, see the spec's "The public feed". The other is in the spec's "Money
  between friends", by Claude: at a payment over Lightning the server of the friend's address
  learns the sum and the payer's network address, and the two servers that give bitcoin's price see
  that a money screen is open.
- The app's name is Kannu. The folder, the repository and identifiers are lowercase `kannu`.
- The code is AGPL-3.0-or-later with the app store exception in `LICENSE-APP-STORE-EXCEPTION` and
  the one for Microsoft's libraries in `LICENSE-WINDOWS-EXCEPTION`, everything else CC BY-SA 4.0.
  A dependency comes under a licence that allows App Store distribution, such as MIT, Apache-2.0,
  BSD or MPL-2.0: a GPL, LGPL or AGPL dependency without an equivalent exception would block the
  iPhone app's release. The map's data is OpenStreetMap's, under the Open Database License 1.0, so
  it stays a file that the app fetches and is never compiled in.
