# Guest rooms

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Akira, 2026-12-08: "can we make it so that we can just give cs random players a link and they
can join a temporary channel for only during the match and they can join from browser?" The
players are strangers a Counter-Strike match puts on the group's team. The Mac and iPhone apps
have the room and the group's side of it since 2026-12-14, see The Mac and iPhone build below,
and the Linux app since 2026-12-16, see [Guest rooms on Linux](#guest-rooms-on-linux), and the
Windows app since 2026-12-23, see [Guest rooms on Windows](#guest-rooms-on-windows). The page a
guest joins from is built since 2026-12-16, see [The guests' page](#the-guests-page), and GitHub
Pages serves it at `https://kaikille.github.io/kannu/` since the same day. No test has run it
on the public relays yet. The Android app has no guest rooms.

Since 2026-12-31 the apps are to show nothing of guest rooms until the web version for the group's
members is built: Akira, "nah guests page comes later hide it from the ui for now. members version
first", see [The web version](design.md#the-web-version). The Mac, iPhone, Linux and Windows apps
hide them, each by one setting named `showsGuestRooms`, which Linux and Windows share in
`kannu_core`. How, which is Claude's: on the Mac and iPhone a chat has no bar for its guest room, the
only way to make or join one, so nothing else of it comes up either. The Linux and Windows apps make
no `GuestRooms` at all while the setting is off, so they do not listen for a room that a member's
older app opens. [Removing someone](members.md#removing-someone), planned and not built, first ends
the group's open guest rooms through that object, so it needs the object back there, also while
guest rooms stay hidden. The code, its tests and the page stay, and the page is still served. An app
from before the change shows and makes guest rooms as it did.

Decided:

- Links are direct, as in the group's room, with no relay server for the sound. Akira,
  2026-12-08: "Yes, direct is fine", when asked "May random players in a guest room see your IP
  address?". So every person in a guest room sees the address of every other, and a stranger
  who has an address can flood that connection. A guest room and a group's room also share the
  open item on devices that cannot reach each other directly, see
  [Not built](design.md#not-built).
- Guests join from a web page: HTML, CSS and JavaScript written by hand, which the guest's own
  browser runs with its built-in WebRTC, with no framework and no account. No native app shows
  the page inside itself. Akira, 2026-12-14: "yes and kannu should also have a web version", when
  asked "May guests join a guest room from a plain web page, though Kannu is native only?", with
  that page described as the recommended answer. So "no flutter. native only" of 2026-12-05 rules
  out a cross-platform toolkit and a web view shell, and not a page that a browser runs.
- A link is short enough to type by hand. Akira, 2026-12-14: "Yes, typeable", when asked "Should
  a guest room's link be short enough to type by hand from the game's chat?". The answer
  recommended to Akira was a code of 10 letters and digits at the link's end, such as
  `k7qm2-xpd9f`, with every guess at it made slow on purpose; the other was 43 random characters
  that nobody types. Not confirmed: whether CS2's chat lets a player copy text. A Steam guide
  from the days of CS:GO describes a copy by right click and says Ctrl+C does not work [1].
- The page is served by GitHub Pages, under the GitHub organisation `kaikille`, which GitHub
  names Taitoa Kaikille ry. Akira, 2026-12-14: "cant we use a github pages link?", when offered
  a domain of its own, a name under Akira's own domain, the repository's GitHub Pages address
  and the Pi; then "kaikille github org", when asked to pick between `zululima.github.io/kannu`
  and the address of an organisation still to be made; then "its the taitoa kaikille ry
  github.com/kaikille", after Claude had read "kaikille" as the Finnish word for "for all" and
  proposed an organisation named `kannuapp`, which is dropped. The organisation exists since
  2026-12-14, and this repository moved into it the same day: Akira, "Yes, move it", when
  asked "Shall I move the kannu repository to github.com/kaikille and serve the page from it?".
  As this repository's project page, a link reads `kaikille.github.io/kannu/#k7qm2-xpd9f`, 37
  characters. A link lives for one match, so the address can change later and break nothing.
  GitHub Pages publishes the root or the `/docs` folder of a branch, or what a workflow uploads
  [2]. The page's source is kept under `src/`, as everything here is, so its files are
  published from the root of a branch of their own (Claude, 2026-12-14), `gh-pages`. GitHub
  Pages serves it since 2026-12-16: Akira, "Yes, publish it", when asked "May I publish the
  page on GitHub Pages now, from its own gh-pages branch?".
- A guest room's signalling goes through several Nostr relays at once, the Pi relay among
  them. Akira, 2026-12-14: "cant guest rooms work with all relays", when asked whether guest
  rooms signal through the Pi relay or a public one; then "several including pi", when asked
  "Shall a guest room use several relays at once, your Pi among them?". A code short enough to
  type carries no relay's address, so the page and the apps hold one built-in list. A device
  sends each event to every relay on it and takes an event from whichever delivers it first,
  so a room works while one of them does. Which public relays are on the list is Claude's to
  settle from the test below; the answer offered Akira `relay.primal.net`, `nos.lol` and
  `nostr.mom` as examples. The Pi takes part once its write policy lets a guest room's events
  in, see [The Pi relay](design.md#the-pi-relay); until then rooms run on the public relays alone.
- A guest gets the voice room and nothing else, and the group ends the room by hand when the
  game is over. Akira, 2026-12-14: "never let them in the chat. we just kick them from voice
  after game is over", when asked how removing a guest holds against one who still has the
  link, with three ways offered: newcomers wait for the maker's yes after a first removal,
  every guest waits for it, or a removal only cuts the connections.
- What follows from those words is Claude's reading, 2026-12-14. Nobody is let in by hand:
  whoever has the link joins while the room lives. Removing a guest closes every device's
  connection to that guest's device and does not stop the guest from joining anew with the
  link. What holds is the room's end: once the group has closed the room, no device of the
  group answers under that link again. No set time ends a room. Claude's additions, not put to
  Akira: a room also ends when the last member of the group in it leaves, and only the group's
  members can remove a guest or end the room, which the spec has to make hold against a guest
  who sends the same events.
- The group's members join a guest room from the Kannu app. Akira, 2026-12-14: "yes from the
  app. also surely the link expires so that the cs2 guest cant come back?", when asked "Should
  the group's members join a guest room from the Kannu app?". A member whose platform has no
  app yet joins from the page as a guest does, until the web version or
  that app exists. The link does expire, with the room: every room has a code of its own, and
  once a member has ended the room no device of the group answers under that code again, see
  [A guest room's events and rules](#a-guest-rooms-events-and-rules).

The plan of 2026-12-08, Claude's, with what each part became:

| Part | Plan | Not checked |
| --- | --- | --- |
| Room | A voice room of its own, outside every Marmot group. A guest gets no chat, no map and no key of the group. Members join from the app. Decided on 2026-12-14, above | |
| Link | It ends in a code of 10 letters and digits after its `#`, which a browser sends to no server. The room's keys are derived from the code slowly, so that a guess costs time. Short by Akira's decision of 2026-12-14, above | What a guess costs, which is Claude's rough figure and not measured: on the order of a thousand years on one fast graphics card |
| Page | A static web page that uses the browser's own WebRTC, with no account, served by GitHub Pages from this repository. All decided on 2026-12-14, above | |
| Signalling | Through the relays decided above, as [A guest room's events and rules](#a-guest-rooms-events-and-rules) has it | |
| End | The room ends when a member of the group closes it, or when the last member in it leaves. No set time. Decided on 2026-12-14, above | |
| Guests | Whoever holds the link joins while the room lives. A member of the group can mute and remove a guest. A removed guest can join anew, and the room's end is what holds. Decided on 2026-12-14, above | |
| Talking | A guest talks on an open microphone or voice activation: a browser tab gets no key presses while the game has the keyboard | Not tested in a browser |

What public relays do with such an event, tested on 2026-12-14 from the Mac, one run each: an
event of kind 24810 with one `h` tag of 64 hex digits and 4800 characters of base64 as its
content, signed by a new key and sent on one connection while a second one was subscribed to
that kind and tag.

| Relay | What happened |
| --- | --- |
| `relay.primal.net`, `nos.lol`, `nostr.mom`, `relay.snort.social` | Accepted, and delivered to the subscriber in 47 to 72 milliseconds |
| `relay.ditto.pub`, `offchain.pub`, `nostr.bitcoiner.social` | Accepted, and delivered in 156 to 275 milliseconds |
| `relay.nostr.net` | Accepted, and delivered after 7.2 seconds |
| `relay.damus.io` | The connection failed |
| `nostr.oxtr.dev` | Connected, and gave no answer in 12 seconds |
| The Pi relay | Refused: "blocked: this relay only stores its owner's and members' events" |

The Pi's strfry 1.1.3 passes an ephemeral event through its write policy like any other
(`src/apps/relay/RelayWriter.cpp` at the tag), keeps it for 300 seconds and refuses one older
than 60 (`ephemeralEventsLifetimeSeconds` and `rejectEphemeralEventsOlderThanSeconds` in the
kit's `strfry.conf`).

## A guest room's events and rules

Every rule and row in this section: Claude, 2026-12-14, on Akira's decisions above. It is a spec
that the apps and the page implement alike, as [The voice room](design.md#the-voice-room) is for a
group's room, and where it says nothing the voice room's rules hold. The Mac and iPhone apps
implement it since 2026-12-14, which added the sentences marked "since the first build" below,
and the Linux app and the guests' page since 2026-12-16. The sentences marked "since
2026-12-16" carry Akira's answers on mutes and on names of that day, which the Linux app and
the page implement since that day and the Mac and iPhone apps since 2026-12-23. Those marked
"since 2026-12-23" are Claude's, from the Mac build. The Mac and iPhone apps, the Linux app and
the page implement them since that day, but where a sentence says that one does not yet.

A host is a device of a member of the group, in the app. A guest is a device on the page. A
device is in one room at a time, a group's or a guest room.

### The room's key and the code

- The app that makes a room makes a secp256k1 key pair for it, the room's key. Its public key
  is written as BIP-340 writes one, 32 bytes.
- The code is the first 50 bits of PBKDF2-HMAC-SHA256 over the public key's 32 bytes, with the
  salt `kannu guest room code v1`, 1000 rounds and 32 bytes of output, written as 10 characters
  of `0123456789abcdefghjkmnpqrstvwxyz`, 5 bits each, the first bits first, and shown as
  `k7qm2-xpd9f`. A device that reads a code lowers its case, takes `i` and `l` as `1` and `o`
  as `0`, and drops hyphens and spaces.
- From the code every device derives 64 bytes with PBKDF2-HMAC-SHA256 over the code's 10
  characters, with the salt `kannu guest room v1` and 600000 rounds. The first 32 bytes are the
  room's id, the last 32 its content key.
- So the code is both the room's secret and a fingerprint of the room's key: a device that has
  the code can check that a public key shown to it is the room's, and nobody can make a second
  key for the same code without about 2^50 tries of 1000 rounds each.

The link is the page's address, `#` and the code: `kaikille.github.io/kannu/#k7qm2-xpd9f`.

### In the group

Two custom events in the group, sent and read as the voice room's are: no tags, a JSON object
as content.

| Kind | Name | Sent | Fields |
| --- | --- | --- | --- |
| 4820 | guest room open | by the member who makes a guest room | `v`, `code`, `secret` |
| 4821 | guest room closed | by the member who ends it | `v`, `code` |

`v` is 1. `code` is the code's 10 characters with no hyphen, and `secret` is the room's secret
key, 64 lowercase hex digits, so every member's app can act as a host. An app takes a 4820 only
from a member of the group, only when the code derived from `secret` is its `code`, and shows
that room as open until a 4821 names the code or the 4820 is 12 hours old. Like the room's list
of who joined, that is a hint. A group shows its newest open guest room. An open reads
`{"code":"8nkyge6kca","secret":"<64 hex digits>","v":1}`.

Since the first build: a 4821 is taken from any member, whenever it arrives, so a 4820 that
arrives after its 4821 shows nothing; and a host in a room whose 4821 arrives leaves that room,
also when the room's `end` never reached it. The review of 2026-12-23: a device does not enter a
room that it ended or whose `end` or 4821 it has taken, also when its person asked to join before
that.

Claude's, 2026-12-23: while the device is in a guest room of a group, or on its way into one, the
group shows that room and its link in place of its newest, also once the room's 4820 is over 12
hours old, until a 4821 names it. A room being made has no link before its own 4820 is out. Linux
does this, and Windows shares its code; so do the Mac and the iPhone.

The second review of 2026-12-23, see the next section: a 4820 whose time is later than the device's
clock counts from its arrival, for the 12 hours and for which room is the newest. Otherwise a member
could keep a room on show, before every later one, for as long as they like. The Mac and the iPhone
do this; Linux does not yet.

### Events in the room

Each event is a Nostr event of kind 24810, which is in the range relays treat as ephemeral and
which the registry of kinds lists for nothing (read on 2026-12-14) [3].

Rules marked "the review of 2026-12-23", here and in [Rules in the room](#rules-in-the-room), are
Claude's, from a review of the Linux code and the guests' page, and not put to Akira. Linux, whose
library Windows shares, the page, the Mac and the iPhone have them since that day. Those marked "the
second review of 2026-12-23" are Claude's too, from a review of the Mac's code later that day. The
Mac and the iPhone have them, and each says how far the others do.

| Part | Value |
| --- | --- |
| `pubkey` | The device's key: a secp256k1 key pair the device makes when it joins and never stores. It is the device's name in the room, where a group's room has the account and the session |
| `tags` | One tag: `["h", "<the room's id in hex>"]` |
| `content` | Base64, in the standard alphabet and padded, of 12 random bytes, then the AES-256-GCM encryption of a JSON object under the room's content key with those bytes as the nonce and the 32 bytes of `pubkey` as associated data, the tag of 16 bytes last |
| `id`, `sig` | As NIP-01 has them. A device checks both itself on every event and drops one whose id it remembers, see below |

Since the first build: a device drops an event with any other kind, with any tag beside that one or
with a key, an id or a signature that is not lowercase hex of its length. The time of an event is
its `created_at`. The review of 2026-12-23: a device also drops one whose `created_at` lies outside
plus or minus 9007199254740991, 2^53 - 1, a `leave` too. It remembers an event's id only once the
event has passed these checks, so that a copy with a false signature cannot block the real event,
and only when it is dated within 60 seconds of its clock, earlier or later, or within 120 on a host,
which takes some events for that long, see [Rules in the room](#rules-in-the-room). It forgets the
id some time after that, since anybody can fill a longer memory with events under a key of their
own. A `leave` dated outside that time may come through more than once and changes nothing the
second time.

The second review of 2026-12-23: a device drops an event whose `content` has a length that is no
multiple of 4, or a `=` anywhere but as its last character or its last two. So padding to spare
makes no second reading of one event. Linux, whose code Windows shares, and the page have done so
since their first build. All of them read a text whose last character sets bits that no byte needs,
such as `WR==` for `WQ==`.

A device asks every relay for `{"kinds":[24810],"#h":["<id>"],"since":<now less 60>}`, sends
each event to every relay it is connected to, and has joined once one relay took its join, which
is that relay's `OK` with `true`. A relay hands a device its own events back, and the device
ignores them.

The review of 2026-12-23: what one device reads and another drops splits the room, so all of them
refuse the same JSON, in the relay's message and in the encrypted object: text that is not UTF-8 or
starts with a byte order mark, half a surrogate pair in a key or a text, a key written twice in one
object at any depth, and a value inside more than 32 arrays and objects. Two keys are the same when
their code points are, once escapes are read and with no Unicode normalization. The depth counts
from the relay's whole message, whose array is the first level, and in the encrypted object from
that object.

A field the tables below name makes the whole event one that does not parse when its value has
another type, also where the event's `t` does not use that field: a `name` that is no text, a `v` or
an `at` that is no whole number within plus or minus 2^53 - 1, a `host` without a text `key` and a
text `sig`. A whole number may be written `1.0`. A field that is `null` counts as absent, and one no
table names is ignored, whatever it holds.

Claude's, 2026-12-23, for the Mac and the iPhone alone: they check the first word of a relay's
message, an event's `id` and tag, the id in a relay's `OK`, `t` and every key of an object by their
bytes and their length before anything hashes or compares them as text. Swift compares and hashes a
text in its normal form, which took over 4 seconds for one letter with 160 kB of combining marks
behind it and grows with the square of their number, so a relay, or a guest with a changed page,
could hold up a room for as long as it went on. C++ and JavaScript compare a text as it is: with
1 MB of such marks a message cost Linux 80 to 130 milliseconds and the page 1 to 43, measured the
same day from the Linux build. The two apps read both rooms' events in the group by the JSON rules
above too, and check their texts in the same way.

The JSON object has `v`, which is 1, and `t`:

| `t` | Sent | Other fields |
| --- | --- | --- |
| `join` | when the device has entered the room, and since 2026-12-23 again after a pause, see [Rules in the room](#rules-in-the-room) | `name` |
| `leave` | when the device leaves | |
| `offer` | to open a link to one device | `to`, `link`, `sdp`, `name` |
| `answer` | once, by the device an offer names | `to`, `link`, `sdp`, `name` |
| `remove` | by a host, to put a guest out | `device` |
| `mute` | by a host, to silence a guest or let it be heard again | `device`, `on`, `at` |
| `end` | by a host, to end the room | |

| Field | Value |
| --- | --- |
| `name` | What the room shows for the device: 32 Unicode code points at most, shown as plain text. A guest types it; a host sends its account's name. A device cuts its own name to that length, and a join with a longer name is an event that does not parse. Since 2026-12-16 an offer carries its sender's `name` too, so a device that joins after another learns that device's name from the offer it gets from it. Claude's reading, 2026-12-16, in the Linux build: an offer with a longer name does not parse either, and one without `name` does, as a Mac or iPhone app built before 2026-12-23 sends it; a device shows for each device the name of the latest join or offer it took from that device that carried one. Since 2026-12-23, Claude's reading of Akira's "a, name in offers", in the Mac build: an answer carries its sender's `name` too, under the rules for an offer's, since a newcomer that opens the link itself gets only the other device's answer. An empty name in an offer or an answer counts as none. The review of 2026-12-23: a device shows a name as one line, with each run of characters that have Unicode's White_Space or Bidi_Control property or are control characters (Cc) as one space, and none at either end. A name with nothing left but spaces and Default_Ignorable_Code_Point characters counts as none, in a join too, and takes no known name away. A device cleans its own name so before it cuts it, and sends an empty `name` when nothing is left, since a join without the field does not parse. It counts the 32 code points of another's name as it came |
| `to`, `device` | A device's key as `pubkey` has it, 64 lowercase hex digits |
| `link`, `sdp` | As in the voice room's offer and answer |
| `on` | `true` to silence, `false` to lift it |
| `at` | Since 2026-12-16: when a host decided the silence or its lift, as an integer count of milliseconds since 1970-01-01 UTC. A `mute` that says a decision again carries that decision's `at`. Claude's reading, 2026-12-16, in the Linux build: a `mute` without `at`, or with one that is not a whole number of 0 or more, is an event that does not parse. Since 2026-12-23, Claude's reading in the Mac build: nor does one with an `at` above 9007199254740991, 2^53 - 1, the largest whole number the page's JavaScript holds exactly, and no host's own decision goes above it. The page and the Linux app refuse a larger one too |
| `host` | In every event of a host: `{"key": "<the room's public key>", "sig": "<signature>"}`, both in lowercase hex, the BIP-340 signature by the room's key over the SHA-256 of the 19 bytes of `kannu guest host v1`, the 32 bytes of the room's id and the 32 bytes of the device's key, in that order |

A device takes a sender for a host when the code derived from `host.key` is the room's code
and `host.sig` holds for that sender's key. A guest's join reads
`{"name":"Guest","t":"join","v":1}` before it is encrypted. The apps write the object's keys
in alphabetical order; a device reads them in any order.

### Rules in the room

The voice room's rules hold with a device's key in place of the account and session: who
offers, how two crossing offers are settled, with the lower key standing, when an answer is
taken, the 60 seconds of a timestamp and the 30 seconds of a link. Beside them:

- A device ignores an event it cannot decrypt or parse, and a `remove`, a `mute` or an `end`
  whose sender is no host or that names a host.
- Since the first build: the 60 seconds hold for a `remove`, a `mute` and an `end` as for a
  join, an offer and an answer. A `leave` counts at any age, as in the voice room.
- At a `remove`, every device closes its link to the named device and ignores that device's
  events from then on. The named device leaves and tells its user that it was removed. Since the
  first build: it sends no `leave`, which every device would ignore.
- At a `mute`, every device stops playing the named device's sound, or plays it again. The link
  stays, and the named device shows its user that it is silenced.
- Since 2026-12-25, Claude's, on Linux and Windows: a volume for each device in the room, push to
  talk and a sound when one comes or goes, by the rules under [The voice
  room](design.md#the-voice-room). A volume goes by the device's key and ends with the stay. A
  device that a `remove` put out counts as gone. Since 2026-12-26 the Mac and the iPhone have the
  volume and the sound of who comes and goes, and the Mac push to talk with the sounds of its key.
- Since 2026-12-26, Claude's, on Linux, Windows, the Mac and the iPhone: mute and deafen are one
  choice for every room, by [Mute and deafen](design.md#mute-and-deafen), and hold before a join
  here too. A deafened device plays nobody, whatever a `mute` said of them, and is shown to the
  others as muted. No event here tells of it.
- Since 2026-12-16: a device keeps, for each device, the `at` of the newest `mute` it took, and
  ignores a `mute` for that device with an older `at`. Of two with the same `at`, silenced
  stands. The 60 seconds count from an event's `created_at`, never from its `at`.
- Since 2026-12-16: a host that takes a join sends, as new events, the newest decision it holds for
  the device that joins and for each device it has a link to, its own or one it took from another
  host, silenced or lifted, each with that decision's `at`. So a device that joins after a `mute`
  learns of it, and a host that missed another host's lift cannot silence the guest again, since its
  `at` is older. Since 2026-12-23, Claude's reading in the Mac build: a host does so once for each
  device that joins, however often that device says its join while its link to the host lives. To a
  device that says its join again and whose link lives no more, as after a pause, the host says them
  again, since the device may have missed some. Each repeat needs a link that failed or lost its
  packets first. A guest with a changed page can make its own link fail at will and so call for the
  repeats. A host ends that by removing the guest, which holds for that key only. The review of
  2026-12-23: a host does so at the first event within the 60 seconds that it takes from that
  device, whatever its `t` other than a `leave`, also when it has no place for a link to it, and it
  says every decision it holds, also for devices it has no link to. A join can be lost on the way,
  and a silenced guest that hides from the hosts was heard by everyone who joined later.
- The review of 2026-12-23: a host that gets an event within the 60 seconds, other than a `leave`,
  from a guest that was put out or has left sends a `remove` for that guest: at once, then at most
  one in 5 seconds for that guest, and one more once the 5 seconds are over when such an event of
  its came meanwhile. A `remove` for each event would let a changed page make every host send as
  fast as the relays take events, until they take none of its offers and answers either. The wait
  holds back nothing said of another device, the time the device sleeps counts in it, and it ends
  with the stay. A `remove` a person chose goes out at once. On Linux it starts no wait, on the Mac
  and the iPhone it does. One that no relay took counts as said. So a device that joins may hear
  such a guest for up to 5 seconds. Linux, whose code Windows shares, the Mac and the iPhone do this
  since that day. If the guest had only left, the host counts it as put out from then on. A device
  makes a new key for each stay, so one that goes on under its old key is hiding from the hosts, who
  no longer list it. Every other device ignores such an event, as after a leave in the voice room.
- The same review: a host takes a join, an offer and an answer dated up to 120 seconds off its
  clock, earlier or later, and does with one all it does with a fresh one, the `remove` of the rule
  before among it. A device whose clock is 60 seconds off the host's takes events up to 120 seconds
  off the host's. So a guest that was put out could date its offers where a device that joined later
  took them and no host answered. Now each such event that reaches a host brings its answer. Two
  gaps stay. A host asks a relay for events from 60 seconds before each time it connects to it, when
  it joins and again after a drop or a pause, so in the minute after that, one dated earlier may not
  reach it. And it hears nothing that is sent only through a relay it is not connected to at that
  moment. The 60 seconds stand for a `remove`, a `mute` and an `end`, and for all that a guest takes
  but a `leave`.
- Since 2026-12-16, Claude's reading in the Linux build: a host's own new decision for a device
  takes as `at` the time on its clock, or one more than the `at` of the decision it holds for
  that device when that is not older. So a host whose clock runs behind another host's still
  replaces the decision it took from that host.
- Since 2026-12-23, Claude's reading in the Mac build: when a device proves to be a host after a
  `mute` for it was taken, a device that holds that decision drops it at that moment, plays the
  host's sound again and no longer shows it as silenced.
- At an `end`, every device leaves and takes no further event of the room. Since the first
  build: none of them sends a `leave`. The host that ends a room also sends the 4821 in the
  group.
- A host that leaves while it knows no other host in the room sends an `end` in place of its
  `leave`. Since the first build: it sends the 4821 with it, and it knows another host while it has
  a link, not failed, to a device it took for a host. The review of 2026-12-23: a host that has just
  joined may not have met the other host yet, and one it cannot reach directly is in the room all
  the same, and an `end` would put everyone out. So a host now knows another one from any event it
  takes from it until that host's `leave`, or until a link to it that had connected fails, and again
  from its next event. A link that never connected does not make it forget that host. It sends the
  `end` and the 4821 only when it knows no other host, a relay took its join, and either this stay
  began with its making the room or 30 seconds have passed since a relay took its join. In every
  other case, a maker that left and joined again among them, it sends its `leave` and no 4821. After
  a pause or a lost link it waits anew, see the rule on a host that was away. The cost: when the
  last member leaves within 30 seconds of joining, the guests leave on their own within 30 seconds,
  and the group's apps show the room until its 4820 is 12 hours old. The same goes for the last two
  hosts when they leave at the same moment: each still knows the other, so each sends a `leave`, and
  the room stays listed until a member ends it or its 4820 is 12 hours old. Still open: a host that
  finds the room full hears of no host there and may end it. Ending the room by hand is unchanged.
- The second review of 2026-12-23: an event of a host that arrives after that host's `leave` does
  not make it known again. Linux does so too.
- Since 2026-12-23, Claude's reading in the Mac build: when Leave, or joining a voice room or
  another guest room, would be such a leave, the app asks its user first and says that the guests
  are put out. It asks nothing when it knows another host there, nor at a quit, nor when the iPhone
  app's view goes away. Before the Mac's window closes it asks too, see [The
  chat](design.md#the-chat). The Linux app asks too, since that day, and not when its window closes.
  Claude's, that day: one value, `leavingEndsRoom`, holds what a leave would be, and the leave reads
  it again when it runs, so the two differ only when another host comes or goes, or the 30 seconds
  end, in between. It turns by itself when the 30 seconds end, for which the time the device sleeps
  counts. A pause of more than 60 seconds begins the time anew. The question goes away when the
  value turns while it is up. A host whose join no relay has taken yet sends a `leave` and never an
  `end`, since it has not heard who is there.
- Claude's, 2026-12-23: a device that is in its group no more, or whose group an admin disbanded,
  leaves the group's guest room at once, if it is in it as a host, with a `leave`, never an `end`,
  and without a 4821, since the group can no longer be told. It asks nothing first, stops its engine
  and forgets the group's open room and its code. The same holds for the only host: the guests then
  leave on their own within 30 seconds, and a member still in the group can join the room or end it.
  A guest room of another group, and one the device joined as a guest, go on. Linux, whose code
  Windows shares, the Mac and the iPhone do this since that day. Android has no guest rooms.
- Open on 2026-12-23: the program of a person taken out of the group can be a changed one that keeps
  the room's key and acts as a host until the room ends, and no host can put a host out. So when
  removing a member is built, the app that removes also ends the group's open guest room, after
  saying so in its question.
- Since 2026-12-23, Claude's reading in the Mac build: the voice room's two rules on the join after
  a pause hold here too, for a host and a guest, with the same key and name, and a join that no
  relay took is the one tried again. Nothing in this section stands against it: the guests have left
  by then if the paused device was the only host, since they wait 30 seconds for one, but the room
  is not ended and its link works.
- Claude's, 2026-12-23: a host that was away, or that lost a link, no longer knows which hosts are
  in the room, the one that made it included. Three things have it wait anew before a leave of its
  is an `end`:
  - Any pause of more than 60 seconds, also when every link still reads as connected. Another host
    may have joined meanwhile.
  - A link that had connected to another host in the room fails. The link of two hosts fails on one
    side first. That one says its join while the other still counts the link as alive and does
    nothing with it. When the other's end fails later, each would have forgotten the other, and
    either one's leave would end the room for both.
  - The last of its links that had connected fails without a pause, as when it lost its network.

  After the second and the third it says its join again as after a pause, also when every link it
  has by then lives. The 30 seconds count from when a relay takes the join it says again, and until
  they are over a leave is a `leave` without a 4821. A host that was paused and never had to say its
  join again, since each link lived on, sends a `leave` whenever it leaves. A link that never
  connected calls for nothing, or two devices that cannot reach each other would go on trying. The
  cost is that of a host that has just joined: when the last one leaves within those 30 seconds, the
  room stays listed until its 4820 is 12 hours old. Linux does so since that day, and Windows shares
  its code.

  The Mac and the iPhone do it too since that day, from a review of the Mac's code that found the
  same three, and differ from Linux in one point: after a pause that every link outlived, a leave of
  theirs is an `end` again once the 60 seconds of looks after it are over, since WebRTC notices only
  after a while that a link is dead. On each of them a loss brings one join at most. When no relay
  takes it in 60 seconds, as when the network is gone for longer, the host sends a `leave` for the
  rest of its stay or until the next pause or lost link. The same holds for a host that joined
  within 60 seconds after one whose app ended without a `leave`: a relay that keeps events, as the
  Pi does for 300 seconds, hands it an event of that host, and the link to that host never connects,
  so it counts as there for good. The guests leave by themselves each time, and End still ends the
  room.

  One case is known on the Mac and the iPhone in which a `leave` still ends the room for a host in
  it: a host that had no connected link when its network went away. Nothing tells it of the loss, and
  it asks a relay for the last 60 seconds alone when it is back, so it may not know of a host that
  joined before that. Found by reading, not run.
- A guest with no connected link to a host for 30 seconds, counted from its join or from the
  loss of its last such link, leaves and says that the room is over. So a guest who opens the
  link of a room that has ended, or not begun, hears nobody.
- A device keeps links to 8 other devices at most and ignores the join and the offer of a
  ninth. Claude's judgement, as the call's size in [Decisions](design.md#decisions) is. Since the
  first build: a failed link is not counted among the 8. The review of 2026-12-23: a device whose
  link has failed keeps its row while the room is full, so a host can still silence it or put it
  out. A join or an offer from it then opens no link and closes none, and a host says its decisions
  at such a join once for each failed link. Linux, whose library Windows shares, the page, the Mac
  and the iPhone do so.
- The review of 2026-12-23: with one device, a device opens at most 8 new links in any 30 seconds,
  its own offers and those it answers counted together. Each counts for 30 seconds from the moment
  it was opened, also when it has failed or was closed or replaced since. Over that, it sends no
  offer and ignores one, before it closes the link it has, and still takes the `name` in it. Each
  new offer otherwise makes it start WebRTC anew. A guest that takes a new key for each join is not
  held back by this.
- The review of 2026-12-23: a device is in one room at a time, the voice room or a guest room, and
  the room the person asked for last is the one they end up in. A join is on its way until a relay
  took it. One given up before that, by a leave or by the wish for another room, undoes itself: it
  stops its engine, also one that was still starting, and sends a `leave` when its join was handed
  to a relay, never an `end`. The engine of the next room starts only once that of the room before
  has stopped, so no two microphones are open. A member who makes a room sends its 4820 only once a
  relay took the join, so a room given up before that has neither a 4820 nor a 4821.
- A guest room carries sound alone. Its offers and answers keep the video section as the
  voice room's have it, and no device sends on it. Claude, 2026-12-23: a card's format and its mark,
  by [Which format goes which way](design.md#which-format-goes-which-way), stay out of its list, so
  no browser gets them and the guests' page needs no change.

### What is authenticated

- The device behind an event, by the signature under the device's key, and the certificate at
  the other end of a link, by the fingerprint in a signed description, as in the voice room.
- That a device is a host: it holds the room's secret key, which only the group's members
  were given, inside the group.
- So nobody without the code can open, read or alter a link, a relay included; anybody with
  the code can join as a guest while a host is in the room; and only a member can remove,
  mute or end.

What is not: who a guest is, and which member a host is. A name is the device's own claim.

What everyone with the code learns: when each device joins and leaves, and the network
addresses in each description, as Akira decided on 2026-12-08. What a relay learns: the room's
id, the device keys, the time and size of each event, and the network address each device
connects from.

After a room has ended, people who have its code can still send each other events under its
id. No host answers them, and each page leaves within 30 seconds. A removed guest can join
anew until the room ends, as decided above.

### Relays

`wss://relay.primal.net`, `wss://nos.lol` and `wss://nostr.mom`, the three that delivered
fastest in the test above, and the Pi relay, `wss://raspi5.tailfe8ffc.ts.net`, whose write
policy takes kind 24810 by its shape since 2026-12-16, limited for each room as kind 445 is for
each group, see [The Pi relay](design.md#the-pi-relay).

Not built, and not in this spec: screen sharing in a guest room, more than one open guest room
in a group, a host that hands the room on when its app quits, and a volume for each device on
the guests' page.

Found in the first build: a device that joined after a `mute` never learned of it and played the
silenced device, since no host said the `mute` again; and of two `mute` events for one device
that relays delivered in the wrong order, the older one stood. Akira, 2026-12-16: "a, newest
decision", the answer to "Which rule should settle a Kannu guest room's mutes?", which offered
the `at` of [Rules in the room](#rules-in-the-room) as the recommended answer a; b was a host
saying its silenced devices again at a join with the newest `created_at` standing, which lets a
host that missed a lift silence the guest again and leaves two `mute` events in one second to
chance; c was leaving the gap open. The rule's cost is one event for each such device for every
device that joins. The device that joins and those the host has a link to, in place of every
device a host holds a decision for, is Claude's, not put to Akira.

Found in the Linux build, 2026-12-16: a device that joined a room after a host learned of that
host only from the host's offer, which carried no `name`. The host's join went out before the
newcomer asked the relays for the room's events, and relays keep no event of kind 24810. So a
guest showed a host it joined after without a name, and the Linux views showed it as "A
member". The same held for a guest that was in the room before the newcomer. The Mac's relay
test checked names on the host's side alone, where the guest joins last, and checks both sides
since 2026-12-23; the Linux test on the guest's side found the name empty. Akira, 2026-12-16:
"a, name in offers", the answer to "Should every offer carry the sender's name, so a newcomer
learns everyone's name?", which offered the `name` in every offer as the recommended answer a,
one field more per offer and no event more; b was a host saying its join again at every join,
one event more per host per join, with a second join from a known device for the rules to
ignore; c was leaving the gap open, with every host shown as "A member".

It was to be built once the Linux app had its voice room: Akira, 2026-12-08, "After Linux
voice", when asked whether then or as a page of its own right away. The room in the Mac and
iPhone apps was built on the Mac on 2026-12-14, as the next section has it, and the Linux app's
side on the CachyOS desktop on 2026-12-16, and the page there the same day, see
[The guests' page](#the-guests-page).

## The Mac and iPhone build

Built on 2026-12-14: Claude, on the spec above. A member's app is always a host. The guest's
role exists in `KannuCore` too, where the tests use it.

| Part | Decision | Why |
| --- | --- | --- |
| Curve | `21-DOT-DEV/swift-secp256k1` 0.25.1, its product `P256K`, a dependency of `KannuCore` pinned to that exact version (https://github.com/21-DOT-DEV/swift-secp256k1). One file imports it, `GuestRooms/GuestRoomCrypto.swift` | It wraps Bitcoin Core's libsecp256k1 and has BIP-340 keys, signing and verifying, so no curve arithmetic is written here. Its licence is MIT |
| PBKDF2 and AES-GCM | CommonCrypto's `CCKeyDerivationPBKDF` and CryptoKit's `AES.GCM`, both the system's | No further dependency |
| The 600000 rounds | On a thread of their own, never on the main thread | They take 0.35 to 0.45 seconds on the M5 Mac, see below, during which the app would not draw |
| Relays | `RelayGuestRoomTransport`, over `URLSessionWebSocketTask`, behind the protocol `GuestRoomTransport`: one connection to each relay of `KannuConfiguration.defaultGuestRelays`, opened anew 2 seconds after it drops, with a ping every 30 seconds | The room's rules are tested against a fake transport, and a room works while one relay does |
| When an event is sent | Once one relay answered `OK` with `true`. With none in 10 seconds, or every relay refusing or unreachable, the send fails. A relay that connects while an event waits gets it too | The spec's "one relay took its join". The 10 seconds are Claude's judgement |
| Where the rules are | `GuestRoomModel`, over the `CallEngine` the voice room uses, with an engine of its own that has no screen source | The rules are tested against the fake engine and the fake transport |
| Signing and checking | Off the main thread, as the 600000 rounds are | A debug build takes milliseconds for each, see below, and the unit tests of other models, which share the main thread, raced their own timeouts while the room's tests signed there |
| Volume, what goes out, mute and deafen | Since 2026-12-26 as in the voice room, see [its rows](design.md#the-mac-and-iphone-build). A volume goes by the device's key and holds for the stay | The rules on the volume of a person and on mute and deafen |
| Silencing | `CallEngine.setPlaying`, which switches off the track a link receives on. The link and its packets go on | A `mute` lifts without a new offer |
| Mutes | Since 2026-12-23 the rules on mutes of 2026-12-16 and of that day: `at` and its limit, the newest decision standing, a host saying every decision it holds at the first fresh event it takes from a device and again when that device says its join again and its link lives no more, and none held against a device that proves to be a host. A `mute` without `at` does not parse, so this app ignores the mutes of a Mac or iPhone app built before. The engine is told to play a link or not by the newest decision at the moment it is told | The spec. Of two quick decisions the older one is never played |
| Names | Since 2026-12-23 every offer and every answer carries the device's own `name`, and a device takes a name from either as from a join. One without, as an app built before sends both, still links and takes no known name away. `GuestSignal.shown` makes one line of a name, its own before the cut and every other when it arrives | The spec |
| What an event is read with | Since 2026-12-23 `GuestJSON`, a reader of its own, for the relay's message, the encrypted object and both rooms' events in the group. Its keys are bytes, and `text(upTo:)` gives a text only within a length. The padding of a `content` is checked before Foundation decodes it | Foundation's `JSONSerialization` and `JSONDecoder`, tried that day on macOS 27.3, both take a key written twice, a byte order mark at the start and 40 levels, and hash a key as text. Its base64 reader takes padding to spare, and a `=` in the middle |
| How old an event may be | Since 2026-12-23 `GuestEventFilter` keeps the ids of events dated within 120 seconds of now, and `GuestRoomModel` takes a join, an offer and an answer that far off as a host, a leave at any age, and all else within 60. A relay is asked for events from 60 seconds back | The rule on 120 seconds. A guest gets an event dated 60 to 120 seconds off once too, and drops it unless it is a leave |
| Failed links | Since 2026-12-23 as in the voice room. In a full room the row of a failed link stays, a join or an offer opens and closes nothing, and the device still gets its name | The rule on 8 links. A host can then still silence that device or put it out, by its name |
| `remove` said again | Since 2026-12-23 `GuestRoomModel` answers a device that is out at once and then waits 5 seconds, and answers what came meanwhile at their end | The spec |
| Links with one device | Since 2026-12-23 `GuestRoomModel` keeps the time of each link it opened in the last 30 seconds, by device, and opens no ninth | The spec. A second join from a device whose link is dead closes that link only when another may be opened |
| The group's side | `GuestRoomsModel`: it reads 4820 and 4821 from `ChatService.groupEvents()`, shows each group's open room, makes, joins, leaves and ends one. Since 2026-12-23 the room the device is in or enters is the one shown, a room it ended or saw end is not entered again, a 4820 dated ahead counts from its arrival, and the wait for a room's 12 hours looks at the clock again at its end and goes on while time is left | One way in and out for group events, as the voice room has |
| What an app knows | The 4820 and 4821 that arrive while it runs. An app started later shows no open room | As the voice room's list. Not built: reading the group's stored events at start |
| Where the room lives | One `GuestRoomsModel` for the account, beside the chat list and the voice room's model | A room goes on while another chat is open |
| One room at a time | Making or joining a guest room leaves the voice room, and joining a voice room leaves the guest room, through `VoiceRoomModel.beforeJoining`. Since 2026-12-23 that holds for a room whose join is still under way too, and the second room's engine starts only once the first one's is stopped. A move from one guest room to another leaves the first at the tap, before the keys of the second are derived. When the second cannot be entered, the person is in no room | The spec's rule. The two models share no engine, so neither needs the other to work. The derivation takes 0.35 to 0.45 seconds, see below, in which another host may leave: a leave after it could end a room the person was not asked about |
| A 4821 while joining | Since 2026-12-23 it ends the join of that room, with a `leave` when the join was handed to the transport | A host in a room whose 4821 arrives leaves it, and one on its way in would otherwise enter a closed room |
| The last host | Since 2026-12-23 `GuestRoomModel` keeps the hosts it knows apart from its links, and `leavingEndsRoom` turns true 30 seconds after a relay took the join, or at once for the device that makes the room. After a pause that cost a link, after the loss of a link to a host and after that of the last link, both kinds of host count the 30 seconds from the join they say again. After a pause that every link outlived they count 60 seconds from the look that saw it. `Task.sleep(for:)` measures them | The spec. By Apple's documentation that call's clock goes on while the device sleeps. Not run through a sleep |
| The group's 4821 | Since 2026-12-23 it goes out beside the room's `end`, not after it | A guest relay that does not answer held it up for as long as 10 seconds |
| Out of the group | Since 2026-12-23, when MarmotKit says that the device's copy of the group is over or that the group was disbanded, it leaves that group's guest room with a `leave`, or ends the join under way, and forgets the group's open room. It never ends the room and sends no 4821 | A host is a device of a member. The room is the group's, whose members go on. The removed member still knows the room's secret key, so only a new room keeps them from hosting |
| When the view goes away | Since 2026-12-23 `GuestRoomsModel` leaves the room, as at Leave, so a host alone ends it and the group gets the 4821. The leave runs in a task of its own | Until then the room ended and the group was not told. The view's task is cancelled by then, and MarmotKit's Swift code gives up a call made in a cancelled task before its first step, as read in `uniffiRustCallAsync` |
| A host's name | The account's name as the chat shows it, cut to 32 code points | The spec's `name` |
| The link | `GuestRoom.link`, from `KannuConfiguration.guestPage`, shown with a copy button in the group's chat while the room is open | The page's address changes in one place |
| Views | In a group's chat, under the voice room's bar: make a guest room, its link, join, and in the room the devices with their names, a mark on members, mute and remove on guests, the microphone, leave and end. No share button | Sound alone, as the spec has it |
| The question | Since 2026-12-23 a dialog, "End the guest room?", at Leave and at joining or making another room, and before the Mac's window closes, when `GuestRoomsModel.leavingEndsRoom` is true. Its button says what follows, such as "End the room and join". At Leave, joining and making it closes when leaving would no longer end the room, as when another host joins while it is up. It closes too once the room it leads to can be joined no more. The model turns `leavingEndsRoom` when the 30 seconds have passed, so the view follows, and the button looks at both again when it is pressed: a leave that has come to end the room is asked about first. End asks nothing, as before | The rule on a host that leaves. End already says what it does |
| A room that goes by itself | Since 2026-12-26 `GuestRoomsModel` keeps why, and an alert says that the room was ended, that a host put the device out, or that the account is out of the group | Until then it closed without a word. Claude, not put to a developer |
| Test relay | Started with `-KannuTestRelay`, a debug build sends a guest room's events to that relay alone | No test event reaches a public relay. Not run in the app |

Not built: Finnish for the new texts, which are in the catalog in English.

## What the tests showed

On 2026-12-14, on the M5 Mac. No test of the build touched a public relay or the Pi that day, and
every engine ran without an audio device and offered loopback addresses only.

- Signatures: rows 0, 1, 3, 5, 6 and 8 of BIP-340's `test-vectors.csv`, read from
  `bitcoin/bips` that day, give the results the file names: the library signs rows 0, 1 and 3
  to the file's signatures with the file's auxiliary bytes, and refuses rows 5, 6 and 8.
- The code and both derivations equal what Python's `hashlib.pbkdf2_hmac` gives: the public key
  of row 1 has the code `8nkyg-e6kca`, the room id `1114d497...ce758f7d` and the content key
  `e32b4149...4e6ee4e3`.
- The 600000 rounds took 0.35, 0.40 and 0.45 seconds in three runs alone, with CommonCrypto.
  Python's `hashlib` took about 0.7 seconds for the same.
- In a debug build an event took 2.6 milliseconds to encrypt and sign, 1.2 to check and 1.8 to
  check its host proof, each the mean of 100. A release build was not measured.
- The rules, against the fake engine and the fake transport, 22 tests: who offers, crossing
  offers, a host's proof and a forged one, `remove`, `mute` and `end` from a host, from a guest
  and against a host, a removed device ignored, the last host's `end`, a guest leaving without
  a host, 8 links, and 60 seconds. With four of the rules broken on purpose, six of the tests
  failed.
- On the Docker test relay, a host and a guest, each the room's model over a real engine and
  `RelayGuestRoomTransport`: both reported the link connected a second after the test began and
  each received more than 20 audio packets. As the message that hands it to the relay, the
  host's join was 800 bytes, the guest's 512, the offer 5888 to 5896 and the answer 5372 to
  5380 in five runs. The host silenced the guest: the guest's model said so and the host's
  engine had the incoming track off; then lifted it, removed the guest, which left saying it
  was removed, linked to the same guest under a new key, and ended the room, which the guest
  left saying it had ended. The test took 2.0 to 5.5 seconds.
- On the same relay, two new accounts in a group: MarmotKit's `sendCustomEvent` took kinds 4820
  and 4821 in five runs of five. Bob's app showed Alice's room open 4 or 5 seconds after it was
  made, in the three runs that timed it. Bob joined as a host and the two linked, each showing
  the other as a host and Alice's device showing Bob under the name of Bob's account, and after
  Bob's end Alice's device had left and neither app showed an open room.
- With the room's tests signing on the main thread, the voice room's test
  `aLinkThatFailsShowsNoScreen`, which races a timeout of 30 milliseconds, failed in 3 runs of
  the whole suite out of 6; without the guest room's tests in 1 of 6; with signing moved off
  the main thread in none of 7.

- The three public relays and larger events, one probe each on 2026-12-14 with the script of the
  relay table above, not with the build: an event of kind 24810 with 8000 characters of content
  was accepted and delivered by `relay.primal.net`, `nos.lol` and `nostr.mom` in 52 to 63
  milliseconds, and one with 34668 characters, more than an offer at the 32768 bytes an `sdp`
  may have, in 192 to 252.

On 2026-12-23, on the M5 Mac, with the rules of 2026-12-16 and of that day and the Pi relay
built in:

- The unit tests: 133, all passing in 10 runs of 10. Of them 16 are new, 14 on guest rooms, one
  on the list of relays and one on the voice room. Each of 39 breaks of a rule, one at
  a time, among them no `at` compared, a host that says nothing at a join or says its decisions at
  every one, an offer or an answer without its `name`, a decision kept on a device that proves to
  be a host and a list without the Pi relay, failed at least one test or, for three on numbers,
  crashed the run.
- `at` is written as an integer and read back exact at 0, at 1800000000123 and at
  9007199254740991. A `mute` whose `at` is missing, negative, a fraction, a string, `true` or
  above that does not parse.
- Three devices, each the room's model, on one fake relay: a guest that joined after a `mute`
  showed the silenced guest as silenced and had its track off, and one that opened the link to the
  host itself showed the host under the name in its answer.
- An event's time is its sender's to write. An event of the room with the smallest or the largest
  64-bit integer as its `created_at`, and a voice room's event dated at the largest unsigned one,
  are dropped as too old, and a 4820 dated there shows its room. With the arithmetic from before
  this build put back, each of the three crashed the run.
- The voice room's `aLinkThatFailsShowsNoScreen` had failed now and then under load. A screen's
  news that came after its link had failed showed the screen all the same, a fault in the model,
  which now ignores it, and the test no longer races a timeout of 30 milliseconds. It passed in the
  10 runs and in 4 of the rooms' tests alone beside 30 busy processes.
- The relay tests: 4 of 4 passed, in 17.6 seconds. The two guest room tests sent the rooms'
  events to the four relays of `KannuConfiguration.defaultGuestRelays`; the chat, the sign-in
  and the group ran on `defaultRelays`, `relay.primal.net`. A third device that only listened
  heard both devices' names in their offers and answers, and each device showed the other under
  its name. The app's log has no relay refusing an event or a connection. It does not say which
  relay took an event, and the Pi relay was not run alone.
- In that run a relay handed a guest that joined anew the events sent before it asked, the host's
  join of 3 seconds earlier among them. The log does not say which relay did.
- As the message that hands it to the relay, with `name` and `at`: an offer was 5624 to 5928
  bytes, a host's answer 5684 to 5700 and a `mute` 924.
- Both apps built unsigned, the iPhone app for the simulator.

Later on 2026-12-23, on the M5 Mac, for one room at a time, the join after a pause and the question
before a leave that ends the room:

- The unit tests: 163, all passing in 3 runs of 4. In the fourth, `aScreenThatStandsStillStaysOn`
  of screen sharing failed on a time while other builds loaded the Mac, and passed when run alone.
  Of the 163, 30 are new: 8 on the voice room, 8 on a guest room and 14 on both rooms together.
  Each of 51 checks in the new code was taken out or turned round, one at a time in a copy, and
  each time at least one test failed. 27 of them were tried on the code as it is, among them every
  check that a review of that day added or changed, the other 24 only on the code before it.
- One microphone at a time, counted over the two fake engines, which never had both on: a voice
  room joined while the guest room's join waited for a relay, a guest room made while the voice
  room's join waited for the member list, the microphone or the relay, and each room entered while
  the other one's engine was slow to stop. Each time the app ended in the room tapped last.
- Leaving while a join waited, and a send that failed after the room was left, also when another
  guest room had been joined since: no engine stayed on and the newer room stayed as it was. No
  fault was shown, apart from that of a 4821 that could not be sent, since the group may have heard
  of the room by then.
- A join that no relay took set one fault, once the room was left, and none when the person left
  first.
- A host that moved to another guest room while a second host left in the same moment sent no 4821
  for the first room. A host alone whose observing task was cancelled, as when its window closes,
  sent the `end` and the 4821.
- Random orders of 40 steps over two groups, each step a tap on join, make, leave or end, or a turn
  of the relay, the service or the voice room's engine to slow and back, and of the relay to
  refusing. After about one step in eight everything answers again until the guest room being
  entered is open. 6 orders run in the unit tests, and 100 more passed in one run, of which 87
  entered a guest room during the steps, 176 times in all. The two microphones were never on at
  once, and at the end each was on only in the room the app showed as joined.
- A join said again after a pause, and a second join taken, as in the voice room, see
  [its tests](design.md#what-the-tests-showed). A host said its decisions again to a device that
  joined a second time after its link had failed, and not to one whose link lived.
- `leavingEndsRoom` was true for a host alone, with guests only and with another host whose link had
  failed, and false with another host, for a guest and while joining.
- The Mac app and the iPhone app for the simulator were built, unsigned. Neither was started.

Last on 2026-12-23, on the M5 Mac, with the rules marked "the review of 2026-12-23" and "the second
review of 2026-12-23" built in. The tests of the times below move a clock of their own:

- The unit tests: 231, with the 5 relay tests among them skipped, the rest passing in 3 runs of 3.
  68 of them are new. With the chat's tests of the same day beside them they were 330, with 9 relay
  tests skipped and the rest passing in one run. The 9 passed that evening over a relay on the Mac.
- The code of the first review was broken in 126 ways, one at a time in a copy. For 124 of them at
  least one test failed. The other two change nothing a device does: a `v` of another type read as
  none, which is no version 1 either, and no limit where the device itself offers, since the join
  that leads there has met the limit already. The code of the second, and of the rules that came
  from Linux that day, was broken in 56 ways in place, and each time at least one test failed. 14 of
  them were tried on the code of that round, the other 42 before the tests moved the clock of the 30
  seconds a link has to connect. The code on a pause that every link outlives, on the loss of the
  last link and on padding was then broken in 18 ways in place, and the limit on new links in one
  more. Each time at least one test failed.
- A host that did not make the room was not yet the last one 29 seconds after a slow relay took its
  join, and was after 30. The maker was at once. Another host counted as there though the link to it
  never connected, until its leave, and a late event of it changed nothing.
- After a pause that left no link, both kinds of host were settled no more, not while relays refused
  the join said again, not while one held it, and again 30 seconds after one took it. With every
  link alive no join went out, and both were settled no more until 60 seconds after the look that
  saw the pause. A host that joined during such a pause was not put out by a leave right after it.
- A link to a host that had connected failed, and that host said no more: one join went out, 30
  seconds after a relay took it the device was the last host there, and no further join came. The
  host's next join made it known again and got a new link. A failed link that never connected
  brought no join, and neither did a guest's while another that had connected lived or was only
  losing its packets. When that one failed too, one join went out, and 30 seconds after a relay took
  it the device was the last host again. With the relay cut off for 300 seconds after that failure,
  a host that joined meanwhile was not put out by a leave right after them.
- An event whose `content` had padding to spare was neither sound nor opened. The Mac's reader
  agreed with the code of Linux and of the page on each of 21,222 texts, most of them made at
  random. Foundation's alone differed on 473.
- A guest that went on after its leave, or after it was put out, was put out at its next event, and
  what it sent in the 5 seconds after that was answered by one `remove` at their end. Its `leave`
  and an event dated 121 seconds off got none, one dated 120 seconds off did. A host that went on
  after its leave got none, and a guest put nobody out.
- A host took a join and an offer dated 61 and 120 seconds off, earlier and later, but not 121, and
  no `mute` or `end` dated 61 seconds off.
- A host said each decision it held once to each device, at that device's first event, also when
  that was an answer to somebody else.
- With eight live links, a device whose link had failed kept its row, took a new name from a join
  and an offer, heard the decisions once more and got no link, until another device left.
- A device opened eight links with another in 30 seconds. The ninth offer got no answer, closed
  nothing and still brought its name. 30 seconds after the first the next link opened, and a third
  device had eight of its own all the while.
- A text of 160 kB of combining marks in each place the rule on Swift's texts names was refused, or
  ignored as a key, in under a second of processor time.
- The group had the 4821 while the room's relay still held the `end` back. A 4821 and the room's own
  `end` each ended the join of that room, which then showed as open no more. A person who pressed
  Join while the room they had ended still closed its engine did not enter it.
- A group showed the room the device was in while a newer one was announced, and after 13 hours. The
  newer one showed once it left, and a room being made not before its 4820 was out. A room listed
  while the clock was set back by an hour went away an hour later, and one announced a day ahead 12
  hours after it arrived.
- At `ended` a host alone in its guest room left with a `leave`, sent no 4821 and showed the room as
  open no more. At another group's `ended` it stayed.
- The relay tests: 5 of 5 passed, in 48.8 seconds, all on a Docker relay of their own. Nothing went
  to a public relay or to the Pi.
- Both apps were built, unsigned, with all of this and the chat of the same day, the iPhone app for
  the simulator. Neither was started.

Not shown: a guest from a browser; a room between this build and the Linux app; an iPhone, the
simulator's test run or a signed app; a microphone, and whether a silenced device is in fact not
heard, since the test engines play nothing; more than two devices in a guest room over a relay; a
device that leaves its guest room because it is out of the group, or whose group is disbanded, other
than against the fakes; the 30 seconds and the 12 hours through a device's sleep; and the pause of a
real phone, for which see the voice room's list. Claude drew the bars of both rooms and the Mac's
text on the microphone to a picture, with no window, and looked at it. Nobody has seen the question
or the alert, on the Mac or the iPhone, and no test covers that the question closes by itself or
that Join, Make and the question's button are off where the account cannot write.

## Guest rooms on Linux

Built on 2026-12-16: Claude, on the spec above, as the Mac and iPhone build has it, apart from
where a row says otherwise. Every row is Claude's but the first, whose source it names. A
member's app is always a host. The guest's role exists in `kannu_core` too, where the tests use
it. The rules of 2026-12-23 are built since that day, those from the review of that day too.

| Part | Decision | Why |
| --- | --- | --- |
| Curve | Bitcoin Core's libsecp256k1 0.7.1, the release's source archive, which CMake downloads from its tag on GitHub into `src/linux/build/deps`, checks against the SHA-256 that Homebrew's formula of that release lists, and builds into `kannu_core` with only its `extrakeys` and `schnorrsig` modules. One file includes it, `core/src/guest_room.cpp`. Akira, 2026-12-16: "a, build it in", the answer to "How should the Linux app get libsecp256k1?", whose answer a was this, with no sudo and nothing installed on the system, and b pacman's `libsecp256k1` 1:0.7.1-1 | As Marmot C and WebRTC are fetched. Its licence is MIT. 0.7.1 is the version pacman builds; 0.8.0, released on 2026-08-03, was not tried |
| PBKDF2, SHA-256 and AES-GCM | The system's OpenSSL, `libcrypto`, through its EVP calls | Installed already, under the Apache-2.0 licence, so nothing is added |
| Relays | `RelayGuestRoomTransport` in `kannu_models`, over Qt WebSockets' `QWebSocket` on a thread of its own, behind `GuestRoomTransport` in `kannu_core`, with the same connections, retries, pings and 10 seconds as on the Mac. It hands on only an event of the room's subscription whose id, signature, kind, time and tag hold, and one dated within 120 seconds of now once. Since 2026-12-23 a message over 1 MB ends the connection, as on Windows, and the next one is opened 2 seconds later, as after any drop | Qt takes 2 GB, so a relay could fill the memory. `kannu_core` has no WebSocket client, since Marmot C talks to the chat's relays itself. Qt WebSockets comes under the LGPL as the rest of Qt the app uses; pacman: `qt6-websockets 6.12.1-1` |
| Where the rules are | `GuestRoomCall` in `kannu_core`, over the `CallEngine` the voice room uses, with an engine of its own that has no screen source. Its sends, signing and checking run on threads of its own; the models call it, and the 600000 rounds, from Qt's thread pool. Since 2026-12-23 a room's time limits wait on one thread, in the voice room too | As the voice room's calls, see Threads in the models under [The Linux build](design.md#the-linux-build). A thread for each limit gave every new link one for 30 seconds, and a guest can offer links without end |
| Reading JSON | `core/src/json.cpp`, which reads the relays' messages and the decrypted events, refuses since 2026-12-23 text that is not UTF-8, a key written twice in one object and more than 32 levels | The page's `readJson` refuses the same, so a guest cannot write an event that only one of them takes |
| A leave and an end | Since 2026-12-23 the 4821 goes to the group while the room's own `leave` or `end` still waits for its relays. A host that knows no other one sends an `end` only when a relay took its join and it made the room or was in it for 30 seconds, and a `leave` in every other case | A slow guest relay took up to 10 seconds of the time the group's event needs when the app closes. A host whose link to another host was not up yet ended the room for everyone |
| Whether a leave ends the room | Since 2026-12-23 `GuestRoomCall::State::leavingEndsRoom`, which `leave()` reads too. It is made anew when a relay takes the join, when another host is heard, leaves or loses its link, 30 seconds after the join, and every 5 seconds with the look for a pause. After a pause, and after a lost link that calls for the join again, it is false until 30 seconds after that join. `leave()` looks for a pause first, so one from less than 5 seconds ago counts too. `GuestRoomsModel::leavingEndsRoom` is true only while the device is in a group's guest room, never for one that was taken out of the group | One value, read again when the leave runs, so the question and the leave differ only when another host comes or goes, or the 30 seconds end, in between. The 30 seconds are of the computer's uptime, as a pause is, and a timer alone stands still while the computer sleeps |
| A pause | Since 2026-12-23 `PauseWatch` in `core/src/pause_watch.h` reads the computer's uptime every 5 seconds while the device is in a room, the voice room too. More than 60 seconds between two looks is a pause. On Linux it reads `CLOCK_BOOTTIME`, on Windows `steady_clock` | Both go on while the computer sleeps, and neither moves when a person sets the time. Linux's `steady_clock` stands still in a sleep. Windows' is `QueryPerformanceCounter`, which [Microsoft's page](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps), read that day, says includes standby and hibernation |
| Silencing | `CallEngine::setPlaying`, through `kannu_call_engine_set_playing` of `libkannu_webrtc.so`, which switches off the track a link receives on. The link and its packets go on | As on the Mac |
| Mutes | The rules of 2026-12-16 and, since 2026-12-23, of that day: `at` and its limit, the newest decision standing, a host saying its decisions once to each device, at the first event it takes from it, and again when it says its join again and its link lives no more, and none held against a device that proves to be a host. One thread sends them, each device's newest decision, so a guest that floods the room holds back no answer. A `mute` without `at` does not parse, so a Linux device ignores the mutes of a Mac or iPhone app built before 2026-12-23 | The spec |
| Answers to a guest that goes on | Since 2026-12-23 `GuestRoomCall` keeps when it last answered each guest that was put out, by the computer's uptime, and answers it again no sooner than 5 seconds later. The same thread sends these answers and the mutes, and passes the guests that wait | The spec. The uptime counts a sleep, as for a pause |
| Two quick changes | The engine is told to play a link or not by the newest decision at the moment it is told, and since 2026-12-23 to mute the microphone or not by the newest choice | Two calls at once could leave the engine with the older of two choices for the microphone |
| Names | Since 2026-12-16 every offer, and since 2026-12-23 every answer, carries the device's own `name`, and a device takes a name from either as from a join. One without, as an app built before that day sends an answer, still links and takes no known name away | The spec |
| The group's side | `GuestRooms` in `kannu_core`, with `GuestRoomsModel` in `kannu_models` as its view model, one for the account, which `SessionModel` makes when it is given a factory for it and an engine. Since 2026-12-23 a 4820 dated more than 68 years off counts as 68 years off, and whether a room's 12 hours are over is looked at every minute and when Join is pressed | As on the Mac. A 4820 can carry any time, and the sums with one far off overflowed. One wait of 12 hours stood still while the computer slept, so a room of the evening before could still have its Join in the morning |
| One room at a time | `GuestRooms` and the account's `VoiceRoom` share one `OneRoom` since 2026-12-23. The room the person asked for last is the one the device ends up in: one that is still opening is given up, the next one opens the microphone only once the other's engine has stopped, and a room left while it opens does not come up. While either kind opens, `VoiceRoomModel::isOpeningRoom` is true and the views disable Make and both Join buttons. A make or a join still on its way when its model goes, as at the app's end, is given up on the thread pool | The spec's rule. Until then a join left the other room only if that one was up, so one of each kind asked for within a slow relay's time left the device in both, with two open microphones and controls for one |
| Views | `GuestRoomBar.qml` in a group's chat under the voice room's bar: make a guest room, its link with a copy button, join, and in the room the devices with their names, a mark on members, since 2026-12-25 a button for the volume of each, mute and remove on guests. `GuestRoomControls.qml` below the chat list while the device is in a guest room: the microphone, leave and end. A device whose name has not arrived shows as "A member" or "A guest" | As on the Mac, sound alone |
| The question | Since 2026-12-23 `LeavingButton.qml`, a button that opens the dialog "End the guest room?" when `GuestRoomsModel::leavingEndsRoom` is true and does its work at once when it is not: the guest room's Leave, the Join of both kinds of room and "Make a guest room". The dialog's own button says what follows, "End the room", "End the room and join" or "End the room and make one". The keyboard starts on Cancel each time the dialog opens. It closes by itself when leaving would no longer end the room, or when the room behind the button can no longer be joined or made. End asks nothing, and neither do closing the window and signing out | As on the Mac. The one dialog stands where the button does, since what follows differs by button |
| Test relay | `--test-relay` sends a guest room's events to that relay alone too | No test event reaches a public relay. Not run in the app |

What the tests showed, on 2026-12-16 on the CachyOS desktop but where a line names another day.
Every engine used the silent device and loopback addresses.

- On 2026-12-23, 112 tests without network, all passing: rows 0, 1, 3, 5, 6 and 8 of BIP-340's
  test vectors, the code and both derivations against the values the Mac's tests use, the events
  and what does not parse, 51 tests of the rules against the fake engine and the fake transport,
  the rules on mutes and a name taken from an offer and from an answer among them, 27 of the
  group's side over the fake service, the room of the voice room and the guest rooms asked for last
  among them, 10 of `RelayGuestRoomTransport` against a WebSocket server on 127.0.0.1 inside the
  test process, 8 of the models and one of the engine, in which a link that plays nothing keeps
  receiving.
- On 2026-12-23, with the code from before that day's changes put back into `kannu_core` on
  purpose, one part at a time in 15 ways, at least one test failed for each. The test of two
  quick mutes of the microphone meets the old fault by chance: it failed in 39 of 40 runs. The same
  for the one room and the order of mutes in 23 ways, of which one, a check that nothing reaches,
  failed no test, and for the rules from the review in 80 ways and what a pause calls for in 28 and
  a device out of its group in 7 and the value a leave reads in 8, each of which failed one.
- On 2026-12-23, with that day's rules, the three guest room relay tests passed again on a Docker
  relay. The answer, which now carries a name, was 6932 bytes.
- With four faults put into `RelayGuestRoomTransport` on purpose, one at a time, the transport's
  tests failed for each: no check of what arrives, no resend to a relay that connects, no new
  connection after a drop, and a refusal that never settles a send. The first try of the second
  passed every test, since on loopback the connection opened before the send; the test now holds
  the relay back until the send waits.
- The test that derives a room took 0.63 seconds in a build without optimisation, the 600000
  rounds in the system's OpenSSL among them.
- On the Docker test relay, a host and a guest, each a `GuestRoomCall` over a real engine and
  `RelayGuestRoomTransport`, linked and each received more than 20 audio packets. As the message
  that hands it to the relay, the host's join was 800 bytes, the guest's 512, the offer 7432 and
  the answer 6916. The host silenced the guest and lifted it, removed the guest, linked to it
  again under a new key and ended the room, as on the Mac, in 1.3 seconds. The guest showed the
  host under its name, which since the `name` in offers it learns from the host's offer alone.
- On the same relay, two new accounts in a group: Bob's device learned of Alice's room by the
  next second of the test's log, which counts whole seconds, joined it as a host, the two
  linked, Alice's device showed Bob under the name of Bob's account, and after Bob's end
  Alice's device had left and neither listed the room; no message in the chat carried a code.
  2.9 seconds. Before the `name` in offers, Bob's device showed Alice's without a name; since
  then it shows the name of Alice's account.
- On the Pi relay alone at 14:41, once it ran the policy that takes kind 24810: the relay tests
  of a host with a guest and of a host with the guests' page passed, the page in Node with no
  WebRTC. A send counts as taken at a relay's `OK`, so the Pi took each event.
- On the four relays of [Relays](#relays) at 14:44, with the chat on `relay.primal.net`: all
  three guest room relay tests passed, each in under 5 seconds, and every send was taken. In
  the group's test `wss://nostr.mom` and `wss://nos.lol` refused Bob's connections with HTTP
  status 429, Too Many Requests, and the room ran over the other two.

Not shown: the app started with a guest room, whose views only the pictures of
`kannu_view_shots` show; a microphone, and whether a silenced device is in fact not heard; a
guest room between Linux and the Mac; and more than two devices in a room.

Known and not put right yet, 2026-12-23: a host that lost its network says its join again for 60
seconds. When no relay takes it in that time, it says none until the next pause or lost link, and
until then a leave of its is a `leave`, also when it is the only host.

## Guest rooms on Windows

Built on 2026-12-23: Claude, on the spec above, with the rules of `kannu_core`, as the Linux app
has them, apart from where a row says otherwise. Every row is Claude's, 2026-12-23. A member's
app is always a host, as on Linux.

| Part | Decision | Why |
| --- | --- | --- |
| Rules, keys and codes | `GuestRoomCall`, `GuestRooms` and `guest_crypto_windows.cpp` of `kannu_core`, unchanged | One set of rules for both apps |
| WebSocket | WinHTTP's, in `win_http_relay_socket.cpp`, behind `RelaySocket`, whose one other implementation is the tests' | It ships with Windows since Windows 8, so nothing is added |
| Relays | `RelayGuestRoomTransport` in `kannu_win_models`, plain C++ over `RelaySocket` on a thread of its own, with the connections, retries, resend and checks of its Linux namesake. The 10 seconds of a send count from the call, also while a connection is still being opened. It asks a socket for the next message only once it has dealt with the last | The protocol is tested with a relay in memory and no network. A relay that sends without end is left waiting, so it fills no memory and holds up no send |
| Ping | WinHTTP has no call that sends a ping or reports a pong. Every 30 seconds the transport asks a relay for the room again, by the same subscription id, and drops a connection on which nothing arrived since the ask before. NIP-01 has such an ask replace the subscription, and a relay ends the stored events it sends for it with `EOSE` [4] | WinHTTP sends a keep-alive packet every 30 seconds by itself, but [WinHTTP's option flags](https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags), as read on 2026-12-23, name no answer to it and no error without one. An event a relay hands over again is dropped by its id. strfry and nostr-rs-relay keep the old subscription until the new one stands, by their code on the same day |
| TLS | Windows checks the certificate. The app sets no flag that skips a check, and offers TLS 1.2 and 1.3, or 1.2 alone where Windows knows no 1.3 | By the same page WinHTTP on Windows 10 offers SSL 3.0, TLS 1.0 and TLS 1.1 too by default |
| What a connection may do | No cookies, no redirects and no login to a server that asks for one. A message over 1 MB ends the connection. One that carries no messages 10 seconds after it was started is dropped and tried again, by the transport's own clock. Each address of a relay gets 3 seconds to take the connection, with WinHTTP's fast change from IPv6 to IPv4 on | A relay needs none of them, and none may lead the app elsewhere or fill its memory. WinHTTP's limits hold for one step each, not for the whole opening. On a network that drops IPv6 without a word, a relay with three such addresses would never be reached in the 10 seconds |
| Models | `GuestRoomsModel` in `kannu_win_models`, one for the account, which `SessionModel` makes when it is given a factory for it and an engine. What a click asks for is taken at once, on the window's thread, and only what waits for a relay runs on the thread pool | As on Linux. Two jobs of a pool may start in either order, and two quick clicks must count in theirs |
| One room at a time | `GuestRooms` with the account's `VoiceRoom`, through `VoiceRoom::setBeforeJoining`. Either room's bar says which room joining it leaves. While a room of either kind is being opened, both Join buttons and the button that makes a room are off. The voice room's Join and that button are off too in a chat the account cannot write to, and come on a moment after a chat opens, once Marmot has loaded the group. The text field stays on | The spec's rules |
| Views | `guest-room-bar.cpp`: the bar in a group's chat under the voice room's, and the microphone, leave and end below the chat list, with the texts of `GuestRoomBar.qml` and `GuestRoomControls.qml`. The buttons on a guest's row carry the guest's name for a screen reader, as in "Mute guest Ville", and the two Join buttons say which room, as in "Join the voice room". The list of who is here shows four and a half rows and then scrolls. Below the chat list a guest room's buttons have a row of their own under the group's name. A row stays while its person does, also when others come and go or change their names, and once a guest leaves whose row has the keyboard, it goes to the next row, or to the link when nobody is left. In the chat list too the keyboard stays on its chat while others move up. An error stands in the bar of the group it came from and goes with the next try. The window gets no smaller than 640 by 400, and in a low one the two bars scroll | A screen reader reads a button apart from its row. With 7 others the list pushed the messages out of the window, and three buttons beside the name cut it. A row made anew under a click loses it, and a guest could cause that at will by changing names. The row and not its button, so that a second press removes nobody else. At 560 the bars' titles broke into single letters |
| Closing the window | The app leaves the room it is in, a voice room too, and waits for the leave to be sent, for up to 25 seconds, with the window already gone. It waits too for a join or a leave that was on its way, and gives up a room that is still being made. A sign-out has a rule of its own, see below. When Windows shuts down or signs the person out the app waits the same way and names the room as the reason on Windows' screen. Windows itself [ends a program that shows no window after 5 seconds](https://learn.microsoft.com/en-us/windows/win32/shutdown/shutdown-changes-for-windows-vista), as read on 2026-12-23, so a shutdown right after the window closed may cut the leave short | A leave has 10 seconds to reach a guest room's relays, and when the room ends with it the group is told meanwhile. Without it the others wait 30 seconds, and a room that has ended stays listed in the group for 12 hours. Which leave ends a room is in [Rules in the room](#rules-in-the-room) |
| A second start | It shows the window of the Kannu that is open and ends. While one whose window was closed is still leaving, it says so and opens once that one is done, for up to 30 seconds, and then offers to try again | Two processes cannot share Marmot's storage, and the first may leave for a while with no window |
| The clipboard | A copy uses Windows' own calls, tries for a fifth of a second while another program holds the clipboard, and otherwise says in the dialog or the bar that nothing was copied. Copying from the field with a guest room's link with the keyboard goes the same way, with the marks that keep a text out of the clipboard's history. A text copied from Kannu stays once Kannu has ended | WinUI's call throws then, and what it copied goes when the app closes unless it is flushed |
| Leaving that would end the room | Since 2026-12-23 the dialog "End the guest room?", when Leave, or joining or making another room, would be a leave that ends the room by [Rules in the room](#rules-in-the-room). Its button says what follows, such as "End the room and join", and Cancel has the focus. It closes when leaving would no longer end the room. End asks nothing, and neither does closing the window | As on the Mac |
| Colours | Every colour is a style in `App.xaml`, which names Windows' own colours for light, dark and a contrast theme | A colour set in C++ stays as it was when Windows changes its theme while Kannu runs |
| The first key | As on Linux, by the rules of [The first key](design.md#the-first-key), with "Use another key" above "Sign out" under "Your key". Its dialog stays open until the other key is accepted, and says in place what is wrong with one that is not | The same library does the work |
| Signing out | As on Linux, by the rules of [Signing out](design.md#signing-out): the question behind "Sign out" under "Your key", then a screen that shows nothing else of the account, then what could not be done, and at a start after one that was cut off, whether to finish it. A device in both kinds of room leaves them beside each other, so that the voice room's microphone goes off while a guest room's last signal still waits for its relays, and the other way round. The copied key carries the three marks by which Windows keeps a text [out of the clipboard's history and of other devices](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats), and while the key is on screen Windows is asked to leave the window out of screen pictures: before the key is shown, and until a frame without it was drawn. Beside the key Kannu puts a format of its own, `app.kannu.secret-key`, which holds nothing, and hears of each change of the clipboard: while that format is there, the key is the last one Kannu copied. So "Your key" says as on Linux to paste it somewhere safe before Kannu closes and then to copy something else, also once the key is hidden again. The mark `marmot.sign-out` and the lock `marmot.lock` lie beside the storage in `%LOCALAPPDATA%\kannu` | The same library does the work. The account in a removed test version stays on the PC, so the uninstaller's page says to sign out first |
| Closing while signing out | Claude, 2026-12-23, as on Linux: the window stays, says that Kannu closes by itself once it is done, and does so when the account and its data are gone and the storage is open again. It stays open when signing out failed or could not delete everything, and while the clipboard still holds a key Kannu copied: then it asks to paste that somewhere safe first, names it as that of an account signed out of earlier where it is one, and "OK" leads to the welcome screen, with no new key made, where the window is closed by hand. The words are Linux's, but for the one on the clipboard, which says that the key stays there only until something else is copied or the PC is turned off, and to paste it now, since on Windows it outlives Kannu and not the sign-in. After 60 seconds it also offers "Close anyway", says that the key and the messages may still be on the device, and ends the app at once. The mark is written before the rooms are left, so the next start asks also when Kannu ended there. Signing out, closing the storage, deleting it and opening the next one are one job off the window's thread, so Windows shutting down waits for all of it, with no limit of Kannu's own and Windows' "Shut down anyway" beside the reason | An app that ended with its window left the storage until the next start, and for good where the person removed Kannu. A window that never closes would be as bad, and the next start asks to finish |
| Test relay | `--test-relay ws://127.0.0.1:7777` sends the chat and the guest rooms to that relay alone and asks no STUN server. Only a build with `-p:KannuTestRelay=true` has it, in `build\app-test-relay`, and that property refuses to go with `-p:KannuPackage=true` | The project has one configuration, Release, whose libraries a Debug build could not link. No test event reaches a public relay |

Run on 2026-12-23 in the Windows container, in three rounds, each against a relay in a container of
its own, with a second member and up to 6 guests in a program with no window, all with silent
sound and no STUN server. What the app did was tried in the build that takes a test relay, which
differs from the Release build in that alone. The Release build was compiled each time and never
started, since it talks to public relays.

- In the first round, at 09:38 to 10:20: the app made a room and joined one the other member made.
  Each direct connection stood within a second or so and carried 50 sound packets a second each
  way. A muted guest got the message on every device, a removed one left the room, and ending the
  room put everyone out.
- A server that takes the connection and never answers was not given up at first. With WinHTTP's
  limit on receiving at 0 the wait went on for the 100 seconds the test ran, for `ws://` and in a
  TLS handshake alike, and `WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT` changed nothing. So the
  transport counts the 10 seconds itself. The limit on receiving is 10 seconds too, since a
  connection dropped in its TLS handshake stays open towards the server until that limit, and for
  ever at 0. An open WebSocket is not held to it: one stayed open through 100 seconds of silence,
  and a test keeps one silent for 15.
- In the second round, with the sources of 12:01: of the 271 tests of `ctest` 260 passed, 10 were
  skipped, the 6 over the public relays and 4 of rules that Windows does not have, and 1 failed. Its
  own server kept a connection open that WinHTTP then used again. With that put right the 15 tests
  of the WinHTTP socket passed at 12:34, a server that drips one message in thousands of pieces, a
  relay that sends without end, a redirect, a cookie and a login among them.
- Closing the window in that round, with the relay stopped in its tracks: while a room was being
  made the process was gone within 8 seconds, and in a room of five after 11, when a second start
  had said that it waits and then opened. Closed right after Leave, the guest got the room's end and
  a new start opened after 3 seconds. Windows was shut down with the app in a room as its host, and
  an event of the group reached the relay 2 seconds later.
- Both Join buttons and Make went off while a room opened. The focus went to the next guest after a
  removal, the colours followed Windows from dark to light, a locked clipboard was reported, and at
  640 by 400 nothing was cut. The width of 640 and the titles on one line came after 12:01, so they
  ran in the test relay's build of 12:34 alone.
- With the microphone turned off in Windows during a room and on again, a guest went on receiving 48
  packets a second. That says nothing about sound, since the container's microphone records silence.
- In the third round, at 17:45 to 18:45, with that day's shared engine and Linux's rules for signing
  out: Visual Studio compiled everything with no error, the Release build too. Of the 352 tests of
  `ctest` 340 passed, 12 were skipped, the 7 over a relay among them, and none failed.
- A relay behind TLS in that round, with an authority made for the test: Kannu connected in 1.0
  seconds once Windows trusted the authority, and not before. It refused a certificate of an unknown
  authority, one for another name and an expired one.
- After Unmute the first packet went out 71 to 143 ms later, over 10 tries, each up to 50 ms too
  late by the way it was measured. After Mute the last one went within 61 ms. Windows' own record of
  who uses the microphone named Kannu only while it was unmuted.
- Signing out in that round: the question stood whole at 640 by 400. Closed meanwhile, the window
  came back, asked to paste the key somewhere safe, and offered "Close anyway" within a minute,
  which ended the app in a second. The next start said that signing out did not finish, and finished
  it. With something else copied the app closed by itself. Ended by force 3 seconds after the click,
  in a voice room, the next start asked too. Sent the message that Windows sends as it ends, in the
  middle of a sign-out, the app answered after 13 seconds, and no file of the account was left.
- The secret key: films of the screen show no key as it is hidden. Windows' clipboard history held
  the public key and neither the secret key nor a guest room's link. A copied secret key was still
  on the clipboard after Kannu had ended, which is why Windows' words say so.
- Kannu stopped for 65 seconds, in a voice room and in a guest room, as a sleeping PC does: both
  others heard silence, and both had sound again by themselves afterwards.
- A contrast theme turned on while Kannu ran: every screen could be read, but a dialog kept a light
  background, with a dark plate behind each text. Dialogs name their colours themselves since then,
  and in the evening's run one stood dark as the window does.
- The keyboard: a dialog keeps its place while the window changes its size, and after a guest left
  it went to the next row. It did not stay on its chat when another one moved up, but went to the
  open chat, and after the last guest it went to the message field. With both changed, the evening's
  run found it on its chat and on the link.
- With three devices in the voice room, one of them muted from the start, the muted one still heard
  Kannu after the third had left. The taskbar showed no microphone 12 seconds after a mute.
- Text typed while messages came stayed as typed, and a screen reader's focus stayed on its button
  while rows moved.
- In the evening's run, at 19:28 to 20:09, with the Windows files changed since the third round:
  Visual Studio compiled the test relay's build with no error, and the 38 tests of `ctest` picked
  for the changes passed. A chat of more than 200 messages kept the reader's place as the oldest
  went: in the middle of a message taller than the window, at the very top, and one step above the
  end. The message that came stayed unread each time, and was read at the end.
- The fault that run found: a chat taken to its end in one jump, as with the scroll bar, did not
  follow new messages any more, so they stayed out of sight and unread. WinUI reports the jump
  before it has laid out the last row. Kannu asks again after each layout since then, and the chat
  followed in 3 tries of 3, and through a flood of messages.
- Taken out of the group during a voice room in that run: the call ended, and Join and "Make a guest
  room" went off. The two pages on a copied secret key, one for the account's own and one for that
  of an account signed out of earlier, stood whole at 640 by 400.
- Windows shut down in the middle of a sign-out in that run: it was off after 21 seconds.
- The test version's installer, made in that run's evening from 3246362: Visual Studio compiled the
  Release build, and of the 368 tests of `ctest` 355 passed, 13 were skipped, 8 of them over a
  relay, and none failed. The setup's first page showed its whole text. It installed, installed over
  itself, and its removal left no program, start menu entry or list entry, and kept the account's
  files. Without a window it left nothing either, 3 tries of 3.
- Reading, with that build: a message that came while the window was minimised, or after Kannu had
  been told that Windows was locked, stayed unread until the window was back or Windows unlocked.
  The newest message stayed in sight as the window went to 700 by 450 and back. A message sent from
  further up took the chat to its end. In a chat of more than 200 messages the picture moved down by
  one pixel once as a message came, and by nothing else.
- Of 30 messages sent right after the account had joined, none was lost, but the list showed no
  number beside them. The same 30 sent later were counted within 10 seconds, twice. See "Unread from
  the start" under [What the other apps lack in
  the chat](design.md#what-the-other-apps-lack-in-the-chat).
- The test version made from 2bf50a8, which counts them: of the 582 tests of `ctest` 565 passed, 17
  were skipped, 12 of them over a relay, and none failed. The list said "30 unread messages" within
  12 seconds of the sending, right after the account had joined and twice later. The checks of reading
  above passed again, but for the one in a long chat, which was not run.
- Its setup takes a while to show itself. Six copies Windows had not seen before were opened as a
  double-click opens them. Five started after 3 to 12 seconds. The first was not there after 24, and
  its window stood on the taskbar in a picture taken three minutes later. Why Windows waits is not
  known. The setup of an earlier run that "did not show in time" may have been as late.

Not checked, with what would settle it:

- Firefox's page of a guest in a room with the Windows app: a room with one on the public relays.
- A real microphone and speakers, and a microphone that is unplugged during a room and comes back:
  a PC with a microphone that hears sound, and someone to listen at the other end.
- Two devices on different networks, Narrator itself, and the app by keyboard alone.
- A relay whose certificate a public authority signed: every relay of the app is one, and the tests
  used an authority of their own.
- A PC that really sleeps: the test stopped Kannu's process and not Windows.
- Whether an account is gone after Windows shut down in the middle of its sign-out: Windows was not
  started again after that test, `19-real-shutdown.sh`.

## The guests' page

Built on 2026-12-16 on the CachyOS desktop: Claude, on the spec above, with the rules of that
day on mutes and names. Every row is Claude's but where it names another source. The page is
always a guest. It is published since the same day. The rules of 2026-12-23 are built since that
day, those from the review of that day too as far as they concern a guest: its answers carry the
guest's name, it takes a name from an answer, it drops a decision against a device that proves to be
a host, it shows a name as one line, it refuses the JSON and the times that the apps refuse, it
takes at most 8 new links from one device in 30 seconds, and it plays one audio stream of a link.
It is published with all of this since 2026-12-24, from main at 4eb7b33: Akira, "Yes, update the
page", when asked "Shall I update the guests' web page at kaikille.github.io/kannu to the newer
version?".

| Part | Decision | Why |
| --- | --- | --- |
| Where | `src/guest-page/`: `index.html`, `page.css` and one module for each part, `signal.js` with the code, the keys and the events, `schnorr.js` with BIP-340, `relays.js` with the relays, `room.js` with the rules, `engine.js` with the browser's WebRTC and `main.js` with the page itself. No framework and no build step | The decision above that guests join from a page written by hand |
| Curve | `schnorr.js`, secp256k1 and BIP-340 written with JavaScript's `BigInt`, 170 lines, checked against BIP-340's test vectors. It is not constant time | No file of someone else's to vendor and keep current. A key on the page signs a few events of one stay and is thrown away, which Claude judged too little for a timing attack to read it from |
| PBKDF2, SHA-256 and AES-GCM | The browser's `crypto.subtle` | Every browser with WebRTC has it. It needs a secure context, which `https` and `127.0.0.1` are |
| Relays | `relays.js`, one `WebSocket` for each relay of `DEFAULT_RELAYS`, the four of [Relays](#relays), with the apps' subscription, resends, new connection 2 seconds after a drop and 10 seconds for a relay's `OK`. It hands on only an event of the room's subscription whose id, signature, kind, time and tag hold, and one from the last 60 seconds once | As the apps. No ping every 30 seconds: a browser's `WebSocket` has no call that sends one |
| Where the rules are | `GuestRoom` in `room.js`, a guest's side of every rule as `GuestRoomCall` on Linux has it, over an engine and relays that the tests replace | The rules are tested against a fake engine and fake relays |
| Reading JSON | `readJson` in `signal.js`, over `JSON.parse`, refuses since 2026-12-23 a key written twice in one object, half a surrogate pair and more than 32 levels, and the text is decoded with its byte order mark kept, which `JSON.parse` then refuses | `JSON.parse` alone takes the last of two keys and has no limit, so a guest's program could write an event that the page took and the apps dropped |
| The link | `engine.js`: one `RTCPeerConnection` for each link, the microphone's track added with `addTrack` so that an offer's audio section takes it over, a video section that sends nothing, and a description sent once its candidates are gathered or after 2 seconds; STUN at `stun.cloudflare.com:3478`. The microphone is asked for with the browser's echo cancellation, noise suppression and gain control | As the apps' engines |
| A pause | Since 2026-12-23 the page looks at `Date.now()` every 5 seconds. A look that comes more than 60 seconds late shows a pause | Only browsers on Windows let `performance.now()` go on in the computer's sleep, by [MDN's page](https://developer.mozilla.org/en-US/docs/Web/API/Performance/now), read that day. A browser may run a hidden tab's timers once a minute, which is no pause. A clock set forward by over a minute counts as one, and costs looks at the links and at most one join, sent only when a link is dead or there is none |
| Silencing and muting | A received track's `enabled` flag silences a device; the microphone track's mutes the page, which then sends silence. Since 2026-12-23 `received` in `engine.js` refuses a description with more than one audio section and takes the lines that announce its audio streams out, before the browser gets it | As `setPlaying` and the apps' microphone switch, and the voice room's rule of one audio stream for a link. Not known: whether Chrome or Firefox plays a stream sent under a number no line announced on a track whose `enabled` is off. It was not run in either |
| The code | Read from the address after `#`, which the browser never sends to the server, or typed in a field when the address has none | The spec's link |
| Test relays | `?relay=` in the address names relays at `ws://127.0.0.1` or `ws://localhost` alone, and a page started so asks no STUN server | The tests run the page against the Docker relay; a link cannot send a guest's page to another relay |
| Content Security Policy | Scripts and styles from the page's own address only, connections to `wss:` and the loopback relays, no referrer. Names from the room are set as text, never as HTML | The page shows names that strangers type |
| Texts | English, in `TEXTS` of `main.js` and in `index.html` | Finnish not built |
| Published | `src/guest-page/publish.sh` puts the page's files, as a commit already pushed to `main` has them, at the root of the branch `gh-pages` with an empty `.nojekyll`, and GitHub Pages serves that branch at `https://kaikille.github.io/kannu/`. The tests and the script stay out | The decision above that GitHub Pages serves the page from a branch of its own |

What the tests showed, on 2026-12-16 on the CachyOS desktop with Node 26.15 and Chrome
159.0.8154.58, but where a line names another day. No test touched a public relay or the Pi.

- On 2026-12-23, 57 tests without network: rows 0, 1, 3, 5, 6 and 8 of BIP-340's test vectors, whose
  keys and signatures `schnorr.js` makes and checks as the file has them, signatures with fresh
  randomness that hold too, the code and both derivations against the values the Mac's and Linux's
  tests use, the host proof, the written form of each signal and event, the JSON that the page and
  the apps both refuse, 28 tests of the rules against a fake engine and fake relays, 8 of
  `relays.js` against a fake socket, 3 of what `engine.js` hands to a stand-in for the browser's
  WebRTC, and one that parses every module of the page.
- With 15 of the rules broken in `room.js` on purpose, one at a time, at least one test failed
  for each, among them the offer of the higher key standing, a tie of two mutes that lifts, a
  `remove` from a guest, nine links and no time limit on a link that does not connect. The same
  on 2026-12-23 with the rules of that day broken in 9 ways in `room.js` and `signal.js`, and with
  those from the review in 31 ways in those two, `relays.js` and `engine.js`, and with what a pause
  calls for in 17 ways in `room.js`.
- On 2026-12-23 the test with the Linux host below, in Node, passed with that day's rules on both
  sides, and with the page as published before them against a host that has them.
- The 600000 rounds took 160 to 170 milliseconds in Node's `crypto.subtle`, and 153 to 167 in
  Chrome's in four runs.
- On the Docker test relay, with the Linux app's `GuestRoomCall` as host, the page's own code in
  Node with an engine that has no WebRTC: the host listed the page under its name, the page
  listed the host as a member, which it took from the host's proof, the host silenced the page
  and lifted it, removed it, took it back under a new key and ended the room, which the page
  left saying it had ended. 1.7 to 1.8 seconds. The host's offer was 7448 bytes as the message
  that hands it to the relay, and the host refused the page's stand-in answer, which carries no
  WebRTC. With the page's additional data changed on purpose, the host dropped every event of
  the page as one that does not open, and the test failed.
- The same test with the page in headless Chrome, served from 127.0.0.1, with Chrome's fake
  microphone and its permission given, as a guest gives it to join: the link connected and each
  side received more than 20 audio packets, the host's engine had the page's track off while
  the page was silenced, and the page linked again under its new key after the removal. 3.1 to 3.4 seconds in four runs. The page's candidates carried
  the machine's own addresses and loopback, and no `.local` names.
- The first run in Chrome stopped at a syntax error in `main.js`, which no Node test loads; the
  test that parses every module came from it.
- At 1440 by 730 both screens fit with room to spare: the code in the heading, two sentences
  on what a guest joins, the name field and Join; in the room each device with its name and
  state, then Mute and Leave.

Not shown: a real microphone, and whether a silenced device is in fact not heard; two machines
on one network, where a browser without the microphone's permission may hide its addresses
behind `.local` names; Firefox and Safari; a phone; a public relay; and more than two devices in
a room.

## Sources

1. https://steamcommunity.com/sharedfiles/filedetails/?id=2492386178
2. https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site
3. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
4. https://github.com/nostr-protocol/nips/blob/master/01.md
