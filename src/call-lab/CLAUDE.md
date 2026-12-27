# The call lab

What tests calls without people, by the plan in [src/docs/call-tests.md](../docs/call-tests.md). The
rules that every part shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

- `pair.sh`: setup A, two or three `kannu-peer` in one call on this machine, over a relay of its own.
- `networks.sh`: setup B, two Linux peers behind made-up routers, each case in a container without a
  network. `network_lab.py` runs in there: it holds the cases with what is expected of each, makes the
  networks, checks them and judges the call.
- `lab.sh`: what the two scripts share, which source it: the common options, the build of the image and
  the Linux peer, and the calls that run at once.
- `Dockerfile`: the image that builds and runs the Linux library without Qt, x86-64 everywhere, with
  the TURN server coturn and what makes the networks.
- `results/`: the logs and results of the last runs, git-ignored.

The peers are not here: the Mac's is `src/apple/KannuCore/Sources/KannuPeer`, and Linux and Windows
share `src/linux/core/tests/call_peer.cpp`. The two do the same steps, wait for each other by the
same texts and print the same result, so a change to one goes into the other. Only the Linux one has
`--reach`, and `--gate` and `--outage` for the network lab.

What is built, run and left of the setups is said in the State column of
[the plan](../docs/call-tests.md#the-four-setups) alone, so a change to that is a change there.

## Running

It needs Docker, and the Mac's peer what `swift test` needs. The first run makes the image and
downloads what [src/linux/CLAUDE.md](../linux/CLAUDE.md#building-and-testing) lists into the Docker
volume `kannu-call-lab-build`. All run from the repository root.

The Mac and Linux, each making the group once, and the Mac with two Linux peers in one room, 80
seconds after the build:

```bash
src/call-lab/pair.sh
```

Ten times each, four calls at once, five minutes:

```bash
src/call-lab/pair.sh --times 10 --at-once 4
```

One call of two or three peers, the first making the group. With Linux alone it runs on a machine that
is no Mac too:

```bash
src/call-lab/pair.sh linux linux linux
```

All calls through a TURN server of the run's own and no other way:

```bash
src/call-lab/pair.sh --turn
```

One thing broken on purpose, which passes when the reason named fits. `silent`, `relay` and `turn` are
the others:

```bash
src/call-lab/pair.sh --break fingerprint
```

Every case of the network lab, four at once, about five minutes. `--names` lists them,
and a name runs one alone:

```bash
src/call-lab/networks.sh
```

```bash
src/call-lab/networks.sh strict-ordinary-turn
```

Remove the image and what it built:

```bash
docker volume rm kannu-call-lab-build && docker rmi kannu-call-lab
```

- No run of the two scripts opens a window, the microphone, the keyring or a permission question. The
  Mac's peer keeps to loopback addresses there, and keys are in memory.
- The containers of `networks.sh` are privileged, which making networks takes, and have no network but
  the made-up ones.
- The TURN server's password is made up and stands in the scripts. A real one never does.
- A run that failed is looked into, not run again until it passes: `results/` has each peer's log.
- More calls at once than the machine has room for make sound come late, which fails as `sound`.

## Two computers

Setup C has no script. A person starts a peer on each of two computers, on networks of their own,
over the apps' relay and STUN server. Both make a throwaway account there, whose profile, relay lists
and KeyPackage anyone can read, as the relay tests do.

Build the peer on each. On the Mac:

```bash
swift build --package-path src/apple/KannuCore --product kannu-peer
```

On Linux, once configured as [src/linux/CLAUDE.md](../linux/CLAUDE.md#building-and-testing) says:

```bash
cmake --build src/linux/build --target kannu-peer
```

On Windows, once configured as [src/windows/CLAUDE.md](../windows/CLAUDE.md#building-and-testing)
says, in Visual Studio's developer shell:

```powershell
cmake --build src/windows/build/msvc --target kannu-peer
```

1. Start one computer's peer, the one that is invited. It prints a line with `npub` and its account.

   On the Mac:

   ```bash
   src/apple/KannuCore/.build/debug/kannu-peer --folder "$(mktemp -d)" --order 1 \
     --relay wss://relay.primal.net --stun stun:stun.cloudflare.com:3478
   ```

   On Linux:

   ```bash
   src/linux/build/kannu-peer --folder "$(mktemp -d)" --order 1 \
     --relay wss://relay.primal.net --stun stun:stun.cloudflare.com:3478
   ```

   On Windows:

   ```powershell
   $folder = New-Item -ItemType Directory (Join-Path $env:TEMP "kannu-peer-$(Get-Random)")
   src/windows/build/msvc/bin/kannu-peer.exe --folder $folder.FullName --order 1 `
     --relay wss://relay.primal.net --stun stun:stun.cloudflare.com:3478
   ```

2. Within 3 minutes start the other computer's peer, with the same command but
   `--order 0 --invite NPUB` in place of `--order 1`, where NPUB is the account that the first
   printed, from `npub1` on.

Each ends by itself, in about 40 seconds, with its result as the last line. `"passed":true` on both is
a pass, and `route` says how each link went. A failure names its reason, and the lines before it say
how far the call came. Which addresses the two found is in no line.

- The Mac's peer is not kept to loopback addresses here, so macOS may ask whether the terminal may use
  the local network. Whoever runs it is told so first. Not checked: whether it asks.
- Two strict routers, or one and an ordinary one, end in `connection` after up to 30 seconds. That is
  what the network lab shows of them without a TURN server, and no fault of the peer.
- A peer takes a TURN server too, with `--turn`, `--turn-user` and `--turn-password`. `--turn-only`
  leaves no other way.
