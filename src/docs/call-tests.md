# Testing calls

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

How calls between different networks and different platforms are tested without people calling each
other each time. Setup A is built between the Mac and Linux, see
[What the pair tests showed](#what-the-pair-tests-showed), and setup B, see
[What the network lab showed](#what-the-network-lab-showed). The rest is planned, as of 2026-12-27.

Lari, 2026-12-27: "create a detailed plan which would enabel convenient way to test following: calls
from different networks, calls from different networks and different platforms (eg. macos and linux
or any other combination with windows)", and "The goal is to conduct as few as possible real calls
and to test the app in deterministic way." Lari approved this plan the same day. How it works is
Claude's. Not put to Akira.

## Why calls need these tests

On the morning of 2026-12-27 these stood between the apps and a first call between the Mac and Linux:

| Risk | What the plan does about it |
| --- | --- |
| Two networks that cannot reach each other get no call, since there is no TURN server | The engine of the Mac and the iPhone and the one of Linux and Windows can use one, and no app sets one. The network lab shows when it is needed. Which server people get is [open](#open-questions-on-call-tests) |
| No account of the Linux library has been in a group with the Mac app | The platform pairs invite and send texts both ways before each call. Done, and it works |
| The Mac's WebRTC offers a key exchange that Linux's does not | The pairs run with each side making the offer. Done, and it works |
| The Linux app keeps no log of a call | A debug build writes `VoiceRoom::setLog` and `KannuClient::setLog` to a file, `~/.cache/kannu/voice.log`, as `CallLog` does on the Mac. Both say whether a link is direct or goes through TURN, and never an address. Done |

## The four setups

One small program without a window, `kannu-peer`, is one person in a call. It uses the app's own
`KannuClient`, room rules and call engine, with made-up sound in place of the microphone.

| | Setup | What it answers | Same result each time | Where |
| --- | --- | --- | --- | --- |
| A | Platform pairs on one machine, over a relay there | Whether two platforms understand each other | Yes, and a failure blocks a merge | The Mac with Linux in a container on the Mac. Linux with Windows in its virtual machine on the CachyOS desktop |
| B | The network lab, made-up routers in one Linux container | Which networks connect directly, which need TURN, and whether a failure looks right | Yes, and a failure blocks a merge | Any machine with Docker, by hand |
| C | The internet run, a Mac, a Linux and a Windows machine of GitHub's in one room | Whether it works over the real internet on all three | Mostly. It is a report and blocks nothing | GitHub, by hand and once a week |
| D | One real call | The microphone, the speaker, echo and the permission questions | No | People, once for each release |

Not every platform is tried on every network. All apps use WebRTC of one branch, M150, so getting
through a router should go alike on each: a judgement, which C checks. In C every device links to
every other, so one call covers all three pairs.

Not covered: the Mac and Windows behind a made-up router, which get a run through TURN alone and C in
its place; mobile networks, VPNs, the iPhone, Android and the guests' page, whose engines cannot use a
TURN server yet. The lab has no IPv6, over which two devices, such as a phone on mobile data, may
reach each other where their IPv4 routers would not let them.

## What one run does

1. Each peer makes a throwaway account. One makes a group and invites the others, and texts go both
   ways.
2. They join the room and send sound for 10 seconds. One mutes and unmutes.
3. All leave and join again in the reverse order, so that each side makes the offer once.

- Each step waits for something seen, with a time limit, and never for a fixed time.
- A run passes when both ends are connected, about 50 sound packets a second arrive each way, and the
  energy of the sound rises. Connected alone is not enough.
- The result is a JSON file. A failure names one reason: `relay`, `invite`, `signalling`,
  `connection` or `sound`.
- No run opens a window, the microphone, the keyring or a permission question.

The network lab runs only by hand (Lari, 2026-12-27: "it should be ran only by hand", on hearing that
the plan had GitHub run it for each push that touches calls). Whoever changes the code of calls runs it
before the commit, and a change to the lab itself needs ten runs in a row of each case it touches.
That is Claude's, and not put to a developer.

## The network lab's cases

Made of Linux network namespaces, nftables and coturn, in a container without a network. Each run
first checks that the made-up routers do what their case says, so that none passes for the wrong
reason.

- An ordinary router keeps a device's port, so every server sees the device at one address. It lets
  in only what comes from an address and a port that something went out to.
- A strict (symmetric) router takes a new port for each address and port that something goes out to.
  So the address the STUN server saw is of no use to the other device.
- A router that filters less than the ordinary one here may connect directly with a strict one. The
  lab has none.

| Case | Its name | Expected, and seen |
| --- | --- | --- |
| The same network | `same-network` | Direct |
| Two ordinary home routers | `ordinary` | Direct, through STUN |
| A strict router with an ordinary or a strict one, no TURN | `strict-ordinary`, `strict` | Fails cleanly within 30 seconds, with the reason `connection` |
| The same with TURN | `strict-ordinary-turn`, `strict-turn` | Through TURN |
| UDP blocked on one side, with TURN | `udp-blocked` | Through TURN, which that side reaches over TCP |
| A STUN server that does not answer, on the same network | `silent-stun` | Direct, about 2 seconds later |
| Two strict routers with TURN, 300 ms from one device to the other and 2 percent lost | `slow` | Through TURN, whose address is found within the 2 seconds a description waits |
| The network of one home gone for 20 seconds during a call | `outage` | Comes back by itself |
| A Nostr relay that delivers 40 seconds late | `late-relay` | Fails with the reason `signalling`, a known fault: [issue 13](https://github.com/kaikille/kannu/issues/13) |

## The order of building call tests

Each step but the first is one commit, made straight on the local branch, with no pull request of its
own (Lari, 2026-12-27: "Each commit should be added straight to local branch").

0. Two trials, not committed. The first is done: the Linux library runs in an x86-64 container on a
   Mac with Apple silicon, which it needs since Marmot C has no build for Linux on ARM. The second is
   not run: whether GitHub's machines reach each other over UDP, which takes a branch pushed for a
   while. If it fails, C goes through TURN alone.
1. `kannu-peer`, setup A and the Linux log. Done on 2026-12-27, but for Windows: its build makes the
   peer, which nobody has built or run there, and `pair.sh` starts none in the virtual machine yet.
   On the Mac the peer is a target of its own in `src/apple/KannuCore/Package.swift`; for Linux and
   Windows it is one source, `src/linux/core/tests/call_peer.cpp`, which needs no Qt.
   `src/call-lab/pair.sh` starts the relay and both peers, and stops only what it started. The relay
   is strfry, for the reason in [A test relay on the Mac](design.md#a-test-relay-on-the-mac).
2. TURN in both engines, as an option that no app sets, with a switch for TURN alone and a way to
   read which route a link took. Then setup B, `src/call-lab/networks.sh`, and a run through TURN
   alone in A, `pair.sh --turn`. Done on 2026-12-27.
3. Setup C, the internet run, in `.github/workflows/`. It uses the default relay, as people do, and a
   slow relay is reported as `relay`. Passwords are GitHub secrets, which a fork never gets, and the
   public logs hold no address.
4. A page in [development.md](development.md) with what to try in the one real call.

## What the pair tests showed

On 2026-12-27, on Lari's Mac with Apple silicon, the Linux peer in a container of Docker Desktop:

- The first group and the first call between the Mac and Linux. The Mac invited Linux and Linux the
  Mac, texts went both ways, and each side made the offer once in each call.
- 20 calls of 20 passed, 10 with each side making the group, five at a time, 32 to 33 seconds each.
  About 50 sound packets a second arrived each way, and each end showed the other's mute.
- With a changed certificate fingerprint both ends named `connection`, with one side silent the other
  named `sound`, and with the relay stopped the first to start named `relay`, with either platform as
  the broken one. `invite` and `signalling` were not provoked.
- Docker gives a container no way to the Mac's 127.0.0.1 but under another address, so the Linux peer
  puts that address in place of 127.0.0.1 in the descriptions it receives. The Mac's peer offers
  loopback addresses alone, so the call touches no network. It says nothing of how the two reach
  each other over a real one, which is for B and C.
- Rosetta cannot run two of the Linux library's tests, those of a system without a thread left: they
  limit the memory, and it needs more.
- Two more of its tests, `nothingFromBeforeAMuteIsHeardAfterIt` and
  `noiseIsSuppressedUnlessThePersonSwitchedItOff`, failed under Rosetta twice while something else
  kept the Mac busy, and passed 12 and 6 times in a row on their own. That load is the cause is
  Claude's guess. No message of a failure was kept.

## What the network lab showed

On 2026-12-27, on the same Mac, with two Linux peers for each case:

- All 11 cases came out as expected 10 times in a row, eight calls at once. `silent-stun` did so at the
  second try: once in the first it connected after 4.52 seconds, over a limit of 4.5 that counted the
  start of the engine on a busy machine too. Its limit is now on the second round, which took 2.4 to
  2.7 seconds.
- Without TURN a strict router got no call, with an ordinary one or another strict one. WebRTC gave up
  on the link after about 16 seconds, before the 30 seconds of the room, which
  [the rules](design.md#rules) allow. A link for which a device finds no address at all, as through a
  TURN server that is off, fails at the 30 seconds.
- With TURN over UDP a call connected as fast as a direct one, about 1.5 seconds after the join. With
  UDP blocked, or a STUN server that did not answer, it took about 3 seconds: WebRTC goes on asking,
  so the description leaves only at the end of its 2 seconds.
- After 20 seconds without a network the room said its join again and the link came back, a few seconds
  after the network.
- Between the Mac and Linux, 20 calls of 20 passed through TURN alone and 20 of 20 directly, 10 of each
  with each side making the group. With the TURN server off both ends named `connection`. One call of
  each kind had stopped before it began in an earlier try, by two faults of `pair.sh` since mended.
- Two faults of the lab itself showed first as failed calls. Without a route for private addresses
  coturn closed every allocation at its first packet to one, where a real server's network loses the
  packet. Where Docker runs, a bridge's own packets pass the router's rules, so two devices of one home
  did not reach each other until the rules let them, which each run now checks.
- Not tested: Windows and the iPhone with a TURN server, a TURN server over TLS, and a real router.

## How the tests are tested

- Setup A, direct and through TURN alone, and every case of B give the expected result 10 times in a
  row. A single miss is looked into, not run again until it passes.
- One thing is broken on purpose at a time, and the reason named has to fit: a changed certificate
  fingerprint, TURN switched off, one side silent, the relay stopped.
- C runs three times by hand before it runs each week.

## Open questions on call tests

- Which TURN server people get, for Akira and Lari to decide after B shows which networks need one.
  It changes "no call server", though it sees only encrypted sound. Cloudflare's needs a server of
  Kannu's own that hands out passwords. Claude's proposal is a small coturn server whose address and
  password travel inside the encrypted group.
- Who opens the Cloudflare account for C's run through TURN. The first 1,000 GB a month are free, by
  its pricing page, read on 2026-12-27. Without one C runs direct alone.
