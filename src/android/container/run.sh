#!/usr/bin/env bash
# Builds Kannu's Android app and runs its tests in containers, so nothing is installed on the
# machine. Needs Docker and, for the emulator, /dev/kvm. Usage:
#   run.sh image            build the image, once and after a change to the Dockerfile
#   run.sh gradle ARGS      run Gradle, such as: run.sh gradle testDebugUnitTest
#   run.sh icon             draw the app's icon from the one in src/apple
#   run.sh start            start the emulator with no window, and the test relay beside it
#   run.sh test             run the instrumented tests of the last build in the emulator
#   run.sh shots DIR        picture every screen of the last debug build into DIR
#   run.sh adb ARGS         run adb against the emulator
#   run.sh stop             stop the emulator and the relay
set -euo pipefail

src="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cache="${KANNU_ANDROID_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/claude-builds/kannu-android}"
image=kannu-android
emulator=kannu-android-emulator
relay=kannu-android-relay

case "${1:-}" in
image)
  docker build -t "$image" "$src/android/container"
  ;;
gradle)
  shift
  mkdir -p "$cache/gradle" "$cache/android"
  docker run --rm --init --name kannu-android-gradle --memory 3g --cpus 4 \
    -v "$src/android:/kannu/src/android" -v "$cache:/cache" -w /kannu/src/android \
    -e GRADLE_USER_HOME=/cache/gradle -e ANDROID_USER_HOME=/cache/android \
    "$image" ./gradlew --no-daemon "$@"
  ;;
icon)
  docker run --rm --init --name kannu-android-icon --network none -v "$src:/kannu/src:ro" \
    -v "$src/android:/kannu/src/android" -w /kannu \
    "$image" java src/android/scripts/draw-icon.java
  ;;
start)
  # No network but its own loopback, which the relay shares: nothing in the emulator reaches a
  # public relay or a STUN server. At 3 GB the kernel ended it after 20 minutes of drawing maps, whose
  # names swiftshader_indirect drew as black blots.
  docker run -d --rm --init --name "$emulator" --network none --memory 5g --device /dev/kvm \
    -v "$src:/kannu/src:ro" "$image" sh -c '
      echo no | avdmanager create avd -n kannu -d pixel_7 \
        -k "system-images;android-37.2;default;x86_64" > /dev/null &&
      exec emulator -avd kannu -no-window -no-audio -no-boot-anim -no-snapshot -no-metrics \
        -gpu swangle -memory 2048 -cores 4' > /dev/null
  # The program of the relays Kannu uses. One that leaves a request without an answer would have
  # MarmotKit ask it nothing for a minute, see "Proof that a relay answered" in src/docs/map.md.
  docker run -d --rm --init --name "$relay" --network "container:$emulator" --tmpfs /app/strfry-db \
    -v "$src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" dockurr/strfry:1.1.3 > /dev/null
  docker exec "$emulator" timeout 300 sh -c '
    adb wait-for-device &&
    until [ "$(adb shell getprop sys.boot_completed)" = 1 ]; do sleep 2; done &&
    until [ "$(adb shell id -u)" = 0 ]; do adb root; sleep 1; adb wait-for-device; done &&
    adb reverse tcp:7777 tcp:7777' > /dev/null
  ;;
shots)
  # Every screen of ShotActivity, light, dark, at the largest font and with the phone on its side,
  # with what TalkBack reads beside each picture.
  mkdir -p "$2"
  out="$(cd "$2" && pwd)"
  result=0
  docker exec -i "$emulator" sh -s < "$src/android/scripts/take-shots.sh" || result=$?
  docker exec "$emulator" test -d /tmp/shots/light || exit $((result ? result : 1))
  # A picture of a screen that is gone would stay otherwise.
  rm -rf "$out/light" "$out/dark" "$out/largest-font" "$out/on-its-side"
  docker exec "$emulator" tar -C /tmp/shots -c . | tar -C "$out" -x
  exit "$result"
  ;;
adb)
  shift
  docker exec -i "$emulator" adb "$@"
  ;;
test)
  # `am instrument` exits 0 whatever the tests did, and a crash prints no count.
  apk=/kannu/src/android/core/build/outputs/apk/androidTest/debug/core-debug-androidTest.apk
  docker exec "$emulator" adb install -r -t "$apk" > /dev/null
  docker exec "$emulator" adb logcat -c
  result=$(docker exec "$emulator" timeout 900 adb shell am instrument -w \
    -e KannuTestRelay ws://127.0.0.1:7777 \
    app.kannu.core.test/androidx.test.runner.AndroidJUnitRunner | tr -d '\r') || true
  printf '%s\n' "$result"
  if ! grep -qE '^OK \([1-9]' <<< "$result"; then
    docker exec "$emulator" adb logcat -d -s kannu-test kannu AndroidRuntime TestRunner | tail -n 80
    exit 1
  fi
  ;;
stop)
  docker rm -f "$relay" "$emulator" > /dev/null
  ;;
*)
  sed -n '2,/^set /{/^#/s/^# \{0,1\}//p}' "${BASH_SOURCE[0]}"
  exit 2
  ;;
esac
