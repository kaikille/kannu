# The guests' page

The guests' page of a guest room, HTML, CSS and JavaScript modules written by hand, with no
framework and no build step; `src/docs/guest-rooms.md`, under The guests' page, names what each file
holds. `tests/` holds its tests, which Node runs, with `fakes.mjs` and `rooms.mjs`, which they
share, and `drive.mjs`, which runs the page as a guest for the Linux relay test. `publish.sh` puts
the page on GitHub Pages. The rules and specs that every app shares are in
[src/CLAUDE.md](../CLAUDE.md).

## Testing and publishing

The page's tests, its verify command, run in Node 26 from the repository root, with no network
and no browser:

```bash
node --test src/guest-page/tests/
```

The Linux relay test `aGuestOnThePageTalksWithAHost` runs the page's own code as the guest of a
Linux host through `src/guest-page/tests/drive.mjs`, in Node with an engine that has no WebRTC,
so it checks what crosses the relays and not the link or its sound. It runs with the relay tests
in [src/linux/CLAUDE.md](../linux/CLAUDE.md) and needs `node` on the `PATH`.

With `KANNU_PAGE_BROWSER` naming Chrome, the same test runs the page in headless Chrome instead,
served from 127.0.0.1, with Chrome's fake microphone, no STUN server and a profile deleted after
the run, and checks the link and its sound too. `KANNU_PAGE_SHOTS` names a folder for the two
screens at 1440 by 730, `entry.png` and `room.png`. Chrome starts a program of its own, so
before this run a session asks the person whose computer it runs on:

```bash
docker run -d --rm --init --name kannu-test-relay \
  -p 127.0.0.1:7777:8080 scsibug/nostr-rs-relay && sleep 4 && \
  KANNU_RELAY_TESTS=1 KANNU_TEST_RELAYS=ws://127.0.0.1:7777 \
  KANNU_PAGE_BROWSER=/usr/bin/google-chrome-stable \
  KANNU_PAGE_SHOTS="$PWD/src/linux/build/page-shots" \
  ctest --test-dir src/linux/build -R aGuestOnThePage -V
```

GitHub Pages serves the page at https://kaikille.github.io/kannu/ from the branch `gh-pages`.
Publish it after a change to the page is pushed to `main`, which changes what every guest gets,
so a session asks Akira before each publish. The script puts the page's files at `HEAD`, or at
the commit it is given, on that branch and pushes it, and GitHub's "pages build and deployment"
run then serves them, in 33 seconds on 2026-12-16:

```bash
src/guest-page/publish.sh
```

- A test of the page's rules uses `FakeEngine` and `FakeRelay` of `tests/fakes.mjs`.
- The page's text is in `TEXTS` of `main.js` and in `index.html`, and names from the room are
  set with `textContent`, never as HTML.
- Never open the page in a browser with a window or a real microphone in a test.
