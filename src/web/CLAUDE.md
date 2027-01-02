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
  out, leaving. `share.png`: the picture of a shared link, cut from `src/assets/social-preview.png`. `links.js`: the invite links of a voice room and the knocks at them. `chats.js`: the
  messages, drafts and read marks. `names.js`: what people are called,
  and `pseudonyms.js` the name that someone without one gets, as in the apps.
- `signal.js` and `room.js`: the voice room's events and rules. `watches.js`: how long each link is
  quiet, who speaks and whose camera shows. `choices.js`: mute, deafen, the volumes, the microphone and
  the camera. `quality.js`: how large the camera goes out, by what the computer has to spare.
  `figures.js`: what each link uses, from the browser's counts, for the settings.
  `microphone-test.js`: the test that plays a person's own words at three bitrates.
  `engine.js`: the browser's WebRTC, the one file that touches a microphone or a camera.
- `index.html`, `page.css` and `main.js`: the page, its content security policy and its start.
  `view.js` draws the session's state and hands on what the person does, `dom.js` makes the elements,
  with text only ever as text, `icons.js` the pictures on the buttons, and `texts.js` holds the
  page's words. `icon.png` and `touch-icon.png`: the app's icon. `serve.mjs`: the page on localhost.
  `publish.mjs`: the page to its address.
- `text.js`: links and days in a chat. `session.js`: all of these as one state for the page, with
  signing in and out.
- `tests/`: `*.test.mjs` run in Node alone, `*.relay.test.mjs` over a relay and
  `*.browser.test.mjs` in a browser. `fakes.mjs` holds the fake engine, `relay.mjs` a relay in
  memory, `pages.mjs` a browser in memory with its sessions, `document.mjs` as much of a browser's
  page as `view.js` needs, `peers.mjs` a member of the web version and one of the apps,
  `crafter.mjs` a member who breaks the rules, and `store.conformance.ts` runs `marmot-ts`'s own
  tests of a database on the store. `browsers.mjs` drives Chrome and Firefox, `closed-off.sh` runs
  them with no way out, `voice.mjs` holds what their tests share, a call between a page and an app
  among it, and `gate.mjs` a relay that can drop.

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

The page in a browser, beside a member of the apps, with the relay above running. Each run needs a
yes, see [src/CLAUDE.md](../CLAUDE.md#working-here), and none runs while a game does: `closed-off.sh` stops at
once when Steam runs one. The browser is
headless, with a profile of its own that is deleted, a microphone and a camera it makes up itself, a sound
server of its own that plays nowhere and no way to anything but this computer. It needs bubblewrap, iproute2,
PipeWire, WirePlumber and socat. For Firefox, name its program in place of Chrome's,
`/usr/lib/firefox/firefox`:

```bash
KANNU_TEST_RELAY=ws://127.0.0.1:7777 \
  KANNU_TEST_BROWSER=/usr/bin/google-chrome-stable \
  src/web/tests/closed-off.sh node --test \
  src/web/tests/page.browser.test.mjs
```

`voice.browser.test.mjs` is the voice room the same way, and `background.browser.test.mjs` 10 minutes
of it with the page behind another, or as many as `KANNU_TEST_MINUTES` says. With
`KANNU_TEST_PICTURES=<folder>` the first two save pictures of the page there. The page hides its messages for
now. On this computer alone, `?relay=ws://127.0.0.1:<port>&messages` after its address shows them, with that
relay as its only one, which is how the tests of the messages run.

To try the page by hand, this serves it at an address that it prints, on this computer alone:

```bash
node src/web/serve.mjs
```

`KANNU_TEST_LOG=1` prints both sides' logs, and `KANNU_MEMBER` names another `kannu-member`.

- A test uses keys made for it alone, never a member's, and no real group.
- A change to a rule of the copy is tested both ways against `kannu_core`, in `rules.relay.test.mjs`
  for a member's devices and in `commits.relay.test.mjs` for what MLS asks of any commit: one that one
  side takes and the other refuses splits a group.
- No log holds a key, a name or a message's text.

## Publishing

This puts the page, as the last commit has it, at
[https://kannu.taitoakaikille.fi](https://kannu.taitoakaikille.fi), where every member who opens it
next gets it. It needs Akira's yes before each run, see [src/CLAUDE.md](../CLAUDE.md#working-here).
It refuses a page with changes that are not committed and a commit that is not pushed:

```bash
node src/web/publish.mjs
```

It pushes to [kaikille/kannu-web](https://github.com/kaikille/kannu-web), which GitHub serves after a
run of its own there. The change is out once that run has finished.
