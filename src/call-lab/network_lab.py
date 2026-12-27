"""One case of the network lab, setup B of src/docs/call-tests.md, inside a container without a network.
networks.sh starts it.

The container itself plays the internet: a bridge with a Nostr relay, a TURN server and what the
probes ask. Each home is a network namespace behind a router, a namespace of its own with nftables.
Before a call, a probe checks from each home that its router does what the case says.
"""

import asyncio
import json
import os
import random
import re
import socket
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path

SERVER, OTHER_SERVER, SILENT_SERVER = "203.0.113.1", "203.0.113.2", "203.0.113.3"
# Of the two devices. Both homes use the same private network, as homes do.
ADDRESSES = ("192.168.1.2", "192.168.1.3")
RELAY_PORT, TURN_PORT, PROBE_PORT = 7777, 3478, 4000
TURN = {"user": "kannu", "password": "lab"}
RESULTS = Path("/results")
LATE, GATE = Path("/tmp/late"), Path("/tmp/gate")
OUTAGE_SECONDS, LATE_SECONDS = 20, 40


@dataclass
class Case:
    """What one call is tried on, and what has to come of it."""

    what: str
    # What the router of each home does: ordinary, strict or blocked, which lets no UDP out.
    routers: tuple = ("ordinary", "ordinary")
    in_one_home: bool = False
    has_turn: bool = False
    has_silent_stun: bool = False
    is_slow: bool = False
    has_outage: bool = False
    is_relay_late: bool = False
    # Which way the link goes, as the first and the second see it.
    routes: tuple = ("direct", "direct")
    # The reason named, where no call comes about.
    failure: str = ""


CASES = {
    "same-network": Case("the same network", in_one_home=True),
    "ordinary": Case("two ordinary routers"),
    "strict-ordinary": Case(
        "a strict router with an ordinary one", ("strict", "ordinary"), failure="connection"),
    "strict": Case("two strict routers", ("strict", "strict"), failure="connection"),
    "strict-ordinary-turn": Case(
        "a strict router with an ordinary one, and TURN", ("strict", "ordinary"), has_turn=True,
        routes=("turn", "turn")),
    "strict-turn": Case(
        "two strict routers, and TURN", ("strict", "strict"), has_turn=True, routes=("turn", "turn")),
    "udp-blocked": Case(
        "no UDP out of one home, and TURN", ("blocked", "ordinary"), has_turn=True,
        routes=("turn over tcp", "turn")),
    "silent-stun": Case(
        "the same network, and a STUN server that does not answer", in_one_home=True,
        has_silent_stun=True),
    "slow": Case(
        "two strict routers, TURN, 300 ms and 2 percent lost", ("strict", "strict"), has_turn=True,
        is_slow=True, routes=("turn", "turn")),
    "outage": Case(f"one home without a network for {OUTAGE_SECONDS} seconds", has_outage=True),
    "late-relay": Case(
        f"a Nostr relay that delivers {LATE_SECONDS} seconds late", is_relay_late=True,
        failure="signalling"),
}


class Missed(Exception):
    """The case did not come out as expected."""


def expect(is_so, otherwise):
    if not is_so:
        raise Missed(otherwise)


def run(command, **options):
    subprocess.run(command.split(), check=True, **options)


def until(condition, what, seconds):
    deadline = time.monotonic() + seconds
    while not condition():
        expect(time.monotonic() < deadline, f"no {what} within {seconds} seconds")
        time.sleep(0.1)


# The networks


def lay_internet():
    run("ip link set lo up")
    run("ip link add internet type bridge")
    for address in (SERVER, OTHER_SERVER, SILENT_SERVER):
        run(f"ip addr add {address}/24 dev internet")
    run("ip link set internet up")
    # What goes to a home's private address is lost on the way, as on the real internet. Without a
    # route for it the TURN server closes every allocation at its first such packet.
    run("ip link add nowhere type dummy")
    run("ip link set nowhere up")
    run("ip route add default dev nowhere")
    rules = f"""table ip internet {{
        chain input {{
            type filter hook input priority 0; policy accept;
            ip daddr {SILENT_SERVER} drop
        }}
    }}"""
    subprocess.run(["nft", "-f", "-"], input=rules, text=True, check=True)


def lay_router(name, address, kind):
    """As a home's: it lets everything out, or everything but UDP, and in only what answers.

    What goes out keeps its port, so every server sees one address: an ordinary router, which lets in
    only the address and port that something went out to. A strict one takes a port at random for each
    address and port that something goes out to.
    """
    run(f"ip netns add {name}")
    run(f"ip netns exec {name} sysctl -qw net.ipv4.ip_forward=1")
    run(f"ip link add {name} type veth peer name wan netns {name}")
    run(f"ip link set {name} master internet up")
    run(f"ip -n {name} addr add {address}/24 dev wan")
    run(f"ip -n {name} link set wan up")
    run(f"ip -n {name} link add lan type bridge")
    run(f"ip -n {name} addr add 192.168.1.1/24 dev lan")
    run(f"ip -n {name} link set lan up")
    blocked = 'iifname "lan" meta l4proto udp drop' if kind == "blocked" else ""
    ports = "fully-random" if kind == "strict" else ""
    rules = f"""table ip router {{
        chain input {{
            type filter hook input priority 0; policy drop;
            iifname "lan" accept
            ct state established,related accept
        }}
        chain forward {{
            type filter hook forward priority 0; policy drop;
            {blocked}
            ct state established,related accept
            iifname "lan" oifname "wan" accept
            # Within the home. Where Docker runs, a bridge's own packets pass here too.
            iifname "lan" oifname "lan" accept
        }}
        chain postrouting {{
            type nat hook postrouting priority 100;
            oifname "wan" masquerade {ports}
        }}
    }}"""
    subprocess.run(["ip", "netns", "exec", name, "nft", "-f", "-"], input=rules, text=True, check=True)


def lay_home(name, router, address):
    run(f"ip netns add {name}")
    run(f"ip netns exec {name} sysctl -qw net.ipv6.conf.all.disable_ipv6=1")
    run(f"ip link add home netns {name} type veth peer name {name} netns {router}")
    run(f"ip -n {router} link set {name} master lan up")
    run(f"ip -n {name} link set lo up")
    run(f"ip -n {name} addr add {address}/24 dev home")
    run(f"ip -n {name} link set home up")
    run(f"ip -n {name} route add default via 192.168.1.1")


def slow_down(router):
    """150 ms and one percent each way between a home and the internet, so twice that between two."""
    run(f"tc qdisc add dev {router} root netem delay 150ms loss 1%")
    run(f"ip netns exec {router} tc qdisc add dev wan root netem delay 150ms loss 1%")


def lost_packets(router):
    command = f"ip netns exec {router} tc -s qdisc show dev wan"
    shown = subprocess.run(command.split(), check=True, capture_output=True, text=True).stdout
    return int(re.search(r"dropped (\d+)", shown).group(1))


# The probe


def serve_probes():
    """Tells who asks which address they came from, and sends them something from another port too."""

    class Answers(asyncio.DatagramProtocol):
        def __init__(self, uninvited):
            self.uninvited = uninvited

        def connection_made(self, transport):
            self.transport = transport

        def datagram_received(self, data, sender):
            self.transport.sendto(json.dumps(["seen", *sender]).encode(), sender)
            self.uninvited.sendto(b'["uninvited"]', sender)

    async def serve():
        loop = asyncio.get_running_loop()
        for address in (SERVER, OTHER_SERVER):
            uninvited, _ = await loop.create_datagram_endpoint(
                asyncio.DatagramProtocol, local_addr=(address, PROBE_PORT + 1))
            await loop.create_datagram_endpoint(
                lambda uninvited=uninvited: Answers(uninvited), local_addr=(address, PROBE_PORT))
        await asyncio.Event().wait()

    asyncio.run(serve())


def answers_stun(address):
    asking = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    asking.settimeout(0.5)
    request = b"\x00\x01\x00\x00\x21\x12\xa4\x42" + random.randbytes(12)
    for _ in range(4):
        asking.sendto(request, (address, TURN_PORT))
        try:
            if asking.recv(1000)[8:20] == request[8:]:
                return True
        except OSError:
            pass
    return False


def takes_tcp(address):
    try:
        socket.create_connection((address, TURN_PORT), timeout=3).close()
        return True
    except OSError:
        return False


def probe():
    """What the network here is like, by one socket that asks two servers."""
    asking = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    asking.settimeout(0.05)
    seen, uninvited, first_answer = {}, False, None
    start = time.monotonic()
    next_question = start
    # Asks again, since a packet may be lost, and listens on for what comes uninvited.
    while time.monotonic() < start + 3:
        if time.monotonic() >= next_question:
            next_question += 0.5
            for address in (SERVER, OTHER_SERVER):
                asking.sendto(b"?", (address, PROBE_PORT))
        try:
            data, sender = asking.recvfrom(1000)
        except OSError:
            continue
        said = json.loads(data)
        if said[0] == "seen":
            first_answer = first_answer or time.monotonic() - start
            seen[sender[0]] = said[1:]
        else:
            uninvited = True
    if not seen:
        kind = "blocked"
    elif len(seen) < 2:
        kind = "half blocked"
    elif seen[SERVER] != seen[OTHER_SERVER]:
        kind = "strict"
    else:
        kind = "open" if uninvited else "ordinary"
    return {
        "kind": kind,
        "firstAnswer": first_answer,
        "stun": answers_stun(SERVER),
        "silentStun": answers_stun(SILENT_SERVER),
        "tcp": takes_tcp(SERVER),
    }


def probe_in(home):
    command = ["ip", "netns", "exec", home] if home else []
    command += [sys.executable, __file__, "probe"]
    return json.loads(subprocess.run(command, check=True, capture_output=True, text=True).stdout)


def reaches(home, address):
    """Whether a device at this address is on the same network: it refuses a connection."""
    ask = f"import socket; socket.create_connection(('{address}', 9), timeout=2)"
    command = ["ip", "netns", "exec", home, sys.executable, "-c", ask]
    return "ConnectionRefusedError" in subprocess.run(command, capture_output=True, text=True).stderr


def check_networks(case, homes):
    # Without a router the probe has to find none, or it could not tell one either.
    expect(probe_in(None)["kind"] == "open", "the probe finds a router where there is none")
    expect(reaches(homes[0], ADDRESSES[1]) == case.in_one_home, "the homes are not as the case says")
    for home, kind in zip(homes, case.routers):
        found = probe_in(home)
        print(f"  {home}: {json.dumps(found)}")
        expect(found["kind"] == kind, f"the router of {home} is {found['kind']} and not {kind}")
        expect(found["stun"] == (kind != "blocked"), f"STUN from {home}: {found['stun']}")
        expect(not found["silentStun"], "the silent STUN server answers")
        expect(found["tcp"], f"{home} has no way to the TURN server over TCP")
        if case.is_slow:
            expect(0.3 <= found["firstAnswer"] < 1.5, f"an answer came after {found['firstAnswer']} s")


# The way to the relay


def door():
    """The relay under this home's 127.0.0.1, the one place where Marmot takes a ws:// address.

    What the relay sends once the file LATE is there comes that much late, in order.
    """

    async def pass_on(reader, writer, is_delayed):
        queue = asyncio.Queue()

        async def read():
            while True:
                try:
                    data = await reader.read(65536)
                except OSError:
                    data = b""
                late = LATE_SECONDS if is_delayed and LATE.exists() else 0
                queue.put_nowait((time.monotonic() + late, data))
                if not data:
                    return

        reading = asyncio.create_task(read())
        try:
            while True:
                due, data = await queue.get()
                await asyncio.sleep(max(0, due - time.monotonic()))
                if not data:
                    return
                writer.write(data)
                await writer.drain()
        except OSError:
            pass
        finally:
            reading.cancel()
            writer.close()

    async def let_in(reader, writer):
        try:
            to_relay = await asyncio.open_connection(SERVER, RELAY_PORT)
        except OSError:
            writer.close()
            return
        await asyncio.gather(
            pass_on(reader, to_relay[1], False), pass_on(to_relay[0], writer, True))

    async def serve():
        async with await asyncio.start_server(let_in, "127.0.0.1", RELAY_PORT) as server:
            await server.serve_forever()

    asyncio.run(serve())


def ask_relay(home):
    """Starts asking the relay for its description through the door of a home."""
    ask = (
        "import time, urllib.request as r; start = time.monotonic();"
        f"r.urlopen(r.Request('http://127.0.0.1:{RELAY_PORT}',"
        " headers={'Accept': 'application/nostr+json'}), timeout=90).read();"
        "print(time.monotonic() - start)"
    )
    return subprocess.Popen(
        ["ip", "netns", "exec", home, sys.executable, "-c", ask], stdout=subprocess.PIPE, text=True)


# The call


class Peer:
    def __init__(self, name, home, case, order, invited=None):
        self.name = name
        folder = Path("/tmp") / name
        folder.mkdir()
        stun = SILENT_SERVER if case.has_silent_stun else SERVER
        command = f"ip netns exec {home} /build/kannu-peer --folder {folder} --name {name}"
        command += f" --relay ws://127.0.0.1:{RELAY_PORT} --stun stun:{stun}:{TURN_PORT}"
        command += f" --peers 2 --order {order} --gate {GATE}"
        if invited:
            command += f" --invite {invited}"
        if case.has_turn:
            command += f" --turn turn:{SERVER}:{TURN_PORT}"
            command += f" --turn turn:{SERVER}:{TURN_PORT}?transport=tcp"
            command += f" --turn-user {TURN['user']} --turn-password {TURN['password']}"
        if case.has_outage:
            command += " --outage"
        self.output = RESULTS / f"{name}.out"
        environment = dict(
            os.environ, DBUS_SESSION_BUS_ADDRESS="unix:path=/nonexistent/kannu-tests-use-no-keyring")
        with open(self.output, "w") as output, open(RESULTS / f"{name}.log", "w") as log:
            self.process = subprocess.Popen(
                command.split(), stdout=output, stderr=log, env=environment)

    def said(self, start):
        """The rest of the first line that begins with this."""
        for line in self.output.read_text().splitlines():
            if line.startswith(start):
                return line[len(start):].strip() or start
        return None

    def wait_for(self, start, seconds=200):
        until(lambda: self.said(start) or self.process.poll() is not None, f'"{start}" of {self.name}',
              seconds)
        said = self.said(start)
        expect(said, f'{self.name} ended without "{start}"')
        return said

    def result(self):
        self.process.wait(timeout=300)
        said = self.said("{")
        expect(said, f"{self.name} gave no result")
        return json.loads("{" + said)


def judge(case, results):
    for result in results:
        print(f"  {json.dumps(result)}")
    if case.failure:
        expect(not any(result["passed"] for result in results), "a call came about")
        for result in results:
            expect(result["failure"] == case.failure,
                   f"the reason is {result['failure']} and not {case.failure}")
        if case.failure == "connection":
            after = [result["failedAfter"] for result in results if "failedAfter" in result]
            # WebRTC gives up after about 15 seconds, and the room does at 30.
            expect(after and 10 <= min(after) <= 32, f"it failed after {after} seconds")
        return
    expect(all(result["passed"] for result in results), "no call came about")
    if case.has_silent_stun:
        # The second round of a call on the same network takes up to 1 second, and a description waits 2
        # more at most. The first has the start of the engine in it, which a busy machine makes longer.
        after = max(result["rounds"][1]["connectedAfter"] for result in results)
        expect(after < 3.5, f"it connected only after {after} seconds")
    for result, route in zip(results, case.routes):
        for number, made in enumerate(result["rounds"], 1):
            found = [link["route"] for link in made["links"]]
            expect(found == [route], f"{result['name']} went {found} and not {route}, round {number}")


def call(case, homes):
    second = Peer("second", homes[1], case, order=1)
    first = Peer("first", homes[0], case, order=0, invited=second.wait_for("npub "))
    peers = (first, second)
    for peer in peers:
        peer.wait_for("ready")
    asked = None
    if case.is_relay_late:
        LATE.touch()
        asked = ask_relay(homes[0])
    GATE.touch()
    if case.has_outage:
        for peer in peers:
            peer.wait_for("in call")
        run("ip link set router-a down")
        gone = time.monotonic()
        found = probe_in(homes[0])
        expect(found["kind"] == "blocked" and not found["tcp"], "the outage lets something through")
        time.sleep(max(0, gone + OUTAGE_SECONDS - time.monotonic()))
        run("ip link set router-a up")
    results = [peer.result() for peer in peers]
    if asked:
        took = float(asked.communicate()[0])
        print(f"  the relay's description took {took:.1f} s")
        expect(took >= LATE_SECONDS, "the relay is not late")
    if case.is_slow:
        lost = [lost_packets(router) for router in ("router-a", "router-b")]
        print(f"  packets lost on the way out: {lost}")
        expect(all(lost), "no packet was lost")
    judge(case, results)


def try_case(name):
    case = CASES[name]
    helpers = []

    def start(command, log):
        with open(RESULTS / log, "w") as file:
            helpers.append(subprocess.Popen(command, stdout=file, stderr=subprocess.STDOUT))

    started = time.monotonic()
    try:
        lay_internet()
        lay_router("router-a", "203.0.113.11", case.routers[0])
        lay_router("router-b", "203.0.113.12", case.routers[1])
        homes = ("home-a", "home-b")
        lay_home("home-a", "router-a", ADDRESSES[0])
        lay_home("home-b", "router-a" if case.in_one_home else "router-b", ADDRESSES[1])
        start(["turnserver", "-n", "--verbose", "--no-cli", "--no-tls", "--no-dtls", "--lt-cred-mech",
               f"--listening-ip={SERVER}", f"--relay-ip={SERVER}", f"--listening-port={TURN_PORT}",
               "--realm=kannu-lab", f"--user={TURN['user']}:{TURN['password']}",
               "--log-file=stdout", "--pidfile=/tmp/turnserver.pid"], "turn.log")
        start([sys.executable, __file__, "serve-probes"], "probes.log")
        for home in homes:
            start(["ip", "netns", "exec", home, sys.executable, __file__, "door"], f"door-{home}.log")
        until(lambda: takes_tcp(SERVER), "TURN server", 30)
        for home in homes:
            until(lambda: ask_relay(home).wait() == 0, f"relay from {home}", 60)
        if case.is_slow:
            slow_down("router-a")
            slow_down("router-b")
        check_networks(case, homes)
        call(case, homes)
    except Missed as missed:
        # A miss that a helper's end explains.
        for helper in helpers:
            if helper.poll() is not None:
                print(f"  {' '.join(helper.args[:6])}... ended by itself, status {helper.returncode}")
        print(f"  missed: {missed}, {time.monotonic() - started:.0f} s")
        return 1
    finally:
        for helper in helpers:
            helper.terminate()
    print(f"  as expected, {time.monotonic() - started:.0f} s")
    return 0


if __name__ == "__main__":
    match sys.argv[1:]:
        case ["names"]:
            print("\n".join(CASES))
        case ["case", name]:
            print(f"{name}: {CASES[name].what}", flush=True)
            sys.exit(try_case(name))
        case ["probe"]:
            print(json.dumps(probe()))
        case ["serve-probes"]:
            serve_probes()
        case ["door"]:
            door()
        case _:
            sys.exit("network_lab.py: networks.sh starts it")
