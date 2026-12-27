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

# shellcheck source=src/call-lab/lab.sh
. "$(dirname "$0")/lab.sh"
at_once=4
names_only=
cases=()

while [ $# -gt 0 ]; do
  if common_option "$@"; then shift "$taken"; continue; fi
  case "$1" in
    --names) names_only=yes ;;
    *) cases+=("$1") ;;
  esac
  shift
done

trap 'wait; exit 130' INT TERM

[ -z "$build" ] || build_image
names="$(docker run --rm --platform linux/amd64 --network none -v "$lab:/lab:ro" "$image" \
  python3 -B /lab/network_lab.py names)"
if [ -n "$names_only" ]; then echo "$names"; exit; fi
for name in ${cases[@]+"${cases[@]}"}; do
  grep -qx -- "$name" <<<"$names" || fail "unknown: $name"
done
# shellcheck disable=SC2206
[ ${#cases[@]} -gt 0 ] || cases=($names)

[ -z "$build" ] || build_linux_peer

# try CASE: one call, in a container of its own.
try() {
  container="kannu-network-lab-$$-$runs"
  trap 'docker rm -f "$container-relay" "$container" >/dev/null 2>&1 || true' EXIT
  trap 'exit 130' INT TERM
  docker run -d --rm --init --name "$container" --platform linux/amd64 --network none --privileged \
    -v "$volume:/build:ro" -v "$lab:/lab:ro" -v "$out:/results" "$image" sleep infinity >/dev/null
  docker run -d --rm --init --name "$container-relay" --network "container:$container" \
    --tmpfs /app/strfry-db -v "$root/src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" \
    "$relay_image" >/dev/null
  docker exec "$container" timeout 600 python3 -B /lab/network_lab.py case "$1"
}

for ((time = 1; time <= times; time++)); do
  for name in "${cases[@]}"; do start "network-$name-$time" try "$name"; done
done
finish "came out as expected"
