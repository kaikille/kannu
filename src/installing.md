# Installing Kannu

What installing Kannu puts where on a Mac and an iPhone, on Linux and on Windows, what it changes
and how each part comes out again. A coding agent such as Claude Code can install or remove it from
this page, in a clone of this repository. The one thing given out so far is a test version for
[Windows](#on-windows). The other apps are built from the clone and installed with the commands in
[src/apple/CLAUDE.md](apple/CLAUDE.md) and [src/linux/CLAUDE.md](linux/CLAUDE.md), the Apple apps
signed as [src/docs/development.md](docs/development.md) sets up. Paths in the clone are given from
its root.
[Linux](#on-linux) and [Windows](#on-windows) have sections of their own.

## What goes where

| What | Where | From |
| --- | --- | --- |
| The Mac app | `/Applications/Kannu.app`, bundle identifier `app.kannu.mac`, 155 MB with the WebRTC and MapLibre frameworks inside | the signed Mac build, `src/apple/build/Build/Products/Debug/Kannu.app`, copied with `ditto` |
| The iPhone app | the iPhone, bundle identifier `app.kannu.ios` | the signed iPhone build, `src/apple/build/Build/Products/Debug-iphoneos/Kannu.app`, installed with `xcrun devicectl` |
| The signing setup | `src/apple/.team-id`, `src/apple/.device-id` and `src/apple/.asc-key`, git-ignored | written by hand, as `src/docs/development.md` says |
| The build | `src/apple/Kannu.xcodeproj`, `src/apple/build` and `src/apple/KannuCore/.build`, git-ignored, about 11 GB together after the builds and tests in `src/apple/CLAUDE.md` | XcodeGen, Xcode and `swift test` |
| Downloaded frameworks | `~/Library/Caches/org.swift.swiftpm/artifacts`, one file per archive: WebRTC 687 MB, MapLibre for iPhone 167 MB and for Mac 114 MB, MarmotKit for iPhone 81 MB and for Mac 41 MB | Swift Package Manager, at the first resolve |

## What the Mac app keeps

The Mac app runs in the macOS sandbox, so it writes its files only inside its container,
`~/Library/Containers/app.kannu.mac`, which macOS makes for it. By the code, the container
holds:

- `Data/Library/Application Support/Kannu/marmot`: MarmotKit's databases, kept out of backups.
  The keys that encrypt them stay on the Mac.
- `Data/Library/Preferences/app.kannu.mac.plist`: the choices for the sound of calls, such as the
  push-to-talk key, the picked microphone and each person's volume, once one was changed, and that
  the map's first line was read.
- `Data/Library/Caches/voice.log`: what the voice room sent and received, written by debug builds
  only. The same lines go to the system log under the subsystem `app.kannu`, where macOS drops
  old entries by itself.
- `Data/Library/Application Support/app.kannu.mac/.mapbox`, from the first look at the map on: the
  map's data for the areas looked at, at most 50 MB. Once the app can save areas, those too, up to
  50 MB each.
- Once the app has the map's places: `Data/Library/Application Support/Kannu/places`, the file of
  shops and other places.

Not checked: what the container holds. It was not listed, so that macOS would put no permission
question on the screen.

Each account's key is a password item in the login keychain under the service `app.kannu`, which
MarmotKit writes. Beside it, under `app.kannu.location-shares`: a Stop of the phone's location share
that the group has not been told of yet. In an app started on a test relay the two are
`app.kannu.test` and `app.kannu.test.location-shares`.

The first time the Mac joins a voice room, macOS asks whether Kannu may use the microphone and
keeps the answer. Not checked: where macOS keeps it, since its privacy database could not be read
here, and whether macOS asks about the local network or screen recording too.

## What the iPhone app keeps

From the code, not checked on the phone:

- The app's container holds MarmotKit's databases under `Library/Application Support/Kannu/marmot`,
  kept out of backups, and in debug builds `Library/Caches/voice.log`. From the first look at the
  map on it also holds the map's data under `Library/Application Support/app.kannu.ios/.mapbox`, at
  most 50 MB. Once the app can save areas and has the map's places, up to 50 MB more for each area
  the person saved, and the file of shops and other places under
  `Library/Application Support/Kannu/places`.
- Its settings hold that a location share runs, with no group and no place.
- Each account's key is in the iPhone's keychain under the service
  `app.kannu.after-first-unlock-v1`, readable after the first unlock and only on that iPhone, as
  MarmotKit 0.21.0 writes it. The keys of the location shares that this iPhone runs are under
  `app.kannu.location-shares`, readable at the same times and only on that iPhone too.
- The iPhone asks whether Kannu may use the microphone and reach devices on the local network the
  first time it joins a voice room, and keeps both answers. When the person first shares their
  location it asks for that, and whether Kannu may use it while it is closed.

## Removing it

None of this was run on the Mac or the iPhone this page was written on. An account whose key is
saved nowhere else is gone for good once its keychain item is deleted.

On the Mac:

- Quit Kannu and delete `/Applications/Kannu.app`.
- Delete the container `~/Library/Containers/app.kannu.mac`. Not checked: whether macOS deletes
  it with the app.
- Delete the keychain items, one per account. Each run deletes one and fails once none is left:

  ```bash
  security delete-generic-password -s app.kannu
  ```

- Delete what is left of a Stop of the phone's location share, the same way. With nothing left the
  command fails at once:

  ```bash
  security delete-generic-password -s app.kannu.location-shares
  ```

- Make macOS forget the microphone answer:

  ```bash
  tccutil reset Microphone app.kannu.mac
  ```

On the iPhone, delete the app from the home screen, or from the clone's root while the phone is
connected and unlocked:

```bash
xcrun devicectl device uninstall app \
  --device "$(cat src/apple/.device-id)" app.kannu.ios
```

Not checked: whether iOS deletes the app's keychain items with it.

In the clone, delete `src/apple/Kannu.xcodeproj`, `src/apple/build` and
`src/apple/KannuCore/.build`, or the whole clone, which takes the signing setup with it. The
downloaded frameworks in `~/Library/Caches/org.swift.swiftpm/artifacts` are the files whose
names hold `livekit_webrtc_xcframework`, `marmotkit` and `maplibre`. Swift Package Manager
downloads them again when a build needs them.

## On Linux

Built and installed on Akira's CachyOS desktop on 2026-12-13, under `~/.local`, the prefix the
install build is configured with in [src/linux/CLAUDE.md](linux/CLAUDE.md). Installing needs no root.
`src/linux/build-release/install_manifest.txt` lists every file the last install wrote.

| What | Where | From |
| --- | --- | --- |
| The app | `~/.local/bin/kannu`, 6.4 MB | the Release build in `src/linux/build-release`, installed with `cmake --install` |
| Its libraries | `~/.local/lib/kannu/libmarmot_c.so`, 111 MB, and `libkannu_webrtc.so`, 14 MB, which the app finds through its RUNPATH `$ORIGIN/../lib/kannu` | Marmot C's release archive and the build |
| Its menu entry | `~/.local/share/applications/app.kannu.desktop` | `src/linux/app/app.kannu.desktop.in`, with the app's full path filled in |
| Its icon | `~/.local/share/icons/hicolor/<size>/apps/app.kannu.png` at 16, 32, 64, 128, 256 and 512 pixels | the Mac's icon set in `src/apple/Kannu/Assets.xcassets/AppIcon.appiconset` |
| The builds | `src/linux/build`, 2.5 GB with the downloaded Marmot C and WebRTC, and `src/linux/build-release`, 92 MB, git-ignored | CMake |

What the app keeps:

- `~/.local/share/kannu/marmot`, or `$XDG_DATA_HOME/kannu/marmot`, mode 700: Marmot C's
  databases. A debug build started with `--test-relay` keeps its accounts in
  `~/.local/share/kannu/marmot-test` instead. Beside the folder lie `marmot.lock`, which keeps a
  second Kannu out, and after a sign-out, until the app has shown how it went, `marmot.sign-out`.
- `~/.config/Kannu/settings.ini`, or `$XDG_CONFIG_HOME/Kannu/settings.ini`: the microphone and the
  speaker picked in the app, by the sound system's names for them. There from the first pick on.
- `~/.config/Kannu/call-choices.ini` beside it, readable by the user alone: whether push to talk and
  the sounds of people who come and go are on, and the volume of each person whose volume was
  changed, by their public key. There from the first change on. The push-to-talk key itself is kept
  by the desktop, after a sign-out too.
- Each account's key in the desktop's keyring through the Secret Service, under the service
  `app.kannu`, or `app.kannu.test` for the test relay. On KDE Plasma, KWallet holds them.
- Beside it, as "Kannu location sharing": a Stop of the phone's location share that the group has
  not heard of yet, with the share's id, group and end. There only while one waits.
- `~/.cache/kannu/voice.log`, or `$XDG_CACHE_HOME/kannu/voice.log`, mode 600: what the voice room
  and Marmot sent and received, written by debug builds only. It names accounts by the first digits
  of their keys. A debug build empties it at a sign-out, and a release build leaves it as it is.
- `~/.cache/kannu/map`, or `$XDG_CACHE_HOME/kannu/map`, mode 700: the map's pictures of the areas
  looked at, at most 50 MB. A debug build started with `--test-relay` keeps them in `map-test`
  beside it.
- `~/.config/Kannu/map.ini`: that the person has read which server the map's pictures come from,
  and the address of another one for who set it by hand. There from the first of the two on.
- Once the app has the map's places: `~/.cache/kannu/places`, the file of shops and other places,
  12.5 MB.

Signing out in the app deletes the account's key, the databases, both of the files in
`~/.config/Kannu` that the calls use, and the map's pictures. Of `map.ini` it leaves only an address
set by hand. A start that finds no account deletes the calls' two files and the map's pictures as
well, and in a debug build empties the log. Once the app has the file of places, that goes too.

Linux asks no permission for the microphone. Each screen share goes through the desktop's own
picker.

Removing it, from the clone's root once Kannu has quit. Not run here:

```bash
xargs -d '\n' rm -v -- < src/linux/build-release/install_manifest.txt && \
  rmdir ~/.local/lib/kannu
```

Then delete `~/.local/share/kannu`, `~/.config/Kannu` and, where there is one, `~/.cache/kannu`,
and each account's key from the keyring. Not checked: a command that deletes the
keys, since the keyring was not read here. An account whose key is saved nowhere else is gone for
good once its key is deleted.

## On Windows

One file, `Kannu-windows-test-installer-<date>-<commit>.exe`, installs the test version for the
Windows user who runs it, with no administrator's question. It is under Assets on the
[releases page](https://github.com/kaikille/kannu/releases), and
[src/windows/CLAUDE.md](windows/CLAUDE.md) says how it is made. `Kannu.exe` alone does not run,
since it loads other files from its folder. Nobody signs the installer, so Windows says "Windows
protected your PC" when it was downloaded, and More info, then Run anyway, starts it. Its window can
take half a minute to show.

| What | Where | From |
| --- | --- | --- |
| The app, 157 MB | `%LOCALAPPDATA%\Programs\Kannu\app`, with its libraries, its uninstaller and the folder `licences` | the setup, which unpacks an update beside it as `new-...` first |
| Its menu entry | `Kannu` in the Start menu, `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Kannu.lnk` | the setup |
| Its entry in Windows' settings | the registry key `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\KannuTest` | the setup |

What the app keeps:

- `%LOCALAPPDATA%\kannu\marmot`: Marmot C's databases, and beside it the files `marmot.lock` and,
  until a sign-out is over and read, `marmot.sign-out`. A build for a test relay keeps its accounts
  in `marmot-test` there instead.
- `%LOCALAPPDATA%\kannu\marmot.audio-devices`: the microphone and the speaker the person picked, by
  their names, once they picked one. Signing out deletes it.
- `%LOCALAPPDATA%\kannu\marmot.call-choices`: push to talk and its key, whether a sound tells that
  people come and go, and the volume of each person whose volume was changed, by their public key.
  Signing out deletes it.
- `%LOCALAPPDATA%\kannu\marmot.voice.log`: what the voice room and Marmot sent and received, at
  most 2 MB at a start. It names accounts by the first digits of their keys. Signing out empties it.
  The package for the Store keeps none.
- Once the app has the map: `map` and `places` beside `marmot`, the map's pictures of the areas
  looked at, at most 50 MB, and the file of shops and other places, 12.5 MB.
- Each account's key in Windows' Credential Manager, under the service `app.kannu`, or
  `app.kannu.test` for the test relay.

Windows asked no permission for the microphone in the tests.

Removing it: to delete the account too, sign out in Kannu first, under "Your key". Then open
Windows' settings, Apps, then Installed apps, or Apps & features on Windows 10, and remove "Kannu
(test version)". The removal closes an open Kannu and takes away the three parts in the table. It
leaves files a person put in the folder, and without a sign-out the account's data and key, which
the next install uses.
