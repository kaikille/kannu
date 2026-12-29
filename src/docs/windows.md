# The Windows app

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Started on 2026-12-16. Chat and the voice room are built since 2026-12-17, a member's side of guest
rooms since 2026-12-23, see [Guest rooms on Windows](guest-rooms.md#guest-rooms-on-windows),
sharing and watching a screen since 2026-12-26, see
[Screen sharing on Windows](design.md#screen-sharing-on-windows), and the live map since 2026-12-29,
see [The map on Windows](map.md#the-map-on-windows).

Its toolkit is WinUI 3 in C++, see [Decisions](design.md#decisions), and it is built and tested in a
container on the CachyOS desktop, see [Order of work](design.md#order-of-work). On rootless Docker
the container gives Windows user-mode networking through passt, which for Windows forwards only port
3389, so SSH into it needs `USER_PORTS=22` (dockur 6.06's `/run/network.sh`, read on 2026-12-16).
For the voice room the container gives Windows a sound card through dockur's `ARGUMENTS`, QEMU's
`ich9-intel-hda` with an `hda-micro` codec on `-audiodev none`, whose microphone records silence,
and Windows' time zone is UTC, which the test of 2026-12-17 below explains.

The group plays Counter-Strike 2 on Windows (Akira, 2026-12-08), so sharing a game's picture from
there is a use to design for: 30 pictures a second and 1920 pixels are Claude's guess for a Mac's
desktop, not for a game.

## Code shared with Linux

`kannu_core` uses no Qt, and the Windows app takes it from `src/linux/core`:
`src/windows/CMakeLists.txt` builds it with Visual Studio's compiler, beside the call engine as
`kannu_webrtc.dll` and the tests. For that, since 2026-12-16, `kannu_core` resolves links with
`std::filesystem::canonical` in place of `realpath`, zeroes secrets through `wipe`, which is
`SecureZeroMemory` on Windows and `explicit_bzero` elsewhere, keeps its storage root on Windows in
`kannu` under `LOCALAPPDATA`, where it sets no mode bits, and takes a guest room's PBKDF2, SHA-256
and AES-GCM from Windows' own CNG in `guest_crypto_windows.cpp` and from OpenSSL elsewhere. The
engine has no screen capture of its own on Windows, so there `WebRTCCallEngine` shares what the
app's source gives it, since 2026-12-26. After the change the Linux tests passed, 173 of 173, and
the 13 files a Windows build takes compiled for Windows with the clang 23.1.8 of the image
`mstorsjo/llvm-mingw:20261215`, syntax only. The guest relays' WebSocket is Qt's, in `kannu_models`,
so the Windows app brings its own. Windows 11 Pro 26200 lets only SYSTEM, the Administrators group
and the user into `LOCALAPPDATA`, by `icacls` in the container on 2026-12-16. On 2026-12-16 MSVC
19.52 of Visual Studio Community 2026 built the library, the engine and the tests there, and 117 of
the 120 tests passed on Windows: the two relay tests skip without `KANNU_RELAY_TESTS`, and
`aRootReachedThroughALinkIsRefused` skips on Windows, see Storage in [The Linux
build](design.md#the-linux-build). WebRTC leaves starting Winsock to the program, which the engine
does on Windows since then: before, every offer there carried no candidates and 11 of the engine's
14 tests failed. `kannu_webrtc.dll` exports the functions of `kannu_webrtc.h` but the desktop
portal's, which are on Linux alone, and nothing else: 17 of the 21 there were that day.

## Marmot C on Windows

MDK's releases 0.21.0 to 0.23.0-rc.1 hold nothing built for Windows: MarmotKit is for Swift and
Kotlin, and Marmot C is one archive for Linux on x86_64, with `libmarmot_c.so`, `libmarmot_c.a` and
`marmot.h` (read on 2026-12-08) [1]. Marmot C is a C interface over the same runtime as MarmotKit,
by its guide [2]. It has every call Kannu makes, see [Marmot C against
MarmotKit](design.md#marmot-c-against-marmotkit).

Marmot C builds for Windows from MDK's source, as found on the CachyOS desktop on 2026-12-16:
- MDK is written for Windows too. On Windows Marmot keeps account keys in its Credential
  Manager, through `windows-native-keyring-store` [3] [4]. "Windows filesystem contracts", a
  job that every full run of MDK's CI requires, runs the tests of its storage, account and
  audit crates on Windows [5]. Marmot C's own build scripts name no Windows target.
- Built at the tag `marmotc-v0.21.0` for the Rust target `x86_64-pc-windows-gnullvm`, in the
  image `mstorsjo/llvm-mingw:20261215`, with the Rust 1.97.1 and the Odin compiler dev-2026-10
  that MDK pins [6], by MDK's release command, `cargo rustc --release --locked -p marmot-c
  --lib --crate-type cdylib,staticlib,lib`. Odin builds Marmot's Markdown parser and refuses
  to target Windows without `-windows-sdk-root`, yet its object build reads nothing there, so
  an empty folder in `ODIN_WINDOWS_SDK_ROOT` does [7]. The build took 12 minutes 26 seconds
  and made `marmot_c.dll` of 102 MB and `libmarmot_c.a` of 639 MB. The DLL exports the same
  718 functions as `libmarmot_c.so` of the Linux release. It imports Windows' own libraries,
  the Universal C Runtime and llvm-mingw's `libunwind.dll`, which ships beside it.
- MDK's C smoke test, `crates/marmot-c/examples/smoke.c`, passed against the DLL and against
  the static library, under Wine 11.23 on the desktop with no display: 108 checks each. Its
  one relay step reached no relay at `relay.example.org`, as the test allows.
- `src/windows/build-marmot-c.sh` makes that build in Docker, takes `marmot.h` from the
  Linux release, and writes an import library for Visual Studio's linker with llvm-mingw's
  `llvm-dlltool`, from the functions the DLL exports.
- On Windows itself Visual Studio's linker takes that import library, and the library's tests,
  built with Microsoft's compiler, ran Marmot C in Windows 11 Pro 26200 in the container on
  2026-12-16. Not checked: a build for the target `x86_64-pc-windows-msvc`, which needs
  Microsoft's C runtime and SDK.

## WebRTC and libsecp256k1 on Windows

LiveKit's WebRTC of the Linux app's release has a Windows build, `webrtc-win-x64-release.zip` of 114
MB [8], made with Visual Studio 2022 and `is_clang=true` [9]. Its `webrtc.lib` of 89 MB is built for
Microsoft's ABI and C++ library with the static C runtime: it names `libcmt.lib` and `libcpmt.lib`
and records `RuntimeLibrary=MT_StaticRelease`. So the call engine on Windows is built with
Microsoft's compiler or clang-cl, and a MinGW compiler cannot link it. As on Linux it can stay
sealed in a library of its own behind the C functions of `kannu_webrtc.h`, which frees the strings
it hands out itself, so the app around it may use another C runtime. `webrtc.lib` defines what
`call_engine.cc` calls, such as `CreatePeerConnectionFactory`, `CreateAudioDeviceModule` and
libvpx's VP8. It has Windows' window and screen capture through Windows.Graphics.Capture and DXGI,
as `WgcCapturerWin` and `ScreenCapturerWinDirectx`, which the app does not use, see [Screen sharing
on Windows](design.md#screen-sharing-on-windows). The engine compiles against it with MSVC 19.52,
and its tests link engines over loopback on Windows, on 2026-12-16. libsecp256k1 0.7.1 documents a
build with Visual Studio 2022 [10], and builds with Visual Studio 2026 too.

## How the app is built

How the app itself is built, Claude's choice of 2026-12-16, not put to Akira:
- The app is an MSBuild project in `src/windows/app/`, made from Visual Studio 2026's C++
  template for a WinUI 3 app with one project, since only MSBuild runs WinUI's XAML compiler.
  It links `kannu_core` and the view models from the CMake build, which writes their paths
  into `kannu-app.props` for the project to import, and the build puts `marmot_c.dll`,
  `libunwind.dll`, `kannu_webrtc.dll` and the Visual C++ runtime that CMake's
  `InstallRequiredSystemLibraries` finds beside `Kannu.exe`. It is self-contained, so no
  Windows App Runtime is installed for it: the build's folder runs as it is, unpackaged, and
  the same app packed as MSIX, below, runs from its package. Its packages are pinned in
  `packages.config`, as the template does: of nuget.org's latest releases on 2026-12-16, the
  Windows App SDK 2.7.2, C++/WinRT 3.1.261203.4, the Windows SDK build tools 10.0.28000.3231
  and the Windows Implementation Library 1.0.260126.7. The SDK's package
  `Microsoft.WindowsAppSDK` pulls in its AI, ML, search and widget parts too, so the project
  takes WinUI's package alone with the ones its package names, Base, Foundation,
  InteractiveExperiences and WebView2 1.0.3719.77, and the SDK's Runtime package, by their
  `.nuspec` files read in the container on 2026-12-17.
- The view models are plain C++ in `src/windows/models/`, one per screen over `ChatService`,
  as `kannu_models` holds them in Qt on Linux. CMake builds them with GoogleTest tests against
  `FakeChatService`, which open no window.
- The views are built in C++ over the view models, one class per screen, and hold no rule:
  they show the models' values and call into them, as the QML views do on Linux. Claude's
  choice of 2026-12-17: no view is a XAML page, so `App.xaml`, which loads WinUI's styles and
  holds Kannu's own, is the one file the XAML compiler reads and no type of the app needs an IDL
  file. A list of
  chats or messages fills each row it shows from the model's rows, and follows which rows the
  model appended, changed or, past the newest 200 messages, dropped. Every text a person reads is
  in the views and in `texts.cpp`, which turns the models' typed values into words, with the
  wording of the Linux app's `Texts.qml`.
- A text field that first shows later than its view, Claude, 2026-12-25: it is made when it is to
  show. The guest room's link stood in the start theme's text colour, white on white or black on
  black, when Windows' theme or a contrast theme changed between the start and the room's first
  link. A field that had been shown once took later changes. Calling `ApplyTemplate` on the hidden
  field did not help. `GuestRoomBar` makes the link's field at the first link, and pictures in a
  Windows VM show it readable after a change either way, after a contrast theme and in a second
  room.
- When a message counts as read, Claude's choice of 2026-12-23: once the end of the chat was on
  screen. [The chat](design.md#the-chat) has the rule for every app, which goes further than Windows
  does so far: it marks more rows than the newest, and asks that the app is in front. The view gives
  `ConversationModel::see` two facts, the chat's last row when its end is on screen and whether the
  window is shown, and the model marks the newest message. The window is not shown while it is
  minimised, the screen is off or Windows is locked. One that lies behind another program's window
  counts as shown. The list stays at its end as messages come, also when one is taller than the
  window, until the person scrolls up. Then it stays where they read, until they scroll back or send
  one from here, also while the oldest of the 200 messages go. Once none of the rows it showed is
  left, it stands at the first one, never at the end. The model's part has tests, and most of the
  view's was tried in the container on 2026-12-23.
- The icon is the Mac app's: `tools/make-icon.cpp` packs five of its pictures, 16 to 256
  pixels, into `kannu.ico` during the CMake build, and `Kannu.exe` carries it as its first
  icon resource, which Explorer and the window's title bar show.

## What was built in December, and what its tests showed

- Built on 2026-12-16 as `kannu_win_models`: `SessionModel`, `SignInModel`, `ChatListModel`,
  `ConversationModel`, `NewGroupModel` and `InviteModel`, with the rules of their Linux
  namesakes, and on 2026-12-17 `VoiceRoomModel`, below. Each gives typed values and a `changed`
  signal, never sentences. Its work runs through a `Dispatcher`, which hands each call to
  `ChatService` off the app's thread and brings the answer back to it, and drops the answer
  when the screen's model is gone by then; the app is to make one on WinUI's
  `DispatcherQueue`, and the tests make one that keeps the answers until the test runs them.
  A list of rows reports which rows it appended or changed, so a list on screen keeps its
  place when a message arrives. 29 tests, ported from the Linux model tests, passed on
  Windows in the container with the library's, 146 of 149 run and 3 skipped, and on Linux
  with AddressSanitizer and UndefinedBehaviorSanitizer.
- Built on 2026-12-17 as `Kannu.exe`: the window and chat's views, the welcome screen, the
  sign-in with a key, the list of chats and invitations, a conversation, and the dialogs for a
  new group, an invitation and the account's key, over the models above. It compiled at
  warning level 4 with no warning in the container, and the 149 tests ran there again, 146
  passed and 3 skipped.
- Built on 2026-12-17 for the voice room: `VoiceRoomModel` in `kannu_win_models`, which runs
  the library's `VoiceRoom` for the signed-in account, as `VoiceRoomModel` runs it on Linux,
  and in `Kannu.exe` the room's bar in a group's chat, with join, who is here with each
  device's link and who was seen in a room the device is not in, and below the chat list,
  while the device is in a room, its name, the microphone and leave, as `VoiceRoomBar.qml`
  and `VoiceRoomControls.qml` show them. The app makes `WebRTCCallEngine` with its default
  options, so a join opens the default microphone and speakers and tells the STUN servers of
  `Configuration::defaultStunServers()` the machine's address. 4 tests, 3 of the room's
  model ported from Linux and one that an account gets a voice room only with an engine,
  passed on Linux with AddressSanitizer and UndefinedBehaviorSanitizer and in the container,
  where 150 of the 153 tests ran and 3 were skipped, and the app compiled at warning level 4
  with no warning. Not checked: a real microphone and speakers on Windows, since no test
  opens them.
- First started on 2026-12-17, at Akira's "Yes, start it", in the container, on the desktop
  of its signed-in user: the window showed the welcome screen, with the app's icon in its
  title bar and on the taskbar, and the app made `%LOCALAPPDATA%\kannu\marmot`, ran a
  minute at 79 MB and left no fault in Windows' Application log.
- Tried with a group on 2026-12-17, at Akira's "Yes, test it", the answer to "Shall I test
  chat and the voice room in the VM with throwaway keys on the public relays?". The app in
  the container made a key, and a throwaway account on the CachyOS desktop, in a program with
  no window that ran `KannuClient`, `VoiceRoom` and `WebRTCCallEngine` with the silent device
  and no STUN server, invited it to a group over `relay.primal.net`. UI Automation drove the
  app from a task on Windows' desktop, and QEMU's monitor took its pictures. The invitation
  showed, Accept opened the group, a message from the app reached the desktop and showed
  Sent, and the desktop's answer showed under its sender's name. Before a join the room's bar
  showed "In the room:" with the desktop's account. Both sides reported the link connected
  within 4 seconds of Join, though Windows sat behind two address translations, QEMU's
  user-mode networking inside rootless Docker, and neither side asked a STUN server: a rule
  of Windows' firewall kept `Kannu.exe` from ports 3478, 5349 and 19302. The packets of the
  silent microphone reached the desktop at 50 a second. Mute stopped them and turned the
  button red, Unmute started them again, and Leave emptied the desktop's room. Not checked:
  sound arriving in Windows, which the app does not count, and a real microphone and
  speakers.
- Found by that test: Windows in the container ran 8 hours ahead, since its setup chose
  Pacific time and read QEMU's clock, which runs on UTC, as local time. The relays refused the
  first account's events, Marmot reported its publication as retried, then deferred, for
  `transport`, and the app went on saying it was publishing, still a minute after a restart
  once the clock was right. With Windows on UTC the library's relay test of chat, the voice
  room and a shared screen passed there in 12.5 seconds, the first relay test run on Windows,
  and a new key in the app was published within 8 seconds. Each row of the app's lists gave
  UI Automation, and so a screen reader, the group's or the message's id as its name, and
  neither list had a name. Since 2026-12-17 a row is named by the texts it shows, in order,
  and a list by the heading above it: in that group's history UI Automation read "Kannu
  Windows test, 11:53 AM, Stellar Kingfisher: Hei Windows 0987ede8" for the chat, "Hello
  from Kannu on Windows, 11:53 AM, Sent" for the app's message and "Stellar Kingfisher, Hei
  Windows 0987ede8, 11:53 AM" for the answer, and "Chats" and "Kannu Windows test" for the
  two lists. Not checked: Narrator itself, and moving through the app with the keyboard
  alone.
- Voice between Linux and Windows both ways, on 2026-12-17, at Akira's "does linux and windows
  voice connection work already?": the app counts no sound that arrives, so a windowless
  program in the container, built beside the tests, made a throwaway account and accepted the
  invitation of the CachyOS desktop's, both running `VoiceRoom` and `WebRTCCallEngine` with
  the silent device and no STUN server over the default relays. Both offered at once, the
  offer of the lower device stood, and the link connected a second after the joins. In 60
  seconds 3008 packets reached Linux and 2998 reached Windows, 50 a second each way. Windows
  logged "failed while negotiating: WebRTC failed" for its own offer, which the room had
  closed while the engine still made it; nothing failed. Not checked: real microphones and
  speakers, the Linux app's views in such a call, and two devices on different networks,
  since both ran on the CachyOS desktop.
- What the app's folder needs from outside it, on 2026-12-17, at Akira's "so can windows
  users now run kannu?": of the DLLs that its 34 programs and libraries import, `dumpbin
  /dependents` found every one but three in the folder or among Windows' own in System32.
  The three were the Visual C++ runtime's, which Kannu.exe alone imports and which were in
  System32 only because Visual Studio had installed them. The build now copies the runtime
  into the folder, 8 files, and a Kannu.exe started from it loaded `VCRUNTIME140.dll`,
  `VCRUNTIME140_1.dll` and `MSVCP140.dll` from the folder. Not checked: a start on a Windows
  that never had the runtime installed.

## How the app reaches people

- How the app reaches the group's Windows players: the Microsoft Store, as an MSIX package,
  under a free Company account of Taitoa Kaikille ry. Akira, 2026-12-17: "Store, as
  association", the answer to "Which route should the Windows installer take?", asked after
  "why not just exe? installer would be good. is it signed so people dont get virus reports
  from windows and or their browser". `Kannu.exe` cannot travel alone, since it loads 41
  other files from its folder. A download nobody signed gets SmartScreen's "Windows protected
  your PC" until it builds a reputation, which "can take several weeks and hundreds of clean
  installs" [11], and Chrome and Edge may warn about an uncommon download [12][13]. The Store
  signs an MSIX package itself after certification, free, and Windows then shows no warning
  [14]. A Company account is free and covers non-profits, verified with a D-U-N-S number or
  the organisation's documents, which may take a manual review of 2 to 5 business days [15].
  The routes left aside, as read on 2026-12-17: the Store under Akira's own Individual
  account, verified with Akira's ID and a selfie [15]; an unsigned installer on a GitHub
  release; and Azure Artifact Signing, about $9.99 a month, open to organisations in the EU
  but not to individuals outside the USA and Canada, with warnings until the app builds a
  reputation [14]. Defender found no threat in the app's folder that day, with signatures
  1.467.39.0.

### The test version and its installer

- Before the Store, a test version. Akira, 2026-12-23: "also can we make a testable version like
  simple exe on windows before we launch it to windows store withduns from taitoakaikille", and of
  2026-12-17 "why not just exe? installer would be good", above. Claude's reading: one file that a
  member of the group downloads and double-clicks. It installs the app's folder for that Windows
  user alone, with no administrator's question, puts Kannu in the Start menu and under Windows'
  installed apps, where it is removed, and starts it. A removal leaves the account's data where it
  is and says so. The file holds the licence texts of everything in it and is made from a build with
  no H.264, see [Video format and quality](design.md#video-format-and-quality). Nobody signs it, so
  SmartScreen warns, as above, and the person picks "Run anyway"; a PC with Smart App Control on
  [blocks an unknown, unsigned
  program](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/overview). The
  Store's app is to take over the account the test version made: on 2026-12-17 the packaged app used
  the one in `%LOCALAPPDATA%\kannu`.
- Where it is given out: on GitHub, as a pre-release on the
  [releases page](https://github.com/kaikille/kannu/releases), since 2026-12-24. Akira that day, on
  whether to put it in a folder to send to friends: "can you put that to github also the file name
  should probably tell if its installer or just non installer". So the file is
  `Kannu-windows-test-installer-<date>-<commit>.exe`, where it was `Kannu-test-setup-...`, and the
  release's tag stands on the commit the name gives. Akira on 2026-12-24, on whether to put the
  second one there: "yes always". Claude's reading: a new one goes there without asking once its
  tests in Windows have passed, and the reply says that it went.
- The test version's installer, built on 2026-12-23 in `src/windows/installer/`, and Claude's
  choices in it. NSIS 3.11 makes it on Linux in a container. NSIS and the bzip2 compression used are
  under the zlib and bzip2 licences; its better LZMA module is under the Common Public License and
  is left unused. The file is 59 MB and puts 157 MB in `%LOCALAPPDATA%\Programs\Kannu\app`. An
  update is unpacked beside that folder and takes its place by two renames, so one that is cut
  short, or finds the disk full, leaves the Kannu that was there. The next setup or removal takes
  away what it left. A setup refuses an ARM processor, a Windows before 10 version 1809, a second
  setup at the same time, and a Kannu that is newer than its own. One that finds Kannu open, and a
  removal too, asks and then closes its window as the close button does, so a room is left, and
  waits 30 seconds for it; on Cancel nothing changes, and nothing ends Kannu by force. A removal
  that finds a file open in another program names the file, and keeps Kannu's entry in Windows'
  settings when the person gives up. Its page says that the account, its key and the messages stay,
  and that signing out first deletes them. The folder `licences` in it holds the texts of Kannu, MDK
  and the 360 Rust packages in `marmot_c.dll`, SQLCipher and OpenSSL among them, Rust's standard
  library, Odin, mingw-w64, LLVM's libunwind, WebRTC, libsecp256k1, C++/WinRT, the Windows
  Implementation Library, WebView2, the Windows App SDK and the Visual C++ runtime. The last two are
  not free software: Microsoft lets an app hand on the files its build puts beside it, and asks that
  whoever gets them agrees to terms that protect them as much. So the installer's first page holds
  those terms, and its button says Agree. Kannu's own licence has a permission for these two and
  WebView2 since 2026-12-23, in `LICENSE-WINDOWS-EXCEPTION`. The AGPL asks whoever passes a program
  on to offer the source of all of it but its System Libraries, and the Free Software Foundation
  [counts Microsoft's runtime as
  one](https://www.gnu.org/licenses/gpl-faq.html#WindowsRuntimeAndGPL) only while its DLLs do not
  come with the program. That condition is the foundation's reading: version 3's own definition of
  the term does not hold it. The copyright holder [is not
  bound](https://www.gnu.org/licenses/gpl-faq.html#DeveloperViolate) and may give the file out all
  the same; a person who passes it on is. Kannu's source, and a build without Microsoft's libraries,
  anyone could pass on before too. Taitoa Kaikille ry, which the installer and the Store name as the
  publisher, is not the copyright holder, so it needs the permission as anyone else does.
- What an installer is made of: `collect.ps1` lists each source of the build with the name git has
  for its content, and `build-installer.sh` makes an installer to give out only when a commit on
  the public main branch holds the same sources, since the AGPL asks for the source of that very
  program. The file's name and its first page name that commit. With `--trial` it takes any
  build, for a test on one's own machine, and the first page says that it is a trial and not to be
  given to anyone.
- That installer tried on 2026-12-23 on Linux, under Wine 11 on a screen nobody sees, in 19 runs,
  most of them with small files in place of the app's: a first install, an update and one to an
  older version, a second setup at the same time, Kannu open, one that takes 12 seconds to leave,
  a file locked, too little space, the disk full half way, a setup ended half way, on a first
  install and on an update, and Kannu's folder as a link to another drive. Then with the real
  files: the first page with its new text, each file as it was packed, the licence for Microsoft's
  libraries among them, and a removal that left nothing of the program.
- The same installer in the container that day, a trial one with the Release build in it: the
  first page showed its whole text, 269 files with 157 MB came with the program and the licence as
  they were packed, it installed over itself, and a removal left nothing of the program. The Kannu
  it installed was never started, since it talks to public relays.
- The installer's first design, which wrote over the program's folder, tried on 2026-12-23 in the
  container, with a build kept off the public relays: marked as downloaded, it got SmartScreen's
  "Windows protected your PC" with an unknown publisher, and started from More info, then Run
  anyway. No administrator's question came. Kannu started from the last page with the account that
  was there, and stood in the Start menu and under Installed apps. An update over an open Kannu
  asked, closed it and went through. A removal left the account's data and a file a person had put
  in the folder. A build for a test relay, installed the same way, sent a message and joined a
  voice room with a partner. That was with H.264 still in the engine. The installer made of the
  engine without it was then marked, installed, started, installed again over an open Kannu and
  removed the same way. Not checked, of either design: a Windows account that is no administrator,
  Smart App Control turned on, a download through a browser, Windows 10, and a screen scaled above
  100 percent.

### The package for the Store

- Built on 2026-12-17: with `-p:KannuPackage=true` the project builds the same app as an MSIX
  package in `src/windows/build/package`, from `Package.appxmanifest`, unsigned, since the
  Store signs it. Identity's Name and Publisher, `Kannu` and `CN=Kannu`, stand in for the ones
  Partner Center gives once the association's account reserves the name. The manifest asks
  for the microphone and for `runFullTrust`, the restricted capability a desktop app runs
  with in a package. Its logos are the Mac icon's 512-pixel picture, which
  `tools/scale-picture.cpp` scales with the Windows Imaging Component during the CMake build,
  and the sizes the taskbar and the Start menu take are unplated. The package was 65 MB, and
  261 files, 172 MB, once installed. In the container it was signed
  with a certificate of its own for `CN=Kannu`, which Windows was told to trust, installed in
  the desktop's session, since `Add-AppxPackage` over SSH was refused with access denied, and
  started through its app id, as the Start menu starts it: the window showed the test
  account's chats, the logo stood on the taskbar and the Application log held no fault. The
  Windows App Certification Kit 10.0.26100.9457 passed it overall. Its two failed tests are
  optional ones, on WinUI's own files and on names it found in the libraries: General
  metadata correctness, for two of WinUI's types that share a GUID with Windows' own, and
  Blocked executables, for `CreateProcessW` in the Windows App Runtime and the strings "DNX"
  in `kannu_webrtc.dll` and "reg" in `libunwind.dll`. The packaged app used the account in
  `%LOCALAPPDATA%\kannu`, which the unpackaged app had made before the install. Not checked:
  where it keeps its data on a Windows with no such folder, where a packaged app's new files
  in AppData go to its package's own folder, and whether the Store's certification accepts
  it.

## Microphone, speaker and other programs' sound

- Choosing the microphone and the speaker, Claude, 2026-12-24: `AudioDevicesModel` in
  `kannu_win_models` holds the rules of the Linux rows Choosing devices, A chosen device that is
  gone and Listing devices, over the library's `AudioDevices`. A button with a headset in the
  controls of both rooms' bars opens the two lists, each led by "System default". What stands in
  for a picked device that is gone, and that nobody hears the person with no microphone, stands
  in the bar too, in the Linux app's words, and a screen reader reads it as it changes. The
  devices are read every 2 seconds while the lists are open or the device is in a room, and
  never otherwise. The controls below the chat list have no such button. Run in a
  Windows VM with one microphone and one speaker on 2026-12-25: the lists held what Windows lists,
  the default first, and sound went both ways with each of the two picked by its name. The only
  microphone was turned off in Windows' sound system during a call: the bar said "No microphone
  is connected, so nobody in a call hears you.", a screen reader was told it once, and the
  partner still showed as speaking. Once the microphone was back the line went and sound went
  both ways again with nothing pressed. The picks held after a restart.
- Where the choice is kept on Windows, Claude, 2026-12-24: `marmot.audio-devices` beside the
  storage's directory in `%LOCALAPPDATA%\kannu`, four lines of text with the id and the name of
  each picked device, and no file while both are the system's default. The app is unpackaged, so
  Windows gives it no settings store of its own, and the files `marmot.lock` and
  `marmot.sign-out` stand there already. Signing out deletes it, since a headset is often named
  after its owner, and so does a start that finds no account. Removing the app leaves it with
  the rest of the account's data.
- What the call engine does with a device on Windows, read on 2026-12-24 in
  `audio_device_core_win.cc` of the WebRTC that LiveKit's release `webrtc-a6e4448` was built
  from, and not run: a device's id is the one Windows gives the endpoint, and the list holds the
  endpoints that are plugged in and enabled. The system's default is the default communications
  device, which Windows' sound settings set apart from the default device. An open stream stays
  with the device that was the default as it opened. When its device goes, WebRTC's sound thread
  ends while WebRTC goes on saying that it plays or records; closing and opening the side again
  brings the sound back. The echo canceller is told both devices as the microphone opens and
  gives sound only while something plays on that speaker.
  So since 2026-12-24 the engine opens the default anew when another device becomes it, and
  opens the microphone anew after the speaker, both on Windows alone.
- A stream that Windows ends while its device stays in the list, Claude, 2026-12-25: as when the
  device's format is changed in the sound settings, another program takes the device for itself
  or a headset is away for less than 2 seconds. WebRTC goes on saying that such a stream runs, so
  `StreamWatch` in the engine keeps when each side last handed over or asked for sound, and at
  each reading of the devices, every 2 seconds, a side that had none for 2 seconds is closed and
  opened again. One that never ran since it was opened is given 4 seconds after the next try,
  then 8 and so on up to 60, since a Bluetooth headset can take seconds to start. Where nothing
  opened, the same devices are tried again after 10 seconds, since the program that had taken one
  may have given it back. On Windows alone: PulseAudio's list tells such a device apart. In a
  Windows VM on 2026-12-25 a call without this stayed silent after a changed sample rate of the
  microphone or of the speaker. With it the sound was back both ways after either, and after
  another program had taken the microphone or the speaker for itself for 8 seconds.
- Other programs' sound during a call on Windows, Claude, 2026-12-24: a game keeps its volume
  when someone joins the voice room. Windows lowers other programs by 80 percent by default
  while a stream is open on the device it gave out for calls, or one of the category
  Communications. WebRTC asks for the default in that role and sets no category. So on Windows
  "System default" is still the default communications device, but the engine asks only for its
  id and opens it by its place in the list, as a picked device is. The cost is that Windows' own
  setting for other sound during a call does nothing for Kannu. Run in a Windows VM on 2026-12-25
  beside a program that played a steady tone: during a call the tone fell to a fifth with the
  engine as it was before, and stayed as it was with this one, muted or not and with picked
  devices too. So the echo canceller that opens the microphone lowers nothing by itself. A stream
  that a test program opened on the same speaker by its id, and not by its place in the list, did
  lower the tone, and why the two differ is not known.

## Who speaks, who is muted and how loud a person is

- Who is speaking, who is muted and a lost connection, Claude, 2026-12-24: the voice room's bar
  shows them by the rules of [Rules](design.md#rules), which Windows shares. A person who speaks has
  three upright bars right after the name, as on Linux, in WinUI's colour for success, which is the
  text's colour in a contrast theme. The same bars stand before the mute button while the others
  hear this person speak. "Muted" stands in place of "Connected" and "Connecting again" in place of
  "Could not connect". The bars keep their place while hidden. A screen reader finds them as the
  texts "Speaking" and "You are speaking" and is told nothing as they come and go. The rows stay as
  they are while people speak: only what changed in one is set anew. Speech changes several times a
  second in a full room, so `VoiceRoomModel` tells the person's own in a signal apart from the rest.
  A guest room has none of the three, since its rules tell none of them. Run in a Windows VM on
  2026-12-25: the bars came and went with the partner's sound, "Muted" came as the partner muted,
  and "Connecting again" and "Connected" as the partner's program was stopped and went on. A join
  connected within a second, also right after a start. The bars for the person's own voice were not
  seen, since the VM's microphone is silent.
- The volume of a person, Claude, 2026-12-25: each person's row in the bars of the voice room and
  a guest room has a slider from 0 to 200 percent in steps of 5 and, beside it, a button with the
  percent that brings it back to 100. Not a double click: a click on a slider's track moves it on
  Windows, so two clicks would first set another volume. Where a row is narrower than 440 points
  the slider goes under the name. A row keeps its place under the mouse and the keyboard while
  names arrive and people come and go. A screen reader reads the slider as "Volume of" and the
  name. Run in a Windows VM on 2026-12-25: at 200 percent the partner's tone left the speaker
  twice as loud as at 100, at 0 nothing of it did, and a volume of 40 held after a restart.

## Push to talk, and the sounds when people come and go

- Push to talk on Windows, Claude, 2026-12-25: a check box under the microphones in the menu of
  the button with a headset, and under it a button with the key. Turned on without a key it asks
  for one at once: the next key or mouse button that is pressed and let go. Escape leaves things
  as they were, and push to talk is never on without a key. A line in the room's bar and in the
  box under the chat list says which of the three states it is, and is hidden while push to talk
  is off. It keeps the height of its longest text, so that nothing moves as the key is pressed,
  and a screen reader is not told of each press. The key has the name Windows gives it on that
  keyboard. Run in a Windows VM on 2026-12-25 with keys pressed by a program: with the key up no
  packet of sound left Windows, and with it held behind another program's window as many did as
  without push to talk, also with Shift held. Muted, the key let nothing out. After the room was
  left the key did nothing, in the next one it worked again, and the setting and the key held
  after a restart. A mouse button as the key has not been run.
- Which keys, Claude, 2026-12-25: any key but Escape, Enter and Pause, and the middle and the two
  side buttons of a mouse. Escape and Enter work the menu, Pause sends no release, and the left
  and the right button work everything else. A key is kept by its place on the keyboard, its scan
  code, so it stays the same key when the layout changes. The left and the right of a pair, such
  as Ctrl, are two keys. Keys held beside it change nothing.
- How the key is read on Windows, Claude, 2026-12-25: raw input at Kannu's window with
  `RIDEV_INPUTSINK`, which tells of keys while another program is in front, and no keyboard hook.
  The program in front gets the key as before. Windows gives raw input by the kind of device and
  not by the key, so while the device is in a room with push to talk on, Windows hands Kannu each
  key that is pressed, or each move of the mouse when the key is a mouse button. `TalkKeys` drops
  all but the chosen one at once, and nothing of the others is kept or logged. Only the kind of
  device that the key is on is asked for, and the asking ends with the room, with push to talk or
  with the app. `TalkKeys` in `kannu_win_models` holds the rules and is tested on Linux over a
  made-up source of keys, `RawTalkKeySource` in the app is the part that Windows calls.
- A release that never comes on Windows, Claude, 2026-12-25: the key counts as let go when the
  screen locks or another session takes the screen, which Windows tells the window. Nothing tells of
  Ctrl+Alt+Del and the administrator question, so while the key is held Kannu also asks Windows
  every 200 milliseconds whether that one key is down. By Microsoft's page on
  [GetAsyncKeyState](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getasynckeystate)
  Windows says no while either is on screen, which has not been run here. In a Windows VM on
  2026-12-25 the window was sent Windows' message of a locked screen with the key down, and nothing
  left Windows after it; the screen itself was not locked.
- Not handled: push to talk while a program that runs as administrator is in front, Claude,
  2026-12-25. Windows keeps that program's keys from Kannu, so nobody hears the person until they go
  to another window.
  [Microsoft](https://learn.microsoft.com/en-us/previous-versions/dotnet/articles/bb625963(v=msdn.10))
  lets only a signed program with the UIAccess right read them.
  [Discord](https://support.discord.com/hc/en-us/articles/205082178) says the same of its own push
  to talk, and has its users run Discord as administrator too. Not run here.
- Where these choices are kept on Windows, Claude, 2026-12-25: `marmot.call-choices` beside
  `marmot.audio-devices`, in lines of text: push to talk, the key, the sounds when they are off,
  and each account whose volume is not 100 with its percent. A change is written within half a
  second. Signing out deletes it, since the volumes name people, and so does a start that finds no
  account.
- The switch for the sounds when people come and go on Windows, Claude, 2026-12-25: a check box
  under the speakers in the same menu. In a Windows VM on 2026-12-25 the sound of a partner who
  left and came back was played with it on, and nothing with it off.

## Mute, deafen and who is in a room

- Mute, deafen and who is in a room on Windows, Claude, 2026-12-26: as on Linux, by
  [Voice as in Discord](design.md#voice-as-in-discord). The keys for a game are two more of `TalkKeys`,
  under the check box "Keys for mute and deafen outside Kannu", each with a button that picks it.
  `marmot.call-choices` keeps them, the check box, mute and deafen in lines of their own.
  Ctrl+Shift+M and Ctrl+Shift+D in Kannu's own window come from a keyboard hook on the window's
  thread alone, which sees no key meant for another program. WinUI's own shortcuts do nothing
  under an open dialog and repeat while the keys are held, read in its source.
  A room's buttons stand under its title where they would cut it. In a contrast theme the mark
  of who speaks is on a plate of the window's colour, as Windows puts one behind every text.
- In a Windows VM on 2026-12-26, with a partner in the room: joined deafened, the partner saw
  "muted, deafened" and no sound packet arrived in 3 seconds. Hearing again, 269 did. The
  partner's own deafening showed and went within 0.2 seconds. Ctrl+Shift+M and Ctrl+Shift+D
  switched once per press, a press of a second and a half too, in the message field, under an open
  menu and under a dialog. F8 and F9, picked for the two, switched within 0.2 seconds with another
  program's window in front, once per hold, and that window got each press as well. Muted by F8, no
  packet arrived. Mute held over a restart. The window at 640 wide, in the dark and in a contrast
  theme was looked at in pictures. Not tried: a game that reads the keyboard its own way, and a
  screen reader.

## The log of calls

- The Windows app writes down what the voice room sent, received and dropped, how each link went, and
  what Marmot answered, so that a call that fails tells why. Lari, 2026-12-27: "yes, add the rule and
  fix both on a new branch", the answer to "Do you want me to add that rule and fix points 1 and 2 on
  a new branch?", where point 2 was "The Windows app writes no call log". It is `kannu_core`'s
  `CallLog`, which a debug build on Linux has too. The rest is Claude's, 2026-12-27, not put to a
  developer:
  - Every build keeps it but the package for the Store. There is no debug build of the Windows app,
    and those who have its test version are the ones who can say what went wrong.
  - It is `marmot.voice.log` beside the storage's directory in `%LOCALAPPDATA%\kannu`, or
    `marmot-test.voice.log` for a test relay, in lines of text. Kannu sends it nowhere.
  - A line names an account by the first 8 digits of its public key, a group by the first 8 of its
    id, and the moment. Kannu writes no message, no name and no network address into it. A fault of
    Marmot's or WebRTC's stands there in their own words, so whoever passes the file on reads it
    first. A guest room is not in it.
  - A file over 2 MB is cut to its last half at a start.
  - Signing out empties it, and so does a start that finds no account. It is not deleted, since
    Windows deletes no file that is open.
- `CallLog` and the view models' part have tests, which ran on Linux on 2026-12-27, the view models
  compiled there for that alone. Not built on Windows, where `window.cpp` makes the log, and not run
  there.

## Sources

1. https://github.com/marmot-protocol/mdk/releases
2. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-c/README.md
3. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/Cargo.toml
4. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/src/keyring.rs
5. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/.github/workflows/ci.yml#L2048-L2116
6. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/scripts/install-odin.sh
7. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-markdown/build.rs
8. https://github.com/livekit/rust-sdks/releases/tag/webrtc-a6e4448
9. https://github.com/livekit/rust-sdks/blob/webrtc-a6e4448/webrtc-sys/libwebrtc/build_windows.cmd
10. https://github.com/bitcoin-core/secp256k1/blob/v0.7.1/README.md#building-on-windows
11. https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation
12. https://support.google.com/chrome/answer/6261569?hl=en
13. https://support.microsoft.com/en-us/microsoft-edge/how-can-smartscreen-help-protect-me-in-microsoft-edge-1c9a874a-6826-be5e-45b1-67fa445a74c8
14. https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options
15. https://learn.microsoft.com/en-us/windows/apps/publish/partner-center/open-a-developer-account
