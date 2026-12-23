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
# Android's own words on how to leave a full screen would cover it.
adb shell settings put secure immersive_mode_confirmations confirmed
adb shell settings put system accelerometer_rotation 0

show() {
  adb shell am start -S -W -n "$app/.ShotActivity" "$@" > /dev/null
}

adb logcat -c
show
missing=
names=$(adb logcat -d -v raw -s kannu-shot | grep -v '^-' | tr -d '\r')
[ -n "$names" ]

# The keyboard comes up later than the screen.
keyboard_comes() {
  adb shell "timeout 15 sh -c 'until dumpsys window InputMethod | grep isVisible=true > /dev/null; do sleep 0.5; done'" \
    < /dev/null && sleep 2
}

# Whether the message field of the view tree $1 stands above the keyboard.
is_above_keyboard() {
  top=$(adb shell dumpsys window InputMethod < /dev/null | sed -n 's/.*touchable region=SkRegion(([0-9]*,\([0-9]*\),.*/\1/p')
  bottom=$(sed -n 's/.*class="android.widget.EditText"[^>]*bounds="\[[0-9,]*\]\[[0-9]*,\([0-9]*\)\]".*/\1/p' "$1")
  [ -n "$top" ] && [ -n "$bottom" ] && [ "$bottom" -le "$top" ]
}

take() {
  mkdir -p "/tmp/shots/$1"
  for name in $names; do
    case $name in *-keyboard) keyboard=1 ;; *) keyboard=0 ;; esac
    adb shell settings put secure show_ime_with_hard_keyboard $keyboard < /dev/null
    # The dump fails now and then while a screen still moves, and exits 0 on some failures. At its end
    # it sets the rotation it found at its start, which can be the one before the screen turned.
    for _ in 1 2 3; do
      adb shell "settings put system accelerometer_rotation 0; settings put system user_rotation $2" < /dev/null
      show --es screen "$name" < /dev/null
      sleep 1.5
      [ $keyboard = 0 ] || keyboard_comes || continue
      adb exec-out screencap -p > "/tmp/shots/$1/$name.png" < /dev/null
      adb exec-out uiautomator dump /dev/tty > "/tmp/shots/$1/$name.xml" 2> /dev/null < /dev/null || true
      grep -q "rotation=\"$2\".*package=\"$app\"" "/tmp/shots/$1/$name.xml" || continue
      [ $keyboard = 0 ] || is_above_keyboard "/tmp/shots/$1/$name.xml" || continue
      continue 2
    done
    missing="$missing $1/$name"
  done
}

adb shell cmd uimode night no > /dev/null
adb shell settings put system font_scale 1.0
take light 0
adb shell cmd uimode night yes > /dev/null
take dark 0
adb shell cmd uimode night no > /dev/null
adb shell settings put system font_scale 2.0
take largest-font 0
adb shell settings put system font_scale 1.0
take on-its-side 1
adb shell settings put system user_rotation 0
adb shell am force-stop "$app"
if [ -n "$missing" ]; then
  echo "no view tree of $app, a crash, a wrong rotation or no keyboard:$missing" >&2
  exit 1
fi
