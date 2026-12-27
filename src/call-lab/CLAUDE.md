# The call lab

What tests calls without people, by the plan in [src/docs/call-tests.md](../docs/call-tests.md). The
rules that every part shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

- `pair.sh`: setup A, two `kannu-peer` in one call on this machine, over a relay of its own.
- `Dockerfile`: the image that builds and runs the Linux library without Qt, x86-64 everywhere.
- `results/`: the logs and results of the last runs, git-ignored.

The peers are not here: the Mac's is `src/apple/KannuCore/Sources/KannuPeer`, and Linux and Windows
share `src/linux/core/tests/call_peer.cpp`. The two do the same steps, wait for each other by the
same texts and print the same result, so a change to one goes into the other.

## Running

It needs Docker, and the Mac's peer what `swift test` needs. The first run makes the image and
downloads what [src/linux/CLAUDE.md](../linux/CLAUDE.md#building-and-testing) lists into the Docker
volume `kannu-call-lab-build`. All run from the repository root.

The Mac and Linux, each making the group once, 40 seconds after the build:

```bash
src/call-lab/pair.sh
```

Ten times each way, five calls at once, three minutes:

```bash
src/call-lab/pair.sh --times 10 --at-once 5
```

Two Linux peers, also on a machine that is no Mac:

```bash
src/call-lab/pair.sh linux linux
```

One thing broken on purpose, which passes when the reason named fits. `silent` and `relay` are the
other two:

```bash
src/call-lab/pair.sh --break fingerprint
```

Remove the image and what it built:

```bash
docker volume rm kannu-call-lab-build && docker rmi kannu-call-lab
```

- No run opens a window, the microphone, the keyring or a permission question. The Mac's peer keeps
  to loopback addresses, and keys are in memory.
- A run that failed is looked into, not run again until it passes: `results/` has each peer's log.
- More calls at once than the machine has room for make sound come late, which fails as `sound`.
