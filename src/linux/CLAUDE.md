# The Linux app

The C++ app for Linux on Qt 6, built with CMake: the library, the view models and the views. Windows
builds its library and call engine from `core/` and `webrtc/` here. The rules and specs that every
app shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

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
  suppression and the sounds, `MicrophoneTest`, which runs an engine linked to itself, `CallLog`,
  the file that a debug build, and Windows' test version, keep their log in, `message_text.h` with
  the links in a message's text and the rows that begin a day, `CallSignal` and `VoiceRoom` with the
  room's rules, `room_link.h` with the rules on a link that a guest room has too,
  `room_connection.h` with how a call is in one word, `screen_place.h` and `PictureZoom` with where
  a watched screen is shown and which part of it; a guest room's code, keys and events in
  `GuestRoom` and `GuestSignal`, its rules in `GuestRoomCall` over `GuestRoomTransport`, and what a
  group knows of its guest room in `GuestRooms`; the live map's events in `LocationShareNotice` and
  `PositionEvent`, and its rules in `LocationShares` over `PositionTransport` and
  `LocationShareStore`, `LocationSharing`, which makes them where a store that fails can be tried
  again, `map_people.h` with the members as the map lists them, `MapPlace` with which part of the
  map is shown and which pictures that takes, and `MapPictureStore` with those kept on the disk;
  `src/guest_room.cpp` is the one file that includes secp256k1, and `src/mapping.cpp` turns Marmot
  C's records into the models; `testing/` the fake `ChatService`, the fake `CallEngine`, the fake
  `GuestRoomTransport`, the fake `PositionTransport`, the fake `LocationShareStore`, the fake
  `AudioDeviceSource` and `GeneratedScreenSource`, which the tests and the pictures use; `tests/`
  the GoogleTest tests, `relay_tests.cpp` and `location_relay_tests.cpp` among them,
  `relay_test_support.h` with what the relay tests share, `call_peer.cpp`, the `kannu-peer` of
  [src/call-lab](../call-lab/CLAUDE.md), which Windows builds too, and `silent_relay.h`, a proxy on
  this machine that keeps a connection open and lets nothing back.
- `models/`: `kannu_models`, the QML module `Kannu.Models`, one QObject view model per screen
  over `ChatService`, giving typed values only, `VoiceRoomModel` with its `ScreenFeed` and
  `GuestRoomsModel` among them, `CallChoicesModel`, which keeps `CallChoices` in a file, its
  `MicrophoneModel` with how loud the microphone is and its test,
  `PortalTalkKey`, which asks the desktop for the push-to-talk key and those that mute and deafen,
  and `RelayGuestRoomTransport`, which talks to a guest room's relays over Qt WebSockets. The live
  map's are `LocationSharesModel`, one for a signed-in account, `LocationMapModel`, one for an open
  map, with its `MapGround`, `MapPictures`, which fetches the map's pictures,
  `RelayPositionTransport` and `KeyringShareStore`, which keeps the shares through libsecret.
  `sign_out_models.h` holds the question before signing out, which also checks the key to use in
  its place, and what could not be done, and `room_calls.h` the room calls under way, which
  signing out and closing the app wait for.
  `tests/` holds the model tests, those of the key over a D-Bus daemon of their own,
  `guest_relay_tests.cpp`, the guest room's relay tests, `position_relay_tests.cpp`, the live map's,
  `location_devices.h` with several devices of a group that share and watch over fakes,
  `picture_server.h`, a server of made-up map pictures on 127.0.0.1, and `view_shots.cpp`.
- `views/`: `kannu_views`, the QML module `Kannu.Views`. `Texts.qml` holds the words for every
  typed value; `Main.qml` is the window, `ScreenWindow.qml` the one for a watched screen, and
  `ChatsView.qml` puts the chat list and the chat side by side or, in a narrow window, in turns, and
  `MapPanel.qml`, the live map with its `PeopleMap.qml`, beside the chat or in its place.
  Three of its types are C++: `src/screen_view.cpp` is `ScreenView`, which draws a shared screen,
  `src/map_view.cpp` is `MapView`, which draws the map's pictures, and `src/message_links.cpp` is
  `MessageLinks`, which marks the web addresses in a message.
  `tests/` drives the views by keyboard, mouse and touchpad in a window of the offscreen platform,
  `app_window.h` with the whole app over the fake service among them and `rooms_window.h` with its
  rooms over fakes, and ctest runs most in both Fusion and `org.kde.desktop`.
- `app/`: `main.cpp` of the `kannu` executable, which wires in the real `KannuClient` and
  `WebRTCCallEngine`, and `app.kannu.desktop.in`, the desktop entry the install writes.

## Building and testing

The packages it needs, which a person installs once, are in
[src/docs/development.md](../docs/development.md#linux). clang builds only `libkannu_webrtc.so`,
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
unread for two that never opened the chat. One sends made-up positions between three devices through
the relays it is given, which all have to be on this machine, and is skipped without one. Eight more
are the live map's, whose made-up positions go to a fake and to no relay. One shares in a group, one
asks a quiet group's relay again and again, and one ends a share at a new invitation. Four take a
member out: while the sender's connection is open and silent, while no new one is made, after a
change of the sender's own waited for the relay, and while the relay's information document comes
late. One uses a relay that Marmot refuses to ask anew. The last five need `KANNU_TEST_RELAYS` to
start with a relay at `ws://127.0.0.1` and are skipped without one. Its information document has to
state a `max_limit`. One more sends a message to a relay that refuses it and is skipped without
`KANNU_TEST_REFUSING_RELAY`, below. They run only with `KANNU_RELAY_TESTS=1`, and
`KANNU_TEST_RELAYS` names other relays, separated by commas:

```bash
KANNU_RELAY_TESTS=1 ctest --test-dir src/linux/build -R RelayIntegration -V
```

A relay on this machine is taken as `ws://` at 127.0.0.1 or localhost, where the test turns on
`Configuration::allowsLoopbackRelays`; `src/docs/design.md` has the rule. The test relay is
strfry, the program of the relays Kannu uses, in a container of rootless Docker, which
[src/docs/development.md](../docs/development.md) sets up, reachable only from this machine. Time
nothing on nostr-rs-relay: after some starts Marmot holds new messages back for about 30 seconds
there, as [A test relay on the Mac](../docs/design.md#a-test-relay-on-the-mac) says. Start the relay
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
in, see [The Pi relay](../docs/design.md#the-pi-relay):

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

A word after the size draws only the screens whose name has it, such as the map's:

```bash
src/linux/build/kannu_view_shots src/linux/build/view-shots 1200x700 map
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
[src/installing.md](../installing.md) lists. Configure once:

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
  `ScreenView` and `MapView` are C++ only because QML has no item that draws pictures handed over in
  memory, and `MessageLinks` only because QML cannot give one stretch of a plain text a look of its
  own. None of the three holds a rule.
- Marmot C is pinned in `src/linux/CMakeLists.txt` by version and checksum, both from its
  release. It moves together with MarmotKit, to the same MDK release.
- `KannuClient::setLog` receives what Marmot answered each group event sent, each group's joins
  and state changes, and Marmot's faults, and `VoiceRoom::setLog` what the room sent, received and
  dropped, and whether a link goes directly or through TURN. The relay test prints them. A debug
  build of the app writes both to `~/.cache/kannu/voice.log`, which `SessionModel` empties at a
  sign-out and at a start that finds no account, and one configured with
  `-DCMAKE_BUILD_TYPE=Release` keeps no log.
- WebRTC is pinned in `src/linux/CMakeLists.txt` by LiveKit's release and the SHA-256 GitHub
  lists for `webrtc-linux-x64-release.zip`. It links only into `libkannu_webrtc.so`, which hides
  every symbol but its C functions, so WebRTC's libc++ never meets the system's libstdc++ that Qt
  and the app use. Only C types cross `kannu_webrtc.h`. `src/docs/design.md`, under The Linux
  build, says why.
- libsecp256k1 is pinned in `src/linux/CMakeLists.txt` by its release and the SHA-256 of the
  source archive of its tag, and built into `kannu_core` with only the modules guest rooms use.
  Nothing of it is installed on the system.
