#!/usr/bin/env bash
# Setup A of src/docs/call-tests.md: two peers in one call on this machine, over a relay of its own
# that nothing else reaches. The first peer makes the group and invites the second.
#
#   src/call-lab/pair.sh [--times N] [--at-once N] [--no-build] [--turn] [--break WHAT] [FIRST SECOND]
#
# FIRST and SECOND are mac or linux; without them it runs mac linux and then linux mac. --break
# breaks one thing, in the second peer where it is a peer's, and passes when the reason fits:
# fingerprint, silent, relay or turn. With --turn the call goes through a TURN server of its own and no
# other way, and --break turn leaves that server out. Two calls run at once unless --at-once says
# otherwise, each with a relay and ports of its own. The results and logs are in src/call-lab/results.
#
# It opens no window, microphone, keyring or permission question, and stops only what it started.
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
lab="$root/src/call-lab"
image=kannu-call-lab
volume=kannu-call-lab-build
times=1
at_once=2
build=yes
broken=
turn=
pairs=()

fail() { echo "pair.sh: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
  case "$1" in
    --times) times="${2:?--times needs a number}"; shift ;;
    --at-once) at_once="${2:?--at-once needs a number}"; shift ;;
    --no-build) build= ;;
    --turn) turn=yes ;;
    --break) broken="${2:?--break needs fingerprint, silent, relay or turn}"; shift ;;
    mac | linux)
      case "${2:-}" in mac | linux) ;; *) fail "name two peers, each mac or linux" ;; esac
      pairs+=("$1 $2"); shift ;;
    *) fail "unknown: $1" ;;
  esac
  shift
done
[ ${#pairs[@]} -gt 0 ] || pairs=("mac linux" "linux mac")
case "$broken" in
  '') expected= ;;
  fingerprint) expected=connection ;;
  silent) expected=sound ;;
  relay) expected=relay ;;
  turn) expected=connection turn=yes ;;
  *) fail "unknown to --break: $broken" ;;
esac

work="$(mktemp -d "${TMPDIR:-/tmp}/kannu-lab.XXXXXX")"
pids=()
stop_peers() {
  local pid
  for pid in ${pids[@]+"${pids[@]}"}; do kill "$pid" 2>/dev/null || true; done
  docker rm -f "$relay-first" "$relay-second" "$relay-turn" "$relay" >/dev/null 2>&1 || true
  for pid in ${pids[@]+"${pids[@]}"}; do wait "$pid" 2>/dev/null || true; done
  pids=()
}
trap 'rm -rf "$work"' EXIT
trap 'wait; exit 130' INT TERM

in_lab() { docker run --rm --init --platform linux/amd64 -v "$volume:/build" "$@"; }

build_linux() {
  docker build -q --platform linux/amd64 -t "$image" "$lab" >/dev/null
  in_lab -v "$root:/kannu:ro" "$image" bash -c '
    { [ -f /build/build.ninja ] || cmake -S /kannu/src/linux -B /build -G Ninja \
        -DKANNU_BUILD_APP=OFF -DKANNU_DEPS_DIR=/build/deps; } && cmake --build /build --target kannu-peer'
}
build_mac() {
  swift build --package-path "$root/src/apple/KannuCore" --product kannu-peer
}

if [ -n "$build" ]; then
  mkdir -p "$lab/results"
  for platform in linux mac; do
    case " ${pairs[*]} " in *" $platform "*) ;; *) continue ;; esac
    echo "building the $platform peer"
    "build_$platform" >"$lab/results/build-$platform.log" 2>&1 || {
      tail -30 "$lab/results/build-$platform.log" >&2
      fail "the $platform peer does not build"
    }
  done
fi

# peer PLATFORM PLACE OTHER [ARGUMENTS]: starts one, its output in PLACE.out and its log in PLACE.log.
peer() {
  local platform="$1" place="$2" other="$3"; shift 3
  local arguments=(--name "$place-$platform" --relay "ws://127.0.0.1:$port" --peers 2 "$@")
  [ -z "$turn" ] || arguments+=(--turn "turn:127.0.0.1:$turn_port" --turn-user kannu --turn-password lab --turn-only)
  if [ "$platform" = mac ]; then
    mkdir "$own/$place"
    "$root/src/apple/KannuCore/.build/debug/kannu-peer" --folder "$own/$place" --loopback \
      "${arguments[@]}" >"$out/$place.out" 2>"$out/$place.log" &
  else
    # Beside the relay, whose 127.0.0.1 is then its own. A peer on the Mac offers the Mac's
    # 127.0.0.1, which Docker gives containers under another address. Through TURN both send to the
    # server alone, which is beside the relay too.
    local reach='--loopback'
    [ "$other" = linux ] || [ -n "$turn" ] ||
      reach='--reach "$(getent ahostsv4 host.docker.internal | awk "NR == 1 { print \$1 }")"'
    in_lab --name "$relay-$place" --network "container:$relay" \
      -e DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/kannu-tests-use-no-keyring \
      "$image" bash -c "mkdir /tmp/peer && exec /build/kannu-peer --folder /tmp/peer $reach \"\$@\"" \
      kannu-peer "${arguments[@]}" >"$out/$place.out" 2>"$out/$place.log" &
  fi
  pids+=($!)
}

result() { grep '^{' "$out/$1.out" 2>/dev/null || echo '{"passed":false,"failure":"no result"}'; }

# The reason of the peer that found it, the earliest stage where both did.
reason() {
  local found stage
  found="$({ result first; result second; } | grep -v '"foundHere":false' || true)"
  for stage in 'no result' relay invite signalling connection sound; do
    case "$found" in *"\"failure\":\"$stage\""*) echo "$stage"; return ;; esac
  done
}

# run FIRST SECOND: one call, in a subshell with its own relay, port, own and out.
run() {
  local started=$SECONDS broken_peer=() npub= ports=(-p "127.0.0.1:$port:$port")
  [ -z "$turn" ] || ports+=(-p "127.0.0.1:$turn_port:$turn_port/udp")
  : >"$out/first.out"
  : >"$out/second.out"
  sed "s/port = .*/port = $port/" "$root/src/linux/core/tests/strfry.conf" >"$own/strfry.conf"
  docker run -d --rm --init --name "$relay" "${ports[@]}" --tmpfs /app/strfry-db \
    -v "$own/strfry.conf:/etc/strfry.conf:ro" dockurr/strfry:1.1.3 >/dev/null
  until curl -s -o /dev/null -H 'Accept: application/nostr+json' "http://127.0.0.1:$port"; do
    [ $((SECONDS - started)) -lt 30 ] || fail "the relay does not answer"
    sleep 0.2
  done
  if [ -n "$turn" ] && [ "$broken" != turn ]; then
    # It passes on between two addresses of its own, both 127.0.0.1.
    in_lab -d --name "$relay-turn" --network "container:$relay" "$image" \
      turnserver -n --verbose --no-cli --no-tls --no-dtls --lt-cred-mech --realm=kannu-lab \
      --user=kannu:lab --listening-port="$turn_port" --relay-ip=127.0.0.1 --allow-loopback-peers \
      --log-file=stdout --pidfile=/tmp/turnserver.pid >/dev/null
    # Not with grep -q, which stops at the line and so ends the other command with an error.
    until docker logs "$relay-turn" 2>&1 | grep 'UDP listener opened' >/dev/null; do
      [ $((SECONDS - started)) -lt 60 ] || fail "the TURN server does not start"
      sleep 0.2
    done
  fi
  case "$broken" in fingerprint | silent) broken_peer=(--break "$broken") ;; esac
  [ "$broken" != relay ] || docker pause "$relay" >/dev/null

  peer "$2" second "$1" --order 1 ${broken_peer[@]+"${broken_peer[@]}"}
  while [ -z "$npub" ]; do
    npub="$(sed -n 's/^npub //p' "$out/second.out")"
    kill -0 "${pids[0]}" 2>/dev/null || break
    sleep 0.2
  done
  if [ -n "$npub" ]; then
    peer "$1" first "$2" --order 0 --invite "$npub"
    while kill -0 "${pids[0]}" 2>/dev/null || kill -0 "${pids[1]}" 2>/dev/null; do
      if [ $((SECONDS - started)) -gt 400 ]; then echo "  stopped after 400 seconds"; break; fi
      sleep 0.2
    done
  else
    # The second found the fault before the first was started.
    echo '{"passed":false,"failure":"none","foundHere":false}' >"$out/first.out"
  fi
  [ -z "$turn" ] || docker logs "$relay-turn" >"$out/turn.log" 2>&1 || true
  stop_peers

  local why
  why="$(reason)"
  echo "  first:  $(result first)"
  echo "  second: $(result second)"
  local passed route=direct
  [ -z "$turn" ] || route=turn
  passed="$(cat "$out/first.out" "$out/second.out" | grep -c '"passed":true' || true)"
  # Each side has made the offer once.
  local offers
  offers="$(cat "$out/first.out" "$out/second.out" | grep -o '"offered":[0-9]*' | tr '\n' ' ' || true)"
  if [ -n "$broken" ]; then
    echo "  the reason named is ${why:-none}, expected $expected, $((SECONDS - started)) s"
    [ "$why" = "$expected" ]
  elif [ "$passed" != 2 ]; then
    echo "  failed: ${why:-no reason}, $((SECONDS - started)) s, logs in ${out#"$root/"}"
    return 1
  elif [ "$offers" != '"offered":1 "offered":0 "offered":0 "offered":1 ' ]; then
    echo "  failed: each side should offer once, in turns: $offers"
    return 1
  elif [ "$(cat "$out/first.out" "$out/second.out" | grep -o "\"route\":\"$route\"" | wc -l)" -ne 4 ]; then
    echo "  failed: not every link went $route"
    return 1
  else
    echo "  passed, $((SECONDS - started)) s"
  fi
}

runs=0
missed=0
batch=()
# Waits for the calls under way, says what they said and counts those that missed.
finish() {
  local entry
  for entry in ${batch[@]+"${batch[@]}"}; do
    wait "${entry%% *}" || missed=$((missed + 1))
    cat "${entry#* }/run.txt"
  done
  batch=()
}
for ((time = 1; time <= times; time++)); do
  for pair in "${pairs[@]}"; do
    out="$lab/results/${pair/ /-}${turn:+-turn}${broken:+-$broken}-$time"
    rm -rf "$out"
    mkdir -p "$out"
    (
      relay="kannu-lab-$$-$runs"
      # The relay has one address in both peers, so its port is the same in the container and here.
      port=$((20000 + $$ % 1000 * 20 + runs % 20))
      turn_port=$((port + 20000))
      own="$work/$runs"
      mkdir "$own"
      trap stop_peers EXIT
      trap 'exit 130' INT TERM
      echo "$pair${turn:+, through TURN}${broken:+, broken: $broken}, $time of $times"
      # shellcheck disable=SC2086
      run $pair
    ) >"$out/run.txt" 2>&1 &
    batch+=("$! $out")
    runs=$((runs + 1))
    [ ${#batch[@]} -lt "$at_once" ] || finish
  done
done
finish
echo "$((runs - missed)) of $runs passed"
[ "$missed" = 0 ]
