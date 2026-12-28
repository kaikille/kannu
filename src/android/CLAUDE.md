# The Android app

The Kotlin and Compose app. It builds in a container: `container/run.sh` without an argument lists
its commands, and [Building and testing](#building-and-testing) has them in order. The rules and
specs that every app shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

- `marmotkit/`: MarmotKit's Kotlin and libraries, unpacked from its release by the build.
- `core/`: everything that is not a view, with the names of `KannuCore`: `client/` with
  `KannuClient` behind `ChatService`, `models/`, `calls/`, `location/` and `viewmodels/`, and the
  unit tests.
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
  The live map is `location/LocationSignal.kt` for its events, `location/LocationCrypto.kt` for the
  keys and the encryption, `location/StrictJson.kt` for the one way its JSON is read,
  `location/LocationShares.kt` for the rules, over `location/PositionTransport.kt`, which
  `location/RelayPositionTransport.kt` implements, and `location/LocationShareStore.kt`, which
  `location/EncryptedShareStore.kt` implements, `location/LocationSource.kt` for the phone's own
  position, `location/MapFrame.kt` for what part of the map shows everyone,
  `location/MapPeople.kt` with the members as the map lists them, `client/RelayProof.kt` for the
  proof that a relay answered, and `viewmodels/LocationSharesModel.kt`, one for a signed-in account,
  and `viewmodels/LocationMapModel.kt`, one for an open map.
  `src/androidTest/` holds the tests against the real MarmotKit, the test relay and the real
  WebRTC, which `container/run.sh test` runs in the emulator.
- `testing/`: `FakeChatService`, `FakeCallEngine`, `MemorySecretStore`, the fake relay, store and
  phone of `FakePositions.kt` and the values the tests share.
- `app/`: the Compose views, `KannuApplication`, which holds the session, `VoiceRoomService`,
  which keeps the microphone while Kannu is not on screen, `LocationService`, which keeps the
  location, `LocationWakes.kt` with what wakes Kannu for a share, and the resources. MapLibre is in
  `views/MapPictures.kt` and `views/PeopleMap.kt` alone. `src/debug/` holds `ShotActivity`, which
  shows any screen over the fakes for the pictures, with the map's from 127.0.0.1:7778 of the
  emulator, where nothing answers unless somebody serves saved ones.
- `scripts/`: `draw-icon.java` draws the icon from the Mac app's, `make-map-styles.sh` makes the
  map's two styles from OpenFreeMap's, and `take-shots.sh` takes the pictures inside the emulator's
  container.

## Building and testing

It builds and runs in containers from one image, which a person builds once as
[src/docs/development.md](../docs/development.md#android) says. The commands run from the repository
root. Build the app and the instrumented tests; the first time downloads Gradle, the libraries,
MarmotKit's archive and WebRTC:

```bash
src/android/container/run.sh gradle assembleDebug :core:assembleDebugAndroidTest
```

Unit tests of the library, the view models and the rules of the voice room and the live map, the
verify command. They run on the JVM against the fakes and against servers on 127.0.0.1, with no
emulator, network, microphone or location:

```bash
src/android/container/run.sh gradle testDebugUnitTest
```

Start the emulator, which has no window, no sound and no network but its own loopback, and the
test relay beside it, strfry as in Linux's tests:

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

Stop the emulator and the relay, which hold up to 5 GB of memory:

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
- No test uses a real position or asks the relays for positions. `LocationTests` sends made-up ones
  to a fake relay, with the group's events on the test relay.
- `am instrument` exits 0 whatever the tests did, so run them through `run.sh test`.
- A new screen, or a state of one, gets an entry in `Shots.kt`.
