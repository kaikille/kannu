#!/bin/sh
# Runs inside the emulator's container, for `run.sh shots`: pictures of every screen that
# ShotActivity shows, and beside each the view tree that TalkBack reads.
set -eu
app=app.kannu.android
rm -rf /tmp/shots && mkdir -p /tmp/shots
adb install -r -t /kannu/src/android/app/build/outputs/apk/debug/app-debug.apk > /dev/null
adb shell settings put global window_animation_scale 0
adb shell settings put global transition_animation_scale 0
adb shell settings put global animator_duration_scale 0
adb shell settings put secure show_ime_with_hard_keyboard 0

show() {
  adb shell am start -S -W -n "$app/.ShotActivity" "$@" > /dev/null
}

adb logcat -c
show
missing=
names=$(adb logcat -d -v raw -s kannu-shot | grep -v '^-' | tr -d '\r')
[ -n "$names" ]

take() {
  mkdir -p "/tmp/shots/$1"
  for name in $names; do
    show --es screen "$name" < /dev/null
    sleep 1.5
    adb exec-out screencap -p > "/tmp/shots/$1/$name.png" < /dev/null
    # The dump fails now and then while a screen still moves, and exits 0 on some failures.
    for _ in 1 2 3; do
      adb exec-out uiautomator dump /dev/tty > "/tmp/shots/$1/$name.xml" 2> /dev/null < /dev/null || true
      grep -q "package=\"$app\"" "/tmp/shots/$1/$name.xml" && continue 2
      sleep 1
    done
    missing="$missing $1/$name"
  done
}

adb shell cmd uimode night no > /dev/null
adb shell settings put system font_scale 1.0
take light
adb shell cmd uimode night yes > /dev/null
take dark
adb shell cmd uimode night no > /dev/null
adb shell settings put system font_scale 2.0
take largest-font
adb shell settings put system font_scale 1.0
adb shell am force-stop "$app"
if [ -n "$missing" ]; then
  echo "no view tree of $app, or a crash:$missing" >&2
  exit 1
fi
