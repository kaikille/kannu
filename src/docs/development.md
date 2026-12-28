# Development

What a person does by hand once. The commands that generate the project, build and test are in each
app's own `CLAUDE.md`, which [src/CLAUDE.md](../CLAUDE.md#layout) lists.

## Tools

### Mac

- A Mac with Apple silicon. MarmotKit publishes its Mac binary for Apple silicon only.
- Xcode 27. The app is built with Xcode 27.2; its deployment targets are iOS 18.0 and macOS 15.0.
- About 6 GB of free disk and a connection for 1.4 GB: the first test run and the first Xcode
  build each download the WebRTC framework.
- Docker Desktop, for a test relay and [the call lab](../call-lab/CLAUDE.md) alone. Its x86-64
  containers run on Apple's Rosetta.
- XcodeGen and xcbeautify, from Homebrew:

  ```bash
  brew install xcodegen xcbeautify
  ```

### Linux

The packages the Linux app builds with, from Arch's repositories:

```bash
sudo pacman -S --needed cmake ninja gcc clang gtest openssl pkgconf \
  glib2 mesa libdrm libpulse libsecret libx11 qt6-base \
  qt6-declarative qt6-websockets
```

On KDE Plasma also the desktop's own style:

```bash
sudo pacman -S --needed qqc2-desktop-style
```

### Windows

- Visual Studio Community 2026 with its C++ desktop workload,
  `Microsoft.VisualStudio.Workload.NativeDesktop`, whose recommended parts hold CMake and Ninja,
  and its C++ tools for WinUI apps,
  `Microsoft.VisualStudio.ComponentGroup.WindowsAppDevelopment.VC`. The compiler was MSVC 19.52
  on 2026-12-16.
- Windows 11. The app was built in Windows 11 Pro in the dockur/windows container that
  [design.md](design.md#order-of-work) describes.

### Android

- Docker on Linux, for one image that holds the JDK, the Android SDK and the emulator, 7.9 GB.
  Nothing else is installed. On Akira's desktop it is the rootless Docker of
  [Docker on Linux](#docker-on-linux). Another machine with Docker builds the app too, and the
  emulator needs Linux.
- `/dev/kvm`, for the emulator, and 3 GB of free memory for a build and 3 GB for the emulator.
- About 10 GB of free disk: the image, and 1.5 GB of downloads and build cache in
  `~/.cache/claude-builds/kannu-android`, or the folder that `KANNU_ANDROID_CACHE` names.
- Build the image once, from the repository root, which downloads the SDK from Google and accepts
  its licences:

  ```bash
  src/android/container/run.sh image
  ```

Android Studio can open `src/android`, which was not tried.

## Docker on Linux

The Linux relay test runs its local relay in rootless Docker, whose daemon runs as the user. The
`docker` group would do without it, but the Arch wiki calls its members root equivalent [1]. Set
up on Akira's CachyOS desktop on 2026-12-12, at their "a, rootless Docker".

1. Docker, RootlessKit and slirp4netns from Arch's repositories:

   ```bash
   sudo pacman -S --needed docker rootlesskit slirp4netns
   ```

2. The user units from the AUR package docker-rootless-extras [2], built from its git clone:

   ```bash
   git clone https://aur.archlinux.org/docker-rootless-extras.git \
     ~/docker-rootless-extras && (cd ~/docker-rootless-extras && makepkg -si)
   ```

3. Check that `/etc/subuid` and `/etc/subgid` give the user a range. Each prints a line such as
   `akira:100000:65536`, which `useradd` writes on Arch:

   ```bash
   grep "^$USER:" /etc/subuid /etc/subgid
   ```

4. Start Docker as the user, and on every login after:

   ```bash
   systemctl --user enable --now docker.socket
   ```

5. Point the `docker` command at it:

   ```bash
   docker context create rootless \
     --docker "host=unix://$XDG_RUNTIME_DIR/docker.sock" && \
     docker context use rootless
   ```

The system's own `docker.service` stays off.

Sources:

- [1] https://wiki.archlinux.org/title/Docker
- [2] https://aur.archlinux.org/packages/docker-rootless-extras

## Signing

The app is signed with Akira's own developer team, the one Mismeet uses (Akira, 2026-12-05: "Done,
yes own team", to whether Kannu is signed with their own team as Mismeet is). Put the team
identifier and the iPhone's identifier where the build commands read them; both files are
git-ignored:

```bash
printf '%s\n' "TEAM_ID_HERE" > src/apple/.team-id && \
  printf '%s\n' "DEVICE_ID_HERE" > src/apple/.device-id
```

`xcrun devicectl list devices` prints the iPhone's identifier.

- The Mac app signs with the Apple Development certificate in the login keychain. The signed build
  and install commands are in [src/apple/CLAUDE.md](../apple/CLAUDE.md).
- The iPhone app signs through the team's App Store Connect key, the one Mismeet uses (Akira,
  2026-12-05: "Yes, use the key"): Xcode has no Apple Account signed in. `src/apple/.asc-key`,
  git-ignored, holds the key file's path and the issuer id, as Mismeet's `ios/.asc-key` does.
- On the Mac, MarmotKit keeps each account's key in the login keychain, where one item under the
  service `app.kannu` was on 2026-12-08. Not checked: whether a signed build reads a key back
  after a rebuild without a password dialog.

## One real call for each release

What only people can try, setup D of [call-tests.md](call-tests.md): the microphone, the speaker, echo
and the permission questions. It takes two people on two networks, about 15 minutes, and the build that
is to be released. A third person is better, on a platform that the other two do not have.

Before it:

- One person is on mobile data, on an iPhone or on a computer that uses a phone's hotspot.
- One person uses the speakers of their device, not a headset, or no echo can be heard.
- One device has never had Kannu, or its answers taken back, or the system asks nothing. On the Mac
  this takes back the one on the microphone:

  ```bash
  tccutil reset Microphone app.kannu.mac
  ```

Then, in the voice room of one group:

| Try | It passes when |
| --- | --- |
| Join on the device that never had Kannu | The system asks what [Permissions](#permissions) lists for it. After a yes the person is in the room |
| Wait for the state of the call | It says Connected within 30 seconds |
| Each says a few sentences in turn | The others hear every word, the first one too, and see who speaks |
| The person with the speakers turned up is silent while another speaks | The one who speaks does not hear themselves |
| Both speak at once, with one on speakers | Each still hears the other |
| Each mutes, says something, and unmutes | Nobody hears it, the others see the mute, and the next words are heard |
| One goes over to another microphone or speaker, a headset for example | The sound goes on |
| The person on mobile data goes to Wi-Fi | It says Connecting again, and the sound comes back by itself |
| All leave | No system still shows the microphone as in use |

- When the call does not connect, try once more with nobody on mobile data. If that works, the mobile
  network and the other router do not let the two reach each other without a TURN server, which Kannu
  has not got, see [the network lab's cases](call-tests.md#the-network-labs-cases). Write that down
  rather than call the release broken.
- Write down each platform, each kind of network and each row that did not pass. A fault becomes an
  issue on [GitHub](https://github.com/kaikille/kannu/issues), with no account, address or name of a
  person in it.
- A debug build keeps a log of the call, which names accounts by the first digits of their keys: on
  Linux in `~/.cache/kannu/voice.log`, on the Mac in the system's log under `app.kannu`. A release
  build keeps none. On Windows the test version keeps one too, in
  `%LOCALAPPDATA%\kannu\marmot.voice.log`, see
  [The log of calls](windows.md#the-log-of-calls).

## Permissions

The first time a device joins a voice room, the system asks whether Kannu may use the
microphone, and on the iPhone also whether it may reach devices on the local network. Allow
both, once per device: without the microphone Kannu does not join, and without the local
network two devices on the same Wi-Fi cannot link. Not checked: whether the Mac asks for the
local network too.

Android asks for the microphone, from version 13 for notifications, and from version 17 for devices
nearby, which is its name for the local network. Kannu joins with the microphone alone. The
notification shows that the microphone is on and has a Leave button, and without devices nearby a
member on the same Wi-Fi may not connect.

To share a screen, a person picks a display, an app or a window in the system's own picker on the
Mac. Not checked: whether macOS also asks for the Screen Recording permission the first time.
