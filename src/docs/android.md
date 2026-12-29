# The Android app

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Started on 2026-12-23 under `src/android/`. The plan and every decision below: Claude, 2026-12-23,
unless a row names Akira. Akira has no working Android phone, so an emulator in a container is the
test device.

As of 2026-12-26 the chat, the voice room with the first round of
[Voice as in Discord](design.md#voice-as-in-discord), and watching a shared screen are built, and
guest rooms are not. Since 2026-12-28 the live map is too, see
[The map on Android](map.md#the-map-on-android). The 523 unit tests pass. In the emulator, on
Android 17, so do the 48 tests against the real MarmotKit and the real WebRTC: throwaway accounts
chat over a local relay and hand out the keys of a location share, two engines link over loopback,
and a screen of generated pictures arrives.

The app itself was used by hand there on 2026-12-26, on the test relay, with a second device in the
same emulator that has a made-up voice. Each saw the other come, mute, unmute and deafen, and the
app saw the second one speak. Android listed no open microphone while the app was muted or deafened,
also when it had joined muted, and one otherwise. With every UDP packet dropped both showed
"Connecting again". The packets went through again after 75 seconds, and within 2 more the two were
connected. A mute and a volume of 40 % were still there after the app was ended and started anew.

No phone has run it, nobody has listened to a call, the sounds when people come and go included, and
no other platform's app has been in a room with it.

| Part | Decision | Why |
| --- | --- | --- |
| Toolkit | Kotlin and Jetpack Compose with Material 3, no cross-platform toolkit and no web view | "no flutter. native only" (Akira, 2026-12-05), see [Decisions](design.md#decisions) |
| Modules | `marmotkit`, MarmotKit's generated Kotlin and its libraries, unpacked by the build; `core`, everything that is not a view, which corresponds to `KannuCore`; `testing`, the fakes that the tests and the pictures share; `app`, the Compose views and the system's parts, such as the service a call runs in | As `KannuCore` and `Kannu` are on the Mac. MarmotKit's Kotlin is one file of 2.5 MB, so a module of its own keeps it from being compiled again on every change to `core` |
| Lowest Android version | Android 8.0, API level 26 | MarmotKit's libraries are built for API level 26 (`android_api` in the archive's `manifest.json`). Compose UI 1.13.1 asks for 24 and WebRTC for 21 (the manifests in their archives) |
| Target version | API level 37 (`targetSdk`), compiled against 37.1 | The newest the Android plugin 9.4 supports. Compose UI 1.13.1 refuses to be compiled against anything older than 37.1 |
| ABIs | arm64-v8a, which phones have, and x86_64, which the emulator has | MarmotKit's archive also has armeabi-v7a and x86, 44 MB and 78 MB more. 32-bit phones that run Android 8 or newer are left out |
| Build tools | Gradle 9.8.1, Android plugin 9.4.1, Kotlin 2.5.0, Compose BOM 2026.12.00 (Compose UI 1.13.1, Material 3 1.5.0), JDK 21 | The newest that [Kotlin's own table](https://kotlinlang.org/docs/gradle-configure-project.html) calls fully supported together: Kotlin 2.5.0 goes up to Gradle 9.8.1 and the Android plugin 9.4.1. Gradle 9.9.4 and the Android plugin 9.5.3 are newer and past that table |
| MarmotKit | `marmotkit-android-0.21.0.zip` of the release `marmotkit-v0.21.0`, the version of the Mac's MarmotKit and Linux's Marmot C | One runtime on every platform |
| WebRTC | `libwebrtc.aar` of `webrtc-sdk/android` release v150.7871.10, with the software codecs and the package name `org.webrtc` | Built from commit `45da21b2e4`, the Mac's, [source 18 of the design](design.md#sources). The release also holds a build without software codecs, which has no VP8 of its own, and one under LiveKit's package name |
| The map | MapLibre Native 13.8.1, `org.maplibre.gl:android-sdk-opengl`, in the app and not in `core`, with its store and its log set in `MapPictures` | [Drawing the map](map.md#drawing-the-map). Its library is 11.1 MB in the app for arm64-v8a and 11.5 MB for x86_64, read from the APK |
| The keys of a position's events | `secp256k1-kmp` 0.26.0 of ACINQ, Apache License 2.0, a wrapper of libsecp256k1 | Android's own key classes do not have the curve. Linux and Windows build libsecp256k1 itself. Claude, 2026-12-28, not put to a developer |
| The relays for positions | OkHttp 4.12.0, Apache License 2.0, for their WebSockets | Android has no WebSocket of its own, MarmotKit has no call that sends an event under another key, and MapLibre brings OkHttp anyway. Claude, 2026-12-28, not put to a developer |
| Pinned downloads | Gradle fetches both archives from their GitHub releases as dependencies, and `gradle/verification-metadata.xml` holds the SHA-256 of these and of every other file the build downloads. A file with another checksum stops the build. The wrapper checks Gradle itself against the checksum in `gradle-wrapper.properties` | Gradle's own mechanism does what `CMakeLists.txt` does on Linux, for every dependency and with no code of Kannu's |
| Icons | Google's Material Symbols, as vector drawables under `app/src/main/res/drawable/`, under the Apache License 2.0. `app/src/main/assets/licenses/material-symbols.txt` names the files and holds the licence, and travels inside the app | The system's own style, with no icon library to add |
| Where it builds | In a container, `src/android/container/`, with the JDK, the Android SDK, the emulator and one system image, Android 17 without Google's services. Android Studio opens `src/android` with the same files | Nothing is installed on Akira's desktop |

## Accounts and storage on Android

- `KannuClient` in `core` is the one class that talks to MarmotKit, behind `ChatService`, with the
  names, models and errors of the Mac's. Each call runs on a background thread, since several of
  MarmotKit's calls read the database before they return.
- MarmotKit aborts most calls whose coroutine is cancelled, and Compose cancels a screen's
  coroutines when the screen goes away. So a call that changes something runs to its end in
  `KannuClient`'s own scope, and a view starts what a person asked for with `rememberCommands()`,
  which belongs to the process. A view's own scope carries only what draws that view.
- The key is kept by MarmotKit's own store for Android: an AES key inside the Android Keystore,
  which the app can use and not read, encrypts the account's key, and the result lies in the
  app's preferences. Kannu adds no store of its own, as on the Mac, where MarmotKit uses the
  keychain.
- The databases are in the directory Android leaves out of every backup, and backups and transfers
  to a new phone are off for the whole app: a copy without the Keystore's key could not be opened.
- The view models are in `core`, one per screen, as on the Mac. They hold Compose's snapshot
  state, which comes from Compose's runtime and draws nothing, as the Mac's use Observation.
- MarmotKit takes its storage for one process and keeps it until it is closed, and a call has to
  outlive the screen it was joined on. So the session and the voice room belong to the process,
  `KannuApplication`, and an activity only shows them. The activity handles a rotation and a change
  of theme or font size itself, so no draft is lost to one.
- Signing out follows [Signing out](design.md#signing-out), its later rules included. The question
  waits until every chat's admins are read, and says so when some could not be read.
- The mark of a sign-out is the file `marmot.sign-out` beside the storage's directory `marmot`, a
  JSON object with what could not be done. It names no account and no chat. One that cannot be read
  counts as a sign-out that was cut off. Where the first mark cannot be written, as on a full disk,
  the sign-out does not begin, and Kannu says that nothing was changed.
- The storage is erased in one place, where it is opened, and never by the sign-out itself: signing
  out closes the storage and opens it again, so an app that is ended in between does the same at its
  next start. A key MarmotKit could not delete has an entry in `.pending-credential-cleanups`
  inside the storage, and MarmotKit deletes it at a later start. Until then the storage stays. Both
  were seen in the emulator on 2026-12-23, with a key store that refuses to delete. A temporary file
  MarmotKit left there, whose name starts with a dot, is no entry.
- What counts as an account's directory, for the rule in [Signing out](design.md#signing-out) on a
  start that finds no account: every one under `accounts` that MarmotKit does not list, apart from
  an empty one and one that holds the setup record of the next point alone. A plain file there is
  none. With such a directory, or an `accounts` that cannot be read, Kannu deletes nothing, says
  that the account on the device could not be read, and offers to try again. Listing the accounts,
  making one and signing in refuse in the same way, so the welcome screen never stands for an
  account that is there.
- MarmotKit takes a key in, or makes one, by writing `.account-setup.json`, then the key, then the
  account's record. An app ended before the last leaves a key that no account names, beside that one
  file. Kannu then writes the missing record itself, as that of an account that is signed out, and
  has MarmotKit remove the account, which deletes the key with it. Where that fails, the storage
  stays for the next start. All of it comes before MarmotKit's `start()`, which would go on by
  itself with an account that was being made. Both cases, a key made and a key taken in, were run in
  the emulator on 2026-12-23 with MarmotKit 0.21.0, and so was that a finished sign-out, a cancelled
  sign-in and a removed account leave `accounts` empty.
- A sign-in that was cancelled closes the storage and opens it again when no account is left, as
  signing out does: the checks leave the key's id, npub and name in the cache that is not encrypted.
- An OK on the notice of a sign-out counts also when the storage is not open at that moment. The
  mark then goes when the storage opens, without the notice coming back.
- MarmotKit counts a device's own group of one among the groups it could not leave. Kannu reads
  every chat's members before the call and leaves such a group out of the count. A chat whose
  members could not be read counts as not left.
- MarmotKit reports a group that stays because of the account's other device where the account is an
  admin, by the reasons in its library. Seen with two devices of one key over the test relay on
  2026-12-23, after another admin made that account one. What it reports where the account is a
  plain member was not tried.
- A new group and an invitation keep their screen until it is known who could not be added, since
  only that screen says so: Back waits while they run.
- An open chat's model, with its draft and a message that is going out, stays with the chat list
  after the chat is closed. A message that then fails is said by a dialog with the chat's name, and
  its text is back in the chat's field.
- Unread messages are counted from the moment a group is made or its invitation is accepted, which
  Kannu tells MarmotKit then. Without that MarmotKit counts none until the chat is first marked as
  read. A message the account itself sends marks everything before it as read, which is MarmotKit's.
- A chat list that breaks says so in a line above the list, and is read again after a second.
- A chat's messages are one stop for a keyboard, which Page Up and Page Down scroll, and Tab goes on
  from there to the field and out of it again. Each message's text can take the focus, for selecting
  it by touch or mouse, so without this Tab passes every message of the chat before the field, and
  the field, which has several lines, takes Tab as text.
- The dialog that shows the key is left blank by screenshots and by the list of recent apps, and
  closes when Kannu leaves the screen. A copied key is marked as sensitive, so Android's own preview
  of the clipboard hides it.
- A debug build started with the extra `KannuTestRelay` uses that relay alone, with a storage root
  and key names of its own, as on the Mac.

## The voice room on Android

The events and the rules are those of [The voice room](design.md#the-voice-room), and since
2026-12-26 those of the first round of
[Voice as in Discord](design.md#voice-as-in-discord), apart from the keys. What Android adds,
Claude, 2026-12-23, where a row names no other day:

| Part | Decision | Why |
| --- | --- | --- |
| Where it is | The rules in `VoiceRoomModel` and WebRTC in the one file `calls/WebRtcCallEngine.kt`, both in `core`, as on the Mac. One room model per account, beside the session | The rules are tested against a fake engine, and a call goes on whatever is on screen |
| While Kannu is not on screen | A foreground service of the microphone type runs from the join until the leave is sent, or for 10 seconds when it cannot be. Its notification opens the chats, has a Leave button, and says what the others hear: that the microphone is on, muted or not working, that the person is deafened, that the room is on hold, or that nobody else is there yet | Android silences the microphone of an app that is off screen without one, and stops an app soon after its last service |
| Permissions | The microphone and, from Android 13, notifications are asked for together at the first join. Only the microphone is needed to join. Refused, the device does not join and says why | The notification is where a person sees that the microphone is on and leaves the room from another app |
| The local network, from Android 17 | Asked for with the other two, after a dialog of Kannu's own that says what it is for, once: to connect directly to members of the room, such as one on this device's own network. The dialog's other button, "Join without it", joins and never asks for it, and Back or a tap outside does not join. Refused, the device joins all the same, and until every link is connected the room says that a member on that network may not connect, and to allow nearby devices in the settings, with a button to them, then leave the room and join it again | Android 17 blocks an app built for it from sending to and receiving from addresses on the local network, UDP included, until the person allows [ACCESS_LOCAL_NETWORK](https://developer.android.com/privacy-and-security/local-network-permission). Its question speaks of devices nearby and gives no reason |
| Swiping Kannu away from the recent apps | The device leaves the room | A microphone that stays on in an app someone closed is a surprise |
| Leaving while a join is under way | Counts as soon as the step the join waits for ends: nothing is sent, and the microphone goes off again or never comes on | The Leave of the notification, a swipe and signing out can all come before the join is through |
| Sound | Android's communication mode, on a headset when one is connected and on the loudspeaker otherwise. Other apps' sound pauses for the call | As on the iPhone: a room people drop into is used hands-free |
| A choice of device | Since 2026-12-26. "Sound settings" beside Leave lists what Android offers a call: headsets over Bluetooth or a cable, the loudspeaker and the earpiece, and the microphone goes with it. A pick ends with the room, or with its device. On Android 8 to 11, while a headset hangs on a cable, the earpiece is not listed | Android gives a call one device for both, so there is no choice of a microphone apart. A pick kept from one room to the next would send a room to the earpiece days later. The old way of those versions has the loudspeaker, Bluetooth and "the other one". The emulator offers a call only a loudspeaker, so a change from one device to another was never tried |
| Mute | Since 2026-12-26 no sound packet goes out and the microphone is closed, as on Linux and Windows: every link loses its sound track, and its sending is switched off. Before the first join it is chosen beside Join, and it is kept from one room and one run to the next | The others then see who is muted without an event, see [Events](design.md#events), and Android's own mark for an open microphone goes out. This WebRTC build needs both halves. A link that has only lost its track goes on sending silence, 50 packets a second, and one that has a track and does not send opens the microphone all the same. Both were seen in the emulator on 2026-12-26 |
| Deafened | Since 2026-12-26. WebRTC's speaker mute, and the mute | The others' sound still arrives and is still decoded, so the person sees who speaks |
| The bar and the chat list | Since 2026-12-26. A chat's row lists who is in its voice room, a line each, with a mark while they speak and "Muted" or "Deafened". The bar below the chat list has the state of the call, Mute, Deafen and Leave | As on Linux and Windows |
| Volume | Since 2026-12-26. A tap on a person opens a slider from 0 to 200 %, in steps of 5. It holds for all of their devices and in every room, and is kept until the account signs out | A slider in each row would move under a finger that scrolls the list |
| Sounds when people come and go | Since 2026-12-26. The two notes of Linux and Windows, beside the call's sound and on its device. A switch in "Sound settings" turns them off | By the rules under [Events](design.md#events) |
| A phone call, or another app that takes the sound for a while | The room is on hold until the sound comes back: nothing of it is played, nothing from the microphone is sent, and the route is left alone. The room says so. It goes on where it was, muted or not | Android gives the sound to the phone call, and neither call's people should hear the other's |
| Another app that takes the sound for good, such as music someone starts | The room goes on beside it | Android never gives the sound back after that, so a room on hold would stay so |
| A microphone that does not open, or that Android gives to another app | The device stays in the room, and the room says that the others do not hear it | The person can still listen, and must not talk to nobody |
| The addresses in the first offer or answer | WebRTC's watch over the device's networks starts with the join, before the first link. A gathering that ends without any address counts as not ended, so the device waits the whole 2 seconds of [Events](design.md#events), since WebRTC reports the end only once | WebRTC starts that watch with the first link otherwise, knows no network for some 70 milliseconds, and calls the gathering complete with nothing gathered. In the emulator on 2026-12-23, 5 of 7 first links of a started app did not connect for it |
| Video section | Offered and answered open both ways with VP8, rtx, red and ulpfec and nothing else. Not built yet, Claude, 2026-12-23: H.264 after VP8, without the mark, on a phone whose decoder takes level 5.1, once a phone has drawn a card's share of 1920 by 1080. The app's own two factories then name that one entry, with no encoder behind it, read in the library's source and not run | [Video format and quality](design.md#video-format-and-quality). A card's share then reaches the phone in H.264, and a Mac still sends it VP8, by [Which format goes which way](design.md#which-format-goes-which-way) |
| A pause | `PauseWatch`, as on the Mac, on Android's `SystemClock.elapsedRealtime()`, which goes on while the phone sleeps and which nobody can set | In the emulator on 2026-12-23 Android did not pause the app: 5 minutes with the screen off, on battery and in Doze, it ran on beside its foreground service, the link stayed connected on both devices, and Android's sound system held a wake lock. With the process stopped by hand for 75 seconds the link failed on both, and 5 seconds after it ran again it sent its join and the two were linked anew. Not seen on a phone, whose maker may stop apps by rules of its own |
| Who shares a screen | Nobody. Android watches only, as the iPhone does | Round one. Sharing a phone's screen is not built |
| Drawing a shared screen | The engine keeps the newest picture of each link and draws it on the surfaces the view gives it, with WebRTC's own `EglRenderer`. A surface has as many pixels as the picture, and Android scales it to the view, which has the picture's shape, so the keyboard changes nothing for the renderer. In an upright window the view lies in a black band as wide as the window, 16:9, at most 360 dp high and at most half of the height the messages have, between the room's bar and the messages. A surface that comes later, as when the screen fills the display, shows the newest picture at once, and one that gets another size, since the shared picture did, is drawn anew | WebRTC stays in the one file that imports it. A still screen sends one picture a second, which a new surface would otherwise wait for. `EglRenderer`, given no aspect ratio, stretches a picture to its surface. In the emulator on 2026-12-23 it also went on drawing at the size its surface had first, which cut the picture off |
| Which screen | The first sharing device in the room's list, as on the Mac. Its row says that it shares | Choosing between two shares is not built |
| A phone on its side | In a window under 480 dp high and at least 600 dp wide, the room's bar and the shared screen stand beside the messages and the message field while this device is in the room, and the bar does outside of it too once the keyboard leaves under 160 dp. The screen gets half of the width and the height that the bar leaves. In every window the message field keeps its height, and what stands above it gives way: a screen left with less than 48 dp, as with the keyboard open, is not shown until there is room again | One above the other, the bar and the screen left nothing for the messages and pressed the field to a line |
| Filling the display | A tap on the screen fills the display with it, without the system's bars, and a tap there or Back closes it. Only one finger that stays where it came down is a tap, so a drag or a pinch does nothing. After 3 seconds without a picture the chat is back, and a picture within the next 10 seconds fills the display again, unless the person left the chat meanwhile. The phone turns when Android's auto-rotate is on, and stays awake while it shows a screen | As on the iPhone. A computer's screen is wide, and a watcher does not touch the phone. At 400 kbit/s a page at rest left up to 4 seconds between two pictures, see [Video format and quality](design.md#video-format-and-quality) |
| Signing out | The sign-out's mark is written first, then the device leaves the room, then the account is removed. A mark that cannot be written leaves the device in the room, its microphone and its notification as they were | The others see the leave, which needs the account's key. An app ended in between asks at its next start whether to finish. The text says that nothing was changed |

Not built on Android: sharing the phone's screen, choosing between two shares, watching as a choice,
zooming into a screen, push to talk, and what the second and the third round of
[Voice as in Discord](design.md#voice-as-in-discord) brought to Linux and Windows.

### Who speaks, on Android

Claude, 2026-12-26. The rules are those of Linux and Windows, under [Events](design.md#events): 45
decibels below the loudest there is, or louder, is speech, looked at five times a second and held
for 0.8 seconds. WebRTC's library for Android gives no loudness for them, so Kannu gets it in two
ways:

- Of the others, from the sound itself: all samples of the newest 20 ms together, as Linux and
  Windows get it, before the volume the person set.
- Of the person at the device, from WebRTC's statistics, which have the loudest sample of about the
  last 0.1 seconds alone. That lies above the loudness of the sound it is in, so Kannu takes 12
  decibels off.

The 12 were measured on 2026-12-26 on the computer, with WebRTC's rule for that number written in
Python, on the voice of [What the Linux tests showed](design.md#what-the-linux-tests-showed). At
full level, 15 and 25 dB lower, each alone and in noise at -60, -50 and -45, the two ways agreed in
93 to 100 % of the looks. Noise alone at -48 or fainter lit neither. With 10 the noise at -48 lit
the mark in 11 % of the looks, and with 14 the two agreed on the faintest voice in 85 %. No phone's
microphone has been tried.

In the emulator the same day, on made-up syllables of half a second, the person's own sound counted
as loud for 0.2 to 0.3 seconds longer than it did for the others, since that number of WebRTC's
falls by 12 decibels in each 0.1 seconds.
