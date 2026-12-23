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
names=$(adb logcat -d -v raw -s kannu-shot | grep -v '^-' | tr -d '\r')
[ -n "$names" ]

take() {
  mkdir -p "/tmp/shots/$1"
  for name in $names; do
    show --es screen "$name" < /dev/null
    sleep 1.5
    adb exec-out screencap -p > "/tmp/shots/$1/$name.png" < /dev/null
    adb exec-out uiautomator dump /dev/tty > "/tmp/shots/$1/$name.xml" 2> /dev/null < /dev/null || true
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
