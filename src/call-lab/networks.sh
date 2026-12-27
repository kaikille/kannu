#!/usr/bin/env bash
# Setup B of src/docs/call-tests.md: calls between two Linux peers behind made-up routers, each case in
# a container of its own that has no network. network_lab.py holds the cases and makes the networks.
#
#   src/call-lab/networks.sh [--times N] [--at-once N] [--no-build] [CASE...]
#
# Without a CASE it runs them all, four at once unless --at-once says otherwise. --names lists them,
# which takes the image too, since network_lab.py in there holds them.
# The results and logs are in src/call-lab/results.
#
# The containers are privileged, which making networks takes. It opens no window, microphone, keyring
# or permission question, and stops only what it started.
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
lab="$root/src/call-lab"
image=kannu-call-lab
volume=kannu-call-lab-build
times=1
at_once=4
build=yes
names_only=
cases=()

fail() { echo "networks.sh: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
  case "$1" in
    --times) times="${2:?--times needs a number}"; shift ;;
    --at-once) at_once="${2:?--at-once needs a number}"; shift ;;
    --no-build) build= ;;
    --names) names_only=yes ;;
    *) cases+=("$1") ;;
  esac
  shift
done

trap 'wait; exit 130' INT TERM

# built WHAT COMMAND...: runs it with its output in the log, and shows the end of that if it fails.
built() {
  local what="$1"; shift
  echo "building $what" >&2
  "$@" >"$lab/results/build-linux.log" 2>&1 || {
    tail -30 "$lab/results/build-linux.log" >&2
    fail "$what does not build"
  }
}

mkdir -p "$lab/results"
[ -z "$build" ] || built "the image" docker build -q --platform linux/amd64 -t "$image" "$lab"
names="$(docker run --rm --platform linux/amd64 --network none -v "$lab:/lab:ro" "$image" \
  python3 -B /lab/network_lab.py names)"
if [ -n "$names_only" ]; then echo "$names"; exit; fi
for name in ${cases[@]+"${cases[@]}"}; do
  grep -qx -- "$name" <<<"$names" || fail "unknown: $name"
done
# shellcheck disable=SC2206
[ ${#cases[@]} -gt 0 ] || cases=($names)

if [ -n "$build" ]; then
  built "the linux peer" docker run --rm --init --platform linux/amd64 \
    -v "$volume:/build" -v "$root:/kannu:ro" "$image" bash -c '
      { [ -f /build/build.ninja ] || cmake -S /kannu/src/linux -B /build -G Ninja \
          -DKANNU_BUILD_APP=OFF -DKANNU_DEPS_DIR=/build/deps; } &&
        cmake --build /build --target kannu-peer'
fi

# try CASE: one call, in a subshell with its own container and out.
try() {
  docker run -d --rm --init --name "$container" --platform linux/amd64 --network none --privileged \
    -v "$volume:/build:ro" -v "$lab:/lab:ro" -v "$out:/results" "$image" sleep infinity >/dev/null
  docker run -d --rm --init --name "$container-relay" --network "container:$container" \
    --tmpfs /app/strfry-db -v "$root/src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" \
    dockurr/strfry:1.1.3 >/dev/null
  docker exec "$container" timeout 600 python3 -B /lab/network_lab.py case "$1"
}

runs=0
missed=0
batch=()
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
for ((time = 1; time <= times; time++)); do
  for name in "${cases[@]}"; do
    [ ${#batch[@]} -lt "$at_once" ] || finish_one
    out="$lab/results/network-$name-$time"
    rm -rf "$out"
    mkdir -p "$out"
    (
      container="kannu-network-lab-$$-$runs"
      trap 'docker rm -f "$container-relay" "$container" >/dev/null 2>&1 || true' EXIT
      trap 'exit 130' INT TERM
      try "$name"
    ) >"$out/run.txt" 2>&1 &
    batch+=("$! $out")
    runs=$((runs + 1))
  done
done
while [ ${#batch[@]} -gt 0 ]; do finish_one; done
echo "$((runs - missed)) of $runs came out as expected"
[ "$missed" = 0 ]
