# Kannu

Everything with your friends, in one app: encrypted chat on Marmot, a voice room, screen sharing and
a live map. [src/docs/design.md](docs/design.md) holds every decision with its source, and a decision
changes there first, then in the code. Ten parts of it have files of their own beside it. All of it
is too long to read whole: before any work here, list the headings with `grep -n '^#' src/docs/*.md`,
then read Decisions, Order of work and the sections on the part in hand, its bullets under Open
included. A prompt that hands work here to another session names those sections too, never the whole
file. GitHub shows a Markdown file of 366 KB and not one of 438 KB (2026-12-23), so a file here
stays under 350 KB.

## Working here

Kannu's developers decide together what it does, and the docs quote their words. They are Akira and
Lari, and whoever joins is added here (Lari, 2026-12-26: "Akira does not decide alone, but we do
together", then "consider that in future some other developers might join"). What needs a yes first:

| What | Whose yes |
| --- | --- |
| Publishing the guests' page, `src/guest-page/publish.sh`, which changes what every guest gets | Akira's, before each publish |
| Publishing the specs' pages, `src/spec-pages/publish.sh`, which changes what others see | Akira's, before each publish |
| Publishing the web version, `src/web/publish.mjs`, which changes what every member gets in a browser | Akira's, before each publish: Claude's reading of the two lines above |
| The guests' page test in Chrome, with `KANNU_PAGE_BROWSER` | That of the person whose computer it runs on, before the run: Akira, 2026-12-26, "Yes, their own yes" |
| The web version's tests in a browser, with `KANNU_TEST_BROWSER` | That of the person whose computer it runs on, before the run: Claude's reading of the line above. Akira gave it on 2026-12-31 for one job on the CachyOS desktop, in Chrome and Firefox |
| Starting an app, which opens a window and in a voice room the microphone | Only when asked to |
| Giving out a Windows test installer | None once its tests in Windows have passed: Akira, 2026-12-24, "yes always". A trial installer is never given out |

The answer on the test in Chrome was to "Should the Chrome test need a yes only from the person whose
computer it runs on?". Nobody else says yes to the three publishes in Akira's place, whoever runs the
session: Claude's reading of the same answer, since the option it took kept publishing Akira's.

- No test opens a window, the microphone, a camera, the machine's keyring or a permission question.
  Each app's own file, see [Layout](#layout), says how its tests keep to that.
- A decision is written with the name of who made it and the day. A developer's is quoted as typed,
  with the question it answers. Claude's own say "Claude", and "not put to a developer" where none
  has seen them. Older ones say "not put to Akira". What was not tried is said too, as "Not
  checked" or "Not run".
- What each app has so far is said in two places: in a word in the table of `README.md`, and in full
  where `src/docs/` describes that app or part. Nothing else repeats it, no `CLAUDE.md` either. A
  mark such as "Not built" beside a plan in `src/docs/` goes when the thing is built.
- A statement that stops being true is replaced where it stands, not answered by a newer one further
  down. The same fact often stands in more than one place, so a change that builds, tries, publishes
  or drops something looks for the others before its commit. With the thing's name in place of
  `real picker`:

  ```bash
  git grep -nEi 'real picker' -- '*.md' | cut -c1-240
  ```

  What a test showed on a day stays as it was, under a heading that says so, such as What the Linux
  tests showed. When a later test shows something else, the rule or table above it changes too.
- Which machine builds what is in [Order of work](docs/design.md#order-of-work).
- A commit's subject says what the change does, as an order: "Keep a guest room's link readable after
  a theme change". The body says why, what was tested and what was not. Then come the prompts that led
  to it, as typed, with the number each has in its session and the question it answers. A reply that
  the prompt needs to make sense follows as `Reply:`, and what is about something else is left out
  with a note in square brackets. The repository is public, so read them for private things first:

  ```
  Prompts behind this commit, as given to Claude Code
  (model claude-opus-5-6, effort xhigh):

  34. (answer to: Shall I fix the slow join to the voice room next?)
  > yes
  ```

## Layout

The root holds only `README.md`, the licences and `.claude/CLAUDE.md`, so GitHub shows the README
first. That file is one line that loads this one: a Claude Code session started at the root would
otherwise have none of this until it reads a file under `src/`. Everything else goes under `src/`,
`.gitignore`, build output and local keys included. Paths here and in the docs are given from the
root.

- `LICENSE`, `LICENSE-APP-STORE-EXCEPTION`, `LICENSE-WINDOWS-EXCEPTION` and `LICENSE-PROSE`: the
  licence texts, see [Rules](#rules).
- `src/CLAUDE.md`: this file, for work on any part. `src/installing.md`: what installing Kannu puts
  where and how each part comes out again.
- `src/docs/`: `design.md`, the decisions, the order of work, what is still open and every part
  without a file of its own; `windows.md`, how the Windows app is built and what its tests showed;
  `web.md`, `android.md`, `guest-rooms.md`, `map.md`, `feed.md`, `status.md`, `money.md` and
  `members.md`, the spec of each of those parts, each file with its sources; `call-tests.md`, the
  plan for testing calls between networks and platforms; `development.md`, what a person sets up
  once.
- `src/assets/`: `screenshot.png`, the README's picture of the app, cut from `room-of-three` of the web
  version's browser tests, whose people are made up; the repository's social preview card, and
  `make-images.swift`, which draws the card. The README opens with a real screenshot, never a drawn
  picture (Akira, 2027-01-02).

Each folder below has a `CLAUDE.md` of its own, with its files, its commands and what its tests must
not do. Read it before any work there, a build or a test included: Claude Code loads it by itself
only once its Read tool opens a file in that folder, and not for a shell command there.

| Folder | What it is | Its file |
| --- | --- | --- |
| `src/apple/` | The Swift and SwiftUI app for Mac and iPhone | [src/apple/CLAUDE.md](apple/CLAUDE.md) |
| `src/linux/` | The C++ app for Linux on Qt 6, with `kannu_core` in `core/` and the call engine in `webrtc/`, which Windows builds too | [src/linux/CLAUDE.md](linux/CLAUDE.md) |
| `src/windows/` | The C++ app for Windows on WinUI 3 | [src/windows/CLAUDE.md](windows/CLAUDE.md), and Linux's for the code they share |
| `src/android/` | The Kotlin and Compose app, built in a container | [src/android/CLAUDE.md](android/CLAUDE.md) |
| `src/guest-page/` | The guests' page of a guest room, in HTML, CSS and JavaScript | [src/guest-page/CLAUDE.md](guest-page/CLAUDE.md) |
| `src/web/` | The web version for the group's members, in JavaScript, with Kannu's copy of `marmot-ts` | [src/web/CLAUDE.md](web/CLAUDE.md) |
| `src/call-lab/` | The tests of calls between platforms and networks, without people | [src/call-lab/CLAUDE.md](call-lab/CLAUDE.md) |
| `src/spec-pages/` | The program, in Rust, that makes web pages of `src/docs/` | [src/spec-pages/CLAUDE.md](spec-pages/CLAUDE.md) |

## Specs every app shares

- Group events have one way in and one way out: `ChatService.groupEvents()` and
  `ChatService.sendGroupEvent`. The voice room's events go through them, and a location share's
  start and end. The feed's posts and statuses do not, since they need a token and every change
  of a row.
  The chat view skips every event kind it does not draw.
- The voice room's event kinds, fields and rules, and the rules of screen sharing, are a spec in
  `src/docs/design.md` that Linux, Windows and Android implement too. Change it there first, then in
  `CallSignal`, `VoiceRoomModel` and `WebRTCCallEngine`, and on Linux in `CallSignal`, `VoiceRoom`
  and `webrtc/src/call_engine.cc`, and in the web version in `signal.js`, `room.js` and `engine.js`.
- What is a link in a message, and above which messages a date stands, are rules of
  `src/docs/design.md`, under The chat. Change them there first, then in `MessageLinks.swift`,
  `Conversation.dayStarts` and `MessageTextTests`, for Linux and Windows in `message_text.h` of
  `kannu_core` and its tests, and for the web version in `text.js` and its tests.
- A guest room's code, events and rules are a spec in `src/docs/guest-rooms.md` that the guests'
  page, Linux and Windows implement too. Change it there first, then in `GuestRooms/`,
  `GuestRoomModel` and `GuestRoomsModel`, and on Linux in `GuestSignal`, `GuestRoomCall` and
  `GuestRooms`, and on the page in `signal.js` and `room.js`. Windows takes the rules from Linux's
  `kannu_core` and has its own `RelayGuestRoomTransport` and `GuestRoomsModel` in
  `src/windows/models`, which change with Linux's. A test of its rules uses `FakeCallEngine` and
  `FakeGuestRoomTransport`, and a room for a test comes from fixed values, as
  `GuestRoomCryptoTests.hosted` does, on Linux `core/tests/guest_test_rooms.h` and on the page
  `src/guest-page/tests/rooms.mjs`: deriving one takes 600000 rounds.
- The live map's events and rules are a spec in `src/docs/map.md` that every platform implements
  too. Change it there first, then in `LocationShareNotice`, `PositionEvent` and `LocationShares`
  of `kannu_core`, and in each app that has them. A member's position never travels as a group
  event, and no log names a position, a share's keys, a map picture's address or a place someone
  tapped, searched for or proposed. The map and the file of places are a spec there too, under
  "Drawing the map" and "Places on the map".
- Marmot's own catch-up says OK on a connection that is open and silent. So a position, which may go
  out only when nobody was taken out of the group meanwhile, waits for the steps of the spec's
  "Proof that a relay answered", `ChatService::catchUp` in `kannu_core`.
- The feed's events and rules are a spec in `src/docs/feed.md` that every platform implements too.
  Change them there first. No log holds a post or its id.
- The status's event and rules are a spec in `src/docs/status.md` that every platform implements
  too, with the feed's rules on what a row says of a send. Change them there first. No log holds a
  status.
- The events, states and order before a payment of money between friends are a spec in
  `src/docs/money.md` that every platform is to implement too. Change them there first. Kannu holds
  no friend's money and runs no mint. No log holds a bill, a sum, a payment address or a phone
  number.

## Rules

- Native only: "no flutter. native only" (Akira, 2026-12-05). Each platform's app uses that
  platform's own toolkit. No cross-platform UI toolkit, no web view shell. A page that a browser
  runs is allowed, for guest rooms and for a web version of Kannu (Akira, 2026-12-14): HTML, CSS
  and JavaScript written by hand, which no native app shows inside itself.
- Chat, groups and identity come from MDK's MarmotKit, the same version on every platform. A browser
  has no MDK, so the web version takes them from Kannu's own copy of `marmot-ts`, see The copy of
  marmot-ts in `src/docs/web.md`, and no app moves to an MDK whose groups that copy cannot join
  (Claude's reading of Akira's choice, 2026-12-31). Voice and screen sharing run device to device on
  WebRTC, with no call server.
- No message, call or position that Kannu sends through a relay or straight to another device is
  readable by anyone but the group: messages and call signalling travel inside the Marmot group, a
  member's position in an event only a key handed out in the group opens, and a call's sound over
  links whose certificates the group vouched for. A guest reads the guest room they were let into,
  and nothing of the group. Public by design are an account's profile, relay lists and KeyPackage.
  What the map tells others, once an app has it, is in the spec's "The live map" and nowhere else:
  the server of its pictures sees which area is on the screen, the host of the file of places sees
  that a device has Kannu, and the maps app a person opens for directions, or a place's website or
  phone, gets that one position, visit or call. Two more are planned. One is by Akira's words of
  2026-12-23, "everyone also", the answer to whether only the group should see the feed's posts:
  what a person posts in the public feed is open to anyone, under a key of its own and never the
  Kannu account's. It comes after the group's feed, whose posts stay inside the rule, and nothing
  of a group ever goes there, see the spec's "The public feed". The other is in the spec's "Money
  between friends", by Claude: at a payment over Lightning the server of the friend's address
  learns the sum and the payer's network address, and the two servers that give bitcoin's price see
  that a money screen is open.
- The app's name is Kannu. The folder, the repository and identifiers are lowercase `kannu`.
- The code is AGPL-3.0-or-later with the app store exception in `LICENSE-APP-STORE-EXCEPTION` and
  the one for Microsoft's libraries in `LICENSE-WINDOWS-EXCEPTION`, everything else CC BY-SA 4.0.
  A dependency comes under a licence that allows App Store distribution, such as MIT, Apache-2.0,
  BSD or MPL-2.0: a GPL, LGPL or AGPL dependency without an equivalent exception would block the
  iPhone app's release. The map's data is OpenStreetMap's, under the Open Database License 1.0, so
  it stays a file that the app fetches and is never compiled in.
