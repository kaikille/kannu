# The web version

Kannu for the group's members in a browser, in JavaScript modules written by hand, on Kannu's own
copy of `marmot-ts`. `src/docs/web.md` holds its decisions, how the copy is kept and what its tests
showed. The rules and specs that every app shares are in [src/CLAUDE.md](../CLAUDE.md).

## Layout

- `marmot-ts/`: Kannu's change to `marmot-ts` and what builds it. `kannu.patch` holds the lines
  changed in its files, `ts-mls.patch` those in `ts-mls` under it and `added/` the files that are
  new, `page.js` names what the page takes from it, `crafting.js` what the tests take beside that,
  and `build.mjs` makes `build/marmot.js`.
- `keys.js`: the account's key, the one place that signs and encrypts with it. `store.js`: all that
  the browser keeps, encrypted, and what `marmot-ts` gets as its database. `relays.js`: the
  connections to the relays.
- `member.js`: the account in its groups over `marmot-ts`: its KeyPackage, invitations, events in and
  out, leaving. `chats.js`: the messages, drafts and read marks. `names.js`: what people are called.
- `signal.js` and `room.js`: the voice room's events and rules. `watches.js`: how long each link is
  quiet and who speaks. `choices.js`: mute, deafen, the volumes and the microphone. `engine.js`: the
  browser's WebRTC, the one file that touches a microphone.
- `text.js`: links and days in a chat. `session.js`: all of these as one state for the page, with
  signing in and out.
- `tests/`: `*.test.mjs` run in Node alone and `*.relay.test.mjs` over a relay. `fakes.mjs` holds the
  fake engine, `relay.mjs` a relay in memory, `pages.mjs` a browser in memory with its sessions,
  `peers.mjs` a member of the web version and one of the apps, `crafter.mjs` a member who breaks the
  rules, and `store.conformance.ts` runs `marmot-ts`'s own tests of a database on the store.

`build/` is build output and not in Git.

## Building the copy of marmot-ts

It needs Node 26 and `git`, and the network the first time. From the repository root:

```bash
node src/web/marmot-ts/build.mjs
```

The change is edited in `src/web/build/marmot-ts`. After an edit there, this writes it back to
`marmot-ts/`, and the build refuses to go on over an edit that was not written back:

```bash
node src/web/marmot-ts/build.mjs --save
```

After a change to the copy or to `store.js`, this checks the copy's types and runs its tests with
Kannu's, in about 2 minutes:

```bash
node src/web/marmot-ts/build.mjs --test
```

## Testing

The verify command, with no network and no browser, once the copy is built:

```bash
node --test src/web/tests/
```

The tests over a relay put members of the web version and of `kannu_core` in one group. They run in
about 2 minutes, skip without `KANNU_TEST_RELAY` and need Docker and the Linux build of
`src/linux`:

```bash
cmake --build src/linux/build --target kannu-member && \
  docker run -d --rm --init --name kannu-test-relay \
  -p 127.0.0.1:7777:7777 --tmpfs /app/strfry-db \
  -v "$PWD/src/linux/core/tests/strfry.conf:/etc/strfry.conf:ro" \
  dockurr/strfry:1.1.3 && sleep 2 && \
  KANNU_TEST_RELAY=ws://127.0.0.1:7777 node --test \
  src/web/tests/*.relay.test.mjs
```

```bash
docker rm -f kannu-test-relay
```

`KANNU_TEST_LOG=1` prints both sides' logs, and `KANNU_MEMBER` names another `kannu-member`.

- A test uses keys made for it alone, never a member's, and no real group.
- A change to a rule of the copy is tested both ways against `kannu_core`, in `rules.relay.test.mjs`
  for a member's devices and in `commits.relay.test.mjs` for what MLS asks of any commit: one that one
  side takes and the other refuses splits a group.
- No log holds a key, a name or a message's text.
