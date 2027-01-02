#!/usr/bin/env bash
# Runs a command with no network but this computer's loopback, no way to its other programs, no screen,
# no speaker, no microphone, no keyring and none of the person's own browser profiles, for the page's
# tests in a browser on Linux:
#
#   src/web/tests/closed-off.sh node --test src/web/tests/page.browser.test.mjs
#
# The relay at KANNU_TEST_RELAY, outside, is reached at the same address inside. Firefox makes no
# connection for a call where no route leads out, so one does, from an address of those kept for
# examples back to this loopback. Nor does Firefox start the sound of a page with no speaker, so there
# is a sound server with one that plays nowhere, at KANNU_TEST_SOUND. What the command puts in its
# temporary folder is deleted after it. Needs bubblewrap, iproute2, PipeWire, WirePlumber and socat.
set -euo pipefail

if pgrep -f 'reaper SteamLaunch AppId=' >/dev/null; then
  echo 'A Steam game is running. Run this once it is closed.' >&2
  exit 1
fi

port="${KANNU_TEST_RELAY##*:}"
folder="$(mktemp -d)"
trap 'kill "$bridge" 2>/dev/null; rm -rf "$folder"' EXIT
socat "UNIX-LISTEN:$folder/relay,fork" "TCP:127.0.0.1:$port" &
bridge=$!

hidden=()
for one in "$HOME/.mozilla" "$HOME/.config/mozilla" "$HOME/.config/google-chrome" "$HOME/.config/chromium" \
  "$HOME/.local/share/keyrings" "$HOME/.local/share/kwalletd" "$HOME/.ssh" "$HOME/.gnupg"; do
  [ -d "$one" ] && hidden+=(--tmpfs "$one")
done
kept=(--bind "$PWD" "$PWD" --bind "$folder" "$folder")
if [ -n "${KANNU_TEST_PICTURES:-}" ]; then
  mkdir -p "$KANNU_TEST_PICTURES"
  kept+=(--bind "$KANNU_TEST_PICTURES" "$KANNU_TEST_PICTURES")
fi

unshare --map-root-user --net \
  bash -c 'ip link set lo up && ip address add 192.0.2.1/32 dev lo &&
    ip route add default dev lo src 192.0.2.1 && exec "$@"' closed-off \
  bwrap --bind / / --dev /dev --proc /proc --tmpfs /run --tmpfs /tmp "${hidden[@]}" "${kept[@]}" \
  --unshare-user --uid "$(id -u)" --gid "$(id -g)" --unshare-pid --die-with-parent --new-session \
  --unsetenv DISPLAY --unsetenv WAYLAND_DISPLAY --unsetenv DBUS_SESSION_BUS_ADDRESS \
  --setenv TMPDIR "$folder" --setenv KANNU_TEST_SOUND "unix:$folder/sound/pulse/native" \
  bash -c '
    socat "TCP-LISTEN:$1,fork,reuseaddr,bind=127.0.0.1" "UNIX-CONNECT:$2" &
    (
      export XDG_RUNTIME_DIR="$TMPDIR/sound" XDG_CONFIG_HOME="$TMPDIR/sound" XDG_STATE_HOME="$TMPDIR/sound"
      export PIPEWIRE_CONFIG_DIR=/usr/share/pipewire
      mkdir -m 700 "$TMPDIR/sound"
      pipewire &
      until [ -S "$TMPDIR/sound/pipewire-0" ]; do sleep 0.1; done
      wireplumber &
      pipewire-pulse &
      until pactl --server "$KANNU_TEST_SOUND" list short sinks | grep -q .; do sleep 0.1; done
    ) >/dev/null 2>&1
    shift 2
    "$@"' \
  closed-off "$port" "$folder/relay" "$@"
