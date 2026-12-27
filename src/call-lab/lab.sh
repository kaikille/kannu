# shellcheck shell=bash
# What pair.sh and networks.sh share, which source it: their common options, the build of the image and
# the Linux peer, and the calls that run at once. Not run by itself.

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
lab="$root/src/call-lab"
image=kannu-call-lab
volume=kannu-call-lab-build
relay_image=dockurr/strfry:1.1.3
times=1
build=yes

fail() { echo "$(basename "$0"): $*" >&2; exit 2; }

# common_option ARGUMENT...: takes the first if it is an option of both scripts, and puts how many words
# it was in `taken`.
common_option() {
  taken=1
  case "$1" in
    --times) times="${2:?--times needs a number}"; taken=2 ;;
    --at-once) at_once="${2:?--at-once needs a number}"; taken=2 ;;
    --no-build) build= ;;
    *) return 1 ;;
  esac
}

# built WHAT COMMAND...: runs it with its output in a log, and shows the end of that if it fails.
built() {
  local what="$1" log="$lab/results/build-${1// /-}.log"; shift
  mkdir -p "$lab/results"
  echo "building the $what" >&2
  "$@" >"$log" 2>&1 || {
    tail -30 "$log" >&2
    fail "the $what does not build"
  }
}

in_lab() { docker run --rm --init --platform linux/amd64 -v "$volume:/build" "$@"; }

build_image() { built image docker build -q --platform linux/amd64 -t "$image" "$lab"; }
build_linux_peer() {
  built 'linux peer' in_lab -v "$root:/kannu:ro" "$image" bash -c '
    { [ -f /build/build.ninja ] || cmake -S /kannu/src/linux -B /build -G Ninja \
        -DKANNU_BUILD_APP=OFF -DKANNU_DEPS_DIR=/build/deps; } && cmake --build /build --target kannu-peer'
}

runs=0
missed=0
batch=()

# start NAME COMMAND...: one call in a subshell, once fewer than at_once are under way. Its results go to
# results/NAME, which the command finds in `out`, and what it says into run.txt there.
start() {
  [ ${#batch[@]} -lt "$at_once" ] || finish_one
  out="$lab/results/$1"; shift
  rm -rf "$out"
  mkdir -p "$out"
  ("$@") >"$out/run.txt" 2>&1 &
  batch+=("$! $out")
  runs=$((runs + 1))
}

# Waits for any call under way, since some take three times as long as others, says what it said and
# counts it if it missed.
finish_one() {
  local at
  while true; do
    for at in "${!batch[@]}"; do
      kill -0 "${batch[at]%% *}" 2>/dev/null && continue
      wait "${batch[at]%% *}" || missed=$((missed + 1))
      cat "${batch[at]#* }/run.txt"
      unset "batch[at]"
      return
    done
    sleep 0.5
  done
}

# finish WHAT: waits for the rest, says how many of all were WHAT, and is false if one was not.
finish() {
  while [ ${#batch[@]} -gt 0 ]; do finish_one; done
  echo "$((runs - missed)) of $runs $1"
  [ "$missed" = 0 ]
}
