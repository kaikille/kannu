# Testing calls

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

How calls between different networks and different platforms are tested without people calling each
other each time. Setup A is built between the Mac and Linux, see
[What the pair tests showed](#what-the-pair-tests-showed). The rest is planned, as of 2026-12-27.

Lari, 2026-12-27: "create a detailed plan which would enabel convenient way to test following: calls
from different networks, calls from different networks and different platforms (eg. macos and linux
or any other combination with windows)", and "The goal is to conduct as few as possible real calls
and to test the app in deterministic way." Lari approved this plan the same day. How it works is
Claude's. Not put to Akira.

## Why calls need these tests

On the morning of 2026-12-27 these stood between the apps and a first call between the Mac and Linux:

| Risk | What the plan does about it |
| --- | --- |
| Two networks that cannot reach each other get no call, since there is no TURN server | Both engines learn to use one, off at first. The network lab shows when it is needed. Which server people get is [open](#open-questions-on-call-tests) |
| No account of the Linux library has been in a group with the Mac app | The platform pairs invite and send texts both ways before each call. Done, and it works |
| The Mac's WebRTC offers a key exchange that Linux's does not | The pairs run with each side making the offer. Done, and it works |
| The Linux app keeps no log of a call | A debug build writes `VoiceRoom::setLog` and `KannuClient::setLog` to a file, `~/.cache/kannu/voice.log`, as `CallLog` does on the Mac. Done. Both are also to say whether a link is direct or goes through TURN, and never an address |

## The four setups

One small program without a window, `kannu-peer`, is one person in a call. It uses the app's own
`KannuClient`, room rules and call engine, with made-up sound in place of the microphone.

| | Setup | What it answers | Same result each time | Where |
| --- | --- | --- | --- | --- |
| A | Platform pairs on one machine, over a relay there | Whether two platforms understand each other | Yes, and a failure blocks a merge | The Mac with Linux in a container on the Mac. Linux with Windows in its virtual machine on the CachyOS desktop |
| B | The network lab, made-up routers in one Linux container | Which networks connect directly, which need TURN, and whether a failure looks right | Yes, and a failure blocks a merge | Any machine with Docker, and GitHub's for each push that touches calls |
| C | The internet run, a Mac, a Linux and a Windows machine of GitHub's in one room | Whether it works over the real internet on all three | Mostly. It is a report and blocks nothing | GitHub, by hand and once a week |
| D | One real call | The microphone, the speaker, echo and the permission questions | No | People, once for each release |

Not every platform is tried on every network. All apps use WebRTC of one branch, M150, so getting
through a router should go alike on each: a judgement, which C checks. In C every device links to
every other, so one call covers all three pairs.

Not covered: the Mac and Windows behind a made-up router, which get a run through TURN alone and C in
its place; mobile networks, VPNs, the iPhone, Android and the guests' page.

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

## The network lab's cases

Made of Linux network namespaces, nftables and coturn. Each run first checks that the made-up
routers do what their case says, so that none passes for the wrong reason. All results are expected,
none is seen yet.

| Case | Expected |
| --- | --- |
| The same network | Direct |
| Two ordinary home routers | Direct, through STUN |
| A strict (symmetric) router with an ordinary or a strict one, no TURN | Fails cleanly at 30 seconds |
| The same with TURN | Through TURN |
| UDP blocked on one side | Through TURN over TCP |
| A STUN server that does not answer, on the same network | Direct, at most 2 seconds later |
| A delay of 300 ms and 2 percent lost | Connects, so TURN's address is found within the 2 seconds a description waits |
| The network gone for 20 seconds during a call | Comes back by itself |
| A Nostr relay that delivers 40 seconds late | Fails, a known fault: [issue 13](https://github.com/kaikille/kannu/issues/13) |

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
   alone in A.
3. Setup C, in `.github/workflows/`: the lab for each push that touches calls, and the internet
   run. It uses the default relay, as people do, and a slow relay is reported as `relay`. Passwords
   are GitHub secrets, which a fork never gets, and the public logs hold no address.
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
