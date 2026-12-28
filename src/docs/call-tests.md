# Testing calls

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

How calls between different networks and different platforms are tested without people calling each
other each time. What is built and what is left is said in one place, the State column under
[The four setups](#the-four-setups). What a run showed stays under its day, from
[What the pair tests showed](#what-the-pair-tests-showed) on.

Lari, 2026-12-27: "create a detailed plan which would enabel convenient way to test following: calls
from different networks, calls from different networks and different platforms (eg. macos and linux
or any other combination with windows)", and "The goal is to conduct as few as possible real calls
and to test the app in deterministic way." Lari approved this plan the same day, and its simpler form
later that day. How it works is Claude's. Not put to Akira.

## Why calls need these tests

On the morning of 2026-12-27 these stood between the apps and a first call between the Mac and Linux:

| Risk | What the plan does about it |
| --- | --- |
| Two networks that cannot reach each other get no call, since there is no TURN server | The engine of the Mac and the iPhone and the one of Linux and Windows can use one, and no app sets one. The network lab shows when it is needed. Which server people get is [open](design.md#open) |
| No account of the Linux library has been in a group with the Mac app | The platform pairs invite and send texts both ways before each call |
| The Mac's WebRTC offers a key exchange that Linux's does not | The pairs run with each side making the offer |
| The Linux app keeps no log of a call | A debug build writes `VoiceRoom::setLog` and `KannuClient::setLog` to a file, `~/.cache/kannu/voice.log`, as `CallLog` does on the Mac. Both say whether a link is direct or goes through TURN, and never an address |

## The four setups

One small program without a window, `kannu-peer`, is one person in a call. It uses the app's own
`KannuClient`, room rules and call engine, with made-up sound in place of the microphone.

| | Setup | What it answers | Same result each time | Where, always started by hand | State |
| --- | --- | --- | --- | --- | --- |
| A | Platform pairs on one machine, over a relay there | Whether two platforms understand each other | Yes, and a failure blocks a merge | The Mac with Linux in a container on the Mac | Done, for two and for three in one room. Left: a made-up sound that Linux does not take for noise or echo, see [What three in one room showed](#what-three-in-one-room-showed) |
| B | The network lab, made-up routers in one Linux container | Which networks connect directly, which need TURN, and whether a failure looks right | Yes, and a failure blocks a merge | Any machine with Docker | Done |
| C | Two computers, a peer on each, over the default relay | Whether Windows understands Linux and the Mac, and whether a real network does what the lab says | No. A failure is looked into and blocks nothing | Akira's CachyOS desktop, with Windows in its virtual machine, and a Mac, once on a phone's hotspot | The commands are written. Left: its [three calls](#what-each-setup-is-made-of), none of them made, and to build and run the peer on Windows, which nobody has yet |
| D | One real call | The microphone, the speaker, echo and the permission questions | No | People, once for each release, one of them on mobile data | The list is written. Left: the call, at the next release |

Not every platform is tried on every network. All apps use WebRTC of one branch, M150, so getting
through a router should go alike on each: a judgement, which C checks for the Mac on one real network.

Not covered: the Mac and Windows behind a made-up router, in whose place the Mac gets a run through
TURN alone and both get C; more than one mobile network, VPNs, the iPhone, and Android and the guests'
page, whose engines cannot use a TURN server yet. The lab has no IPv6, over which two devices, such as a
phone on mobile data, may reach each other where their IPv4 routers would not let them.

## What one run does

1. Each peer makes a throwaway account. One makes a group and invites the others, and texts go both
   ways.
2. They join the room and send sound for 10 seconds. One mutes and unmutes.
3. All leave and join again in the reverse order, so that each side of two makes the offer once.

- Each step waits for something seen, with a time limit, and never for a fixed time.
- A run passes when both ends are connected, about 50 sound packets a second arrive each way, and the
  energy of the sound rises. Connected alone is not enough.
- The result is a JSON file. A failure names one reason: `relay`, `invite`, `signalling`,
  `connection` or `sound`.
- No run of A or B opens a window, the microphone, the keyring or a permission question. In C the Mac's
  peer leaves the loopback addresses, and macOS may ask whether it may use the local network: not
  checked, see [below](#open-questions-on-call-tests).

The network lab runs only by hand (Lari, 2026-12-27: "it should be ran only by hand", on hearing that
the plan had GitHub run it for each push that touches calls). Whoever changes the code of calls runs it
before the commit, which is Claude's and not put to a developer. A small change to the lab itself needs
one or two runs of each case it touches (Lari, 2026-12-27: "for small edits and changes 1 or 2 runs
should suffice", on hearing that the plan asked for ten each time). A new case, or a large change,
needs ten in a row, by Claude's reading of that.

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
| A strict router with an ordinary one, with TURN | `strict-ordinary-turn` | Through TURN |
| UDP blocked on one side, with TURN | `udp-blocked` | Through TURN, which that side reaches over TCP |
| A STUN server that does not answer, on the same network | `silent-stun` | Direct, about 2 seconds later |
| Two strict routers with TURN, 300 ms from one device to the other and 2 percent lost | `slow` | Through TURN, whose address is found within the 2 seconds a description waits |
| The network of one home gone for 20 seconds during a call | `outage` | Comes back by itself |
| A Nostr relay that delivers 40 seconds late | `late-relay` | Fails with the reason `signalling`, a known fault: the 30 seconds of a link end before the offer arrives, see [Open](design.md#open) |

## What each setup is made of

Each piece is one commit, made straight on the local branch, with no pull request of its own (Lari,
2026-12-27: "Each commit should be added straight to local branch").

- **The peer.** On the Mac `kannu-peer` is a target of its own in `src/apple/KannuCore/Package.swift`.
  For Linux and Windows it is one source, `src/linux/core/tests/call_peer.cpp`, which needs no Qt. Both
  engines take a TURN server as an option that no app sets, with a switch for TURN alone, and tell which
  route a link took.
- **A**, `src/call-lab/pair.sh`, starts a relay and both peers, with `--turn` through a TURN server
  alone, and stops only what it started. The relay is strfry, for the reason in
  [A test relay on the Mac](design.md#a-test-relay-on-the-mac). The Linux peer runs in an x86-64
  container on a Mac with Apple silicon too, since Marmot C has no build for Linux on ARM. It starts two
  or three peers.
- **B**, `src/call-lab/networks.sh`, runs each case in a container of its own.
- **C** has no script. A person starts `kannu-peer` on each of two computers, over the default relay
  and the apps' STUN server, and pastes the account that one prints into the command of the other,
  which has to follow within the 3 minutes a peer waits for its invitation. The commands are in
  [src/call-lab/CLAUDE.md](../call-lab/CLAUDE.md#two-computers). It is three calls:
  1. Linux with Windows, in the virtual machine on Akira's CachyOS desktop.
  2. The Mac with Windows, once.
  3. The Mac on a phone's hotspot with a computer at a home, once, before the TURN server is chosen. It
     compares the lab with a real network, and a call that fails there is an answer too.
- **D** is a list of what to try, in
  [development.md](development.md#one-real-call-for-each-release).

Until 2026-12-27 C was to be a Mac, a Linux and a Windows machine of GitHub's in one room, once a week.
Lari first took the weekly run away, "yes, only by hand, no weekly run", and then the whole of it: "yes,
write it this way once step 2 is committed", the answer to "Should I write the plan this way, with the
GitHub run removed and only setups A to D, once step 2 is committed?". Run by hand it would no longer
find a fault by itself, and it needed a Windows build on GitHub, stored passwords and perhaps a TURN
server of its own. What that costs: no call is tried without somebody starting it.

## What the pair tests showed

On 2026-12-27, on Lari's Mac with Apple silicon, the Linux peer in a container of Docker Desktop:

- The first group and the first call between the Mac and Linux. The Mac invited Linux and Linux the
  Mac, texts went both ways, and each side made the offer once in each call.
- 20 calls of 20 passed, 10 with each side making the group, five at a time, 32 to 33 seconds each.
  About 50 sound packets a second arrived each way, and each end showed the other's mute.
- With a changed certificate fingerprint both ends named `connection`, with one side silent the other
  named `sound`, and with the relay stopped the first to start named `relay`, with either platform as
  the broken one. `invite` and `signalling` were not provoked.
- Later that day 20 calls of 20 passed through TURN alone and 20 of 20 directly, 10 of each with each
  side making the group. With the TURN server off both ends named `connection`. One call of each kind
  had stopped before it began in an earlier try, by two faults of `pair.sh` since mended.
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

## What three in one room showed

On 2026-12-27, on the same Mac, the third peer a second Linux one, in a container beside the first:

- The first call of three connected, with sound both ways on all three links. Of 55 calls by the end
  53 passed, 10 of them through TURN alone. The two that did not were looked into.
- Three show what two cannot. A signal goes to the whole group, so who joins sees an offer meant for
  another before the one meant for it, takes its sender for one it has no link to, and offers too. So
  offers crossed in each of the 39 calls where they were counted, and how many each side makes differs
  from call to call. The run counts them for two peers alone.
- One call ended in `connection`, by a fault of the room's rules and not of the test. Two peers had
  offered to each other. The higher gave its offer up and answered, and the relay handed over the
  answer before the older offer. The lower then closed the link that was just connecting and answered the
  offer given up, which nobody waited for. Its link failed 15 seconds later. It takes
  three in a room, or two that join at the same moment. [The rule](design.md#rules) was changed the same
  day, and says what is left in which app. With the new rule 12 calls of three of 12 passed, 10 directly
  and 2 through TURN.
- One call ended in `sound`, by a fault of the peer as far as the logs tell. An offer that the other
  side's own replaces leaves a link that the engine still finishes before the room closes it. The peer
  took that one for a link of the call and waited for its sound. Such a link was seen open for a moment
  as the others connected. The same end was not brought about on purpose. The peer now listens on the
  links whose two descriptions are there, and this has not come back in 44 calls since. The pairs, the
  Mac and Linux each way, passed 20 of 20 directly and 20 of 20 through TURN with it, and every case of
  the network lab came out as expected once.
- Another call ended in `sound` later that day, one of 13 of three. Its links were connected and brought
  50 packets a second, and one Linux peer's sound reached both others as silence. All peers send the
  same steady hum, which Linux's sound processing takes out as noise or as an echo, as its engine's own
  tests note. The Mac's hum arrives with an energy of about 0.045, Linux's with 0.007 down to 0.000003 in
  the calls before it. Which of the two did it was not tried. So a lone `sound` with 50 packets a second
  and no energy, from a Linux peer, is this and no fault of the call.
- With the third peer broken on purpose, the reason named fitted for all four faults, each tried once.
- The commands of setup C were tried with two Linux peers in two containers of this Mac, over
  `relay.primal.net` and Cloudflare's STUN server. Both rounds passed, in 38 seconds. The two were on one
  network, so it says nothing of two homes.

## What the network lab showed

On 2026-12-27, on the same Mac, with two Linux peers for each case:

- All 11 cases came out as expected 10 times in a row, eight calls at once. `silent-stun` did so at the
  second try: once in the first it connected after 4.52 seconds, over a limit of 4.5 that counted the
  start of the engine on a busy machine too. Its limit is now on the second round, which took 2.5 to
  2.8 seconds.
- The eleventh, `strict-turn`, two strict routers with TURN, was taken out later that day, since `slow`
  is the same with delay and loss. After that and a change to the probe, the ten left came out as
  expected, each once or twice, and so did a call between the Mac and Linux each way.
- Without TURN a strict router got no call, with an ordinary one or another strict one. WebRTC gave up
  on the link after about 16 seconds, before the 30 seconds of the room, which
  [the rules](design.md#rules) allow. A link for which a device finds no address at all, as through a
  TURN server that is off, fails at the 30 seconds.
- With TURN over UDP a call connected as fast as a direct one, about 1.5 seconds after the join. With
  UDP blocked, or a STUN server that did not answer, it took about 3 seconds: WebRTC goes on asking,
  so the description leaves only at the end of its 2 seconds. In `slow`, with 300 ms and 2 percent
  lost, it took 4.5 to 7.8 seconds.
- After 20 seconds without a network the room said its join again and the link came back, a few seconds
  after the network.
- Two faults of the lab itself showed first as failed calls. Without a route for private addresses
  coturn closed every allocation at its first packet to one, where a real server's network loses the
  packet. Where Docker runs, a bridge's own packets pass the router's rules, so two devices of one home
  did not reach each other until the rules let them, which each run now checks.
- Not tested: Windows and the iPhone with a TURN server, a TURN server over TLS, and a real router.

## How the tests are tested

- When new or much changed, setup A, direct and through TURN alone, and every case of B give the
  expected result 10 times in a row. A single miss is looked into, not run again until it passes.
- One thing is broken on purpose at a time, and the reason named has to fit: a changed certificate
  fingerprint, TURN switched off, one side silent, the relay stopped.

## Open questions on call tests

- Which TURN server people get, which is under [Open](design.md#open) in the design.
- Whether macOS asks a program started in a terminal for the local network, once it is not kept to
  loopback addresses. The person who runs C on the Mac is told of it before the run.
