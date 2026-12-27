#!/usr/bin/env bash
# Setup A of src/docs/call-tests.md: two or three peers in one call on this machine, over a relay of
# its own that nothing else reaches. The first peer makes the group and invites the others.
#
#   src/call-lab/pair.sh [--times N] [--at-once N] [--no-build] [--turn] [--break WHAT]
#                        [FIRST SECOND [THIRD]]
#
# Each peer is mac or linux; without them it runs mac linux, linux mac and mac linux linux. --break
# breaks one thing, in the last peer where it is a peer's, and passes when the reason fits:
# fingerprint, silent, relay or turn. With --turn the call goes through a TURN server of its own and no
# other way, and --break turn leaves that server out. Two calls run at once unless --at-once says
# otherwise, each with a relay and ports of its own. The results and logs are in src/call-lab/results.
#
# It opens no window, microphone, keyring or permission question, and stops only what it started.
set -euo pipefail

# shellcheck source=src/call-lab/lab.sh
. "$(dirname "$0")/lab.sh"
at_once=2
broken=
turn=
peers=()
places=(first second third)

while [ $# -gt 0 ]; do
  if common_option "$@"; then shift "$taken"; continue; fi
  case "$1" in
    --turn) turn=yes ;;
    --break) broken="${2:?--break needs fingerprint, silent, relay or turn}"; shift ;;
    mac | linux) peers+=("$1") ;;
    *) fail "unknown: $1" ;;
  esac
  shift
done
case ${#peers[@]} in
  0) calls=("mac linux" "linux mac" "mac linux linux") ;;
  2 | 3) calls=("${peers[*]}") ;;
  *) fail "name two or three peers, each mac or linux" ;;
esac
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
  docker rm -f "${places[@]/#/$relay-}" "$relay-turn" "$relay" >/dev/null 2>&1 || true
  for pid in ${pids[@]+"${pids[@]}"}; do wait "$pid" 2>/dev/null || true; done
  pids=()
}
trap 'rm -rf "$work"' EXIT
trap 'wait; exit 130' INT TERM

if [ -n "$build" ]; then
  case " ${calls[*]} " in *" linux "*) build_image; build_linux_peer ;; esac
  case " ${calls[*]} " in
    *" mac "*) built 'mac peer' swift build --package-path "$root/src/apple/KannuCore" --product kannu-peer ;;
  esac
fi

# peer ORDER [ARGUMENTS]: starts one of the call's platforms, its output in PLACE.out and its log in
# PLACE.log.
peer() {
  local order="$1" platform="${platforms[$1]}" place="${places[$1]}"; shift
  local arguments=(--name "$place-$platform" --relay "ws://127.0.0.1:$port"
    --peers "${#platforms[@]}" --order "$order" "$@")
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
    case "$turn ${platforms[*]}" in
      ' '*mac*) reach='--reach "$(getent ahostsv4 host.docker.internal | awk "NR == 1 { print \$1 }")"' ;;
    esac
    in_lab --name "$relay-$place" --network "container:$relay" \
      -e DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/kannu-tests-use-no-keyring \
      "$image" bash -c "mkdir /tmp/peer && exec /build/kannu-peer --folder /tmp/peer $reach \"\$@\"" \
      kannu-peer "${arguments[@]}" >"$out/$place.out" 2>"$out/$place.log" &
  fi
  pids+=($!)
}

result() { grep '^{' "$out/$1.out" 2>/dev/null || echo '{"passed":false,"failure":"no result"}'; }

# The reason of the peer that found it, the earliest stage where several did.
reason() {
  local found stage place
  found="$(for place in "${used[@]}"; do result "$place"; done | grep -v '"foundHere":false' || true)"
  for stage in 'no result' relay invite signalling connection sound; do
    case "$found" in *"\"failure\":\"$stage\""*) echo "$stage"; return ;; esac
  done
}

# Whether a peer started here still runs.
any_runs() {
  local pid
  for pid in "${pids[@]}"; do ! kill -0 "$pid" 2>/dev/null || return 0; done
  return 1
}

# run PLATFORM...: one call, with its relay, ports, own and out.
run() {
  local platforms=("$@") last=$(($# - 1)) used=("${places[@]:0:$#}")
  local started=$SECONDS ports=(-p "127.0.0.1:$port:$port") invited=() broken_peer order npub place
  [ -z "$turn" ] || ports+=(-p "127.0.0.1:$turn_port:$turn_port/udp")
  for place in "${used[@]}"; do : >"$out/$place.out"; done
  sed "s/port = .*/port = $port/" "$root/src/linux/core/tests/strfry.conf" >"$own/strfry.conf"
  docker run -d --rm --init --name "$relay" "${ports[@]}" --tmpfs /app/strfry-db \
    -v "$own/strfry.conf:/etc/strfry.conf:ro" "$relay_image" >/dev/null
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
  [ "$broken" != relay ] || docker pause "$relay" >/dev/null

  for ((order = 1; order <= last; order++)); do
    broken_peer=()
    case "$order $broken" in "$last fingerprint" | "$last silent") broken_peer=(--break "$broken") ;; esac
    peer "$order" ${broken_peer[@]+"${broken_peer[@]}"}
  done
  for ((order = 1; order <= last; order++)); do
    npub=
    while [ -z "$npub" ]; do
      npub="$(sed -n 's/^npub //p' "$out/${places[order]}.out")"
      kill -0 "${pids[order - 1]}" 2>/dev/null || break
      sleep 0.2
    done
    [ -z "$npub" ] || invited+=(--invite "$npub")
  done
  if [ ${#invited[@]} -eq $((2 * last)) ]; then
    peer 0 "${invited[@]}"
    while any_runs; do
      if [ $((SECONDS - started)) -gt 400 ]; then echo "  stopped after 400 seconds"; break; fi
      sleep 0.2
    done
  else
    # One found the fault before the first was started, and those that still wait for it did not.
    local none='{"passed":false,"failure":"none","foundHere":false}'
    echo "$none" >"$out/first.out"
    for ((order = 1; order <= last; order++)); do
      ! kill -0 "${pids[order - 1]}" 2>/dev/null || echo "$none" >>"$out/${places[order]}.out"
    done
  fi
  [ -z "$turn" ] || docker logs "$relay-turn" >"$out/turn.log" 2>&1 || true
  stop_peers

  local why route=direct passed=0 offers= links
  why="$(reason)"
  [ -z "$turn" ] || route=turn
  for ((order = 0; order <= last; order++)); do
    place="${places[order]}"
    echo "  $place: $(result "$place")"
    case "$(result "$place")" in *'"passed":true'*) passed=$((passed + 1)) ;; esac
    offers+="$(result "$place" | grep -o '"offered":[0-9]*' | cut -d: -f2 | tr '\n' ' ' || true)"
  done
  links="$(for place in "${used[@]}"; do result "$place"; done | grep -o "\"route\":\"$route\"" | wc -l || true)"
  if [ -n "$broken" ]; then
    echo "  the reason named is ${why:-none}, expected $expected, $((SECONDS - started)) s"
    [ "$why" = "$expected" ]
  elif [ "$passed" -ne $# ]; then
    echo "  failed: ${why:-no reason}, $((SECONDS - started)) s, logs in ${out#"$root/"}"
    return 1
  elif [ $# = 2 ] && [ "$offers" != '1 0 0 1 ' ]; then
    # Of three, who joins may offer as well: it sees an offer to another before the one to itself.
    echo "  failed: each side should offer once, in turns: $offers"
    return 1
  elif [ "$links" -ne $((2 * $# * last)) ]; then
    echo "  failed: not every link went $route"
    return 1
  else
    echo "  passed, $((SECONDS - started)) s"
  fi
}

# try CALL: the platforms of one call, with a relay, ports and a folder of its own.
try() {
  relay="kannu-lab-$$-$runs"
  # The relay has one address in both peers, so its port is the same in the container and here.
  port=$((20000 + $$ % 200 * 100 + runs % 100))
  turn_port=$((port + 20000))
  own="$work/$runs"
  mkdir "$own"
  trap stop_peers EXIT
  trap 'exit 130' INT TERM
  echo "$1${turn:+, through TURN}${broken:+, broken: $broken}, $time of $times"
  # shellcheck disable=SC2086
  run $1
}

for ((time = 1; time <= times; time++)); do
  for call in "${calls[@]}"; do
    start "${call// /-}${turn:+-turn}${broken:+-$broken}-$time" try "$call"
  done
done
finish passed
