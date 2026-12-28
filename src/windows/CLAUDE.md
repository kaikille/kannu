# The Windows app

The Windows app on WinUI 3 in C++. `CMakeLists.txt` builds, with Visual Studio's compiler,
`kannu_core` from `src/linux/core` with Windows' own cryptography, the call engine from
`src/linux/webrtc` as `kannu_webrtc.dll`, the view models, the tests, the app's icon and the MSIX
package's logos, and writes `kannu-app.props`, which tells the app's project where they are.
`build-marmot-c.sh` builds Marmot C for Windows on Linux, in Docker, since MDK's releases hold none.
A change to `kannu_core` or the call engine follows [src/linux/CLAUDE.md](../linux/CLAUDE.md). The
rules and specs that every app shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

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
  `win_http_relay_socket.cpp` implements with WinHTTP. The live map's are `LocationSharesModel`,
  one for a signed-in account, `LocationMapModel`, one for an open map, with its `MapGround`,
  `MapPictures`, which gets the map's pictures through `win_http_picture_fetcher.cpp` and
  `wic_picture_decoder.cpp`, `RelayPositionTransport` over `RelaySocket` too, and
  `CredentialShareStore`, which keeps the shares in Credential Manager. `src/loop.h` is the thread
  with timers that the transports and the pictures work on. `tests/` holds their tests, with
  `test_dispatcher.h`, the tests' `Dispatcher`, `memory_relay.h`, `memory_position_relay.h` and
  `memory_picture_server.h`, servers in memory, and `loopback_server.h`, one on 127.0.0.1.
- `app/`: `Kannu.vcxproj`, the MSBuild project of `Kannu.exe`, with its packages pinned in
  `packages.config`, `Package.appxmanifest`, the MSIX package's manifest, and the views, built in
  C++ with no XAML page: `window.cpp` the window, which wires in the real `KannuClient`,
  `WebRTCCallEngine` and the [log of calls](../docs/windows.md#the-log-of-calls), one `*-view.cpp`
  per screen, `voice-room-bar.cpp` the voice room's bar and controls, `microphone-choices.cpp` the
  part of its menu on when the others hear the person, `guest-room-bar.cpp` a guest room's,
  `room-people.cpp` the people of a room under its chat in the list, `shared-screen.cpp` a watched
  screen, `screen-window.cpp` its own window, `screen-capture.cpp` what this device shares,
  `map-panel.cpp` the live map beside its chat or in its place, `people-map.cpp` the map in it,
  `sign-out-views.cpp` what signing out shows, `dialogs.cpp` the dialogs, `texts.cpp` the words for
  every typed value, `ui.cpp` what the views share, and `dispatcher.cpp` the `Dispatcher` on WinUI's
  `DispatcherQueue`. `App.xaml` loads
  WinUI's styles and holds Kannu's own, every colour of a view among them, since a colour set in
  C++ does not follow a change of Windows' theme.
- `tools/`: `make-icon.cpp`, which packs the Mac app's icon pictures into `kannu.ico`, and
  `scale-picture.cpp`, which scales its 512-pixel picture to the MSIX package's logos.
- `installer/`: the test version's installer. `collect.ps1` packs the built app and its licence
  texts on Windows, and `build-installer.sh` makes the setup of them on Linux, in Docker, from
  `kannu.nsi` and `terms.txt`, its first page, with the licences of Marmot C that
  `marmot-licences.sh` gathers.

## Building and testing

It builds on Windows with the compiler, CMake and Ninja of Visual Studio, which a person installs
once as [src/docs/development.md](../docs/development.md#windows) says. CMake builds `kannu_core`,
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

The tests, the verify command. They are the Linux library's tests and keep the rules in
[src/linux/CLAUDE.md](../linux/CLAUDE.md):
every `KannuClient` gets a `MemorySecretStore` and every `WebRTCCallEngine` the test options, so
none opens a window, the microphone or the network. The view models' tests run against
`FakeChatService` and, for the rooms, the fake `CallEngine`, and the guest rooms' transport
against a relay in memory. The tests of what uses WinHTTP open a server of their own on loopback.
The engine's own tests run too, but for the choice of devices, whose tests need PulseAudio:

```powershell
ctest --test-dir src/windows/build/msvc
```

The tests of `CredentialShareStore` are skipped unless `KANNU_CREDENTIAL_TESTS` is set, since they
write to the Credential Manager of whoever runs them, under a name of their own, and delete it
again. Set it in a virtual machine only:

```powershell
$env:KANNU_CREDENTIAL_TESTS = '1'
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

The build makes `kannu-peer.exe` too, one person in a call for
[src/call-lab](../call-lab/CLAUDE.md).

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
with one of its own:
[The package for the Store](../docs/windows.md#the-package-for-the-store) says how it was tried.
`Add-AppxPackage` over SSH is refused with access denied, so the install runs in the desktop's
session.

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
  [The Windows app](../docs/windows.md).
