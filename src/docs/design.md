# Design

What Kannu is, what was decided, by whom and from which source. Dates are when the decision was
made. A decision changes here first, then in the code.

## What it is

Everything with your friends, in one app: encrypted chat, a voice room people drop into, screen
sharing and a live map of the members. It runs on computer and phone.

Akira's words:

- 2026-12-05: "lets start working on app that runs on computer and phone. should combine white
  noise, mismeet and discord". White Noise is the Marmot messenger, Mismeet is Akira's location
  sharing app.
- 2026-12-05: "small private groups", picked over public communities.
- 2026-12-05: "all three. we have usage. voice is most important. screen sharing is bad on signal
  so that is also should be there".
- 2026-12-05: "no flutter. native only. name is Kannu", then "cant it be kannu with lowercase
  github project namewise". The app is Kannu, the folder and the repository are `kannu`.
- 2026-12-23: "also one small group dont really add up in the name when we try to be the next
  facebook app with everything built in it". Claude read "the name" as the line under it, until then
  "One private space for a small group", and wrote the one at the top of this file. A group still
  holds a few dozen members at most, and a person can be in several.

## Decisions

| Part | Decision | Source |
| --- | --- | --- |
| Group size | Small private groups, a few dozen members at most | Akira, above |
| A group's members | Every app shows who is in a group. An admin removes someone and makes or unmakes an admin, anyone leaves a single group, and the only admin picks another one first, see [A group's members](#a-groups-members). Not built | Claude, 2026-12-23, on what MDK 0.21.0 allows |
| Protocol | Marmot (MLS over Nostr) through MDK's app runtime | [1] |
| Toolkits | Each platform's native one, no cross-platform toolkit. A page that a browser runs is not ruled out, see Web below | Akira, above, and 2026-12-14 |
| Mac and iPhone | Swift and SwiftUI, one codebase, MarmotKit for Swift | [2] |
| Android | Kotlin and Compose, MarmotKit for Android | [2] |
| Linux | A native app in C++ on Qt 6 with QML, on Marmot C. Akira, 2026-12-08: "i assume qt since ill be using kde", when asked to pick between Qt 6 with QML and GTK 4 | Akira, [3] |
| Windows | A native app in C++ on WinUI 3, over the Linux app's `kannu_core`. Akira, 2026-12-16: "WinUI 3 in C++", the answer to "Which toolkit should the Windows app use?", whose other options were Qt 6 as on Linux, which the rule native only rules out as written, and WinUI 3 or WPF in C#. Akira, 2026-12-08: "windows native app is also crucial because we play there cs2". Until then no app was planned (Claude, 2026-12-05) | Akira, [47] [48] |
| Web | A web version of Kannu, run in a browser, beside the native apps. Akira, 2026-12-14: "yes and kannu should also have a web version", the answer to "May guests join a guest room from a plain web page, though Kannu is native only?". The guests' page of [Guest rooms](#guest-rooms) is its first part. It is Kannu for the group's members in a browser, built after the guests' page: Akira, 2026-12-14, "sure", see [The web version](#the-web-version) | Akira |
| Voice and screen sharing | WebRTC, device to device: each device in a call connects directly to every other one, with no call server (Akira, 2026-12-05: "livekit server? cant we do that serverless?", then "Yes, go serverless") | [4] [5] [6] |
| Call encryption | WebRTC's own encryption of each direct link. The two devices exchange the link's certificate fingerprints inside the Marmot group, so only a member can be at the other end | Claude, 2026-12-05 |
| Call size | About 4 to 6 people: every device uploads to every other one, and a screen share is encoded once per viewer | Claude's judgement, 2026-12-05, not measured |
| Call setup | An offer and an answer per pair of devices are custom events in the group, each a complete session description with its network candidates and its certificate fingerprint. [The voice room](#the-voice-room) has the events and the rules | Claude, 2026-12-05 |
| Screen sharing's video format | VP8, for now, with a choice of quality for the person who shares, see [Video format and quality](#video-format-and-quality) | Akira, 2026-12-23: "vp8 for now though there should be option to stream higher quality with the cpu/gpu hit. or even nvidia/amd own codec or just worse quality but better perf", the answer to "Should Kannu keep H.264 for screen sharing while only your group uses it?" |
| Encoding on the graphics card | A choice for the person who shares. AV1 on a card that encodes it, and H.264 through NVENC on an older NVIDIA card such as the RTX 3060, see [Encoding on the graphics card](#encoding-on-the-graphics-card) | Akira, 2026-12-23: "yes av1 but cant rtx 3060 use hevc", then "sorry i meant nvec on rtx 3060". That this means H.264 is Claude's reading: NVENC makes H.264 or HEVC on that card, and few could watch HEVC |
| Call signalling | Joining and leaving a group's voice room are custom events in the group. Nothing announces a call and nothing rings | Claude, 2026-12-05 |
| Live map | A location share is announced in the group with a key of its own. Positions travel outside the group's messages, encrypted with that key, in one relay event that each new one replaces and that relays are asked to drop after 24 hours. Phones share, computers watch, see [The live map](#the-live-map). Until 2026-12-23 the plan was a custom event in the group for each position | Akira, 2026-12-23: "also implement mismeet there". The rest is Claude's reading of that, the same day |
| The map itself | OpenStreetMap on every platform, with the shops and other places on it and what is known of each, such as opening hours. The aim is everything Google Maps shows of a place, an area and a way there, as far as open sources have it, see [What else the map can show](#what-else-the-map-can-show). The places come from a file that holds OpenStreetMap's own data for Finland and that Akira's Linux desktop is to make anew each week, see [Places on the map](#places-on-the-map). Both the places and the map are downloaded to the device and work there without a connection, on Linux and Windows the places alone at first, see [The map on the device](#the-map-on-the-device). The iPhone and the Mac leave Apple's map for it, and with that its satellite pictures, Look Around and 3D view: MapLibre Native draws it there from OpenFreeMap, as on Android. Not built | Akira, 2026-12-23: "the map should be also openstreetmap but better like there should be info on shops etc", "yes, switch iphone and mac to openstreetmap", and "by shop i meant like literally all data that gmaps would otherwise show", and "just do it like comaps does so download to device" |
| Repository | Public, on GitHub as `kaikille/kannu`, in the organisation that GitHub names Taitoa Kaikille ry. Until 2026-12-14 it was `zululima/kannu`, under Akira's own account, and GitHub sends that address on to the new one | Akira, 2026-12-08: "Public now", after asking "why private?"; 2026-12-14: "Yes, move it", when asked "Shall I move the kannu repository to github.com/kaikille and serve the page from it?" |
| Relay | Akira's own strfry relay on their Raspberry Pi 5, which every member's device reaches through Tailscale Funnel at `wss://raspi5.tailfe8ffc.ts.net`. It stores what a Kannu group needs from the keys on its member list, see [The Pi relay](#the-pi-relay). Not in `defaultRelays` until the relay test passes on it alone | Akira, 2026-12-12: "ill use this relay for kohina" (Kohina is Kannu), then "a, Funnel", when asked how the group's other members reach it |
| Guest rooms | A temporary voice room that people outside the group join from a browser by a link, with direct links as in the group's room, see [Guest rooms](#guest-rooms) | Akira, 2026-12-08, below |
| Signing out | Removes everything from the device, in every app: the account leaves its groups, and its key and messages are deleted, after a warning to save the key first, see [Signing out](#signing-out) | Akira, 2026-12-23: "yes", the answer to "Should signing out delete everything from the device in every Kannu app, as on Android?", whose other option kept everything on the device |
| Feed | Posts of text, pictures and videos, as Primal shows them. Two feeds, kept apart: the group's, encrypted for its members, first, and a public one on Nostr after it, see [The feed](#the-feed). Not built | Akira, 2026-12-23: "also implement mismeet there and social media feed like a mix of text and media stuff like primal does"; then "everyone also", to the question whether only the group should see the posts, which Claude read as both feeds |
| Money between friends | Asking a friend for money and splitting a bill in the chat, paid in each person's own MobilePay or Lightning app. Kannu never holds friends' money and runs no mint. Whether a wallet comes inside later is [open](#the-open-questions-on-money), see [Money between friends](#money-between-friends). Not built | Akira, 2026-12-23: "kannu shoudl also ahve mobilepay like bitcoin wallet you can send money to friends", and "maybe lightning/cashu and mobilepay". How it works is Claude's, not put to Akira |
| Status | What a member is doing, in one line that ends by itself, shown to the group. Kannu offers one on an iPhone and a Mac while a Focus with Kannu's filter is on, and on Android while Do Not Disturb is on, and the person sets it, see [The status](#the-status). Not built | Akira, 2026-12-23: "also way to share status like what youre doing. iphone could also tell if dnd is on etc" |
| Big files | A file of gigabytes goes from one device to another over iroh, with its offer as a custom event in the group, see [Big files](#big-files). Not built | Akira, 2026-12-10: "b, iroh" |
| Licence | The code AGPL-3.0-or-later with an app store exception, in `LICENSE` and `LICENSE-APP-STORE-EXCEPTION`, both as Mismeet has them, and since 2026-12-23 a permission in `LICENSE-WINDOWS-EXCEPTION` to pass the Windows app on together with Microsoft's Visual C++ runtime, Windows App SDK and WebView2 libraries, whose source Kannu cannot offer; the rest, such as the docs and the pictures, CC BY-SA 4.0 in `LICENSE-PROSE`. MDK is MIT, and MarmotKit's generated Swift keeps MDK's licence beside it. The repository of the WebRTC build for Apple platforms is MIT [5], and the framework in it carries WebRTC's own licence, BSD with three clauses (the `LICENSE` file inside the framework archive); the Android build's licence [6] is not checked. White Noise's Mac and iPhone apps are AGPL-3.0; Kannu holds no code of theirs | Akira's licence for their own repositories, with the public repository of 2026-12-08. The permission: Akira, 2026-12-23, "yes" to adding it. The AGPL asks whoever passes a built program on for the source of all of it but its System Libraries, and the Free Software Foundation [counts Microsoft's runtime as one](https://www.gnu.org/licenses/gpl-faq.html#WindowsRuntimeAndGPL) only while it does not come with the program |

Why call setup travels as custom events and no key is derived from the group: MDK's function that derives extra keys from a group,
`safe_export_secret`, is in its Rust crate `marmot-app` but not in the Swift and Kotlin bindings
(checked at MDK commit 24480770b, 2026-12-05, and in the Swift bindings of MarmotKit 0.21.0, the
release the app uses, the same day). A custom event is encrypted by the group like any message, so
only current members read it, and it needs no change to MDK or to the Marmot spec.

MarmotKit's README on custom events: they "retain their numeric `kind` and verbatim `plaintext`
content", and they "do not change chat-list activity or notification policy", apart from a
kind-1111 thread message [2]. Two things follow for the later slices (Claude, 2026-12-05):

- A custom event is a row in the conversation like a message, so the chat view draws only the
  kinds it knows, kind 9 text and the group's own notices, and skips the rest.
- Sent through the app's client, an event of kind 4242 reached the other member's event stream
  over public relays in the relay test. The voice room's events travel the same way since the
  second slice. A location share's start and end are to travel so too, and its positions not, see
  [Why a position is no group event](#why-a-position-is-no-group-event).

## Relays and direct connections

How devices find each other through Nostr relays and then talk straight to each other, what goes
which way, and where people's information lives. Drawn by Claude on 2026-12-17 from the sections
below, the relay lists in the code and the sources it names. It decides nothing but what
[VPNs](#vpns) quotes Akira on.

### How devices connect

Two devices talk directly only once they have found each other through a relay. A device that
joins a voice room says so in a group event. Each device already in the room then sends it an
offer through the relay, and it answers each offer the same way. An offer and an answer carry
the sender's addresses, which it first asks the STUN server for, and its certificate's
fingerprint. With those the two devices connect directly, and their sound and screens never pass
a relay. Here device C joins a room where A and B already talk:

```mermaid
sequenceDiagram
  participant R as Nostr relay
  participant B as Device B
  participant A as Device A
  participant C as Device C
  Note over B,A: in the room, connected directly
  C->>R: 1 join
  R->>B: 1 C's join
  R->>A: 1 C's join
  A->>R: 2 offer to C: addresses, fingerprint
  R->>C: 2 A's offer
  C->>R: 3 answer to A: addresses, fingerprint
  R->>A: 3 C's answer
  A->>C: 4 sound and screens, directly
  C->>A: 4 sound and screens, directly
  Note over B,C: B offers and C answers through the relay the same way,<br/>then B and C connect directly too
```

A guest room works the same way through its own relays and events, see
[A guest room's events and rules](#a-guest-rooms-events-and-rules).

### What goes where

Thick lines go device to device, dotted lines are not built, and the numbers are the rows of the
table under it.

```mermaid
flowchart TB
  subgraph servers["Servers"]
    pages["GitHub Pages<br/>kaikille.github.io/kannu"]
    stun["STUN<br/>stun.cloudflare.com"]
    irohrelay["iroh relay<br/>not chosen"]
    blossom["Blossom media server<br/>not named"]
    pictures["The map's<br/>pictures<br/>OpenFreeMap,<br/>OpenStreetMap"]
    places["The file of<br/>places<br/>GitHub"]
    payservers["A friend's<br/>Lightning<br/>address, prices"]
  end

  subgraph devices["Devices"]
    m1["Member's app<br/>Mac, iPhone, Linux, Windows"]
    m2["Another member's app<br/>through a VPN, if they run one"]
    guest["Guest's browser<br/>the guests' page"]
  end

  subgraph nostr["Nostr relays"]
    group["relay.primal.net<br/>the group's relay"]
    guestrelays["relay.primal.net, nos.lol,<br/>nostr.mom, the Pi relay"]
    positionrelays["relay.primal.net,<br/>nos.lol"]
    publicrelays["Public relays<br/>relay.damus.io,<br/>nos.lol"]
  end

  pages -- "the page's files" --> guest
  stun <-- "own address" --> m1
  irohrelay <-. "5 fallback" .-> m1
  blossom <-. "6 small files" .-> m1

  m1 <== "3 voice and screen" ==> m2
  m1 <== "4 guest room voice" ==> guest
  m1 <-. "5 big files" .-> m2

  m1 <-- "1 group events" --> group
  m2 <-- "1 group events" --> group
  m1 <-- "2 guest room events" --> guestrelays
  guest <-- "2 guest room events" --> guestrelays
  m1 <-. "7 positions" .-> positionrelays
  m1 <-. "9 public posts" .-> publicrelays
  pictures -. "8 the map" .-> m1
  places -. "10 places" .-> m1
  m1 -. "11 payments" .-> payservers
```

| Line | What | How | Who can read it |
| --- | --- | --- | --- |
| 1 | Chat, the voice room's join, leave, offer and answer, a guest room's open and closed, invitations; later a location share's start and end, the posts, comments and reactions of [the feed](#the-feed), [statuses](#the-status), the bills and answers of [money between friends](#money-between-friends), and big file offers | Marmot group events through the group's relay, see [Relays](#relays). The Pi relay is to replace it, at a time still [open](#open) | The group's members, by MLS. An account's profile, relay lists and KeyPackage are public |
| 2 | A guest room's join, leave, offer, answer, mute, remove and end | Ephemeral events of kind 24810, each sent to every relay of [the room's list](#relays-1) | Whoever has the room's code, by AES-GCM under a key derived from it |
| 3 | Sound and shared screens of a group's voice room | WebRTC, device to device, every device in the room to every other | The two ends, by WebRTC's own encryption; the certificate fingerprints arrive in line 1 |
| 4 | Sound of a guest room, between members and guests alike | WebRTC, device to device | The two ends; the fingerprints arrive in line 2 |
| 5 | Files of gigabytes. Not built | iroh, QUIC between the two devices, through an iroh relay where hole punching fails, see [Big files](#big-files) | The two ends, by TLS |
| 6 | Pictures and small files. Not used yet: Kannu names no media server, so a group is text only | An encrypted Blossom attachment and a group message or a post of [the feed](#pictures-and-videos-in-a-post) that points to it | The group's members. The server sees the account's key at an upload, sizes, times and addresses |
| 7 | Positions of the members who share where they are. Not built in any app yet | One event of kind 34830 for each share, which the next one replaces, at every relay of [a fixed list](#the-relays-for-positions) | The group's members, by AES-GCM under the share's key, which arrives in line 1 |
| 8 | The map's pictures or their data, while a person has the map open or saves an area. Not built in any app yet | HTTPS from OpenFreeMap on Android, iPhone and Mac and from OpenStreetMap on Linux and Windows, see [Drawing the map](#drawing-the-map) | That server sees which area is on the screen and that Kannu asks, and no member and no position, see [Who learns what of the map](#who-learns-what-of-the-map) |
| 9 | Posts of [the public feed](#the-public-feed), built after the group's. Not built | Nostr events signed by a key of their own, at public relays the person can change | Anyone, for good: they are not encrypted |
| 10 | The file of places, the same for everyone, when a person opens the map and the one on the device is old. Not built in any app yet | HTTPS from a release on GitHub, checked by a signature, see [Places on the map](#places-on-the-map) | Anyone: the file is public. Its host sees that the device has Kannu, and nothing of what is looked at |
| 11 | A payment over Lightning, after a press on Pay, and bitcoin's price while a money screen is open. Not built | HTTPS to the server of the friend's Lightning address, and to Kraken and mempool.space. The money itself goes from the payer's own wallet app and never through Kannu | That server: the sum, the time and the payer's network address. The other two: that somebody looked, see [Who learns what of a payment](#who-learns-what-of-a-payment) |

Signing in with an existing key also looks up that key's relay lists, which are public, on
`relay.damus.io`, `nos.lol` and `purplepag.es`. The STUN server learns each device's public
address when the device opens a connection, and nothing of the group. No relay carries sound or
pictures: two devices that cannot reach each other directly, such as a phone on mobile data, get
no connection, see [Not built](#not-built).

### Where people's information lives

Cylinders hold what Kannu stores, and boxes what is seen without Kannu storing it. The table
under it says who can read each.

```mermaid
flowchart LR
  subgraph devices["On the devices"]
    direction TB
    key[("Keychain<br/>the account's<br/>secret key")]
    db[("Database,<br/>encrypted<br/>groups,<br/>members,<br/>messages, calls")]
    browser["Guest's browser<br/>keeps nothing"]
    key ~~~ db ~~~ browser
  end

  subgraph relays["On the relays"]
    direction TB
    public[("Group's relay,<br/>open to anyone<br/>names,<br/>profiles,<br/>KeyPackages,<br/>who is invited")]
    sealed[("Group's relay,<br/>encrypted<br/>messages,<br/>invitations,<br/>call events")]
    guestev[("Guest relays,<br/>encrypted<br/>a guest room's<br/>names, offers,<br/>answers")]
    public ~~~ sealed ~~~ guestev
  end

  subgraph servers["Seen by servers"]
    direction TB
    stun["STUN server<br/>each device's<br/>address"]
    pages["GitHub Pages<br/>each guest's<br/>address"]
    stun ~~~ pages
  end

  devices ~~~ relays ~~~ servers
```

| Place | What it holds | Who can read it |
| --- | --- | --- |
| A member's keychain | The account's secret key: in the Keychain on the Mac; on the iPhone for that device only, so neither iCloud nor a backup moves it to another [41]; in the Secret Service on Linux and in Credential Manager on Windows; on Android in the app's preferences, encrypted by a key in the Android Keystore. Kannu uses no recovery service | That device alone |
| A member's database | Groups, members and messages, once an app has [the feed](#the-feed) its posts, also the first text of an edited or deleted one, once it has [the status](#the-status) every status a member set, also an ended one, once it has [money between friends](#money-between-friends) every bill, payment and answer, and the voice room's joins, offers and answers, which hold the public address of each device that was in a call. Under `Application Support/Kannu/marmot` on the Mac and iPhone, kept out of backups; under `~/.local/share/kannu/marmot` on Linux; under `%LOCALAPPDATA%\kannu` on Windows; under `no_backup/marmot` in the app's own directory on Android, kept out of backups | That device alone: each database's key is derived from the account's secret key [22]. Whether the call events should stay there is [open](#open) |
| A sharing phone's own store, once an app has [the live map](#the-live-map) | The keys of the shares this phone runs, the group and end of each, the members' device counts, the group's epoch and the time of the last event, and no position. In the iPhone's Keychain for that device only; on Android in a file under `no_backup`, encrypted by a key in the Android Keystore. A computer runs no share. When its Stop for a share of the phone has not reached the group yet, it keeps that share's id, group and end and no key, beside the account's key: in the Keychain on the Mac, for that device only, in the Secret Service on Linux and in Credential Manager on Windows | That device alone |
| The map's stored pictures, once an app has the map | The areas the person looked at, at most 50 MB: under `~/.cache/kannu/map` on Linux, `%LOCALAPPDATA%\kannu\map` on Windows and in MapLibre's store in the app's own directory on Android, iPhone and Mac | Whoever can read that user's files |
| The file of places, once an app has it | 12.5 MB of shops and other places from OpenStreetMap, the same for everyone, and nothing of the person: under `~/.cache/kannu/places` on Linux, `%LOCALAPPDATA%\kannu\places` on Windows, `no_backup/places` on Android and `Application Support/Kannu/places` on the Mac and iPhone, kept out of backups | Anyone: the file is public |
| The feed's own notes, once an app has [the feed](#the-feed) | The latest post seen in each group, the people muted, what is being sent, with its files, and on a phone the post being written: in a folder `feed` beside Marmot's, see [What the feed keeps](#what-the-feed-keeps) | Whoever can read that user's files |
| The notes of changes to a group, once an app has [A group's members](#a-groups-members) | Which group, what was done to whom, when and how far it came, until the change is settled, see [When a change does not go through](#when-a-change-does-not-go-through). Where they lie is not specified yet | Whoever can read that user's files |
| The notes on money, once an app has [money between friends](#money-between-friends) | The payments tried and how far each came, what the person can pay with, and the bills and addresses seen, with a phone number where someone showed theirs. No key and no balance. A file beside Marmot's databases, whose name is not specified yet | Whoever can read that user's files |
| A guest's browser | Nothing: the page uses none of the browser's storage. The room's code is in the page's address after `#`, which the browser never sends to GitHub; the page leaves it there, so the browser's history may keep it | The guest |
| The group's relay, open | Each account's profile with its name, its follow list, relay lists and KeyPackage, which every account publishes when it is made, and the account each invitation names | Anyone who asks the relay |
| The group's relay, encrypted | Messages, invitations and every group event: the voice room's joins, offers and answers, a guest room's open and closed, and later [statuses](#the-status) too | Messages and events: the group's members, by MLS. An invitation: the account it names. Anyone sees the group's id and each event's time and size. The relay's information document names no limit on how long it keeps them |
| The guest relays | A guest room's events: each device's name, its offers and answers with its addresses, and a host's mutes and removals | Whoever has the room's code, by AES-GCM. The Pi relay deletes them after 300 seconds. NIP-01 says relays are not expected to store such ephemeral events [51], and on 2026-12-17 none of the three public ones handed out a stored one when asked for kind 24810 |
| The STUN server | The public address of each device that asks it, at each call | Cloudflare. Its docs say nothing on how long it keeps them [52] |
| GitHub Pages | The address of each guest who loads the page | GitHub, which logs and stores it for security purposes [53] |
| The relays for positions, once an app has [the live map](#the-live-map) | Each position of a location share, under a key that names nobody. The relays are asked to keep only the newest and to drop it after 24 hours, and may keep them all [51] [66] | The group's members, by AES-GCM. Anyone sees when that key sent |
| The map's server, once an app has it: OpenFreeMap on Android, iPhone and Mac, OpenStreetMap on Linux and Windows | The part of the map on the screen, the device's address and the app's name | That server, see [Who learns what of the map](#who-learns-what-of-the-map) |
| GitHub, which hands out the file of places, once an app has it | The device's address, the time and that Kannu asked | GitHub |
| The server of a friend's Lightning address, once an app has [money between friends](#money-between-friends) | The sum, the time and the address of the device that pays | Whoever runs that server |
| The media server, once Kannu names one, see [Open](#open) | Pictures and videos, encrypted, with the public key of who uploaded each, its size and time, and the address of everyone who fetches it | The files: the group's members. The rest: whoever runs the server, who can match it with the group's relay by times and addresses when they run both |
| The public relays, once an app has [the public feed](#the-public-feed) | Public posts, likes, the people followed and the public name, under a key that is not the account's | Anyone |

Every relay also sees the address a device connects from, and the Pi relay lets anyone read what
it stores, see [The Pi relay](#the-pi-relay). Sound and shared screens are kept nowhere: they go
device to device, and Kannu records no call. With a VPN on, the addresses above are the VPN
server's, see [VPNs](#vpns).

### Signing out

Signing out leaves nothing of the account on the device, on every platform. The rules below are
Claude's, 2026-12-23, from that answer and from MDK's docs at 0.21.0:

- It is MarmotKit's `signOutAndWipe`, in Marmot C `marmot_sign_out_and_wipe`, never the sign-out
  that keeps the account's data. It leaves the account's groups, deletes the device's KeyPackage
  from the relays, and deletes the databases and the secret key. A joined voice room, a group's or
  a guest room, is left first, and beside that a location share is stopped, see
  [What the device that shares does](#what-the-device-that-shares-does). What the app keeps
  outside that directory goes too: a share's keys and notes, in the iPhone's Keychain, on Android
  in their file under `no_backup` and on a computer beside the account's key; the map's pictures,
  on a computer as well, under `~/.cache/kannu/map`, `%LOCALAPPDATA%\kannu\map` and in
  MapLibre's store; the file of places, under `places` beside them; the notes on
  [money](#money-between-friends); the feed's notes, in the folder `feed` beside Marmot's, see
  [What the feed keeps](#what-the-feed-keeps); and a file that names an account, such as the debug
  log on the Mac and iPhone.
- That call leaves a cache of profiles, `shared.sqlite3` in the storage's directory, not encrypted,
  with the id, npub and name of the account and of the people it met. MDK 0.21.0 has no call that
  clears it: read in the Android emulator on 2026-12-23, and `libmarmot_c.so` of that release holds
  no statement that deletes from its table. So once the call reports the local data deleted and no
  account is left, the app closes the storage, deletes its whole directory and opens a new one. When
  the call could not delete everything, or another account is left, the directory stays.
- The app asks before it does this. The question says that the key and the messages go from this
  device, that coming back takes the saved key and a new invitation to each group, and that this
  may be the only copy of the key. It leads to the key.
- The key is shown only when asked for, and copied only by a press of its button, marked for the
  system's clipboard as a secret wherever the system has such a mark. Nothing else shows, logs or
  copies it.
- Once an app has [the feed](#the-feed), the question also says how many posts, comments, edits,
  hides and reports have not been sent yet and will be lost, that a post whose delete still waits
  can stay visible to the others for good, and that posts this admin hid may be shown again. The
  account's folder in `feed` is deleted after the mark below is written and before the library's
  call, and a start deletes what an ended sign-out left there. The rules are in
  [Several devices, leaving and coming back](#several-devices-leaving-and-coming-back).
- Once an app has [money between friends](#money-between-friends), the question names each payment
  that still waits and offers the export of one's payments, since the notes on them go with the
  account.
- Once an app has [the public feed](#the-public-feed), the question names the public key as a
  second one to save, and signing out deletes it too. The public posts stay on the relays under
  that key, and without it nobody can ask for them to be deleted.
- A group's only admin cannot leave it. Where another member is an admin too, MDK takes the
  account off the admin list and then leaves. So the question names each group where the account is
  the only admin among other members, before anything is deleted, and says that the group would
  stay without an admin anyone can act as. A group where another device of the account is listed is
  named too, with that said: the other device goes on as its admin, but it may be one the person has
  lost or erased, and a device can only see that it is listed.
- It can take a minute: MDK waits up to about 30 seconds for the account's other devices, and
  about 30 more for the groups it had to step down in first. With a relay that takes the connection
  and does not answer it is longer, measured on 2026-12-23 at 32 seconds for two groups and 168 for
  six. The app shows that it is working, and says to keep it open.
- With no relay reached, the library still counts each group as left, and only the KeyPackage as not
  deleted. So when no relay took the KeyPackage's deletion, the notice also says that the groups may
  still list the account.
- What could not be done is shown afterwards: a group that was not left, a KeyPackage still on the
  relays, by which people could go on inviting a key this device no longer has, local data that was
  not deleted, and the account's other devices not reached in time, `siblingsNotReached`, which may
  list this device until the user removes it from one of them. The rest is deleted all the same.

Android has these, see [Accounts and storage on Android](#accounts-and-storage-on-android), and so
do Linux and Windows. The Mac and the iPhone do not yet. A review of Android's code on 2026-12-23,
by reading, led to the rules below. They are Claude's too. Android, Linux and Windows follow them:

- While signing out runs, the app shows that and nothing else of the account, with no way back to
  the chats: a group made meanwhile would be neither left nor named.
- Once the library's call has returned, its result is always shown, also when closing the storage
  or listing the accounts fails after it. The app then leaves the account's screens in any case,
  since the account is gone.
- The app may be ended in the middle. So it leaves a mark outside the storage's directory before
  the call, which names no account, and adds to it what could not be done. At the next start with
  the mark there and the account still listed, the app says that signing out did not finish and asks
  whether to finish it. With no account listed, it shows what could not be done. The mark goes once
  that is read.
- The mark is written before the location shares are stopped. While it is there, a start sends no
  position, one that the system makes in the background too: it stops every share this device runs
  and deletes their keys, without asking, and only then asks whether to finish. A share stopped so
  stays stopped when the answer is no. An iPhone that shares needs the mark too.
- A start that finds no account at all in a storage that is not new deletes the directory before
  the welcome screen, unless `.pending-credential-cleanups` in it still lists a key to delete. No
  account at all means that `accounts` in the storage holds no account's directory either: the
  library's list leaves out an account whose record it cannot read and reports no error, so the list
  alone would delete every chat of an account that is still there. Then nothing is deleted, and the
  app says that the storage could not be opened. Run on 2026-12-23 with Marmot C 0.21.0, with a
  record cut short and with one it may not read.
- An app that ends while a new account's key is being written leaves a directory with
  `.account-setup.json` alone, which the library neither lists nor removes. That one, and an empty
  one, count as no account: the start removes them with their key, and where the key cannot be
  deleted the storage stays. Anything else beside that file makes it an account. Run on 2026-12-23
  with Marmot C 0.21.0.
- An account the library lists as signed out or unlinked, such as one left by a cancelled sign-in,
  is removed at the start: Kannu never keeps one. If one still holds the directory in place after a
  sign-out, the notice says that not everything was deleted.
- A group with no other member is named neither in the question nor in the notice.
- With the same key on a second device, the other device stays in the groups and goes on receiving
  invitations. So the texts speak of this device alone, and a group that lists the account because
  of its other device gets a sentence of its own.

### VPNs

A member or a guest may run a VPN on their device. Akira, 2026-12-17: "some people can use vpn
if they so choose to". With a VPN on, what the device sends goes through the VPN's server: to
the relays, to the STUN server and to the other devices alike, which see the server's address
instead of the device's. Without one, every device in a call learns the public address of every
other from the offers and answers, a guest's too, see [Guest rooms](#guest-rooms). Not tested:
a call in which a device runs a VPN, and whether the direct connection forms through the VPN's
server.

## The Mac and iPhone app

Decided while building chat, the first slice. All rows: Claude, 2026-12-05.

| Part | Decision | Why |
| --- | --- | --- |
| Systems | iOS 18.0 and macOS 15.0, the Mac on Apple silicon only | MarmotKit's minimums, and its Mac binary has no Intel slice [11] |
| Bundle identifiers | `app.kannu.ios` and `app.kannu.mac`, two targets built from one set of sources | The identifiers a signing team registers stay apart per platform |
| Project | XcodeGen spec `src/apple/project.yml`, Swift 6, as in Mismeet | The project file is generated, so it is never merged by hand |
| MarmotKit | Release 0.21.0, pinned by checksum: its binary for each platform, its generated Swift and its privacy manifest, in the local package `KannuCore` | The way its distribution guide gives for a Swift package [11] |
| Where MarmotKit is used | One object, `KannuClient`, behind the protocol `ChatService`. Views and view models never import MarmotKit | View models are tested against a fake, with no relay and no keychain |
| Group events | One stream in, `groupEvents()`, and one call out, `sendGroupEvent`, both on `ChatService` | The voice room's events travel this way, and a location share's start and end. Positions do not, see [The live map](#the-live-map). The feed's posts, comments and hides, and [statuses](#the-status), go another way, since they need a token and every change of a row, see [The list and its order](#the-list-and-its-order) |
| Storage | MarmotKit's databases under `Application Support/Kannu/marmot`, kept out of backups. The app keeps no store of its own, apart from the keys and notes of the shares this device runs and of the Stops still to be told, in the Keychain, once it has [the live map](#the-live-map), the notes on [money](#money-between-friends), the few notes of [the feed](#what-the-feed-keeps), which hold no post but one being written or sent, and those of [changes to a group](#when-a-change-does-not-go-through) | A second store drifts from the first. The database keys stay on the device, so a restored copy could not be read |
| Account keys | In the system keychain, through MarmotKit, under the service `app.kannu` | MarmotKit's default on both platforms [2] |
| Services | MarmotKit's neutral settings: none of White Noise's media, picture, ranking or recovery services. A new group is text only until Kannu names a media server | Nothing falls back to another project's servers [2] |
| What others can see | No client name on the published KeyPackage, and no fetching of profile pictures or attachments | A client name tells every relay which app a key uses; a fetch tells a server who looks at whom |
| New account | A new key gets MarmotKit's generated name. Until its relay lists and KeyPackage are published, the chat list and the key sheet say that it cannot be invited yet | Before that nobody can invite it [2] |
| Signing in with a key | MarmotKit's step by step sign-in. The key's published relay lists change only through a repair the person approves, the person is told when the key may be in use on another device, and a cancelled sign-in leaves no account and no key behind | An existing key may already have relay lists and other devices that a blind publish would overwrite [2] |
| Chat list and chat view | MarmotKit's live windows: 100 chats, and the latest 200 rows of a chat. Since 2026-12-23 the older rows of a chat come from MarmotKit's store, see [The chat](#the-chat). The chat list has no paging | The window holds 200 rows at most, and a voice room's events are rows too, so an evening of calls fills it |
| Drafts | Since 2026-12-23 in MarmotKit's own store, one for each chat | The app keeps no store of its own |
| Mac window | Since 2026-12-23 one, a `Window` scene. Closing it quits the app | Two windows had models of their own, so they could be in two rooms with two microphones on |
| Sending | MarmotKit's durable local send: the message shows at once and is marked sent or failed afterwards | A message typed offline is not lost [2] |
| Texts | English, in a string catalog, with the sentences written in the views | Finnish is added as a second language of the same catalog |

### The chat

The rules on messages, drafts and the chat list, built in the Mac and iPhone app on 2026-12-23 after
a review of its chat found them missing. Claude's, 2026-12-23. What the other apps lack of them is
[below](#what-the-other-apps-lack-in-the-chat).

- An open chat shows more than MarmotKit's window. While the window and what was read before it hold
  fewer than 40 messages a view draws, and there are older rows, the app reads on, page by page.
  Scrolling up to the first message reads at least 40 more. Older rows come from
  `timelineMessages`, 200 at a time from the first row held, since paging the window back takes its
  newest rows away.
- When new messages push rows out of the window, the app reads them into the older ones, so none is
  missing between the two, also when the window held the whole chat until then and when more rows
  than a page came at once. A read that fails drops nothing: the rows held stay, the person is told
  once, and the next change of the window reads again. MarmotKit has no error of its own for a
  position whose row is gone, so the app takes it for gone only when the chat's last row, which
  takes no position, can be read. A first row that is gone goes alone, and the older rows go only
  when none of them is left.
- The older rows follow the store. MarmotKit stores a row and then names it in `projectionUpdated`,
  whether it is new, has changed or is gone. While older rows are held the app asks which row stands
  before the named one. When that is an older row, or the named one is and has moved, it reads them
  all again from the first one held: a message that comes late, and an own one that waited, stand
  where the group's epoch and the time in the message put them, and the event does not say where. A
  new message at the end costs that one question, a read of one row. The first one that pushes a row
  out while no older ones are held costs a page as well.
- A line about the group is drawn only from a row whose `provenance` is `authenticatedGroupState`,
  in the chat and in the chat list. A member can write a row that claims such a change, and
  `timelineMessages` hands it out like any other. That one shows nothing. Neither does a line in the
  chat whose row has an `invalidation_status`, since the group did not settle on that change. It
  comes back once MarmotKit sends the row without one.
- A new message shows at the bottom when the chat was at its end, 8 points from it at most.
  Otherwise nothing on the screen moves, neither for a new message nor for older ones, also when the
  reader is further up inside a last message taller than the screen. A chat at its end stays there
  when the message field grows or the keyboard opens. Older ones are shown once the scrolling rests,
  since SwiftUI holds no place while a finger or its momentum moves the view.
- A message is one of four things to its sender. `recipient_confirmed` makes it sent. Then comes
  `invalidation_status`: `local_publish_failed` on a row with no source id is a message that failed,
  which no relay is known to have taken, and any other status, or that one beside a source id, is a
  message that is lost: the group went on without it, so the others cannot read it. With no status
  a row with a source id, which it gets once a relay took it, is sent, and one without waits. So a
  source id makes a message sent only while no status stands beside it.
- A failed and a lost message both read "Not sent" and have a menu there. Send again sends the text
  as a new message, Copy copies it, and Delete, which only a failed one has, takes it away with
  `discardFailedSend`. MarmotKit takes no lost one away, so that row stays, and it can be sent again
  once for each time the chat is opened.
- Send again of a failed message first stores its text in front of the chat's draft, then takes the
  row away, then sends, then stores the draft without it. If it cannot be stored, or MarmotKit may
  still publish the row, nothing is sent and the row stays. If the send fails, the text is in the
  message field. So it is when taking the row away ends in any other error, since MarmotKit may have
  done it and answered too late.
- A text whose send fails goes back into the message field, in front of what was written since.
  Texts that fail come back in the order they were written, so one waits for the sends that began
  after it to end, and the stored draft has them in that order meanwhile.
- What went wrong in a chat is shown one error after the other, in the order they came: closing one
  shows the next, so the reason a send failed is not lost behind an error of the chat. The same
  error is there once until it is closed.
- What is written in a chat and which texts of it are on their way out is kept once for each account
  and chat for as long as the app runs, not by the view. The stored draft holds every text on its
  way in front of the rest until its send has ended, apart from a lost message's, whose row stays.
  A chat left and opened again meanwhile does not show such a text as a draft, and if the send fails
  the text and the reason are there.
- With no relay connected for four looks in a row, 5 seconds apart, the chat list and the open chat
  say so in one line. It goes at the first look that finds one. A device that slept starts the count
  again, but a line that shows stays until then. MarmotKit announces changes too, in
  `subscribeRelayLiveness`, for one account at a time and for the relays in its own lists. What is
  shown is how long there was none, which takes a clock either way, so the app asks `relayHealth`.
- What is written and not sent is stored half a second after the last key, when the chat is left and
  when the app leaves the screen, and is there when the chat opens again. Sending clears it. The
  chat list shows "Draft:" and the text in place of the last message.
- A row is marked as read once a person can have seen it, and only while they look at the end of the
  chat. All of this holds then: the end itself is on the screen, within a point, so nothing is
  marked for a reader a few points further up or at the top of a tall last message; the app is in
  front; and the window can be seen. Each of them is looked at again when it changes: a message that
  came while one did not hold is marked once all do.
- The rows to mark are those of other members that MarmotKit counts: a text, a poll (kind 1068), an
  answer in a thread (kind 1111 with a message it answers), and a line that says who was added,
  removed or left, or who became an admin or is one no longer. The app takes the newest text among
  them and every such row after it, or all of them when none is a text, and marks them one by one,
  oldest first, each once. So rows that count do not stay unread because a row MarmotKit takes no
  marker on, such as a new name, stands after them. The marker only moves forward, and takes what is
  before it along.
- Of those rows one the chat draws is marked only once it has been on the screen, at any time since
  the chat was opened, also a late text that lands above the last row. One it does not draw, such as
  a poll today, is marked with the nearest drawn one before it or with any after it, and at the end
  of the chat at once when no drawn one stands before it.
- Own rows are passed over: one that did not go out stands below every other, and with the marker on
  it nothing counts as unread any more. MarmotKit moves the marker itself when an own message goes
  out. It takes no marker on a line about members in a group of two with no name, so the text before
  it is marked too.
- In front is an active scene, and on the Mac also the focused window: a Mac window's scene can be
  active without the focus, as Apple's page on `ScenePhase` says, so the app reads `appearsActive`
  too, which is always true on the iPhone. Whether the Mac's window can be seen is `occlusionState`
  of `NSApplication`, whose `visible` means that some part of a window of the app can be. Kannu has
  one window.
- Unread messages are counted from the moment a group is made or its invitation is accepted, which
  the app tells MarmotKit then with `initializeChatReadState`, as the Android app does.
- The chat list and an open chat are opened again a second after their window ends or fails, for as
  long as they are on the screen. MarmotKit closes a window for good when it restarts an account,
  which is not said. Of several failures in a row one is said, and the row ends once a window was
  open for 10 seconds, since MarmotKit updates one it has just opened by itself. The older rows
  stay when the window ends by itself, and go when the chat is left.
- An `http` or `https` address written out in a message is a link, and nothing else is: no Markdown,
  no address without its scheme, none with a user name in it, and none that would open another
  address than the one shown. The text itself is never changed.
- So a text with a mark that embeds, overrides or isolates the direction of what follows, U+202A to
  U+202E and U+2066 to U+2069, has no link. U+200E, U+200F and U+061C may stand before an address,
  which reads the same after them. An address has no link when it holds a letter written from right
  to left or a character that shows nothing, U+2800 and U+FFFC among them, apart from U+FE0F right
  after an emoji. One with an escape that is no UTF-8 is a link only when it opens exactly as
  written, and one with a letter outside ASCII in its host is none.
- An address begins at its scheme, unless a Latin letter or a digit stands right before that: an
  underscore may, and so may a letter of a script written without spaces. It ends before white
  space, `<`, `>`, `"`, U+3001, U+3002, U+300C and U+300D, and before the first closing bracket that
  was not opened in it. The punctuation at its end is left out, and of an address right after an
  underscore the underscores at its end too.
- The app finds where an address begins with a pattern and walks over its characters to its end,
  since `NSDataDetector` took 5.8 seconds for a text of 14000 bytes in the review. Only the first
  100 of a message are links, since SwiftUI's layout took 6 seconds for 8333.
- A line with the date stands above the first message of a day that is later than every day above
  it, in the reader's own calendar, time zone and language. A message that failed on an earlier day
  stands below the newer ones with no line of its own, also when it is the only one of its day. The
  group's own events begin no day, since their time is when the device saw them.
- Closing the Mac's window ends the room the device is in, as before, and so does quitting: the app
  waits for the `leave`, the draft and the messages on their way for 5 seconds at most before it
  goes. A message that takes longer is still in the draft, also if it goes out later. When the close
  would end a guest room for its guests, the app asks first, in the words of the Leave dialog.
  Quitting asks nothing.

Not built in the chat:

- A chat accepted before the app told MarmotKit where to begin counting shows no unread number until
  it has been open once.
- What MarmotKit names in no event stays as it was in the older rows until the chat is opened again:
  a message erased because its time is up, a sender's new name, and whatever was dropped because
  more than 1024 events waited to be read.
- A search, and paging in the chat list.

#### What the chat tests showed

On 2026-12-23, on the M5 Mac:

- The unit tests all passed in 3 runs of 3, with the relay tests among them skipped. Each of 55
  checks in the new code was then taken out, one at a time in a copy: 54 times a test failed, and
  once, for the loop that has to end with its view, the test run never ended.
- The Mac app and the iPhone app for the simulator were built, unsigned. Neither was started.
- Against MarmotKit 0.21.0 and nostr-rs-relay 0.10.0 in a container on the Mac, with throwaway
  accounts: texts from before 230 group events, and later from before 460, were read back, and each
  stood once; a draft was stored, shown in the list and cleared; and a new member as the last row
  cleared the unread number. These are in `ChatRelayTests`, which send hundreds of events, so they
  run only when `KANNU_TEST_RELAYS` names relays on this device.
- After a second review the same day, against the same relay and MarmotKit, 4 runs of 4: a text
  deleted while it was one of the older rows showed as deleted; 230 texts stayed through 3 restarts
  of the account; a chat left while its window was closed opened with the newest 200 again; and a
  member who had made the group and done nothing else in it saw the unread number. So did one who
  had only accepted the invitation, in 2 runs of 2.
- Then the unit tests: 242, all passing in 3 runs of 3, with 8 relay tests among them skipped. Each
  of 49 checks in the code of that review was taken out, one at a time, 5 of them against the relay,
  and each time a test failed.
  One of the tests changes a small chat in random ways and tells the app of it late. Of 100,000 such
  runs 4 ended with rows before the first one held that could not be scrolled to; the test that
  stays does 2,000.
- After a third round the same day, which fixed what a review of the second one found, the unit
  tests: 263, all passing in 4 runs of 4, with 8 relay tests among them skipped. Each of 48 checks
  in the code of that round was taken out, one at a time: 47 times a test failed, and once, for the
  loop that reads until the window begins, the test run never ended.
- With that code, against the same relay image and MarmotKit, `ChatRelayTests` passed in 2 runs of
  2. A new member with a new name after them cleared the unread number, and so did a text with a
  poll after it, which no view draws.
- In those unit tests, at the end of a chat with a window and pages of 200, each of 500 new messages
  cost one read of one row at most, apart from the first, which cost 2 reads and 201 rows.
- With that relay stopped, `relayHealth` showed no connection at the next look. A text sent then
  waited, also after 40 seconds, and could not be discarded. The relay was connected 1 second after
  it was started again, and the text was sent after 2. So a relay that is gone makes no message
  fail.
- With the relay set to refuse the group messages (kind 445) a text failed at once. Sent again it
  failed again as one row, and with a relay that took it, it was sent, as one row.
- MarmotKit gives a text sent twice within one second the same id, so a message sent again that
  quickly keeps its id. The first version of Send again then refused a third try.
- The chat view, off screen on the Mac at 390 by 700 points, scrolled by code and with wheel events,
  in 207 checks on chats of equal and mixed heights, with a tall last message, of one message and
  empty, and on an invitation: it opened at the end, a new message showed at the end, the end stayed
  when the space below grew by 120 and by 300 points, a new message moved nothing for a reader 40 to
  900 points further up, and 60 older messages at the top moved the view by less than a point. All
  passed at the normal text size and with text of 53 points, the iPhone's largest. The version
  before the review failed 25 of them: it moved a reader inside the last message, and lost the end
  in some chats when that message, the width or the space below changed.
- The same view after the third round passed the same 207 checks at the normal text size. The
  largest was not run again. A newest message of 40, 60, 80 and 100 words at 360 points of width, an
  own one and another's, showed whole as the chat opened and as it came to a chat at its end, and
  the chat went on following: a short one, another as long and five as long.
- The read marker in that view: nothing was marked for a reader 9 to 200 points further up, or at
  the top of a tall last message, until they came to the end. At 3 and 5 points up the chat still
  follows, and a new message was marked. While `appearsActive` was false or the app's occlusion
  state said that nothing of it can be seen, both set by the test, nothing was marked, and what had
  come was marked once that ended with the end in view. With the state macOS gives an app whose
  window is not on the screen, nothing was marked.
- Two errors in a row in that view: closing the alert of the first asked for the alert of the
  second, on the Mac and with no window shown.
- 46 kinds of text of 750000 bytes made to be slow, about the longest the default relay lets
  through, each also after an address, took the search for addresses 0.28 seconds of processor time
  at most, and 0.31 seconds on the clock with other work on the Mac. The code before took 0.24 and
  0.26 in the same run.
- An earlier version of the view, not run again on iOS since the review, in a test with no app on a
  simulator of iOS 27, at 390 by 844 points, with a drag played to the scroll view by code: the
  same, and the older messages moved it by 9 points at most. Before older messages waited for the
  view to rest, those that arrived during a drag left the reader at the oldest of them, some 5200
  points from the message they were at.
- The quit, in a small program with the app's own class and no window: a leave that took a second
  went out before the program ended, and one that hung held it for 5 seconds. Asked for from a task
  on the main thread, macOS holds that thread and the first version hung for good. The app now takes
  such a quit back, finishes the work and quits.
- Not shown: the Mac app itself being closed or quit, with the question before it; a tap on a link
  or on the menu of a message; scrolling on an iPhone with a finger, by a tap on the status bar or
  with VoiceOver; the iPhone's keyboard opening over a chat; the read marker with another app in
  front, or with the Mac's window minimised, on another desktop, covered whole or behind a locked
  screen, where the app rests on what Apple's header says of `occlusionState`; a second alert after
  the first on the iPhone; what VoiceOver says; and a real race that loses a message.

#### What the other apps lack in the chat

Read on 2026-12-23 in `src/linux/core`, `src/linux/models`, `src/windows/models`, the views beside
them and `src/android`, and not run. The rows on the read marker and on a new message were read at
bfb3cd4, after Linux and Windows had changed both, and brought up to 4e993e6 from its changes:

| Rule | Linux and Windows | Android |
| --- | --- | --- |
| Older messages | Missing: the window's 200 rows are all | Missing |
| Lost message | Missing: `mapping::delivery` calls a row with a source id sent, whatever its `invalidation_status` | Missing, in `Mapping.delivery` |
| Send again, Copy and Delete | Missing: "Not sent" is a text | Missing |
| A failed text goes back in front of what was written since | Missing: with a new text in the field the failed one is dropped | Built |
| No relay connected | Not said | Not said |
| Drafts | In the open chat's model only, and gone with it | Kept by the app for each chat, in Android's saved state, not in MarmotKit's store |
| Whose group lines are drawn | Every row that holds a group event, whatever its `provenance`, so a member can write one that claims a change. One Marmot took back is hidden since that evening | As there, in `Mapping.content` |
| Reading a last row that is no text | Missing: the model marks a text only, so the number stays | Missing, as there |
| The read marker passes own rows over | Missing: the newest text is marked, an own one too | Missing, as there |
| The read marker waits for the end of the chat | Built | It waits until the newest message is the lowest one on the screen, also when that message goes on below it |
| The read marker waits for the app to be in front | Linux waits for a frame that shows the chat, with the focus or without. Windows waits while the window is minimised, the screen off or Windows locked, and takes a window behind another one for one that is seen | Missing: the view does not ask |
| A new message moves nothing for a reader further up | Built | One whose lowest message is the newest or the one before it is taken to the end, also from inside a tall one |
| Unread from the start | Missing | Built |
| The number read aloud | Windows says "3 unread messages", Linux the chat's name and "3 unread" | Built |
| Opening again | Missing: a list or chat that Marmot closes stays as it is, and one that fails says so and stays | The list opens again after a failure, and a chat once the error is read. Neither does after a close |
| Links and days | Missing | Missing |

The chat list of all three would show no last message for a chat that has a draft in MarmotKit's
store. None of them writes one there today.

### Relays

A new account names `wss://relay.primal.net` as its only relay, for its relay list and for its
inbox, where invitations arrive. Signing in with an existing key also looks for that key's lists on
`wss://relay.damus.io`, `wss://nos.lol` and `wss://purplepag.es` (Claude, 2026-12-05).

Why one relay: of 12 public relays tried on 2026-12-05, two carried the whole flow, and the other
of the two is White Noise's own. Each relay was tried alone with the relay test: two new accounts
in one process on one home connection, a group, an invitation by npub, a text each way.

| Relay | What happened |
| --- | --- |
| `relay.primal.net` | Passed, in 4 to 6 seconds |
| `relay.eu.whitenoise.chat` | Passed, in 9 seconds |
| `relay.damus.io` | Answered the connection with HTTP 503; the account was never published |
| `nos.lol`, tried twice | Accounts published; the invited account was reported as not added and no invitation arrived |
| `nostr.mom` | As `nos.lol` |
| `offchain.pub` | As `nos.lol` |
| `relay.snort.social` | As `nos.lol`, though the relay held the inviter's relay lists and KeyPackage |
| `relay.nostr.net` | Held the relay lists and KeyPackage; the invitation never arrived |
| `nostr.bitcoiner.social` | The invitation was reported sent and never arrived |
| `relay.ditto.pub` | The account was not published within 60 seconds |
| `relay.0xchat.com` | As `relay.ditto.pub` |
| `nostr.oxtr.dev` | As `relay.ditto.pub` |

Why the ten failed is not checked. A guess: a relay refuses or does not hand out one of the event
kinds Marmot needs, the KeyPackage (30443), the wrapped invitation (1059) or the group message
(445). Reading each relay's answers to a publish and to a subscription would settle it.

White Noise's relays are run by the Internet Privacy Foundation, and their information document
calls them "not a general-purpose Nostr relay", so Kannu does not use them unasked.

### A test relay on the Mac

Akira, 2026-12-09: "Test relay on Mac", when asked what to do about `relay.primal.net`, which
still timed out a publish at 21:26 on 2026-12-08, and "Yes, start it" to the program. It is
nostr-rs-relay 0.10.0 [23] in a Docker container named `kannu-test-relay`, reachable only from
the Mac itself at `ws://127.0.0.1:7777`, with its data inside the container. On 2026-12-09 both
relay tests passed on it: two accounts chatted in a group and linked in its voice room in 14
seconds, and a key signed in a second time.

The CachyOS desktop runs the same relay since 2026-12-12, in rootless Docker 29.10.1, whose daemon
runs as Akira's own user. Akira, 2026-12-12: "also we should probably install docker on this
machine", then "a, rootless Docker" over the `docker` group and Podman. The Linux relay test
starts the container with `--rm` and removes it after, so its throwaway accounts go with it.
`src/docs/development.md` has the setup.

What MarmotKit takes as a relay, from MDK's source [24]:

- Every relay needs TLS. `ws://` passes only for the device itself, 127.0.0.1 or localhost, and
  only when the runtime is opened with the relay policy `allowLoopback`, which
  `KannuConfiguration.allowsLoopbackRelays` asks for. The relay tests turn it on when every relay
  they are given is on the device itself; the apps never do.
- An address that is a private number, such as 192.168.0.101, is refused under `wss://` too.
- A name under `wss://` passes, whatever it resolves to.

So this relay serves tests whose accounts all run on the Mac. An iPhone reaches a relay on the
Mac only by a name with a certificate.

An iPhone simulator on the Mac shares the Mac's own address and reaches the relay. Akira,
2026-12-09: "Simulator on the Mac", when asked how the screen sharing test gets a working relay.
A debug build of either app started with the launch argument `-KannuTestRelay
ws://127.0.0.1:7777` uses that relay alone, for its own, its inbox and its discovery relays, and
keeps its accounts under a storage root and a keychain service of their own, so the accounts of
the app's normal runs stay as they are. A release build ignores the argument. On 2026-12-09, on
an iPhone 17 simulator booted without a window:

- Both relay tests passed against the test relay: two accounts chatted and linked in the voice
  room in 18 seconds.
- The iPhone app, started with the argument, made a new key, and the relay held that account's
  events.

On 2026-12-10 the signed Mac app, started with the argument, was in a room with the simulator's
app. Akira's yes covered Kannu's window, the microphone and clicks sent to the Mac for about 10
minutes:

- The Mac app in its sandbox made a new key on the test relay. The simulator's app created a
  group and invited that account. The invitation showed in the Mac app within 3 seconds, and
  accepting it joined the group.
- Both joined the group's voice room in the same second. The hello, the offer of 3987 bytes and
  the answer of 3815 bytes passed through the relay within a second. macOS asked the Mac app
  for no microphone permission again.
- No link formed. macOS asked whether SimulatorTrampoline.xpc may access the microphone, its
  question for the simulator, and nobody answered it. 10 seconds after the simulator's app had
  asked for the microphone it was ended by an abort in `AURemoteIO::Initialize`, at
  `_ReportRPCTimeout`, by its crash report. The Mac app's link failed 15 seconds after it began
  connecting. That the unanswered question timed the audio unit out is read from the crash
  report and the two times and is not tested: a join with the question answered settles it.
- macOS also asked whether Kannu.app may accept incoming network connections, the firewall's
  question, which stayed unanswered too. Whether a link between two apps on the Mac needs it
  is not checked.
- The share button was not pressed, so no picture was sent.

A second run the same day, with the same builds and the same steps, after Akira's yes to another
10 minutes. macOS asked nothing this time: its microphone question had ended by itself 3 minutes
after it came up, with an answer this session cannot read, and the firewall's list held
Kannu.app as allowed.

- Neither app was ended, which fits the reading above of the first run's abort.
- The link was connected on the Mac half a second after its hello and on the simulator within a
  second. The offer was 3983 bytes and the answer 3671.
- [Screen sharing](#screen-sharing) has what the share showed.

After those runs the relay held events of seven kinds: 0, the profile; 3, the follow list;
10002 and 10050, the relay lists; 30443, the KeyPackage; 1059, the wrapped invitation; and 445,
the group message. The first five are not encrypted, and every account publishes them when it
is made.

### The Pi relay

Akira's Raspberry Pi 5 runs strfry 1.1.3 since 2026-12-12, from a kit kept outside this
repository: Raspberry Pi OS Lite 64-bit, unattended upgrades, and strfry on 127.0.0.1:7777 with
Tailscale as the one way in. It was set up for Akira's encrypted notes and stored only the NIP-44
content of its owner's key. Akira, 2026-12-12: "ill use this relay for kohina", then "a, Funnel",
when asked whether the group's other members reach it through Tailscale Funnel or through the Pi
shared to each member's own tailnet.

What it stores for Kannu, from Marmot's Nostr binding [33] and the guest room's spec below.
Rows: Claude, 2026-12-12, and the row for kind 24810 on 2026-12-16.

| Event | Signed by | Stored when |
| --- | --- | --- |
| Profile 0, follow list 3, relay lists 10002 and 10050, KeyPackage 30443, deletion 5, backup pointer 30078 | The account | The key is on the member list |
| Gift wrap 1059, the invitation | A one-time key | A `p` tag names a member or the owner, its content is NIP-44, and that key has had fewer than 30 in the last minute |
| Group message 445 | A new one-time key for each event | Its tags are one `h` of 64 hex digits and at most one `expiration`, its content is base64 of at least 28 bytes, its key is no member's, and the group under that `h` has had fewer than 120 in the last minute |
| Guest room event 24810 | A key the device makes when it joins the room | Its tags are one `h` of 64 lowercase hex digits, its content is padded base64 of at least 28 bytes, and the room under that `h` has had fewer than 120 in the last minute. Kept 300 seconds, as every ephemeral event |

Why a group message is taken from any key: Marmot signs each one with a key made for it alone,
so no relay can tell a member's from a stranger's, and the binding leaves admission to the
relay [33]. NIP-42 sign-in does not help on strfry 1.1.3: it asks a client to sign in only when
an event marked protected arrives, and tells the write policy who signed in only for such an
event (`src/apps/relay/RelayIngester.cpp` at the tag). A list of allowed group ids would break
when a group's id changes, which the binding allows. The limit per group keeps a stranger who
read a group's id from filling the Pi's card; such a flood still holds up that group's own
messages for the minute.

A position's event, kind 34830, is refused until the policy has a row for it, see
[The relays for positions](#the-relays-for-positions).

A guest room's event is taken from any key for the same reason: a device signs it with a key it
makes when it joins, and a guest has no account, see
[Events in the room](#events-in-the-room). strfry 1.1.3 hands an ephemeral event to the write
policy as it does any other (`src/apps/relay/RelayIngester.cpp` and `RelayWriter.cpp` at the
tag), refuses one older than 60 seconds and deletes it after the 300 seconds of
`ephemeralEventsLifetimeSeconds`, both as the kit's `strfry.conf` sets them. Whether a device
that asks for the last 60 seconds of a room gets the Pi's copies of earlier events is not
tested.

The member list is `/etc/strfry/members` on the Pi, one npub per line, read again at every
event. The admin account owns it, so a key is added over SSH with no sudo. A line
`open-until <unix time>` lets every key in as a member until that time, for the relay test's
throwaway accounts, and closes by itself.

On 2026-12-12 the policy gave the expected answer to 34 checks of sample events, on the desktop
and on the Pi. At 14:46 the kit's `setup.sh` installed it in the Pi's relay and switched on
Funnel. Funnel's first start asked for an approval on Tailscale's admin page, which edited the
tailnet's policy file to let its members use Funnel. From Akira's CachyOS desktop, which has no
Tailscale, the relay's address resolved to Tailscale's Funnel servers and answered with its
information document, and both Linux relay tests passed through it, see
[What the Linux tests showed](#what-the-linux-tests-showed).

On 2026-12-16 the kit's policy with the row for kind 24810 gave the expected answer to 51
checks on the desktop, and took a join, a leave and an offer with 32500 bytes of `sdp` that the
guests' page's own code sealed. The kit's `setup.sh` installed it on the Pi at 14:40 the same
day, where the 51 checks passed too, and the Linux relay tests of a host with a guest and of a
host with the page passed with the Pi as their only relay.

What Funnel exposes, from Tailscale's Funnel page [34], read 2026-12-12:

- The relay on port 443 of a public address. Tailscale's Funnel servers stand in front of it,
  so the home connection's address stays hidden, and they pass the TLS connection through to
  the Pi without reading it. Funnel's bandwidth has limits nobody can set; the figure is not
  checked.
- Every stored event, to anyone who has the address: strfry 1.1.3 limits no reads. That is the
  members' keys, profiles, relay lists and KeyPackages, who receives an invitation, each group's
  id, and the times and sizes of its messages. The contents stay encrypted. The name was public
  before Funnel: its certificate is in the certificate transparency logs.
- Against `relay.primal.net`, the same reads are open and the writes are tighter.

Not checked: whether MDK answers a NIP-42 sign-in, which a read limit later would need
(`restrictedReadKinds` is on strfry's master since commit b6f9284b, in no release). Not built:
a copy of the relay's data that leaves the Pi.

The alternative, the Pi shared to each member's tailnet, keeps strangers off it, at the cost of
a Tailscale account and Tailscale switched on for every member on every device, one VPN at a
time on a phone, and Akira seeing each member's Tailscale email address.

## A group's members

Planned, not built, as of 2026-12-23. It needs none of the other planned parts first and goes in by
steps of its own beside them, see [Names, order and tests](#names-order-and-tests): seeing the
members and what a removed device shows come before anyone can be removed. Removing someone needs
the stored events of [guest rooms](#guest-rooms) read, on Android too, which has no guest rooms
yet. What it says of the live map, the feed and the status holds once those are built.

Seeing who is in a group, removing someone, saying who is an admin, and leaving one group. On
`main` on 2026-12-23 every app can add someone to a group that exists, where Marmot says
the account may, and Android alone lists the members, by name. No app removes anyone, changes an
admin or leaves a single group.

A rule that ends in "Claude." is Claude's, 2026-12-23. The others are MDK's, read at its tag
`marmotc-v0.21.0` and not run: "the guide" is `crates/marmot-uniffi/README.md` there, "the engine"
is `crates/cgka-engine`, "the app layer" is `crates/marmot-app`, and "the header" is Marmot C's
`marmot.h`.

### Who may change what

| Act | Who may | What stops the others |
| --- | --- | --- |
| Add or remove someone, make or unmake an admin | An admin, towards any other admin too, and towards whoever made the group | Every member's device refuses such a change from someone who is no admin, by the same check that the sender's own device makes: the engine's `src/commit_class.rs` |
| Stop being an admin | An admin, while there is another one | `MARMOT_STATUS_WOULD_REMOVE_LAST_ADMIN` in the header |
| Leave | Everyone but the only admin | The header, at `marmot_leave_group` |

- The app shows an act where the header's `MarmotGroupManagementState` allows it: `can_invite`,
  `can_leave`, and each other member's `can_remove`, `can_promote` and `can_demote`. The last is
  always false on one's own row, by the app layer's `src/conversation_presentation/capabilities.rs`.
  So Stop being an admin shows there while `can_invite` holds and `is_last_admin` does not. Claude.
- A hidden button guards nothing, the members' devices do, so a refusal is shown in words. Claude.
- A member who is no admin sees the same list, who the admins are, Leave, and the line "Only an
  admin can add or remove people." The other acts are left out, not greyed. Claude.
- Whoever makes a group is its only admin until they make another: no app names more at the start.

### The list

- Members is a button in the chat's title bar, as Android has it. On a phone and in a narrow window
  it opens a page of its own, in a wide window a column to the right of the chat. Claude.
- One's own row comes first, then the others by name. A row, one for each account, shows the name,
  the short npub, since two people can choose one name, "You" or "Admin" where it is so, and "2
  devices" where Marmot counts more than one. Claude.
- A row says "Invitation not delivered yet", or "Invitation not delivered" once Marmot has given it
  up, after 7 days at most, from `marmot_invite_deliveries`. That lists only people this account
  invited, and does not know who joined: the guide, "Invite delivery". Claude.
- A press on a row, or its menu button on a computer, opens its acts: Remove from group, and Make
  admin or Remove as admin. One's own row has Stop being an admin,
  `marmot_self_demote_admin_detailed`. Add people stands above the list and opens the Invite that
  exists. Leave group stands under it. Claude.
- The app reads the list when it opens, at `GROUP_STATE_UPDATED`, at every `GROUP_EVENT` but a
  message, and at `INVITE_DELIVERY_CHANGED` and `GROUP_CHANGE_SUPERSEDED`, which are events of their
  own. `kannu_core` does not pass on those two today, nor the kinds `QUEUED_INTENT_REFUSED` and
  `GROUP_CHANGE_NOT_DELIVERED` of a `GROUP_EVENT`. Claude.

Every question names the group, has Cancel, and its button says the act again. Claude, all of them:

| Act | Question |
| --- | --- |
| Remove | "Remove Bob from Friends? Bob gets no new messages. What Bob has already received stays with Bob. To come back, Bob needs a new invitation." |
| Remove, with a guest room open | The same after this first sentence: "The open guest room ends first, for everyone in it, guests too." |
| Make admin | "Make Bob an admin of Friends? Bob can then add and remove people, you too, and choose who is an admin." |
| Remove as admin | "Remove Bob as an admin of Friends? Bob stays in the group." |
| Stop being an admin | "Stop being an admin of Friends? Only another admin can make you one again." |
| Leave | "Leave Friends? You get no new messages, and the others keep yours. The old messages stay on this device until you delete them. To come back, you need a new invitation." |
| Leave, as the only host in the guest room | The same after this first sentence: "The guest room ends, and its guests are put out." |
| Leave, where one's own row counts more than one device | The same, then "Your other device stays in the group.", and for an admin "Your other device stays in the group, but you are no longer an admin there." |
| Delete chat | "Delete Friends from this device? Its messages go from here for good. The others keep theirs. To come back, you need a new invitation." |
| Delete chat, while a leave is under way | The same after these first sentences: "Your leave may not have reached the others yet. If you delete now, they may go on seeing you in the group until an admin removes you." |
| Delete chat, where a stuck change holds back Leave | The same, then "The others are not told. They go on seeing you in the group until an admin removes you." |
| Delete chat, with nobody else in the group | "Delete Friends from this device? Nobody else is in it, so its messages may exist nowhere else.", or, with another device of the account in it, "Delete Friends from this device? Your other device stays in the group." |

Where an admin goes or stops being one, the feed's design adds a sentence to the question: "Posts
Bob hid may be shown again", or "Posts you hid may be shown again". For Leave it also counts the
posts and deletes that still wait, see
[Several devices, leaving and coming back](#several-devices-leaving-and-coming-back).

### Removing someone

1. The app reads the group's stored 4820 and 4821 with `marmot_messages`, by its `kinds`: the guest
   rooms' model holds only what arrived while the app ran. A room is open when no 4821 names it and
   its 4820 is less than 12 hours old, also when its maker has left the group since. When they
   cannot be read, the app says that it cannot tell whether a guest room is open, and offers Try
   again and Remove anyway. Claude.
2. With a room open, it reads what would make Marmot refuse the change, since `can_remove` does not
   tell. `marmot_group_pending_commit` gives a commit, `marmot_group_commit_delivery` has a relay
   that refused or a `since` two minutes old, or `marmot_account_recovery_status` lists the group as
   catching up, which is only a hint. Then it shows that row of the
   [answers](#when-a-change-does-not-go-through) and ends no room. With none open, Marmot's answer
   to the call counts. Claude.
3. It asks Marmot again whether the account may, then asks the person. Claude.
4. It ends every open room, not only the newest, which is the one the app shows. A removed person's
   changed program holds each one's key and could go on as its host, and no host can put a host out.
   The app does not join for this and opens no microphone: under a fresh key it sends a host's `end`
   to the room's relays, then the 4821 in the group, which guests do not see. Linux, the Mac and the
   page take such an `end`, read in their code on 2026-12-23. Claude.
5. When no relay takes an `end`, the app says so before it removes anyone, sends no 4821 for that
   room yet, and offers Try again and Remove anyway, which says that Bob could keep the guest room
   open. Android, without guest rooms yet, cannot send an `end`. It says "This app cannot end the
   guest room for the guests. The members in it leave, but Bob could keep it open for guests.", and
   offers Remove anyway and Cancel. Remove anyway always sends the 4821 of each room it knows,
   before the removal, so that the members' devices leave. Claude.
6. It calls `marmot_remove_members_detailed` for that one account. MDK takes out all the account's
   devices, and its place as an admin, in one change: the engine's `src/message_processor/send.rs`.
7. Then it ends a room opened in between, and later, looked for at each start too, any whose 4820
   was sent under an epoch before the removal, by the message's `source_epoch`. Its maker's device
   had not heard of the removal, so the removed person could read its key. Claude.

What the rest of Kannu does at a removal:

- The voice room: every device closes its links to the account, by [the room's rules](#rules).
- The live map: whoever shares changes the key, and the removed person's own shares end, by
  [What the device that shares does](#what-the-device-that-shares-does).
- The feed: judges the group's admins, and so which posts are hidden, again.
- The status: shown only of those the group lists now, so the removed person's goes.

### What each side sees

The others see a line in the chat, from the kind 1210 row MDK writes on each device. Claude's words:

| `system_type` | Line | When Marmot names no actor |
| --- | --- | --- |
| `member_removed` | "Alice removed Bob." | "Bob was removed." |
| `member_left` | "Bob left." | the same |
| `member_added` | "Alice added Bob." | "Bob joined." |
| `admin_added` | "Alice made Bob an admin." | "Bob is now an admin." |
| `admin_removed` | "Alice removed Bob as an admin.", or, when Bob did it, "Bob is no longer an admin." | "Bob is no longer an admin." |

- The last two read "The group changed." today. One's own account is "you" in every line, found by
  its id and not its name. The app never guesses an actor. Claude.
- Removing an admin gives two rows from one change, `admin_removed` and `member_removed`, with the
  same actor and person. When they stand side by side, in either order, the app draws only "Alice
  removed Bob." Claude.
- A line is drawn only for a row with the provenance `AUTHENTICATED_GROUP_STATE`, since the other
  kind is a member's own claim: the guide, "Group-system previews". And none is drawn for a row
  with an `invalidation_status`, so a withdrawn removal loses its line. Since
  2026-12-23 the Mac and iPhone app does both, and Android, Linux and Windows only the second.
  Claude.

A device whose account is out of the group, or on its way out:

- It learns that it is out from `LOCAL_GROUP_COPY_TERMINATED`, `GroupLeft` in `kannu_core`. It ends
  its voice room, and leaves the group's guest room with a `leave`, never an `end`. Claude.
- Today the chat would then vanish without a word: every app opens Marmot's list `CHATS`, which
  leaves such a group out, by `crates/storage-sqlite/src/app/chat_list/pages.rs`. So the app also
  shows the list `LEFT`, folded, after its own, as "Groups you are no longer in". `LEFT` also holds
  a group whose leave is under way, and the app keeps that one among the chats. Claude.
- In place of the text field stands the first row here that holds. What else is off then is in
  [the voice room's rules](#rules). Claude:

| Marmot says | The chat says |
| --- | --- |
| `disbanded` in the group's record, which an admin with another Marmot app can bring about | "This group was closed for everyone." |
| `self_membership` is `REMOVED` | "Alice removed you from this group.", or with no actor "You were removed from this group." |
| `DEVICE_REMOVED` | "This device was taken out of the group. Your account is still in it on another." |
| `disbanding` | "This group is being closed for everyone." |
| `leave_blocked` | "You are now the only admin, so you are still in the group.", with Cancel leaving |
| `leave_request_pending`, or the app's own note of a leave that waits | "Leaving this group, not confirmed yet. The others may still see you in the group. An admin can remove you." |
| `LEFT` | "You left this group." |

- Old messages stay readable, since MDK keeps the history: the engine's
  `src/message_processor/ingest.rs`. Members shows who the others were, and says so. Claude.
- Delete chat calls `marmot_forget_group_local`: the messages and the group's keys go from this
  device, nothing is sent, a leave under way is dropped, and only a later invitation brings the
  group back. After `marmot_delete_group_local` a late event could. By the header and the engine's
  `src/engine.rs`. It is offered during a leave too, or the chat would stay for good when nobody
  carries the leave out. Claude.

### When a change does not go through

"Removed" is said only once the change is settled: the call answered `PUBLISHED`, or Marmot later
has no commit under way, no record of a failure, and a list that has the change. `PUBLISHED` means
that a relay took the change, or that there was nothing to send: the app layer's `src/groups.rs`.
Until then the row stays, with these words. Claude, all of them:

| Act | Not confirmed | Not done | Cannot tell |
| --- | --- | --- | --- |
| Remove | "Removing Bob, not confirmed yet" | "Bob was not removed" | "Kannu could not tell whether Bob was removed." |
| Make admin | "Making Bob an admin, not confirmed yet" | "Bob was not made an admin" | "Kannu could not tell whether Bob is an admin." |
| Remove as admin | "Removing Bob as an admin, not confirmed yet" | "Bob is still an admin" | "Kannu could not tell whether Bob is still an admin." |
| Stop being an admin | "Stopping being an admin, not confirmed yet" | "You are still an admin" | "Kannu could not tell whether you are still an admin." |
| Leave | The chat's words above | "You are still in the group" | "Kannu could not tell whether you left." |

| Marmot answers or tells | The row or the notice says | What happens next |
| --- | --- | --- |
| `ACCEPTED_PENDING` or `COMPLETION_UNKNOWN` | Not confirmed | Nothing is sent again, as the header asks. The app reads `marmot_group_pending_commit` every 5 seconds while the list is open, since no event says that it ended well |
| That commit is `STUCK`: ten minutes, and no relay has confirmed it | "No relay has confirmed this yet. Kannu keeps trying.", and the relays' names | MDK sends it on and never gives it up: the guide. Until it ends, no act here works from this device, nor the leave of a member who is no admin, who is offered Delete chat instead. Messages still go out |
| `PUBLISH`, `GROUP_CHANGE_NOT_DELIVERED`, or a record or refusal with `not_delivered` or `refused` | Not done, then ": no relay took it." | Try again, a new press |
| `EVENT_TOO_LARGE`, or a record or refusal with `event_too_large` | Not done, then ": the change is too large for the group's relays." | No Try again |
| `NO_USABLE_RELAY` | Not done, then ": this device may not use any of the group's relays." | No Try again: it fails the same way while the relays stay the same, by the header |
| `GROUP_COMMIT_PENDING` | "Another change of yours is still on its way.", or, when that commit has no `intent_kind`, "A change is still on its way to the group." | The acts are off until it ends |
| `GROUP_CATCHING_UP` | "This device is still catching up with the group." | Try again. The app does not offer to go on: the header warns that it can split the group |
| `GROUP_COMMIT_UNDELIVERED` | "Your last change has not reached every relay. Some members may not follow the next one.", and the relays' names, from `marmot_group_commit_delivery` | Wait, only while its `refused_relays` is empty, since MDK never sends the change again to a relay that refused it. Or Go on, which calls `marmot_acknowledge_group_commit_undelivered` and makes the change again at once. That lets one attempt through, also when it fails |
| `NOT_GROUP_ADMIN`, or `QUEUED_INTENT_REFUSED` with `not_group_admin` | Not done, then ": you are no longer an admin." | The list is read again |
| `WOULD_REMOVE_LAST_ADMIN` | Not done, then ": the group needs another admin first." | The list is read again |
| `MEMBER_NOT_IN_GROUP` at a removal, `ALREADY_ADMIN`, `NOT_ADMIN` | Nothing | The list is read again: the change is there already |
| `MEMBER_NOT_IN_GROUP` at an admin change | "Bob is no longer in the group." | The list is read again |
| `GROUP_REMOVED` | What a removed device shows | No Try again |
| Anything else, a timeout too | Cannot tell | The list is read again, and it decides. Try again while the change is not in it |

- A record is one of `marmot_group_changes_not_delivered`, a refusal is `QUEUED_INTENT_REFUSED`. The
  app acknowledges a record once shown. An error that the call itself gives leaves none: the guide.
- The app keeps a note of its own from the press: the group, the act, the person, the time, how far
  it came (asked, guest room ended, called, queued) and whether a leave follows. The row is drawn
  from it: MDK's records and events name no person, and Marmot's list leaves the person out once the
  change is made, and puts them back if it fails. Signing out deletes the notes. Claude.
- No commit under way proves nothing: after `ACCEPTED_PENDING` the change may still wait to be made.
  So with no commit and no record the list decides. With the change in it, it is done, also after a
  refusal. Without it, it still waits. But a refusal can be lost when the app ends at that moment,
  so at the next start the row says what the list shows, such as "Bob is still in the group.", with
  Try again, and the note ends. A second removal does no harm. Claude.
- A note that never came to the call says at the next start Not done, then ": Kannu was closed
  first.", with Try again. Wherever a removal fails after a guest room has ended, the notice says
  that too. Claude.
- Two admins at once: one change wins, and MDK withdraws the other, also after it was published, up
  to 5 changes back. It sends a removal again while the person is still a member, twice at most, and
  an admin change only if the admin list is still as it was: the engine's spec,
  `docs/marmot-architecture/cgka-engine-spec.md`, "Superseded own commits". A device that had
  already taken a removal withdrawn later stays out until a new invitation: the guide, "Device-local
  membership events".
- So a done note stays, with the group's epoch, until the group is more than 5 changes past it. At
  `GROUP_CHANGE_SUPERSEDED`, and at each start, the app reads the list again. Someone noted as
  removed who is listed was not removed after all if their "removed" line has an
  `invalidation_status`. If not, they were invited again, and the note goes. For an admin change the
  list of admins counts the same way. Claude.
- That event's outcome gives the words: `reissued` Not confirmed, `already_satisfied` nothing,
  `not_member` what a removed device shows, and any other Not done, then ": the group changed at the
  same time." with Try again. For the kind `invite`, MDK invites the person again by itself at
  `reinvite_required`, and the app says nothing. At `abandoned` it says "Someone you invited is not
  in the group: the group changed at the same time. Invite them again.", since the event names
  nobody. Claude.
- A device that never gets its removal shows the group as before, and nobody is told. Claude.

### Leaving

- First the location shares stop and both rooms are left, then comes `marmot_leave_group`. An open
  guest room goes on, though the person keeps its key, unless they are in it as the only host. Then
  leaving ends it, by [Rules in the room](#rules-in-the-room), after the look at Marmot in step 2 of
  a removal, and the 4821 goes out before the call, since the device cannot send in the group
  afterwards. Claude.
- Leaving can be refused: a member's with `GROUP_COMMIT_PENDING`, an admin's with
  `GROUP_CATCHING_UP` or `GROUP_COMMIT_UNDELIVERED`. The notice uses the words of the table above,
  then "You are still in the group. Your location sharing and the calls have ended." Claude.
- A member's leave is a request that another member's device carries out, so the others list the
  person until one of them is online: the engine's spec, "Auto-publish lifecycle". An admin's is
  only recorded by the call. The step down from the admin list goes out afterwards, then the
  request, also after a restart: `crates/traits/src/engine.rs`.

| `marmot_leave_group` answers | What it means | `leaveGroup` gives |
| --- | --- | --- |
| `PUBLISHED`, with `published` at least 1 | A relay took a member's request | `sent` |
| `COMPLETION_UNKNOWN` | No relay has confirmed it | `notConfirmed` |
| `PUBLISHED`, with `published` 0 | An admin's leave is recorded | `recorded` |
| `ACCEPTED_PENDING` | It waits behind an earlier change | `recorded` |
| `MARMOT_STATUS_PUBLISH` | Every relay refused it. It stays recorded, and MDK asks again after the group's next change | `recorded` |

- None of these says that the person has left, nor does `self_membership`, which is `LEFT` from the
  call on. So the app goes by `leave_request_pending`, and the chat reads as left only once it
  clears. A leave that waits gets that flag when MDK reaches it, and the app's note stands in until
  then. Claude.
- A request that crosses a change to the group made without it counts for nothing. While the account
  is on this device, MDK asks again under the new epoch, also after a restart:
  `auto_repropose_leave_request` in the engine's `src/message_processor/send.rs`, and its test
  `selfremove_leave_request_reproposes_when_later_epoch_keeps_member`. `leave_request_pending` holds
  all that time, so the chat's words stay true.
- At [signing out](#signing-out) such a leave is lost. MDK sends a member's request once, counts
  the group in `groups_left`, and deletes the account with the request in it: `sign_out_and_wipe`
  in the app layer's `src/runtime/mod.rs`. So the question before signing out says that the others
  may still see one afterwards, and with step 4 it adds "An admin there can remove you." Claude.
- `leave_blocked` comes when the last two admins leave at once. Cancel leaving calls
  `marmot_cancel_leave` while `can_cancel_leave` holds: the guide, "Linked devices".
- The only admin among others gets a choice first: "You are the only admin of Friends. Choose who
  takes over, then you can leave.", with the Leave question's sentences after its first, and the
  button Make admin and leave. The app leaves only once the promotion is settled. If it closes
  before that, the next start says "Bob is now an admin. You are still in Friends.", with Leave, and
  never leaves by itself. Claude.
- That choice leaves out someone whose invitation was not delivered. It puts first those from whom
  this device has a message or another event in the group. Anyone else carries "Has not been seen in
  the group yet", since a delivered invitation does not show that they joined, and choosing them
  asks: "Bob may not have joined yet. If Bob never does, nobody can add or remove people in Friends.
  Make Bob an admin and leave?" Claude.
- The only admin of a group with nobody else in it is offered Delete chat in place of Leave, only
  while no change of the group is pending, since it would drop an unsent removal. Claude.
- Closing a group for everyone, `marmot_disband_group`, is not offered: it cannot be undone, and an
  admin has to turn it on in the group first. Claude.
- Leaving takes along the devices that Marmot holds in the account's device group. The same key
  typed in on two devices makes no such group, and then this device leaves alone: the guide, "Linked
  devices". Kannu links no devices yet, so the question names the other device. It stops being an
  admin with this one, since the admin list names accounts. Claude.
- Taking out one device of one's own, `marmot_remove_linked_device`, belongs to a list of the
  account's devices, which Kannu does not have. Claude.

### What a removal cannot do

- A removed person keeps every message, picture and name they received. By how MLS keeps its keys,
  they can also read what a member sends whose device has not heard of the removal yet. Claude.
- No relay keeps a guest room's `end` for long. Someone who opens the old link later could meet the
  removed person's changed program there, shown as the host. So the notice says to send a new link.
  Claude.
- An admin who joined after a guest room was made cannot read its 4820. That admin's app does not
  know of the room and does not end it, which leaves it open for 12 hours at most. Claude.
- Coming back takes a new invitation from an admin. What was sent in between stays closed.

### The members' open questions

Both are Akira's to settle, and neither has an answer as of 2026-12-23. The section has the
recommended one of each, and the recommendations are Claude's.

1. Who is an admin from the start?
   - a. Whoever makes the group, alone. Recommended: it is what the apps do now, and only a person
     someone chose can remove others.
   - b. Everyone who is added. Then anybody can put anybody out, and a group is never left without
     an admin by one person going.
2. May an admin close a group for everyone, with `marmot_disband_group`?
   - a. No. Recommended: it cannot be undone.
   - b. Yes, after an admin has turned it on in the group.

### Names, order and tests

The names are `kannu_core`'s, and `KannuCore` and Android's `core` take the same. Claude:

| Name | What it is |
| --- | --- |
| `groupMembers(groupId, account)`, giving `GroupMembers` | `members`, `canInvite`, `canLeave`, `isOnlyAdmin`, `membership` and `change`. `members()`, which the voice room asks, stays as it is |
| `MemberDetails` | `id`, `npub`, `displayName`, `isAdmin`, `isSelf`, `deviceCount`, `canRemove`, `canMakeAdmin`, `canRemoveAdmin`, `invitation`, `hasBeenSeen` |
| `OwnMembership` | `member`, `leaving`, `leaveBlocked`, `left`, `removed`, `deviceRemoved`, `closing`, `closed`; also on `Conversation` |
| `MemberChange`, the note | `kind` (`remove`, `makeAdmin`, `removeAdmin`, `leave`), `memberId`, `startedAt`, `step`, `epoch`, `leaveFollows`, `state` (`notConfirmed`, `stuck`, `done`, `notDone` with its reason, `unknown`) |
| `removeMember`, `setAdmin`, `leaveGroup`, `cancelLeave`, `forgetGroup` | The calls. The first two give a `MemberChange` |
| `changesNotDone`, `acknowledgeChange`, `departedChats` | What to show at a start, and the list of groups left |
| `GuestRooms::openRooms(groupId)`, `GuestRooms::endAllWithoutJoining(groupId)` | Steps 1 and 4 of a removal. The second gives the codes of the rooms whose `end` no relay took |
| `SystemEvent` | Gains `actorId` and `subjectId`, and the kinds `adminAdded` and `adminRemoved` |
| `MembersModel` | The screen's view model in every app; Android has one to build on |

The steps: (1) the list and the lines, (2) what a removed device shows, before anyone can be
removed, (3) admins, (4) reading the stored 4820 and 4821, on Android too, then removing, (5)
leaving. Linux first, whose `kannu_core` Windows shares, with Android beside it, then the iPhone and
the Mac, which first learn to read `LOCAL_GROUP_COPY_TERMINATED`. Claude.

The tests that show it. Claude:

- A relay test with three accounts over the loopback relay. Alice makes a group with Bob and Carol.
  Bob asks Marmot to remove Carol and is refused. Alice makes Carol an admin, and Carol removes Bob.
  Alice and Carol have the same list and the line "Carol removed Bob." Bob's device says `removed`,
  reads the old messages, cannot send, and gets nothing sent after. Alice leaves, Carol then cannot,
  and Bob comes back by a new invitation.
- The same with the relay cut off by a forwarder that the test closes: nothing says "removed", and
  once it is open again the change settles by itself or shows as not done.
- Alice and Carol each change the group while cut off from each other: afterwards all lists are the
  same, and no line of a withdrawn change is left.
- Bob leaves while Alice, who has not got his request, changes the group: his chat says "Leaving
  this group" until both lists lack him, without a second press.
- A guest is out of the guest room at the `end`, and the device that sent it made no call engine.
  With two rooms open both end, also when Alice's app restarts between the 4820 and the removal.
- Over the fake service, in every app: each row of the tables above, a row that a member wrote and
  one that was withdrawn. The new screens get pictures in `view_shots.cpp` and `Shots.kt`.

## The voice room

Built for Mac and iPhone as the second slice. Every rule and row in this section: Claude,
2026-12-05, on Akira's decision of the same day that calls run device to device with no call
server. Android and Linux implement the same events and rules.

A group has one voice room. A device that joins it opens one direct WebRTC link to every other
device in it and sends its microphone over each. A device is in one room at a time.

### Events

Each event is a custom Marmot event in the group, sent with MarmotKit's `sendCustomEvent`: no
tags, and a JSON object as its content. The group encrypts it like a message, so every member's
device reads it, in the room or not, and nobody else does.

| Kind | Name | Sent | Fields |
| --- | --- | --- | --- |
| 4810 | join | when the device has entered the room, and again after a pause, see [Rules](#rules) | `v`, `session` |
| 4811 | leave | when the device leaves the room | `v`, `session` |
| 4812 | offer | to open a link to one device | `v`, `session`, `to`, `link`, `sdp` |
| 4813 | answer | once, by the device an offer names | `v`, `session`, `to`, `link`, `sdp` |

| Field | Value |
| --- | --- |
| `v` | 1. A device ignores an event with any other value |
| `session` | The sending device's name for this stay in the room: 16 lowercase hex digits from 8 random bytes, new at every join |
| `to` | The device the event is for: `{"account": "<its account's public key in hex>", "session": "<its session>"}` |
| `link` | The link's name: 16 lowercase hex digits, picked by the offering device. The answer repeats it |
| `sdp` | The WebRTC session description, complete: the device first waits for its network candidates, 2 seconds at most, so no candidate travels as an event of its own. 32768 bytes at most |

A join reads `{"session":"3f9a02c41be07d55","v":1}`.

The kinds are four numbers MarmotKit keeps for nothing of its own: `sendCustomEvent` refuses a
kind it reserves, and the relay test sent all four. The table of kinds in the Nostr NIPs
repository lists none of them [14]. The events carry no tags, so nothing in them can pass for a
mention.

### Rules

A device in a room is the pair of its account and its session. The account is the event's sender
as MarmotKit reports it. The session is the device's own claim.

What a device ignores:

- an event it cannot parse, and an event of its own account under a session it used itself. On the
  Mac and the iPhone an event with an account of more than 64 bytes in `to` does not parse, for the
  reason in [Events in the room](#events-in-the-room);
- an event whose sender is not a member of the group now. The device asks MarmotKit for the
  members when it joins, again when a sender is not among them, and again at every change of the
  group, when it closes its links to accounts that are members no longer. Removed itself, it ends
  its call. Found with three devices on 2026-12-23: Marmot tells of a change that another member
  made as a group event alone, `EPOCH_CHANGED`, `GROUP_STATE_CHANGED` or
  `COMMIT_ROLLED_BACK`, never as `GROUP_STATE_UPDATED`, which is for what the device did
  itself. `LOCAL_GROUP_COPY_TERMINATED` says that the device itself is out: its call ends there
  without asking for the members. So does a `GROUP_STATE_CHANGED` whose `change` is
  `group_disbanded`: an admin of another Marmot app ended the group for all, and its list still
  names who was in it. Marmot can say that again at the app's next start, which changes nothing. A
  list that cannot be read at any other change leaves the call as it is. Every app has this. No
  group was disbanded in a test of the Mac's;
- a join, an offer or an answer whose sender's timestamp is more than 60 seconds from its own
  clock, earlier or later. A device that comes online hours later starts nothing from what it
  missed, and two devices whose clocks differ by more than that cannot call each other;
- a join, an offer or an answer of a session whose leave it has already received, since relays
  keep no order.

What a device in the room does:

- Any other event of a device shows that the device is in the room. A device with no link to it
  opens one and sends an offer. So of two devices, the one already in the room offers to the one
  whose join it receives, and a join lost on the way is made up for by that device's next event.
- It answers an offer that names it in `to`, and no other.
- Two devices that join at the same moment both offer. Then the offer of the lower device stands:
  the higher one closes its own link and answers. Lower is the smaller account, compared as the
  bytes of its hex, and between two devices of one account the smaller session.
- An offer with a new `link` from a device replaces the link to it, unless the receiver's own
  offer to that device stands by the rule before: still unanswered, not failed, and the receiver
  the lower of the two.
- It takes an answer only from the device its offer named, carrying that offer's `link`, and only
  while the offer is unanswered.
- At a leave it closes the link to that device.
- A link that has not connected 30 seconds after it was opened has failed, and so has one WebRTC
  gives up on. Since 2026-12-23, Claude's: a device closes its end of a failed link, which stays
  failed whatever WebRTC still says of it. Every app does, and Windows shares Linux's code. A
  failed link is shown and not tried again, unless its device says its join again, see the next
  rule. Leaving and joining anew, as a new session, makes every device offer again.
- Since 2026-12-23, Claude's reading, in the Mac build, on Android and on Linux, whose library
  Windows shares: a device sends its join again, under the session it has, when its app runs again
  after it did not run for more than 60 seconds, the time an event stays fresh. The others' links to
  it have failed, and of what they sent meanwhile it acts only on the last 60 seconds. It sends the
  join when it has no link or when one of its links lives no more, also when another one lives, such
  as one to a device that joined at the end of the pause. While every link lives it sends nothing. A
  link lives while it is connected or is being opened for the first time; one that was connected and
  lost its packets does not. After such a pause the device looks for 60 seconds, since WebRTC
  notices only after a while that a link is dead, and sends the join once in that time. A join that
  MarmotKit refuses with an error is tried again within the same 60 seconds. Any other answer counts
  as sent, as at the first join, also when the event has not gone out yet, see what MarmotKit
  answers under [Open](#open).
- Since 2026-12-23, Claude's reading, in the Mac build, on Android and on Linux: a device in the
  room that takes a second join of a session it knows does nothing while its link to that device
  lives. With no link it opens one and offers, as at any event. A link that lives no more it closes,
  opens a new one and offers. The 60 seconds and the leave hold as for a first join: one that is too
  old, or whose session has left, is ignored. Outside the room a second join is recorded like a
  first one: it adds the device if it is not on the record, and changes nothing if it is.

One account in the room on two devices is two devices like any other two: they link to each
other and to everyone else, and each shows the other as its own account on another device.

Join is off in a chat this account cannot write to, where the conversation's `canSend` is false:
taken out of the group, on its way out of it or not in it yet. So are making a guest room there and
sharing a location with it, since each begins with an event in the group. Found on 2026-12-23: after
a removal Send was off and Join was not, and a press ended in an error. Claude. Built on
2026-12-23 for Join on Android, which has no guest rooms, for Join and making a guest room on Linux
and Windows, and for both of these and joining a guest room on the Mac and the iPhone. Joining a
guest room sends the group nothing, so Linux and Windows leave it on. The Mac and the iPhone turn it
off all the same, since a host is a device of a member.
`canSend` is false too right after a chat is opened, until Marmot has loaded the group, read in its
code. So the text field stays on then, or nobody could type at once.

A device outside the room keeps the same record of who joined and left, for the events that
arrive while the app runs. It is a hint: a device that dropped out without a leave stays on it.

A join costs one event, then an offer and an answer for each device already in the room. A leave
costs one.

Each link carries one audio stream each way, and since 2026-12-08 a video section for a screen,
see [Screen sharing](#screen-sharing). Mute stops the sound, not the link. On Linux and Windows a
muted device sends nothing and its microphone is closed until the person unmutes. On the other
devices it sends silence and keeps the microphone open. On 2026-12-23, on the CachyOS desktop at a
load of 32 to 40, the first packet went out 47 to 119 milliseconds after the unmute, 30 times over a
private PipeWire with made-up devices. Not run on Windows, which shares the code.

A device takes one audio section of a link and no announced streams, so that silencing the link
silences all it sends. Since 2026-12-23 it refuses a description with more than one audio section,
and takes the `a=ssrc` and `a=ssrc-group` lines out of the audio section before it gives the
description to WebRTC. With them left in, WebRTC holds a track's switch for the announced streams
alone: in a test on Linux a program that announced one number and sent under another was heard on a
link that was silenced. The sender of such a description is a guest's own program, or a changed app.
Every app and the guests' page do both, and Windows shares Linux's code.

### What is authenticated

- The account behind every event. MarmotKit reports the sender from the MLS credential that
  OpenMLS verified for the message (`member_id_of_processed_message` in
  `crates/cgka-engine/src/identity.rs` at the 0.21.0 tag), and the device checks that account
  against the group's members.
- The certificate at the other end of a link. A session description carries the fingerprint of
  the certificate its device made for the link, and WebRTC completes a link only with the holder
  of that certificate's key. The description arrives in an authenticated event, so a link ends at
  a device that holds a member's key, and the room lists that member for it. Tested: with one
  digit of the fingerprint changed, in the answer or in the offer, the deceived device's link
  fails and neither device receives audio.
- So nobody outside the group can open, read or alter a link, a relay included, and no member
  can pose as another or listen without being listed.

What is not authenticated:

- Which device of an account sent an event. MarmotKit names the account only: its received
  message has a `sender` and no device, and its README lists members as accounts with a count of
  devices [2]. Any device that holds the account's key in the group can join as that account,
  under any session.
- The timestamp. It is the sender's own clock, so a member can make an old event of theirs look
  fresh, which gains them nothing a new event would not.
- Who is in the room, for a device outside it: the hint above.

What every member of the group learns, in the room or not: who joins and leaves and when, and the
network addresses in each description, which are the device's addresses on its own network and,
through the STUN server, the address its router shows the internet.

Not checked: whether MarmotKit compares the public key written inside an event with the MLS
sender; which DTLS version and ciphers the WebRTC build negotiates; what a relay can tell a
call's events from a chat's by, such as their size and timing.

### The Mac and iPhone build

| Part | Decision | Why |
| --- | --- | --- |
| WebRTC build | `livekit/webrtc-xcframework` 150.7871.10 [5], a binary target of `KannuCore` pinned by the checksum of its archive | See below |
| Where WebRTC is used | One file, `Calls/WebRTCCallEngine.swift`, behind the protocol `CallEngine`. The room's rules are in `VoiceRoomModel` | The rules are tested against a fake engine, and another WebRTC build replaces one file |
| Candidates | Only UDP. A description goes out when candidate gathering is done, or after 2 seconds with those found | One offer and one answer per pair. Where the STUN server does not answer, a description probably waits the whole 2 seconds: not measured |
| STUN server | `stun:stun.cloudflare.com:3478`, in `KannuConfiguration.defaultStunServers` | Two devices behind different routers can try to reach each other. Akira picked Cloudflare's on 2026-12-17, over Google's, none, or one of Kannu's own, see below |
| Session | A new random one at every join, never stored. A join sent again after a pause keeps it | MarmotKit names no device, and an event for an earlier stay in the room finds nobody |
| Where the room lives | One `VoiceRoomModel` for the account, beside the chat list | A call goes on while another chat is open, and on the iPhone while the chat list is |
| A join under way | Since 2026-12-23 leaving, or entering a guest room, ends it: the join looks after each wait whether it is still the newest tap, and stops if not. The engine starts and stops in the order asked, through `EngineSwitch`, and `leave()` returns once the engine is stopped | The last tap wins, however late a relay, the member list or the answer about the microphone is |
| A pause | Since 2026-12-23 `PauseWatch` reads the clock every 5 seconds while the device is in a room. More than 60 seconds between two looks is a pause, whatever caused it, so also a Mac that slept | No news from the system is needed, and none has to be trusted to arrive |
| Mute | Since 2026-12-23 through `EngineSwitch` too, after the mute asked for before it | Two quick taps could reach the engine in the other order, and leave the microphone on with the app showing it off |
| When the window closes | Since 2026-12-23 the leave runs in a task of its own, so the 4811 goes out | See the guest rooms' row [When the view goes away](#the-mac-and-iphone-build-2) |
| A failed link | Since 2026-12-23 the model closes the engine's link when it fails, for whatever reason, takes the device's screen off show and ignores what the engine still says of that link | The rule on a failed link |
| Join | Since 2026-12-23 off while `ConversationModel.canJoinRoom` is false, with the guest room's Join and Make. A question that is up closes then, and its button does nothing | The rule on `canSend` |
| A change of the group | Since 2026-12-23 `Mapping` passes on what another member changed as `stateChanged`, and `localGroupCopyTerminated` and the change `group_disbanded` as `ended`. A join that waits for the member list reads it again when the group changed meanwhile | The rule on members. The list read before a change may still hold a member who is out |
| A description from another device | Since 2026-12-23 `WebRTCCallEngine.received` checks and cleans it before WebRTC gets it, for the voice room and guest rooms alike. A second audio section makes the link fail | The rule on one audio stream |
| Microphone | Asked for at the first join. Refused, the device does not join and says why. Since 2026-12-23 that alert has a button beside OK: on the iPhone it opens the app's page in Settings, through `UIApplication.openSettingsURLString`, and on the Mac it opens System Settings, whose way to the switch the text names: Privacy & Security, Microphone | Nobody sits in a room unheard without knowing. Claude found no address of the Mac's microphone page in Apple's documentation: the one `x-apple.systempreferences` address in the macOS 27.3 SDK, in EndpointSecurity's `ESClient.h`, opens the page for full disk access |
| iPhone audio | Play and record, voice chat mode, the speaker unless a headset is connected, Bluetooth hands-free allowed. Background mode `audio`, so a call goes on with the screen locked | Claude's judgement: a room people drop into is used hands-free. Not run on an iPhone |
| Mac sandbox | Entitlements for audio input and, beside outgoing connections, for incoming ones | A link receives the other device's packets on a port it opened, and the sandbox profile allows packets in only with `network.server` (`network-server` in `/System/Library/Sandbox/Profiles/appsandbox-common.sb`). Not checked on a signed build whether a link connects without it |
| Local network | A usage text for the local network on both platforms | Two devices at home link over the local network, which the iPhone lets an app use only after asking. From Apple's documentation of `NSLocalNetworkUsageDescription` as remembered, not read today |
| Permission texts | In `InfoPlist.xcstrings`, with the same English in `project.yml` | Finnish is added to the catalog like every other text |

Why LiveKit's build of WebRTC and not `stasel/WebRTC` [12], both read on 2026-12-05:

| | `livekit/webrtc-xcframework` | `stasel/WebRTC` |
| --- | --- | --- |
| Newest release | 150.7871.10 of 2026-12-04, one a week before it | 158.0.0 of 2026-11-18, two in the month before it |
| Source | `webrtc-sdk/webrtc`, WebRTC with LiveKit's changes | Google's WebRTC, by its README with no changes |
| Licence | Repository MIT, the framework WebRTC's BSD | Build scripts BSD, the framework WebRTC's BSD |
| Platforms | iOS 13, macOS 10.15, device and simulator, Apple silicon and Intel | iOS 15, macOS 12, the same slices |
| Download | 687 MB, most of it debug symbols for eight platforms. The Mac framework is 29 MB, the iPhone one 12 MB | 46 MB |

LiveKit's was chosen for its audio. Its audio module runs on AVAudioEngine and has a mode with
no audio device at all, `setManualRenderingMode`, so the tests here send real audio packets
between two engines without touching the microphone. The same fork is published for Android [6],
so both platforms can run one WebRTC. Against it: the download, which SwiftPM and Xcode each
fetch and unpack to 2.1 GB, more code than Google's own in the call path, and class names with
the prefix `LKRTC`. Not tried: `stasel/WebRTC` itself, whose factory takes an audio device an app
writes.

What the STUN server learns: the address and port a device's router shows the internet, each time
the device opens a link, and so when it joins a room and about how many devices are there.
Nothing of the group, the accounts or the call. That is how WebRTC gathers candidates as Claude
knows it; the tests ask no STUN server, so it is not measured. Cloudflare's documentation lists
the address among its service addresses [13]. The page prices the relay beside it and states no
price and no terms for STUN alone. Not checked: whether an app may use it without a Cloudflare
account.

Why not the relay, or a STUN server on the Pi beside it, as Claude found on 2026-12-17:

- The relay cannot answer for STUN. A call runs over UDP, and a router gives each UDP socket its
  own outside port [54]. The relay sees only the device's WebSocket, a TCP connection from
  another socket, so it knows the device's address but not the port a call comes in on.
- A STUN server on the Pi would carry the load. Each link asks again every 10 seconds for the
  whole call, and stops after 2 minutes only on 2G, 3G or a mobile network of unknown kind
  [55][56]. A call of 10 devices asks 9 times a second, and each answer is 60 bytes with its
  headers, as coturn 4.19.2 in Docker and Cloudflare's server both answered: 4.3 kbit/s. coturn
  answered 627,709 a second on a desktop Intel 8700K [57]; a Pi 5 is not measured.
- What stops it: Funnel carries only TLS over TCP, on ports 443, 8443 and 10000 [34]. The home
  router would forward a UDP port to the Pi, and the home connection's address, which Funnel
  keeps hidden, would be in every app's settings.

### What the tests showed

On 2026-12-05, on the Mac. The engines in every test ran without an audio device and offered
loopback addresses only.

- Two engines in one process linked, and each had sent and received 21 audio packets, 0.6
  seconds after the test began. The offer was 1341 bytes with 2 candidates, the answer about
  1300. The Mac's default microphone was not running before or during, by CoreAudio's
  `kAudioDevicePropertyDeviceIsRunningSomewhere`. The same test passes on the iPhone simulator.
- Three devices that joined in the same moment, each with the room's model over a real engine and
  the group a table in memory, all linked to both others, six runs out of six.
- Over `relay.primal.net`, two new accounts in one process: Bob's device saw Alice join, both
  devices reported the link connected within a second of Bob's join, audio packets arrived at
  both, and Alice's device dropped the link when Bob left. The whole test took 9.5 seconds.
  MarmotKit did not hand a device its own join back.

On 2026-12-07, between the signed Mac app in its sandbox and the app on the iPhone XR, each on
its own account, in a group the Mac created and invited the iPhone to:

- With the Mac in the room, the iPhone joined. The Mac got the join and sent its offer within a
  second, the iPhone answered in the same second, and both reported the link connected two
  seconds after the join, by the debug log of both apps.
- Akira spoke into each device and heard it on the other: "Yes, both ways".
- Before that, in the first run of the iPhone app after it accepted the invitation, nothing the
  iPhone sent in the room reached the Mac, while the iPhone showed the Mac in the room. Both
  apps were then reinstalled with the debug log, which restarted them, and the next join
  linked. The cause is open, see [Open](#open).
- Three tries to make that happen again, none did. The iPhone app was installed afresh, its key
  made with its button, the Mac invited it to a new group and the iPhone joined the room right
  after accepting: the Mac got the join in the same second, and the link connected a second
  after the Mac joined. A simulator's new account sent a chat message right after accepting an
  invitation, once to the first group the Mac app created in a run and once to the second: both
  arrived at once.
- Over `relay.primal.net`, MarmotKit answered `published` to every voice room event of the
  relay test, each on the one relay, and the group stayed at epoch 1 from the invitation to
  the leave.

On 2026-12-08, between the same two apps in the group "Hunt", from 17:20 to 17:32, no link formed:

- MarmotKit answered every join, offer and leave of both devices with `completionUnknown,
  published 0`, 13 to 14 seconds after the event's timestamp. The day before it answered
  `published`.
- The events still arrived, 39 to 43 seconds after their timestamp, where they took under a
  second the day before. One leave arrived after 176 seconds.
- The iPhone's join reached the Mac 41 seconds old, inside the 60 seconds, so the Mac opened a
  link and sent its offer. The offer reached the iPhone 43 seconds old, 13 seconds after the
  Mac's link had failed at its 30 seconds. With the rules as they are, a relay that delivers
  after 40 seconds lets no link form.
- Between 17:32 and 17:36 the relay answered a plain read, a `REQ`, in 0.24 seconds, while the
  relay test's new account failed twice with "publish failed: send event timed out" after 13
  seconds. The same test published its account to `nos.lol` in those minutes. The Mac was on
  the home network with no VPN.

Not checked: whether `relay.primal.net` took events that slowly from everyone or only from this
address, which the relay tests of the same day had sent new accounts from, and which network
the iPhone was on.

On 2026-12-10, over `relay.primal.net`:

- Both relay tests passed on the Mac at 08:07, in 9 seconds, so the slow answers of 2026-12-08
  were gone.
- At 08:21 the signed Mac app, on its normal account, found the iPhone's join, 18 seconds old,
  in a group's voice room and joined it twice, 41 seconds apart. MarmotKit answered
  `published` to the first join. The iPhone sent no offer in the 39 and 40 seconds the Mac
  waited, so no link formed and nothing was shared. The iPhone's log could not be fetched, and two
  minutes later the Mac listed the phone as unavailable. Akira had been asked to keep the
  phone unlocked on the chat.
- The phone's log, fetched later, has no line between its own join at 08:21:05 and 08:25:32,
  when it left and joined again without having been started anew. Two seconds later it took
  the Mac's two joins, 222 and 181 seconds old, and dropped them as too old. So the app ran no
  code in between. That iOS had paused it with the phone locked is a reading of the log, not
  tested: a room joined alone on a phone that is then locked on purpose settles it.
- At 08:25:51 the Mac joined that room again. The phone's offer of 4380 bytes came within a
  second, the Mac answered with 3816 bytes, and both ends were connected by 08:25:53.
  [Screen sharing](#screen-sharing) has the share that followed.

On 2026-12-23, on the M5 Mac, against the fake engine and the fake chat service, for the join after
a pause and a join that is left:

- With the test's clock moved on 61 seconds a device alone in the room sent its join a second time,
  once and under the same session, and with 60 seconds it sent none. It sent none while both of two
  links were connected, and one as soon as the first of them was lost. With one link from before the
  pause and one to a device that joined at its end, it sent one when the older link failed, and the
  newer link stayed. A join the service refused with an error was sent when the service took events
  again, with no fault shown.
- At a second join a device with a failed link, or one that had lost its packets, closed it and
  offered anew. One with a link that was connected or being opened did nothing.
- A small program with `PauseWatch` in it, stopped for 65 seconds with `SIGSTOP`, asked for the
  join 0.01 seconds after it ran on. Stopped for 30 seconds it asked for nothing.
- A room left while its join waited for the member list, the microphone or the relay stayed left,
  with the engine off and no fault shown.
- [Guest rooms](#what-the-tests-showed-2) has the tests of both rooms together, the counts and the
  builds.

Later on 2026-12-23, on the M5 Mac, for a member who is taken out of the group, mute, the closing
window and one audio stream:

- Three new accounts on a Docker test relay, in one group and its voice room, every device linked to
  both others over real engines without an audio device. The first removed the second through
  MarmotKit's own call. Within 2 seconds, in each of 3 runs, the third device had dropped the
  removed one, and the removed device had ended its call with no link left. The link between the two
  that stayed was still connected. The third device got no 4811. With `Mapping` made to drop another
  member's change again, the third device kept the removed one and the test failed.
- Against the fakes: at `ended` a device in the room, or with a join under way that waited for the
  member list, the microphone or the relay, was out of it with its engine off, sent no 4811 and
  showed no fault, though the member list could no longer be read. Another group's `ended` changed
  nothing, and neither did a change after which the list could not be read. Marmot's change
  `group_disbanded` was read as `ended`; no group was disbanded.
- A link the engine reported failed was closed once, its screen went off show, and a later
  `connected` for it changed nothing.
- With the engine slow to take the first of two mutes, it ended up as the second said. A device
  whose observing task was cancelled sent its 4811.
- Real engines refused an offer and an answer with two audio sections. The offer left no link open,
  and the same link then took the answer as it was made.
- The counts and the builds are with [the guest rooms](#what-the-tests-showed-2).

Not shown, since only a real phone can: whether and when iOS pauses the app in a room, what WebRTC
reports about its links after that and how soon, a second join between two devices over a relay, and
the page the alert's button opens. Nor did anyone see the alert or press its button on the Mac.

Not tested: the STUN server, two devices on different networks, a phone on mobile data, more
than two devices with sound, and a call while the iPhone app is in the background. Not checked:
which network each device was on in the test of 2026-12-07, and which addresses the link used.

### Not built

- A second try for a failed link other than after a pause, and a new path when a device changes
  network. The person leaves and joins again.
- A leave when the iPhone app is ended or a device loses its network: the others see the link fail.
  The Mac app sends one when it quits, since 2026-12-23, see [The chat](#the-chat).
- Removing a member. The apps act on a removal, and no Kannu app can make one yet.
- Ringing, notifications and CallKit.
- Who is speaking, who is muted, and a choice of microphone and speaker.
- The relay for pairs of networks that cannot connect directly.

## Screen sharing

Built for Mac and iPhone on 2026-12-08: the Mac shares, both show a shared screen. Built for
Linux on 2026-12-13: it shares and shows, see [Screen sharing on Linux](#screen-sharing-on-linux).
Every rule and row in this section: Claude, 2026-12-08, apart from those that name another day.
Android and Windows implement the same rules.

A device in a voice room can show its screen to the other devices there. The pictures travel on
the room's links, so they are encrypted and authenticated as the sound is. No event announces a
share, and a device outside the room does not learn of one.

### On a link

- Every offer has one video section beside its audio section, open in both directions, from the
  start. A device that shares nothing sends nothing on it. The answer keeps the section open
  both ways.
- To share, a device puts its screen's video track on that section of every link it has, and of
  every link it opens or answers while it shares. To stop, it takes the track off. Neither needs
  a new offer or answer.
- While it shares, a device sends at least one picture a second, also of a screen that stands
  still.
- A device takes a link's screen as on from the first picture that arrives on the link, and as
  off when none has arrived for 3 seconds or the link closes.
- A link whose offer has no video section carries no screen. No build has been released, so no
  such offer exists outside this repository's history.
- A device that can neither share nor show a screen yet, as the Linux app could not from
  2026-12-10 to 2026-12-13, keeps the section all the same: it offers it and answers it open both
  ways, with the list [Which format goes which way](#which-format-goes-which-way) gives it, sends
  nothing on it, and shows nothing that arrives on it.
  Claude, 2026-12-10: so every offer still has the section, as the first rule says, the
  Mac's link to such a device stays a link like any other, and the device shows a share as soon
  as it can draw one, with no change to what it sends. The cost: a device that shares sends its
  pictures to one that drops them.
- The video format is the sharer's pick among those the watcher shows, VP8 by default since
  2026-12-23, see [Which format goes which way](#which-format-goes-which-way).
- Any number of devices in a room can share at once. Which screen a device shows is its own
  choice.

Why pictures and no event say that a share is on: a device that joins a room later, or whose
link opens late, sees the share from its first picture, with nothing told again, and a share
leaves nothing in the members' message databases, where every custom event is kept, see
[Open](#open). The cost: a share's end shows up to 3 seconds late, and a device outside the room
cannot show that someone shares.

A device that shares encodes its screen once for every device it has a link to, as
[Decisions](#decisions) says of the call's size.

### Which format goes which way

Claude, 2026-12-23. Not built yet. The apps of that day keep rules 1 to 3 as they are: Linux,
Windows and Android list VP8 alone, the Mac and the iPhone H.264 and then VP8, and each can decode
what it lists. A Linux app built before that day lists H.264 first, unmarked, and can draw it.

A graphics card can make a format that its own device cannot show, such as H.264 on Linux. The one
video section stays, open both ways, and each device says in its own offer or answer what it shows:

1. **VP8 is in every list, first and never marked**, also on a device that draws no screen yet. Only
   a Mac and an iPhone put H.264 before it. A sharer that picks nothing sends the first format of
   the watcher's list that it can encode. The Apple library cannot pick for each watcher, and this
   order alone has it send H.264 between a Mac and an iPhone and VP8 to everyone else.
2. **After it, every other format the device can send or show**, one of the two being enough.
   - It can show a format once a device of its kind has drawn 1920 by 1080 at 30 pictures a second
     in it. AV1, which every library decodes in software, has not been measured so on any platform.
   - It can send a card's format once the card has passed a check as the app starts, off the
     interface thread: the driver's libraries load, an encoder opens and encodes one picture. The
     format is then listed whether the card is chosen or not, since a list holds as long as its
     link.
   - H.264 is listed in its Constrained Baseline profile with packetization mode 1 and
     `level-asymmetry-allowed=1`, on a Mac and an iPhone after the Constrained High they have today.
     Android and Windows list it without the mark only when the device's decoder takes level 5.1 or
     higher, and name that level. It covers the largest share, 1920 by 1920 at 60 pictures a second.
     The level 3.1 that WebRTC names for every Android device ends at 1280 by 720.
3. **The mark.** A format the device lists and cannot show carries `x-kannu-shown=0` in its `a=fmtp`
   line. Without the mark the device can decode it, and shows it once it draws screens at all. An
   app takes the mark off in the build that can show the format, never before. An example:

   ```text
   a=fmtp:98 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e02a;x-kannu-shown=0
   ```

4. **The sharer picks for each watcher**, on Linux and Windows. With the card chosen, it sends the
   card's format, AV1 or on an older card H.264, to a watcher that lists it unmarked, and VP8 to
   everyone else. It compares the name and, for H.264, the profile and the packetization mode, never
   the level, since each side names its own. It names its pick to WebRTC in one step with the
   quality's limits, VP8 too, since a Mac's list would otherwise choose H.264. It does so once the
   link's answer is in place, before the share goes on the link, and again when a share starts or
   the quality or the card changes, with no event and no new offer. If WebRTC refuses the pick, the
   limits are refused with it, so the app then sets VP8 with the limits.
5. **When the card's encoder breaks**, the app names VP8 and the lighter quality in one step, on
   every link. The card then counts as not chosen, also on a link opened later, until the next share
   starts or the person chooses the card again. After a VP8 encoder that breaks, the share comes off
   that link. The app tells the sharer of each once. It does all this itself, on Linux and Windows,
   because WebRTC's own way takes another format of the list and does not know the mark.
6. **A picture in a marked format is a fault of the app that sent it.** The watcher's screen stays
   off, as with no share, and its app writes a line in its log.

An app that encodes and shows VP8 alone keeps every rule by listing VP8 alone.

**Why not two one-way sections**, my screen and your screen, which this file asked for until
2026-12-23. In them WebRTC itself refuses a format the watcher does not list. But no order of the
two works both ways with an app of today. Three ways around that, none of them run:

- A field in the events that says which offers an app takes, and two kinds of offer.
- Today's section first and one-way sections for a card's formats after it. Every offer grows, and
  each app has to find the screen among several sections.
- A new offer under a new `link` once an answer shows an old app. That link opens later.

With one section no app has to know how old another is, and the Mac, the iPhone and the guests' page
change nothing. The price is that Kannu's own code keeps a format from a device that cannot show it,
and that a program without these rules takes a marked format for one that is shown. With VP8 first
it sends that format only once its VP8 encoder has broken. A Mac does so too, and its watcher then
sees nothing, as with VP8 alone, where WebRTC has nothing else to take. For H.264 the standard has a
receiver ignore a parameter it does not know
([RFC 6184](https://www.rfc-editor.org/rfc/rfc6184#section-8.2), section 8.2).

Run on 2026-12-23 with a changed copy of the Linux engine, over loopback, a picture of 640 by 360
and silent sound, two devices at a time. Software encoders stood in for the cards, and the Mac and
the Android device were their lists of formats in the Linux library:

- 20 links: a card with H.264, one with AV1, a Mac, an Android device, and the Linux library of that
  day unchanged, most pairs with each side offering once. All 40 shares were drawn, each of their
  100 pictures too. The Mac and Android got H.264 from the card, Linux got VP8, or AV1 where it
  listed it, and the Mac sent VP8 to all but a Mac.
- 8 links with the Linux app of 16 December, which lists H.264 first. All 16 shares were drawn.
- A sharer made to ignore the mark sent 100 pictures and none was drawn. The sound went on.
- A card that broke during a share, 10 times, to the Mac's and Android's lists. The quality was then
  changed twice and a second watcher joined. The card's encoder was not made again, the limits were
  the new ones, and every picture after the change to VP8 was drawn. The watcher's picture stood
  still for 0.1 seconds with a card that failed at once and for 2.1 with one that hung for a second
  a picture. Where the broken card still counted as chosen, the hanging one was tried again at every
  change: the picture stood still for 6 seconds and the screen went off.
- A VP8 encoder that broke: the share came off the link and the sound went on.
- A share that ran before the offer, its quality changed before the answer: every picture was drawn.
- The card was chosen and dropped during a share, and every picture was drawn.
- An offer grew from 2.9 to 3.2 kB with H.264 and to 3.5 kB with AV1 too.

Not run: a Mac, an iPhone, an Android device, Windows, a card itself, a picture larger than 640 by
360. The rules rest on three things WebRTC m150 does and, in what was read of it, promises nowhere:
it keeps a parameter it does not know, it takes a listed format that has no decoder, and it lets the
encoders listed differ from those there are. Each gets a test, which a new WebRTC has to pass.

### Video format and quality

Akira's words are under [Decisions](#decisions). What follows is Claude's reading of them,
2026-12-23. The Linux and the Windows app send VP8 alone since that day, and the Linux app has the
three qualities. The rest is not built yet:

- **VP8 is what every app can send and show**, so any two devices agree on it. The Linux and Windows
  apps drop their H.264, which OpenH264 encoded and FFmpeg decoded, and with it the question of a
  patent licence for a release to others.
- **Between a Mac and an iPhone** H.264 stays, and everyone else gets VP8 from them. Akira,
  2026-12-23: "i presume they should a codec apple gpu uses the best". Every Apple chip from the A12
  and the M1 on encodes and decodes H.264 and HEVC in its media engine, and Apple's pages list no
  encoder for VP8 or AV1. Claude chose H.264 of the two: the pinned WebRTC does not offer HEVC
  between two devices by itself, its HEVC encoder starts at a thousandth of the asked bitrate, and
  no measurement of what HEVC would save in a live share at 1920 by 1080 was found.
- **The person who shares picks the quality**, and can change it while sharing. Normal is what
  Kannu sends today. Lighter sends a smaller picture, for a game or a slow computer. Higher sends a
  larger or smoother picture and costs the computer more. The sizes, picture rates and bitrates of
  the three come from measurements.
- **Encoding on the graphics card** is a choice of its own, offered only where the computer has an
  encoder Kannu can use. An NVIDIA or AMD card has no format of its own: it encodes H.264, HEVC or
  AV1 in hardware, never VP8. Kannu sends AV1 from a card that encodes it and H.264 from an older
  one, see [Encoding on the graphics card](#encoding-on-the-graphics-card). A watcher that cannot
  show it gets VP8.

Why the lighter choice and the graphics card matter: every watching device costs one more encoding.
Measured on 2026-12-23 on the CachyOS desktop, while other work held it at a load of 18 to 53, for a
generated picture of 1920 by 1080 at 30 pictures a second with sharpness first. "Shared" is one
encoding for every watcher, see below:

| Watchers | An encoder each: a processor core | Pictures a second | Shared: a processor core | Pictures a second |
| --- | --- | --- | --- | --- |
| 1 | 54 % | 26 | 49 % | 24 |
| 3 | 137 % | 22 | 63 % | 25 |
| 5 | 167 % | 15 | 64 % | 21 |

On Linux and Windows the VP8 encoder is told of two processor cores at most, from which WebRTC sets
its number of threads. With all twelve cores of that desktop named and a load of 20 to 60 from other
work, one watcher got 2 to 24 pictures a second at 1920 by 1080, with four named 17 to 30, and with
two 26 to 30, on 2026-12-23. Not measured on an idle computer.

Two settings of WebRTC keep a share going on Linux and Windows, both Claude's, 2026-12-23. The app
for the Mac and the iPhone has both since that day, and what they did on a Mac is under
[What the tests showed](#what-the-tests-showed-1). The figures here were measured that day on the same
busy desktop, over loopback, with a generated picture of 1920 by 1080:

- **A busy computer sends no fewer pictures of sharp text.** WebRTC would send a fraction of them
  once the encoder is busy. Told to keep both the rate and the size, one watcher got 27 to 30
  pictures a second in place of 14 to 16 in three runs, and three watchers 18 to 21 in place of 13
  to 14, for up to about half more of the processor. With movement first WebRTC keeps its own way, a
  smaller picture, which was smoother there: 28 pictures a second against 23.
- **A poor connection costs the picture and not the voice.** WebRTC sends whatever would wait for
  more than 2 seconds faster than it measured the connection to carry, which its setting
  `WebRTC-Pacer-DrainQueue` turns off. A page that was scrolled and then rested, at 400 kbit/s, took
  13 to 35 percent of the voice's packets with it and showed nothing for 13 to 37 seconds. Without
  that burst 0.2 percent were lost at most, and the longest time with no picture was 3 to 4 seconds.
  The price is delay, up to 6 seconds for the picture in one case. Nothing tells when a new WebRTC
  drops the setting, no test either.

At about 400 kbit/s and below, a whole page at rest still arrives as single pictures, one every 2
to 3 seconds. Not tried: whether a watcher's app then turns the screen off now and then by the rule
of 3 seconds, a real network, several watchers on one, and the same setting on an iPhone or an
Android device.

One encoding shared by every watcher works in WebRTC m150: the app's factory hands out stand-ins
around a single real encoder, with a second, smaller one for a watcher on a slow connection. It was
built and measured on 2026-12-23 and is not in the app, Claude's choice: with the two cores above,
three watchers do without it, it ties them together, so that one on a poor connection lowers the
others, and it spares no upload. It is taken up for rooms of five or more, or with encoding on the
graphics card.

### Encoding on the graphics card

Researched on 2026-12-23 from the makers' and WebRTC's own pages and code, each answer read again by
a second agent. Nothing here is in the app yet, and the plan is Claude's.

| Card | H.264 | HEVC | AV1 |
|---|---|---|---|
| NVIDIA RTX 3060 | yes | yes | no |
| NVIDIA RTX 40 and 50 series | yes | yes | yes |
| AMD RX 6000 series, apart from the RX 6300 to 6500 | yes | yes | no |
| AMD RX 7000 and 9000 series, the RX 9070 XT among them | yes | yes | yes |

- **H.264** is the one format every card with an encoder has. Apple's and Android's devices decode
  it in hardware and Windows through Media Foundation. The one H.264 decoder in the Linux library is
  FFmpeg's, under the LGPL, which [Rules](../CLAUDE.md#rules) leave out, so a Linux watcher gets VP8.
  It is patented: the makers' licences grant no patents, and Via LA's list charges $0.00 for the
  first 100,000 units a year [the list](https://www.via-la.com/licensing-programs/avc-h-264/). What
  that asks of a free app given to others is settled before a release that has it.
- **AV1** is Akira's choice of 2026-12-23. It needs no fee by its alliance's licence, and every
  platform's library already decodes it in software. Another patent pool, Sisvel's, claims fees for
  devices that have it.
- **HEVC** is encoded by the RTX 3060 as fast as H.264, 232 pictures a second against 238 at 1920 by
  1080, but few could watch it: the Linux and Windows libraries have no decoder and Firefox has none
  in WebRTC. Its pool Access Advance says that software people download needs a licence in general.
- **An RTX 3060** therefore sends H.264, made by NVENC, NVIDIA's encoder in the card. Akira asked for
  NVENC there on 2026-12-23. Claude's reading, the same day: an older AMD card, which has no AV1
  either, sends H.264 too.
- **Who sees H.264**: a Mac and an iPhone with the app of today, and an Android device once its app
  lists it. Windows needs a decoder built on Media Foundation first. Linux gets VP8, which the
  sharer's processor encodes beside the card's picture, so a share to Linux watchers alone gains
  nothing from the card.
- **How two devices agree** on a card's format is under
  [Which format goes which way](#which-format-goes-which-way), in the one video section of today. In
  it WebRTC keeps only a format that is in both of a device's lists, what it encodes and what it
  decodes. So a device that can do one of the two names the format in both, with no encoder or no
  decoder behind the other entry. Two one-way video sections, which stood here as the first step
  until 2026-12-23, are not needed.
- **On an NVIDIA card** the encoder is NVENC, through the MIT headers of FFmpeg's `nv-codec-headers`
  13.0, which need driver 570 or newer, never NVIDIA's own sample classes, whose licence bars them
  from an open source app. **On an AMD card** it is VA-API on Linux and Media Foundation on Windows,
  which serves Intel's too.
- **When the card's encoder fails** during a share, the app goes back to VP8 at the lighter quality
  and says so in one line, and leaves the card alone until the next share or until the person
  chooses it again. All of it is the app's own code: WebRTC by itself drops the first format of the
  watcher's list, which for most watchers is VP8, and takes the next. An encoder that gives no
  picture for 1 second counts as failed: with 2 seconds the watcher's picture stood still for up to
  2.8, and a device turns a screen off after 3.
- NVIDIA allows 12 encodings at a time in one computer. On the RTX 3060 five at once ran at about 66
  pictures a second each, a test pattern at 1920 by 1080, on a busy machine.
- **A trial on the RTX 3060** on 2026-12-23, outside the app: a share of 1920 by 1080 at 30 pictures
  a second set to sharpness, over loopback, NVENC and the app's VP8 in turns, three runs each. The
  load average was 39 to 70 on 12 threads, and another program was encoding on the
  same card. When the card failed, the watcher's picture stood still for 0.3 to 0.6 seconds, and for
  1.5 to 2.0 when it hung. Not tried: a watcher that marks H.264, a driver under 570, Windows, and a
  Mac, an iPhone or an Android device as the watcher.

| Watchers | Pictures a second, card | VP8 | Sharer's share of one core, card | VP8 | Median delay, card | VP8 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 29.7 to 30.0 | 15.8 to 19.0 | 9 to 11 % | 39 to 44 % | 39 to 66 ms | 144 to 156 ms |
| 3 | 29.2 to 29.6 | 11.0 to 11.9 | 22 to 24 % | 81 to 86 % | 64 to 79 ms | 202 to 222 ms |
| 5 | 29.3 to 29.9 | 9.9 to 12.3 | 35 to 36 % | 118 to 146 % | 62 to 77 ms | 203 to 262 ms |

### The Mac and iPhone build

| Part | Decision | Why |
| --- | --- | --- |
| Who shares | The Mac. The iPhone watches only | Round one. Sharing an iPhone's screen is not built |
| What is shared | What the person picks in the system's own picker, `SCContentSharingPicker`: a display, an app or a window | Kannu never lists other apps' windows itself, and macOS shows in the menu bar that the screen is shared. Not checked: whether macOS also asks for the Screen Recording permission |
| Capture | ScreenCaptureKit, at most 30 pictures a second, the longer side at most 1920 pixels, the pointer shown | Claude's judgement, not measured |
| Still screen | ScreenCaptureKit sends no picture while nothing on the screen changes, so the app sends the last one again: every 100 milliseconds for 3 seconds after the newest picture, then every second | The rule above, and the first test below |
| Sending | At most 30 pictures a second, and every link, with a screen on it or not, starts from an assumed 1.5 Mbit/s where WebRTC's own start is 300 kbit/s | The first test below |
| Busy encoder | Since 2026-12-23 every link asks WebRTC to keep both the picture rate and the size, `maintainFramerateAndResolution`, as Linux does for sharp text | Claude's choice. The app has no choice between text and movement, and WebRTC treats its picture as a screen's: it keeps the size and would send fewer pictures. That this helps on a Mac is not shown, see the tests |
| Poor connection | Since 2026-12-23 `WebRTC-Pacer-DrainQueue` is off for the whole process, set before the first call engine makes its WebRTC factory | As on Linux: a page sent in a burst takes the voice's packets with it. Measured on the Mac, see the tests |
| Codec | H.264 offered first, VP8 second, each with the entries that resend and protect its packets. VP9, AV1 and H.265 are left out | Both devices encode and decode H.264 in hardware. VP8 is for a platform whose WebRTC has no H.264. Fewer codecs keep the session description small. [Which format goes which way](#which-format-goes-which-way) rests on this order and leaves it as it is |
| What the picker allows | One display, one app or one window. The whole display stays on offer: Akira, 2026-12-10, "Yes, keep it", when asked "Should the Mac's sharing picker keep offering the whole display?". Changing the content from the menu bar while sharing is switched off | A full-screen game or the whole desktop is shared as a display. The running capture is not moved to new content |
| Drawing | The call engine hands the decoded pictures on as pixel buffers, and a view of the app draws them with `AVSampleBufferDisplayLayer` | WebRTC stays in the one file that imports it |
| Which screen | The first sharing device in the room's list | Choosing between two shares is not built |
| iPhone | The app also turns to landscape, a tap on the screen fills the display with it, and the phone stays awake while it shows a screen | A Mac's screen is wide, and a watcher does not touch the phone |
| Tests | A source of generated pictures stands in for the screen | A test never captures the screen and never brings up the picker |

Not built: sharing from the iPhone, the sound of what is shared, choosing between two shares,
zooming into a screen, and a choice of sharpness against smoothness. A link that is replaced
while its screen is shown may stay black until the list of sharing devices changes.

### What the tests showed

On 2026-12-08, on the Mac, between two engines in one process that offered loopback addresses
only. Generated pictures stood in for the screen.

- With WebRTC's defaults and one still picture resent every second, 1 of 9 pictures arrived at
  the other engine, so its screen would have gone off after 3 seconds. With the three changes
  the table gives under Still screen and Sending, one picture of 1920 by 1080 pixels kept the
  other engine's screen on for 9 seconds. Why the others were dropped is not checked.
- A share started and stopped on a linked pair with no new offer or answer, and pictures of
  640 by 360 pixels arrived at that size. A link offered or answered while its device shared
  carried the pictures too.
- An offer with the video section is 3528 bytes and an answer 3366, where they were 1339 and
  1302 with sound alone. Over `relay.primal.net` the relay test passed with them, as events of
  3907 and 3739 bytes.
- A source that ended by itself ended the share, and an offer with no video section left its
  link without a screen.

On 2026-12-08, in the signed Mac app in its sandbox, in the room of the test the voice room's
section gives for that day:

- The share button brought up the system's picker. Akira picked, and the capture started 60
  milliseconds after Kannu asked for it, by the system log, so macOS put no permission question
  in between.
- No link formed in that test, so no picture left the Mac.

On 2026-12-10 the signed Mac app and the iPhone simulator's app joined a room on the test relay
and formed no link, for the reason [A test relay on the Mac](#a-test-relay-on-the-mac) gives, so
the share was not tried. In a second run the same day the two linked, and the Mac app shared
twice. The session pressed the app's buttons and the picker's through the Mac's accessibility
interface:

- Kannu's own window, 900 by 600 points, chosen with the picker's button for that window. Its
  picture was on the simulator 1.1 seconds after the share began, above the chat's messages,
  with the pointer in it, and the row of the Mac's account showed the sharing mark. The window
  did not change and its picture stayed on for the 29 seconds the share ran. A tap filled the
  simulator's display with it and hid the status bar, and a tap closed it. The screen went off
  within 4 seconds of the share's end.
- Before that, the whole display, 1470 by 956 points, for 63 seconds. Nobody chose it by a click
  the session sent: 8 seconds after the picker came up, while the session had only read it and
  moved the pointer, the picker closed with the display chosen. What chose it is not known,
  and the test below did not find it. The simulator's screen came on after 1.8 seconds, went
  off 3 seconds later and came on again 42 seconds after that, until the share was stopped. Why
  no picture arrived in those 42 seconds is not checked.

Sound was not checked in either run: the Mac's output was muted and nobody listened.

Later that day, at 09:20, a test for what had chosen the display: the Mac app on the test
relay, alone in the room, with the picker brought up once and left up for 85 seconds.

- Untouched for 33 seconds, with the pointer at rest over Kannu's window and Kannu in front,
  the picker stayed up and chose nothing.
- Return and Space chose nothing. Escape closed the picker, so a key does reach it.
- The pointer moved over Kannu's window, another app's window and the picker's own bar chose
  nothing. Over a window the picker showed its buttons for that window and its app.
- Not tried: a click anywhere, other keys, and a room with another device in it, which the run
  that chose the display had.

On 2026-12-10, from the signed Mac app to the iPhone XR, both on their normal accounts over
`relay.primal.net`, in the room the voice room's section gives for that day:

- The Mac shared Kannu's own window, 900 by 600 points. By the phone's log its screen came on
  in the same second, 08:26:01, stayed on for the 43 seconds the still window was shared and
  went off 3 seconds after the share was stopped.
- Akira saw the Mac's Kannu window on the phone: "Done, it showed", when asked whether it
  showed. The session read the phone's log, not its display. Which codec the two agreed on is
  not checked.

On 2026-12-23, on the Mac, between engines in one process over loopback, with generated pictures and
silent sound. The watcher was the app's own engine with its list of formats rewritten to that of the
Linux app, so no Linux program took part. The formats are those WebRTC's statistics name at both
ends:

- H.264 stands before VP8 in the Mac's offer and in its answer, also in the answer to an offer that
  lists VP8 first. An offer with VP8 alone is answered with VP8 alone and its rtx, red and ulpfec
  entries.
- A watcher that lists VP8 alone got VP8, and so did one that lists VP8 and then H.264, whichever
  side made the offer. Pictures arrived at their size, 640 by 360.
- Two watchers at once, one with VP8 alone and one with the Mac's own list, got VP8 and H.264.
- A VP8 encoder that fails during a share, brought about with a picture 16400 pixels wide, which VP8
  cannot hold and the app never captures: no picture left the Mac from then on, the watcher's screen
  went off, after 1 second here where the app waits 3, the sound went on, and the engine gave the
  app nothing to tell the person sharing. Once the pictures had their old size the screen came on
  again in VP8 by itself. To a watcher that lists H.264 too, WebRTC changed to H.264 and stayed with
  it. Not tried: an encoder that fails for good, that hangs, or that fails at a picture of ordinary
  size.
- The setting for a poor connection arrives: with 200 kbit/s allowed, the first 50,000 bytes of a
  page of 1920 by 1080 took 3.3 to 3.7 seconds, and 0.8 to 0.9 without it.
- What it does, one run each, through a program that let 400 kbit/s through each way and is not in
  the repository, for a page that was scrolled for 5 seconds and then rested. The Mac's load was 6
  to 8 from other work:

  | Format | Voice packets lost, before | With the setting | First picture, before | With the setting |
  | --- | --- | --- | --- | --- |
  | H.264 | 16.9 % | 0.2 % | 14.7 s | 8.2 s |
  | VP8 | 32.8 % | 0.3 % | 15.4 s | 8.3 s |

- The setting for a busy encoder reads back from the sender on a link the Mac offered and on one it
  answered. No gain from it was seen: a page of small changes, 1920 by 1080, went out in H.264 at 30
  pictures a second with and without it, and in VP8 at 12 to 19 with it and 12 to 15 without, three
  runs each at a load of 7 to 10. In the one run each way whose log was read, WebRTC counted no cut
  for a busy encoder, so the case the setting is for did not come up.

Not tested: a share stopped from the menu bar, landscape, the iPhone staying awake, VP8 between two
real devices or with a Linux, Windows or Android app, a share to more than one real device, and two
devices on different networks.

### Screen sharing on Linux

Every row: Claude, 2026-12-13. The rules above hold unchanged; the rows say how the Linux app
keeps them. What its tests showed is under
[What the Linux tests showed](#what-the-linux-tests-showed).

| Part | Decision | Why |
| --- | --- | --- |
| Who shares | The Linux app shares and shows | The rules above, as on the Mac |
| What is shared | What the person picks in the desktop's own picker, xdg-desktop-portal's ScreenCast: a screen or a window, with the pointer drawn into the pictures. The whole screen stays on offer | Kannu never lists windows itself, as on the Mac, where Akira chose on 2026-12-10 to keep the whole display on offer. On KDE the portal offers monitor, window and virtual sources, see [The Linux app](#the-linux-app) |
| Capture | WebRTC's own `BaseCapturerPipeWire` from `libwebrtc.a`, made in `src/linux/webrtc/src/portal_screen_source.cc` with `CaptureType::kAnyScreenContent`, its D-Bus calls on a GLib loop of the library's own thread. Each picture goes on as PipeWire delivers it, at most as many a second as the chosen quality sends | `DesktopCapturer::CreateGenericCapturer` returns the capturer as a `DesktopCapturer`, which tells neither the picker's answer nor the end of the portal's session, and cannot hand pictures on as they come. The class itself does all three |
| Libraries | `libkannu_webrtc.so` links the system's `gio-2.0`, `gobject-2.0`, `glib-2.0`, `gbm` and `libdrm`, found through pkg-config. It does not link `libpipewire-0.3` or `libEGL`: `libwebrtc.a` holds stubs whose 37 `pw_` symbols are weak (`pipewire_stubs.o`, `nm`), which load `libpipewire-0.3.so.0` with `dlopen` when a capture starts, and it loads EGL the same way. GLib is LGPL-2.1-or-later, linked dynamically from the system as Qt is; Mesa's gbm and libdrm are MIT | `-z defs` asked for exactly these. Linked, libpipewire would load into every process, the engine tests' too, which check that no sound library is loaded |
| Still screen | As the Mac: the last picture again every 100 milliseconds for 3 seconds after the newest, then every second, from a timer thread of the engine. Since 2026-12-23 a screen that stands still goes out whole, whatever smaller size WebRTC asks for. It stands still until five pictures in a row changed more than a twentieth of it, and again a second after the last such picture | The rule above. WebRTC makes a moving picture smaller to keep it smooth, and a still screen's few pictures gave it no reason to make it larger: a page scrolled on 2026-12-23 was still 640 pixels wide 16 seconds after it stopped, and with the change it was whole after 1.3 to 2.6 seconds. The next movement then starts at 1 to 7 pictures a second for about 4 seconds. With Kannu's own still window shared through KDE's picker, the other device got about one picture a second and its screen stayed on (test of 2026-12-13). Not checked: whether KDE's portal sends pictures of a screen that stands still, or all came from the resending |
| Sending | Every link from an assumed 1.5 Mbit/s, as on the Mac, both sides of the picture even, turned into I420 with libyuv inside the library. How large, how many a second and at how many bits is the quality's, below | The Mac's number |
| Quality | Since 2026-12-23 the person who shares picks one of three while sharing: Lighter, at most 1280 pixels on the longer side, 30 pictures a second and 1.5 Mbit/s for each link; Normal, 1920, 30 and 2.5 Mbit/s; Higher, 1920, 60 and 6 Mbit/s. Normal is what an app starts with. The table is `limitsOf` in `call_engine.cc`. A change goes to every link at once, with no new offer, and a still screen goes out again at its new size | [Video format and quality](#video-format-and-quality). Normal is what went out before, with WebRTC's own limit of 2.5 Mbit/s for that size. Claude, 2026-12-23 |
| Movement or text | Since 2026-12-23 the person who shares picks what the picture keeps when the computer or a link is too slow for both: smooth movement, which every app starts with, sends smaller pictures; sharp text sends fewer. It is WebRTC's content hint of the track, `kFluid` or `kText`, changed while the share runs with no new offer. Each link's encoder gets the picture at the size it asks for itself, so a slow link makes only its own picture smaller. A link that allows about 100 kbit/s or less may keep a large picture that comes slowly: WebRTC sent it 30 kbit/s, about one picture in three seconds, and asked for no smaller one within a minute in 2 of 19 runs at 100 kbit/s, measured with the engine's tests on 2026-12-23 on the CachyOS desktop at a load of 18 to 32. At 200, 300 and 400 kbit/s it asked within 7.3 seconds in all 24, at a load of 20 to 28 | A game or a video needs the one, a page or code the other, and no source tells which is shared. WebRTC's own source gives every encoder the smallest size any of them asks for. Claude, 2026-12-23 |
| Where the two are picked | A button beside the one that shares, shown while this device shares. Both choices hold for later shares and rooms until Kannu quits, and are not written down | A choice made for one game would surprise in the next day's meeting. Claude, 2026-12-23 |
| Codec | Since 2026-12-23 VP8 alone, encoded and decoded by libvpx, with its rtx, red and ulpfec entries. An offer that names H.264 first, as the Mac's does, is answered with VP8. Until then H.264 through OpenH264 came first. Not built yet, Claude, 2026-12-23: after VP8, the format of the computer's card, with the mark when Linux cannot show it, and AV1 once it is measured | [Video format and quality](#video-format-and-quality), [Which format goes which way](#which-format-goes-which-way) |
| Drawing | The engine hands each decoded picture of a link a view watches across the C API as a plain buffer of 4 bytes a pixel, `KannuCallPicture`, and none of a link nobody watches. `ScreenFeed` in `kannu_models` keeps the newest as a `QImage`, with at most one hand-over to the UI thread queued, and `ScreenView`, a `QQuickItem` in C++ in `kannu_views`, draws it with a scene graph image node, where `ScreenZoom` puts it, on black in a band 16:9 of the width and at most 360 pixels high under the voice room's bar | No new dependency. An image node draws under both the GPU renderer and the software one the pictures of the views use; an image provider would reload by address for every picture |
| Which screen | Until the person picks, the first sharing device in the room's list, as on the Mac. Since 2026-12-23, with more than one device sharing, each of their rows has the choice "Show screen", with the shown one marked. The picked screen stays shown while that device's share goes on, whoever else starts or stops. Once it ends, or the link closes, the pick is over and the first sharing device is shown again, also when the picked device shares again later. With one device sharing, its row says "Sharing a screen" and there is nothing to pick. A pick is this device's own and no other device learns of it | Which screen a device shows is its own choice, by the rules above. A pick that outlived its share would take the screen from someone who shares now. Claude, 2026-12-23 |
| Zoom | Since 2026-12-23. A shown screen starts whole, fitted and centred. It can be drawn up to 8 times that size, and the band it is drawn in keeps its size. The mouse wheel and a touchpad's pinch zoom around the pointer, a wheel's notch by a quarter. Dragging with the mouse and scrolling with two fingers on a touchpad move it. Over a whole picture, which cannot move, two fingers scroll the room's bars where those scroll. With the keyboard on the picture, which a click or Tab puts there, plus and minus zoom around the middle, the arrow keys move it by an eighth of the band, and 0 shows the whole picture. While it is zoomed, a "Whole picture" button in its corner does the same as 0. An edge of the picture never comes further in than the band's edge, or than the middle leaves it when the picture is narrower than the band. A zoom holds while that screen is shown, also when the picture or the window changes size, and another screen starts whole | A screen of 1920 by 1080 pixels is drawn in a band at most 360 high, where small text cannot be read. 8 times that is a little under 3 of the band's pixels for each of the picture's. The sum is `ScreenZoom` in `kannu_models`, which the tests hold to this row. Claude, 2026-12-23 |
| Picker closed | The view says "Nothing is shared: no screen or window was chosen." A desktop without a Wayland session or whose portal fails gets "This desktop does not let Kannu share a screen." | The Mac's picker closes quietly; the person who closed this one learns that nothing went out |
| End of a share | When the portal closes its session, as when the person stops the share from the desktop, or the stream fails, which a capture tried every second shows, the share ends and the room shows it as over | The rules above: a share that ended by itself sends nothing more |
| Tests | `GeneratedScreenSource` in `core/testing/` draws the Mac's test pictures in place of the screen | A test never captures the screen and never brings up the picker |

Not built on Linux: the sound of what is shared, and encoding on the graphics card.

Tried once with KDE's real picker on 2026-12-13, sharing Kannu's own window, see
[What the Linux tests showed](#what-the-linux-tests-showed). Not checked on Linux: a picker closed
with nothing chosen, the pointer in the pictures, a screen or another app's window shared, a
share stopped from the desktop's own controls, a share between Linux and the Mac, and whether a
share with the picker's "without asking next time" left ticked, as KDE offers it, skips the
picker the next time and for how long.

## The Linux app

Started on 2026-12-08 with its library, `kannu_core` under `src/linux/`, which chats through
Marmot C. Since 2026-12-09 it has view models, QML views and an app target, which was first
started on 2026-12-12, on the test relay. Since 2026-12-10 it has the voice room, on WebRTC,
tested between engines in one process and between two accounts over a relay, not yet with the
Mac. Since 2026-12-13 it has screen sharing, tested the same ways, not yet with the desktop's
real picker or the Mac. The plan below is Claude's of 2026-12-08, written on the Mac. The column
Checked holds what a session on Akira's CachyOS desktop found the same evening, by the command,
file or source it names. The desktop runs KDE Plasma 6.8.4 (`plasmashell --version`).

| Part | Plan | Checked |
| --- | --- | --- |
| Toolkit | Qt 6, the views in QML, the rest in C++ | Akira's pick, see [Decisions](#decisions). pacman: `qt6-base 6.12.1-1`, `qt6-declarative 6.12.1-1`. The Wayland platform plugin is in qt6-base (`/usr/lib/qt6/plugins/platforms/libqwayland.so`), so `qt6-wayland`, not installed, is not needed |
| Session | | Wayland: `XDG_SESSION_TYPE=wayland`, and `loginctl` shows the session on seat0 with type wayland and desktop KDE |
| Build tools | CMake | pacman: `cmake 4.5.1-1`, `ninja 1.13.2-3`, `gcc 16.2.1+r23+gd564253eb6c8-1` (`c++` is GCC), `clang 23.1.5-1`, `gtest 1.18.0-1`. Nothing is missing. The library builds with GCC; the WebRTC side needs clang, see WebRTC |
| Folder | `src/linux/`, built with CMake: a library with everything that is not a view, and the app with the QML views, as `KannuCore` and `Kannu` are on the Mac | The library, the view models and the app with its views are built, with chat, the voice room and screen sharing, see [The Linux build](#the-linux-build). The app was first started on 2026-12-12, see [What the Linux tests showed](#what-the-linux-tests-showed) |
| Marmot | Marmot C from the MDK release the Apple app's MarmotKit comes from, linked as `libmarmot_c`. One class talks to it, behind an interface, as `KannuClient` does behind `ChatService` | Release `marmotc-v0.21.0` holds `marmot-c-linux-x86_64-0.21.0.zip`, 233 MB, and its `.sha256`, which matched [15]. It and `marmotkit-v0.21.0` are tags of one MDK commit, `abf100f10`, so both apps run one runtime. The archive holds `libmarmot_c.so` (111 MB, no SONAME, its newest glibc symbol version 2.39), `libmarmot_c.a` (687 MB), `marmot.h`, a pkg-config file, the guide [3] and API references for C and for the Swift and Kotlin bindings. Every MarmotKit call of `KannuClient.swift` has a C counterpart, see [Marmot C against MarmotKit](#marmot-c-against-marmotkit) |
| WebRTC | Google's WebRTC as LiveKit builds it for Linux, the build the Apple app uses for Mac and iPhone. One class uses it, behind an interface, as `WebRTCCallEngine` does behind `CallEngine` | `webrtc-linux-x64-release.zip` of LiveKit's release `webrtc-a6e4448`, 156 MB, with the SHA-256 GitHub lists for it [16]. It is WebRTC M150: the build script syncs the `m150_release` branch of `webrtc-sdk/webrtc` [17], and the release is named for that branch's head when it was made, commit `a6e44487fb` of 2026-12-01. The Apple app's 150.7871.10 is commit `45da21b2e4` of the same branch [18], two commits later; one of the two turns on post-quantum key exchange in DTLS, X25519MLKEM768, by default [19], so the Mac offers it and Linux does not. Not checked: that the two link, which DTLS should allow by falling back to a group both have. The archive holds `lib/libwebrtc.a` (86 MB), 53047 files of headers (520 MB, 52162 of them `.h`), `args.gn`, two ninja files and `LICENSE.md`. It is built with Chromium's own libc++ (`use_custom_libcxx = true`, namespace `std::__Cr`), whose compiled code is inside `libwebrtc.a` and whose headers ship beside it [20]. A program that makes a PeerConnectionFactory with WebRTC's dummy audio device, a PeerConnection and an offer compiles with clang 23 against those headers and links, alone and with Qt 6, see [The Linux build](#the-linux-build) |
| Sound | The microphone and the speakers through WebRTC's own audio device code | 2026-12-10: the app's engine uses WebRTC's Linux audio device; the tests use a silent device of Kannu's own, see [The Linux build](#the-linux-build). PipeWire: pacman `pipewire 1:1.6.12-1`, `pipewire-pulse 1:1.6.12-1`, `wireplumber 0.5.19-1`, no `pulseaudio`; `pactl info` names the server "PulseAudio (on PipeWire 1.6.12)". `libwebrtc.a` holds WebRTC's PulseAudio and ALSA devices, which load `libpulse.so.0` or `libasound.so.2` when they start, and `libpulse 17.0` is installed. Not checked: that a call's sound works, which needs the microphone |
| Screen capture | The desktop portal's screen cast, which shows the system's own picker and hands over a PipeWire stream, so Kannu lists no windows itself, as on the Mac | pacman: `xdg-desktop-portal 1.22.1-2`, `xdg-desktop-portal-kde 6.8.4-1`, running as the user services `xdg-desktop-portal` and `plasma-xdg-desktop-portal-kde`. The KDE backend serves ScreenCast, and the portal reports ScreenCast version 6 with monitor, window and virtual sources (`busctl --user get-property`, `AvailableSourceTypes` 7). WebRTC is built with `rtc_use_pipewire = true` and loads `libpipewire-0.3.so.0` at run time; `libpipewire 1:1.6.12-1` is installed. Built on 2026-12-13, see [Screen sharing on Linux](#screen-sharing-on-linux). Not tried: a screen cast, which brings up the picker |
| Keys | The desktop's keyring, never a file of Kannu's own | Marmot C keeps account keys in the Secret Service over D-Bus, through `zbus-secret-service-keyring-store` [21], under the deployment's keychain service, unless the app passes a store of its own. Here KWallet's `ksecretd` owns `org.freedesktop.secrets` on the session bus (`busctl --user list`). Marmot C keeps no other key there: each database key is derived from the account's secret and a salt of that database [22]. Not tried: a key in the Secret Service; the tests leave it untouched |
| Texts | Written in the QML views and marked for translation there. The library returns typed values, never sentences | The library and the view models return typed values. The views hold every text, in English through `qsTr`, and `views/Texts.qml` turns the typed values into words, as `Texts.swift` does on the Mac. No translation exists yet |
| Tests | Of the library alone: no window, no keyring, no microphone, no picker and no network, as on the Mac. The relay tests run only when asked for | Built for the library and, since 2026-12-09, for the view models over a fake `ChatService` under `QT_QPA_PLATFORM=offscreen`. Since 2026-12-10 for the voice room too, with real WebRTC engines that use the silent device and loopback addresses, and since 2026-12-13 for screen sharing with generated pictures, see [What the Linux tests showed](#what-the-linux-tests-showed) |

The order within the app is the one for every platform: chat first, then the voice room, then
screen sharing, then the map. The first step before any view: a test in which two accounts made
through Marmot C chat in a group over the relay, as `RelayIntegrationTests` does on the Mac, and
one in which an account made by the Linux library chats with the Mac app. The first is built, the
second is not. The same holds for the voice room: two Linux accounts link over the relay, a Linux
device and the Mac have not, and so for screen sharing.

The voice room and screen sharing follow the rules in [The voice room](#the-voice-room) and
[Screen sharing](#screen-sharing). Where a rule there turns out to say too little for a second
implementation, the rule is made clearer there first.

### The Linux build

All rows: Claude, 2026-12-08, apart from those that name another day. What a row says since
2026-12-13: Claude, 2026-12-13.

| Part | Decision | Why |
| --- | --- | --- |
| Library | `kannu_core`, a static library in C++20 that uses no Qt: the models, `ChatService` and `KannuClient`, which is the one class that calls Marmot C. The view models are a Qt layer over it, `kannu_models` below | The QML views need QObject view models, while the client below them could serve a Windows app on another toolkit, see [Open](#open) |
| Threads | Every `ChatService` call blocks until Marmot C answers. The chat list, a conversation and the group events reach handlers on threads of the client, each a `Subscription` that stops when it is destroyed | Marmot C's calls block, by its guide's rules [3]. The app makes them off its UI thread |
| Marmot C | `libmarmot_c.so` of the release archive, which CMake downloads into `src/linux/build/deps` and checks against the SHA-256 in `src/linux/CMakeLists.txt` | The static library is 687 MB. The `.so` has no SONAME, so it is linked by name and found through the build's RPATH. An installed app finds it beside itself, see Install below |
| Storage | `$XDG_DATA_HOME/kannu/marmot`, or `~/.local/share/kannu/marmot` when that is unset or relative, mode 700, the path with its links resolved | The place the XDG Base Directory spec gives user data. Marmot C refuses a root with a link in its path: "open directory component ... Not a directory", in the test of 2026-12-08. On Windows it opens such a root, in the test of 2026-12-16, so there only the app's own resolving keeps the path free of links |
| Account keys | Marmot C's default, the Secret Service, under the service `app.kannu` | As on the Mac. The tests pass their own store and point the session bus at a socket that does not exist, so a call that reached for the keyring would fail |
| Services and what others can see | As on the Mac: the neutral deployment, attachments left to the app, no avatar fetches, no client name | See [The Mac and iPhone app](#the-mac-and-iphone-app) |
| Sign-in | 2026-12-09: signing in with an existing key as `KannuClient.swift` does it, through Marmot C's onboarding calls, with the same steps, actions and relay proposals. The client checks the nsec's bech32 checksum itself and wipes the key from memory after Marmot C took it. A cancelled sign-in cancels the onboarding and removes the account, so its key leaves the store | Marmot C answers a malformed key such as `nsec1notakey` with status 31, a runtime fault, not `INVALID_IDENTITY` (test of 2026-12-09), so the client could not tell a wrong key from a broken runtime without its own check |
| View models | 2026-12-09: `kannu_models`, a static Qt library under `src/linux/models/` and the QML module `Kannu.Models`, with one QObject per screen as the Swift view models have it: `SessionModel` for onboarding, `SignInModel`, `ChatListModel` with the invitations, `ConversationModel`, `NewGroupModel`, `InviteModel` and their `MemberEntry`. Since 2026-12-10 `VoiceRoomModel`, since 2026-12-13 with screen sharing and `ScreenFeed`. The map is left out | The views stay bindings, and the models are tested without a window |
| Typed values | 2026-12-09: the models give enums, never sentences. They are in the namespace `KannuEnums`, which QML knows as `Kannu`, as in `Kannu.Phase.Ready`, and `static_assert`s keep their order in step with the library's | The texts live in the views, as on the Mac. QML needs enum values that start with a capital, while the library's start in lower case |
| Who makes a model | 2026-12-09: `SessionModel` makes each screen's model and replaces the previous one of its kind; before an account is signed in it makes none | A model needs the account and the service, which QML has no business holding. A replaced model is deleted, which ends its subscription |
| Threads in the models | 2026-12-09: each `ChatService` call runs on Qt's global thread pool, and its answer is posted back to the main thread, where a `QPointer` made on that thread drops it if the model is gone | The calls block (Threads, above), and a view can close before Marmot answers |
| Lists | The chats, the messages and the members are list models that compare ids. Of a new snapshot the rows that are gone go out first, then each row that has another place is moved there and each new one put in where it belongs, and changed rows are updated in place. The list is reset only when an id is in it twice. 2026-12-09, moves instead of a reset Claude's, 2026-12-23 | Marmot hands over whole snapshots. The models keep the rows that stay, and with them the selection and the keyboard's place in one, also when a message takes its chat to the top. After a reset the keyboard was on another chat |
| Views | 2026-12-09: QML under `src/linux/views/`, the module `Kannu.Views`, on Qt Quick Controls with no logic beyond bindings and calls into the models. Text that other people wrote, such as names and messages, is shown as plain text | A Label's default text format guesses rich text, which would let a member's name or message carry markup |
| Style | 2026-12-09: the app sets no style and is a `QApplication`. On Plasma, plasma-integration's platform theme then sets `org.kde.desktop` from qqc2-desktop-style, or `org.kde.union` when the widget style in `kdeglobals` is Union; a `QGuiApplication` would get `org.kde.breeze`. `QT_QUICK_CONTROLS_STYLE` overrides it. Elsewhere Qt's own default applies. Installed here: `qqc2-desktop-style 6.32.0-1`, `qqc2-breeze-style 6.8.4-1`, `union 6.8.4-1`, `kirigami 6.32.0-1`, and Qt's Basic, Fusion, Material, Universal, Imagine and FluentWinUI3. This desktop's widget style is Breeze (`widgetStyle=Breeze` in `~/.config/kdeglobals`), so the app gets `org.kde.desktop` | So the desktop's own style and colour scheme apply on KDE Plasma. `KdePlatformTheme::setQtQuickControlsTheme` in plasma-integration 6.8.4 [25] |
| Buttons and colours | 2026-12-09: every button shows its text, with an icon from the theme beside it where one fits. The views set two colours of their own: the message bubbles' tints and Breeze's negative red, `#da4453`, for a message not sent and a wrong key | Under Fusion with no icon theme, icon-only buttons were drawn empty. A Page's palette left the colour scheme's text colour out: text coloured from it came out near black on Breeze Dark |
| Window | Claude, 2026-12-23: at least 360 pixels wide and 400 high. From 640 pixels on, the chat list and the open chat are side by side, at least 240 and 280 wide. Below that they take turns: the list, until a chat is picked, and then the chat, whose Back button, or Escape, returns to the list. Widening and narrowing the window keeps the chat that is open, with its draft. The bar of the room the device is in stands below the chat list, and in the narrow layout also below a chat of another group. Its title is above its buttons where they do not fit beside it, and so are those of the two bars above the messages. The bars and a shared screen leave the messages at least 120 pixels: the shared screen gets lower first, down to 140, and past that they scroll together. Of a room's people four rows and a half show, and the rest scroll. A chat opens at its newest message. Where that is in view, it stays so as another one comes, as it gets taller itself, such as a line whose people's names come late, as the lines wrap anew and as a room's bar grows above it. Whoever reads older messages keeps their place until they send one from here. A chat holds its newest 200 messages, so in a longer one each new message drops the oldest, and whoever was reading that one goes on with the message after it. What came meanwhile is marked as read only once the end is in view. A message is marked only once a frame showed the end of the chat, so not while the window is minimised or the screen is off. With the keyboard the chat list is one stop of the Tab key, whose chats the arrow keys go through, and as the list and the chat take turns the keyboard goes with them, to the message field or to the chat's row, which the list scrolls to. A dialog that is open keeps the keyboard until it closes. A window that gets narrow shows the chat that is open. It shows the list when none is, or when Back or Escape led to the list in the narrow window and the chat has not been used since. Whatever gets the keyboard in a dialog, on a page or in the bars of the rooms is scrolled into view whole, and nothing scrolls past its end for it. The two lists do not do it yet: an invitation's buttons and a message can have the keyboard out of sight | 360 is what a tiled quarter of a small screen and the smallest phones give. Two panes at their least need 520, and a chat of 280 beside a list shows few words a line, so they part only where both get about half of 640 |
| Signing out | Claude, 2026-12-23: the rules are those of [Signing out](#signing-out). "Your key" holds the secret key, behind the button "Show secret key", and "Sign out", which opens the question. The question has the key's button too. Until every chat's admins are read, "Sign out" there cannot be pressed. The key is no text to select, only one to copy with its button, which marks it for the clipboard's history with KDE's `x-kde-passwordManagerHint`; it is hidden again once its dialog closes. What an app copied may go when it ends, and the mark asks the history not to hold it. On GNOME, and on X11 with a clipboard manager, it stays, read in the source of Mutter and of Qt 6.12.1 and not run. So once this account's key is copied, a line above the button says to paste it somewhere safe before Kannu closes, then to copy something else. While the clipboard still holds a key Kannu copied after signing out, the window does not close by itself: it asks the same, and names the key as that of an account signed out of earlier where it is one. "OK" leads to the welcome screen, and the window is then closed by hand. "Close anyway" says the same. The mark of a sign-out is written first, then the room the device is in is left, then the chats. Where the mark cannot be written nothing is begun: the error is shown and the room goes on. While signing out runs the window shows that alone, then what could not be done, with "OK": a short paragraph for each, of what is left and what the person can do. Closing the window waits until the next storage is open, which erases what the account left: the window stays, says that Kannu closes by itself, and does once the account and its data are gone. After 60 seconds it also offers "Close anyway", says that the key and the messages may still be on the device, and ends the app at once. A start after a sign-out that was cut off asks before it shows the chats, with "Stay signed in" and "Sign out". Joining or making a room that is on its way as the person signs out ends before the account goes: its microphone and speaker close at once, also while the room before it still waits for its relays, what is still to be sent is not sent, and what is being sent is followed by the leave. The mark of a sign-out, `marmot.sign-out`, and the lock that keeps a second Kannu out are files of Kannu's own beside the storage, so erasing the storage takes neither. The microphone and the speaker the person chose are forgotten with the account | A selection would be copied without the mark. A headset's name can hold its owner's. An app that ended with its window left the storage until the next start, and for good where the person removed Kannu. What the end of a desktop session does with a window that stays was not tried. A join that ends after the leave would leave the device in the room for the others, with no account to leave it with. A key copied as the only one left was lost with the window that closed by itself. A line that said the next account's key was copied, with the earlier one's on the clipboard, could lose the next one for good. An app that ended between leaving the room and writing the mark would have started again with nothing said |
| A leave that is lost | Claude, 2026-12-23: a leave is a request that another member's device carries out. One that crosses another change to the group counts for nothing, and the account stays on the others' list. Marmot still counts the group as left, so nothing can tell that it was lost, and signing out deletes what would have asked again. After a group is left without signing out MDK asks again by itself (`auto_repropose_leave_request` in its source), so this holds for signing out alone. The question before signing out says it: "The others may still see you in a chat afterwards." No notice follows | A notice after every sign-out, since none can be told from another, would hide the real ones |
| App | 2026-12-09: the executable `kannu`, `app/main.cpp`, which hands `SessionModel` a `KannuClient` over `Configuration::standard()`. Built, never started in the session that made it. First started on 2026-12-12, see [What the Linux tests showed](#what-the-linux-tests-showed). Since 2026-12-13 its engine shares through the desktop's portal; not started since | Started for real it opens a window and reaches the keyring |
| Pictures of the views | 2026-12-09: `kannu_view_shots`, which loads each screen over the fake service with sample data under the offscreen platform and Qt's software renderer and saves a PNG of it. It sets `org.kde.desktop` itself unless `QT_QUICK_CONTROLS_STYLE` names another, and the Breeze icons | The offscreen platform loads no platform theme, so nothing else would pick the style the app gets on Plasma |
| WebRTC | Behind one shared library of Kannu's own that exports C functions only. It is built with clang against WebRTC's libc++, with every symbol of `libwebrtc.a` hidden (`-Wl,--exclude-libs,ALL`). Qt, `kannu_core` and the app use the system's libstdc++ | Two standard libraries meet in one program. Linked straight into a Qt program, WebRTC's `operator new` and `operator delete` became the program's, for Qt too (`nm -D` showed `_Znwm` and `_ZdlPv` exported). Sealed, the library exported one symbol. LiveKit's build script calls the libc++ an ABI contract: libstdc++ lays out `std::span` differently [20] |
| The sealed library | 2026-12-10: `libkannu_webrtc.so` from `src/linux/webrtc/`, a CMake project of its own that the main build runs through `ExternalProject` with clang, so `kannu_core` and the app stay on GCC. CMake downloads the archive into `src/linux/build/deps` and checks its SHA-256. The library links with `-nostdlib++`, a version script that exports `kannu_call_*` alone, `-z defs` and `--gc-sections`. Its C API in `kannu_webrtc.h`: an engine with options, start, stop, mute, offer, answer, accept, close and audio counters per link, link states through a callback, and strings the caller frees with `kannu_call_string_free`. Since 2026-12-13 also a share's start, pictures and stop, the watching of a link's screen, callbacks for a screen on or off and for its pictures, and the desktop's portal as `kannu_call_portal_*`, see [Screen sharing on Linux](#screen-sharing-on-linux) | One CMake project has one C++ compiler. Only C types cross the boundary, so no `std::string` of one library reaches the other. `-z defs` makes a symbol the library lacks a link error instead of a fault at run time |
| Call engine | 2026-12-10: `CallEngine` in `kannu_core`, the interface the room uses, and `WebRTCCallEngine` over the C API, as `CallEngine` and `WebRTCCallEngine` are on the Mac. Options: STUN servers, sound from the devices or silent, loopback addresses only, and how long a description waits for candidates. Since 2026-12-13 also the screen source, `PortalScreenSource` by default and none or a generated one in the tests, how often a still share is sent again and when a link's screen counts as off | The room's rules are tested against a fake engine, as on the Mac |
| Silent sound | 2026-12-10: with silent sound the engine uses an audio device of Kannu's own that opens nothing and drops what it is given to play. Every 10 ms it hands WebRTC 10 ms at 48 kHz, a low hum of 200 Hz since 2026-12-23. The tests read the energy of the sound a link has played, which silence leaves at zero whether the link plays or not. WebRTC's audio processing runs only with the real devices | WebRTC's `AudioDeviceModuleDefault`, the base of its dummy device, does nothing in each of its methods (its header), so no audio packet would leave a test's link and the tests could not count them as the Mac's do. Echo cancellation and noise suppression act on a microphone, which a test never opens |
| Microphone | 2026-12-10: starting the engine with the devices fails with `microphoneUnavailable` when WebRTC finds no device to record from, and the room is not joined. The view says so. Since 2026-12-23 the microphone is closed while the person is muted, see [The voice room](#the-voice-room), and a call whose last microphone goes says that nobody hears the person | As on the Mac, nobody sits in a room unheard without knowing. Linux asks no permission, so the one case is a missing device. Not checked on a machine without a microphone |
| Choosing devices | Claude, 2026-12-23: the controls of the voice room and of a guest room list the system's microphones and speakers, each list led by the system's default, which holds until the person picks another. A choice holds for a call that runs and for every later one, the voice room's and the guest room's alike. It is kept by the sound system's own name for the device, such as PulseAudio's `alsa_input.usb-...`, with the words people know it by beside it | A place in the list changes when a device comes or goes, the name does not. One choice, since a person has one headset on, whichever room they talk in |
| A chosen device that is gone | Claude, 2026-12-23: the call goes on with the system's default, the controls name the device that is missing, and the choice stays. Once the device is back the call returns to it by itself. A device that is listed and does not open is treated the same, and tried again only once the list or the choice changes. The same holds when the default does not open either, as when the only microphone is unplugged: the call goes on without one, and once the list or the choice changes it is tried again. A device that was away between two readings is opened again, told by the serial the sound server gave it. With no microphone in the list none is opened, since PulseAudio's default is then a monitor, which records what the computer plays, and the controls say that nobody hears the person. On Windows, whose build shares this code, the speaker plays for as long as the microphone is open, also with nobody to hear, and a microphone waits for a speaker that opens. The Windows app does not follow the list of devices yet, so there the microphone is tried again only as a link opens or the person unmutes | A headset that runs out of battery in a game must not end the call or need a second choice after charging. Each try stops the sound of the call for a moment. WebRTC asks for its microphone again only as a link opens or the person unmutes. Its echo canceller on Windows records only while a speaker plays, read in its source and not run there |
| Listing devices | Claude, 2026-12-23: the PulseAudio server, or PipeWire in its place, is asked for its sources and sinks through libpulse, loaded when first needed as WebRTC loads it, every 2 seconds while a call runs or the menu is open and never otherwise. No reading opens a device. With no such server nothing is listed and nobody can join a call: WebRTC's audio device opens PulseAudio alone, and ALSA by itself is not supported. A server that is there and does not answer within 2 seconds is an error, for the list and for the start of a call. When the server starts again during a call, the engine connects to the new one and opens the devices anew | WebRTC's PulseAudio list gives a device's description and no stable name. Its order is the server's, and it opens the device that stands at a place, so the place of the chosen name is looked for each time WebRTC opens a device, with the description checked beside it. A reading took 1.3 ms, 0.2 ms of it processor time, on a private PipeWire with made-up devices on 2026-12-23 |
| Where the choice is kept | Claude, 2026-12-23: `~/.config/Kannu/settings.ini`, or under `$XDG_CONFIG_HOME`, Qt's `QSettings` in its INI format, the app's first settings | The place the XDG Base Directory spec gives a person's settings. It is no secret, so it needs no keyring |
| Candidates | 2026-12-10: as on the Mac: UDP only, gathered once, and a description goes out when gathering is done or after 2 seconds. Leaving meanwhile closes the microphone and the speaker at once, and the link that was being made opens none any more, since 2026-12-23. The STUN server is `Configuration::defaultStunServers()`, Cloudflare's, as the Mac's. With loopback only, the engine gathers on the loopback interface and keeps only candidates on 127.0.0.1 or ::1 in its descriptions; the tests also pass no STUN server, but for one that leaves while a link is made, whose server on 127.0.0.1 never answers | Two platforms that gather alike link alike. The tests stay off the network. A link lives until its description is made, up to those 2 seconds, and until 2026-12-23 it kept the microphone open for as long |
| Video section | 2026-12-10: every offer has a video section open both ways, since 2026-12-23 with VP8 alone and its rtx, red and ulpfec entries; the answer keeps it. It stays the one section when a card's format joins its list. Since 2026-12-13 a share goes out on it and a shared screen is drawn from it, see [Screen sharing on Linux](#screen-sharing-on-linux) | The rules of [Screen sharing](#screen-sharing) |
| Events and rules | 2026-12-10: `CallSignal` writes and reads the four events of [Events](#events) as the Swift `CallSignal` does, with sorted keys. `VoiceRoom` holds the rules of [Rules](#rules), as `VoiceRoomModel` does on the Mac, and since 2026-12-13 those of the screen. A small JSON reader and writer of its own, `core/src/json.cpp`, strict to RFC 8259 and at most 32 levels deep, reads the events | `kannu_core` had no JSON library, and the events are small. A reader that refuses what Swift's `JSONDecoder` refuses keeps the two platforms' rules alike |
| Threads in the room | 2026-12-10: one lock guards the room's state. Calls into the engine and the service, which block, run on threads of the room's own, and so do the 30-second timers; the room's destructor leaves the room and waits for them all. Ending a subscription of the client, the engine or the room waits for a handler of it that runs (`kannu/listeners.h`) | So no handler runs on a room that is gone. `KannuClient`'s event subscription did not wait before |
| The room in the app | 2026-12-10: `VoiceRoomModel` in `kannu_models`, one per account, which `SessionModel` makes when it is given an engine factory; the app gives it `WebRTCCallEngine` with its defaults. The bar of the voice room is above a group's messages and, while the device is in a room, below the chat list with the room's chat, mute and leave, as `VoiceRoomView.swift` and `ChatsView.swift` have it. Since 2026-12-13 both have the share button, and a shared screen shows under the bar | A call goes on while another chat is open, as on the Mac |
| Test doubles | 2026-12-10: the fake `ChatService` moved to `core/testing/`, the library `kannu_testing`, with group members, group events and a hub that hands one account's events to every account's fake; beside it a fake `CallEngine`, and since 2026-12-13 `GeneratedScreenSource` | The room's tests in `kannu_core` need them, and the model tests and the pictures keep using them |
| Video codecs | The app builds its own codec factories from WebRTC's template headers, since 2026-12-23 for VP8 alone, so nothing of OpenH264 or FFmpeg is linked: `nm` and `strings` find neither in `libkannu_webrtc.so`, which went from 17.4 to 14.1 MB. Not built yet, Claude, 2026-12-23: both factories also name a card's format, the one for decoding with no decoder behind it where Linux has none | `libwebrtc.a` has neither `EnableMediaWithDefaults` nor built-in video factories: the probe's first link failed on the former. The codec is [Video format and quality](#video-format-and-quality)'s |
| Test relay | 2026-12-12: `Configuration::allowsLoopbackRelays` gives Marmot C the relay policy `MARMOT_RELAY_POLICY_ALLOW_LOOPBACK`, which lets `ws://` through at 127.0.0.1 and localhost, as `KannuConfiguration.allowsLoopbackRelays` does on the Mac. The relay test turns it on when every relay it is given is on this machine; since 2026-12-13 it also shares a generated screen in the voice room. A build without `NDEBUG` started with `--test-relay <address>` uses that relay alone, under the storage root `marmot-test` and the keyring service `app.kannu.test`; a build with `NDEBUG` ignores the argument | As on the Mac: a relay test runs on a relay that no public relay's slow day stops, and the app's normal accounts stay apart |
| Tests | GoogleTest, run by ctest | On the desktop already, and ctest runs each test in a process of its own |
| Install | 2026-12-13: a Release build in `src/linux/build-release`, installed with `cmake --install` into the prefix it was configured with, `~/.local` on Akira's desktop. It puts `kannu` in `bin`, `libmarmot_c.so` and `libkannu_webrtc.so` in `lib/kannu`, which the app finds through its RUNPATH `$ORIGIN/../lib/kannu`, the desktop entry `app.kannu.desktop`, whose `Exec` names the installed app by its full path, in `share/applications`, and the Mac's icon at 16 to 512 pixels as `app.kannu` in `share/icons/hicolor`. The app sets `app.kannu` as its desktop file name and window icon | Akira, 2026-12-13: "Yes, install it", asked whether to build a Linux install step and install the app on the desktop. The rest Claude's, the same day: a prefix in the home folder needs no root; the RUNPATH keeps `libmarmot_c.so`, which has no SONAME, out of every other program's library path; KWin on Wayland finds a window's icon through the desktop file the app names. A package for other people is open, see [Open](#open) |

How the WebRTC probe was built, so the call step can start from it. The compiler is clang 23 with
`-std=c++20 -fno-exceptions -nostdinc++`, WebRTC's libc++ headers as system headers
(`include/third_party/libc++/src/include`, `include/third_party/libc++abi/src/include`), the
includes `include`, `include/buildtools/third_party/libc++`, `include/out-x64-release/gen`,
`include/third_party/abseil-cpp`, `include/third_party/libyuv/include`, and the defines
`WEBRTC_POSIX`, `WEBRTC_LINUX`, `WEBRTC_USE_H264`, `NDEBUG`,
`_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE`,
`_LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS`, `_LIBCXXABI_DISABLE_VISIBILITY_ANNOTATIONS`,
`_LIBCPP_INSTRUMENTED_WITH_ASAN=0` and `ABSL_ALLOCATOR_NOTHROW=1`, all as WebRTC's own ninja
files have them. It links with `-nostdlib++ -pthread`, `libwebrtc.a`, `-ldl -lm -lX11`; `libX11`
answers `XOpenDisplay` and `XQueryKeymap`. Not tried: GCC against WebRTC's headers.

### Marmot C against MarmotKit

Every MarmotKit call `src/apple/KannuCore/Sources/KannuCore/Client/KannuClient.swift` makes, with
its counterpart in `marmot.h` of Marmot C 0.21.0. None is missing. Two differences hold
throughout: an error is a `MarmotStatus` with its text from `marmot_last_error_message`, and a
subscription has a blocking `next` with a timeout, or a callback, in place of `nextCancellable`.

| MarmotKit | Marmot C |
| --- | --- |
| `marmotDeploymentNeutral()`, `keychainService` | `marmot_deployment_neutral`, `marmot_deployment_set_keychain_service` |
| `MarmotOptions` with a `SecretStore`, `.hostManaged` attachments, `disablePublicAvatarAcquisition` | `MarmotClientOptions` with a `MarmotSecretStore` table of callbacks, `MARMOT_ATTACHMENT_ACQUISITION_MODE_HOST_MANAGED`, `disable_public_avatar_acquisition` |
| `Marmot.newWithConfiguration` | `marmot_client_new_with_configuration` |
| `start`, `shutdownAndClose`, `storageIsClosed`, `notifyConnectivityRestored` | `marmot_client_start`, `marmot_client_shutdown_and_close`, `marmot_storage_is_closed`, `marmot_notify_connectivity_restored` |
| `subscribeEvents` | `marmot_subscribe_events`, `marmot_events_subscription_next` |
| `listAccounts`, `createIdentityWithProfile`, `accountSetupReadiness`, `removeAccount` | `marmot_list_accounts`, `marmot_create_identity_with_profile`, `marmot_account_setup_readiness`, `marmot_remove_account` |
| `npub`, `displayName`, `defaultProfilePseudonym`, `normalizeMemberRef` | `marmot_npub`, `marmot_display_name`, `marmot_default_profile_pseudonym`, `marmot_normalize_member_ref` |
| `beginOnboarding` with `OnboardingOptionsFfi` | `marmot_begin_onboarding_with_options` with its two flags |
| `onboardingSnapshot`, `subscribeOnboarding`, `runOnboarding` | `marmot_onboarding_snapshot`, `marmot_subscribe_onboarding` with `marmot_onboarding_subscription_snapshot` and `_next`, `marmot_run_onboarding` |
| `retryOnboardingStep`, `continueOnboardingWithout`, `proposeOnboardingRecommendedRelays`, `cancelOnboardingRepair` | `marmot_retry_onboarding_step`, `marmot_continue_onboarding_without`, `marmot_propose_onboarding_recommended_relays`, `marmot_cancel_onboarding_repair` |
| `approveOnboardingRepair`, `approveOnboardingRepairInEpoch` | `marmot_approve_onboarding_repair`, `marmot_approve_onboarding_repair_in_epoch` |
| `acknowledgeOnboardingSingleDevice`, `acknowledgeOnboardingSingleDeviceInEpoch` | `marmot_acknowledge_onboarding_single_device`, `marmot_acknowledge_onboarding_single_device_in_epoch` |
| `cancelOnboarding` | `marmot_cancel_onboarding` |
| `createGroup`, `inviteMembers`, `acceptGroupInvite`, `declineGroupInvite`, `groupMembers` | `marmot_create_group`, `marmot_invite_members`, `marmot_accept_group_invite`, `marmot_decline_group_invite`, `marmot_group_members` |
| `openChatListWindow` | `marmot_open_chat_list_window`, `marmot_chat_list_window_subscription_snapshot` and `_next` |
| `openConversationWindow` | `marmot_open_conversation_window`, `marmot_conversation_window_subscription_snapshot`, `_next` and `_cancel` |
| `sendTextWithClientToken`, `markTimelineMessageRead`, `sendCustomEvent` | `marmot_send_text_with_client_token`, `marmot_mark_timeline_message_read`, `marmot_send_custom_event` |

`kannu_core` calls all of them, the sign-in ones since 2026-12-09. The Mac's relay test also calls
`createIdentity` and `revealNsec`, which are `marmot_create_identity` and `marmot_reveal_nsec`.

### What the Linux tests showed

On 2026-12-08, on the CachyOS desktop.

- The 23 tests of `kannu_core` pass in 0.1 seconds, and pass again inside a namespace with no
  network (`unshare -rn`). They open Marmot C's real runtime on a temporary root without starting
  it, and map hand-made Marmot C records. A second client on the same root is refused with
  `RuntimeBusy`, as on the Mac.
- The WebRTC probe made a PeerConnectionFactory with the dummy audio device, a PeerConnection
  with an audio and a video section, and an offer of about 4470 bytes with opus, VP8 and H.264, alone
  and inside a Qt 6 program that also linked Qt Qml and Qt Quick. It loaded neither `libpulse`,
  `libpipewire` nor `libasound` (`LD_DEBUG=files`).
- The relay test over `relay.primal.net`, started at 19:17:10 EET: both accounts were created,
  and Alice's was not published within the test's 60 seconds, so the test stopped there. That
  run logged nothing more; the log of Marmot's faults was added after it.
- The same test over `nos.lol` at 19:19:37 EET: both accounts were published within a second,
  and Bob was reported not added, `lookupIncomplete`, as `nos.lol` reported the Mac's invitee,
  see [Relays](#relays). So this client publishes accounts. Alice's staying unpublished on
  `relay.primal.net` matches the Mac's failed publishes there the same afternoon, see
  [What the tests showed](#what-the-tests-showed), whose open question holds here too.
- The relay test over `relay.primal.net` again at 20:05:00 EET, with the log of Marmot's faults:
  for both accounts Marmot reported "generated account publication retry scheduled: transport"
  after 13 and again after 29 seconds, then "generated account publication deferred: transport"
  after 41 seconds. Alice's account stayed `publishing` until the test stopped after 62
  seconds. The first fault came after 13 seconds, as the Mac's "publish failed: send event timed
  out" did that afternoon.

On 2026-12-09, on the same desktop.

- ctest runs 61 tests in 0.8 seconds: 33 of `kannu_core`, of which the 2 relay tests are skipped
  unless asked for, and 28 of the view models over the fake service. All pass, and pass again
  with no network (`unshare -rn`).
- The relay tests, run once from 18:57:44 to 18:57:53 EET over `relay.primal.net`, both passed.
  In the chat test, 4.86 seconds, Alice's account was `networkReady` at once and Bob's after a
  second, each text reached the other side within 4 seconds, and the custom event 4242 went out.
  In the sign-in test, 3.65 seconds, an account made by the client was `networkReady` at once; a
  sign-in with its key that was cancelled left no account and an empty store; a second sign-in
  stopped once, at the device notice, which offered Continue and Try again and said other
  sign-ins were possible, and was ready after one answer. So the timeouts on `relay.primal.net`
  of 2026-12-08 did not come back.
- `kannu_view_shots` drew nine screens under `org.kde.desktop` with this desktop's Breeze Dark
  colours, and again under Fusion and under Union. Fixed after looking at them: delivery labels
  and message text near black on the dark scheme, icon-only buttons empty under Fusion, and
  message bubbles one letter wide, as a wrapping text area reports its wrapped width. Left as
  found: under Union the selected chat has no highlight, and buttons and the message field have
  no frame. qmllint reports nothing on the views.

On 2026-12-10, on the same desktop.

- `libkannu_webrtc.so`, 17 MB, exports the 11 functions `kannu_call_*` and nothing else
  (`nm -D --defined-only`). Of the C++ runtime it imports only glibc's `__cxa_atexit` and
  `__cxa_finalize`, and it needs `libX11`, `libm`, `libgcc_s` and `libc`, no `libstdc++`
  (`readelf -d`). The app `kannu` imports `_Znwm` and `_ZdlPvm` from `libstdc++`, and with
  `LD_DEBUG=bindings` the tests' own code, `libQt6Core`, `libQt6Qml` and `libQt6Network` bind
  `_Znwm` to `/usr/lib/libstdc++.so.6`.
- ctest runs 92 tests in 3.3 seconds: 50 of `kannu_core`'s client, configuration, mapping,
  room and event tests, 7 of the WebRTC engine, the 2 relay tests, skipped unless asked for, and 33 of the view
  models. All pass, five runs of the 26 room, event and engine tests in a row too. In a namespace
  with no network (`unshare -rn`) they pass once its loopback interface is up; with it down, as
  `unshare -rn` leaves it, the engine tests fail, as two engines then have no address to link on.
- Two engines in one process linked over loopback: the offer was 4610 bytes with 2 candidates,
  the answer 4443 bytes, both carried a certificate fingerprint, and each side received 22 audio
  packets within 0.6 seconds. The process loaded neither `libpulse`, `libasound`, `libpipewire`
  nor `libjack` (`/proc/self/maps`). With one digit of the fingerprint changed, in the answer and
  again in the offer, the deceived side's link failed after 50 and 0 milliseconds, never reported
  connected, and no audio packet arrived at either side.
- Every offer and answer carried the video section open both ways, its codecs in the order H.264
  (six profiles), VP8 and red, each followed by its rtx, then ulpfec, within the 32768-byte limit. An offer cut to
  its audio section was answered with audio alone. Since 2026-12-23 they are VP8 and red, each
  with its rtx, then ulpfec, and an offer with H.264 put first was answered without it and
  carried a screen.
- Three rooms over real engines and the fake group's hub, joined at the same moment so that
  offers crossed, each ended linked to both others within 0.2 seconds, and after one left the
  other two kept their link.
- The relay tests, run once at 09:22 EET over `relay.primal.net`, both passed in 9.0 seconds. In
  the chat test, 5.33 seconds, the voice room part followed: Alice joined, Bob's device saw her in
  the room, Bob joined, Alice's offer (5063 bytes) and Bob's answer (4891 bytes) crossed the relay
  and both reported the link connected within the same second, audio packets arrived at both, and
  Bob's leave reached Alice and dropped the link. Marmot did not hand Alice's device its own join
  back. The sign-in test took 3.68 seconds, as on 2026-12-09.
- `kannu_view_shots` drew 14 screens, 5 of them the voice room's: outside the room with a member
  in it, in it muted with one link connected, one connecting and one that could not connect, in
  it alone, in another chat's room, and the error of a missing microphone. Fixed after looking at
  them: the link states near black, from a palette the style does not fill, and 15 pixels of
  empty bar under the Join button, the desktop style's least height for a tool bar. qmllint
  reports nothing on the views.

On 2026-12-12, on the same desktop.

- ctest runs 94 tests, all pass.
- Both relay tests passed over a second strfry 1.1.3 that the Pi's admin account ran on the
  Pi's port 7778, with the write policy of [The Pi relay](#the-pi-relay) and its member list
  open, reached through an SSH tunnel at `ws://127.0.0.1:7778`: the chat test with the voice
  room in 3.87 seconds, the sign-in test in 1.56. The policy refused nothing, and the relay held
  kinds 0, 3, 10002, 10050, 30443, 1059 and 445.
- With the member list closed, the relay refused all 29 events of the two throwaway accounts,
  of kinds 0, 3, 10002, 10050 and 30443. Marmot reported each account's publication as retried,
  then deferred, for `transport`, and the test stopped after 61 seconds with Alice's account
  still `publishing`. Not checked: whether Marmot publishes a deferred account once its key is
  on the list.
- With the policy in the Pi's own relay and Funnel on, both relay tests passed five times out of
  five over `wss://raspi5.tailfe8ffc.ts.net`, the chat test in 8.6 to 9.2 seconds in the three
  runs that printed its time, while the member list was open for them. Through an SSH tunnel to
  the same relay at `ws://127.0.0.1:7777` the chat test failed in 8 of the 31 runs whose end was
  logged, each failure that printed its stage while waiting for Bob's chat list to preview
  his reply. In each failure Alice's message and Bob's reply carried the same second, and Marmot
  showed the reply before Alice's message in Bob's chat and kept Alice's as the preview. So
  Marmot orders a chat by whole seconds, and two messages of one second can show in either
  order, which a fast relay makes likely. The test now sends Bob's reply in the next second;
  after that both tests passed 12 runs out of 12 through the tunnel.
  For a person this is a known limit of Marmot, on every platform, with no fix in Kannu: a message
  one sends marks everything before it as read, so a friend's message that carries the second of
  one's own and an id that sorts before it stays without an unread mark. On 2026-12-23, in the
  Android emulator over the local test relay with MarmotKit 0.21.0, that happened to the answer in
  11 of 30 rounds that answered as fast as the test could, and in 0 of 30 that answered in the next
  second. Counted on Android alone.
- Both relay tests passed six runs out of six on nostr-rs-relay 0.10.0 in rootless Docker on
  the desktop at `ws://127.0.0.1:7777`: the chat test with the voice room in 7.8 to 7.9 seconds,
  the sign-in test in 1.7 to 1.8.
- The app started for the first time, at Akira's "Yes, start it", as
  `kannu --test-relay ws://127.0.0.1:7777` on that relay, driven through its accessibility
  interface (AT-SPI) with `QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1`. The window showed the welcome
  screen. Create a new key opened the empty chat list within 8 seconds, with no dialog: the
  key went into KWallet's wallet `kdewallet` as one item of the service `app.kannu.test`, the
  data into `~/.local/share/kannu/marmot-test` (2.7 MB), and the relay received the account's
  kinds 0, 3, 10002, 10050 and 30443. Your key showed the generated name and the 63-character
  npub, read-only, with Copy. The app printed nothing and quit on SIGTERM.
- A second start the same day, at Akira's "Yes, start it", read the key back from KWallet with
  no dialog and opened the same account's chat list, Brisk Elk with the same npub. The relay was
  a new container, emptied since the first start, and in 63 seconds the app connected to it five
  times and published nothing, so the account's events, its key package among them, were not on
  it. Not checked: whether Marmot publishes them again later, or after a relay comes back
  emptied; how the window looks; a group, a chat and the voice room in the app.

On 2026-12-13, on the same desktop, with screen sharing built.

- `libkannu_webrtc.so`, 17 MB, exports the 19 functions `kannu_call_*` and nothing else
  (`nm -D --defined-only`). It needs `libX11`, `libm`, `libgio-2.0`, `libgobject-2.0`,
  `libglib-2.0`, `libgbm`, `libdrm`, `libgcc_s` and `libc` (`readelf -d`); `libpipewire-0.3.so.0`
  and `libEGL.so.1` appear only as names it loads at run time (`strings`), and it imports no
  `pw_` symbol.
- ctest runs 110 tests in 21.5 seconds: 59 of `kannu_core`'s client, configuration, mapping, room
  and event tests, 13 of the WebRTC engine, the 2 relay tests, skipped unless asked for, and 36
  of the view models. All pass, five runs of the 47 room, event and engine tests in a row too,
  and in a namespace with no network but its loopback interface (`unshare -rn`). The engine
  tests still load no sound library, `libpipewire` among them (`/proc/self/maps`).
- Between two engines over loopback, with generated pictures, a still share sent again every 100
  milliseconds and a screen off after 1 second, as the Mac's tests have it: a share started and
  stopped on a linked pair with no new offer or answer. The other engine's screen came on 100
  milliseconds after the start, measured in steps of 50; the first picture arrived
  at 640 by 360, its size; of a screen that changed 20 times a second, 37 pictures arrived in 2
  seconds; and the screen went off 1001 milliseconds after the stop. A link offered and one
  answered while the device shared both carried the pictures. A screen of 2560 by 1440 arrived
  as 1920 by 1080.
- At the app's own timings, a share sent again every second and a screen off after 3 seconds,
  one still picture of 1920 by 1080 kept the other engine's screen on for 9 seconds: 6 pictures
  arrived, at most 2051 milliseconds apart. How many of the pictures sent were dropped is not
  counted.
- A source that ended by itself after 10 pictures ended the share: the engine reported it, stopped
  the source once, and the other engine's screen came on and went off. A picker closed with
  nothing chosen started no share and gave `screenNotPicked`. An offer cut to its audio section
  was answered with audio alone while the answering engine shared.
- The relay tests on nostr-rs-relay 0.10.0 in rootless Docker at `ws://127.0.0.1:7777` both
  passed, the chat test in 7.43 seconds and the sign-in test in 1.74. In the voice room part
  Alice's offer was 5056 bytes and Bob's answer 4893; Alice then shared a generated screen and
  Bob's device showed it within the same second, by the test's log of whole seconds, and went
  off 3 seconds after she stopped.
- `kannu_view_shots` drew 16 screens, 2 of them new: a room in which this device shares and
  Leo's screen shows a generated picture of 1280 by 720 under the bar, with "Sharing a screen" in
  his row, and the message for a picker closed with nothing chosen. Fixed after looking at them:
  the share button's icon, `monitor`, is drawn in its own colours, which the desktop style does
  not tint green while sharing; `monitor-symbolic` takes the tint. qmllint reports nothing on the
  views.

On 2026-12-13 from 14:19 to 14:24 EET, the first test of KDE's real picker, at Akira's "Yes,
try it": the app on its test account and the test relay, nostr-rs-relay in rootless Docker at
`ws://127.0.0.1:7777`, and a throwaway peer built outside the repository, a `KannuClient` with a
`MemorySecretStore` and a `WebRTCCallEngine` with the silent device, no STUN server and every
address of the machine. The session drove the app and the picker through AT-SPI alone, with the
desktop's accessibility switched on for the test and off again after it, and took no screen
capture.

- The app made the group "Picker test" with the peer, which had the invitation and accepted it
  by 14:20:43. The app joined the voice room at 14:20:51.8, which turned the microphone on, and
  the peer reported the link connected 0.2 seconds later.
- Share screen at 14:21:02.9 brought up KDE's dialog: the screens, the full workspace, a new
  virtual output, a region, and the open windows, one of them named Kannu. Its option "Allow the
  application to do this without asking next time" was ticked; the test unticked it. Pressing
  Kannu's window chose it and closed the dialog at once, with no separate button to confirm, and
  the peer's screen came on 0.79 seconds after the press. The first picture was 960 by 668
  pixels, where the window is 960 by 640 in `Main.qml`.
- Over 39 seconds of the still window 43 pictures arrived, all 960 by 668: 11 in the first 5
  seconds, then one a second, at most 2.0 seconds apart. The peer's screen stayed on. The app's
  button read Stop sharing, and its row for the peer showed it connected and not sharing. The
  app's log shows OpenH264 encoding, so the two agreed on H.264, and its rate control reported
  skipped frames.
- Stop sharing at 14:22:26.7: the last picture had arrived at 14:22:26.3 and the peer's screen
  went off at 14:22:29.3, 3 seconds after it.
- A second Share screen at 14:22:36.9 brought the dialog up again. It offers no cancel or close
  control through AT-SPI, and Claude Code's permission check refused closing it through KWin's
  scripting, so a picker closed with nothing chosen was not tried. While the dialog was up the
  app's button still read Share screen.
- Leave at 14:23:21.6: the peer saw it at once, and `pactl` then listed no recording stream from
  Kannu. The app quit on SIGTERM at 14:23:29 and the dialog closed with it. The microphone was on
  from 14:20:51.8 to 14:23:21.6, 2.5 minutes.

The choice of a microphone and a speaker, 2026-12-23, on a private PipeWire server of the test's
own with two made-up devices of each kind, and no window or real device:

- 20 readings of the devices opened no stream, and a started engine with no link had none open.
- Between two engines in one process, a call moved to a picked microphone and speaker and back to
  the default while it ran, with 50 packets in the second after each switch.
- The picked microphone was taken away: the call went on with the default one. It came back, and
  the call returned to it.

Not built: translations, a package for other people, the map, the voice room's log in the app, the
test in which an account of the Linux library chats with the Mac app, and the one in which a Linux
device and the Mac link in a voice room. Not checked: the app's microphone
and speakers, a choice among real ones, and its main account outside the
test relay; that the link to the Mac works with its DTLS key exchange, see the WebRTC row above;
in KDE's picker, a picker closed with nothing chosen, the pointer in the pictures, a screen or
another app's window shared, a share stopped from the desktop and whether a still screen sends
pictures; a share between Linux and the Mac either way; the window on a real desktop, since the
tests that open the dialogs in it and use it with the keyboard alone draw it offscreen; the dialogs
in the pictures, which show their views alone; what a clipboard's history on a real desktop does
with a copied key, and whether the key stays there once Kannu has closed; that nothing is marked as
read while the window is minimised, on another virtual desktop or on a screen that is off; screen
readers.

Known and not put right yet, 2026-12-23, read in the code beside what the relay tests on the Mac
showed of Marmot that day. Only a text is marked as read, and only where it is the last row of the
chat, so a chat keeps its count of unread messages until the next text is seen when:

- The last row is a line on the group, such as a new name, with a new text above it.
- The last row is a message of one's own that waits or was not sent, which stands below everything
  else, and a new text comes above it.
- The newest row is one that Marmot counts and Kannu does not draw, such as a poll of another
  Marmot app.

## The Android app

Started on 2026-12-23 under `src/android/`. The plan and every decision below: Claude, 2026-12-23,
unless a row names Akira. Akira has no working Android phone, so an emulator in a container is the
test device.

As of 2026-12-23 the chat, the voice room and watching a shared screen are built, and guest rooms
are not. The library's unit tests pass. In the emulator, on Android 17, its tests against the real
MarmotKit and the real WebRTC pass: two throwaway accounts chat over a local relay, two engines link
over loopback, and a screen of generated pictures arrives. The app itself was used by hand there, on
the test relay, with a second device in the same emulator that joined the voice room and shared such
a screen. No phone has run it, nobody has listened to a call, and no other platform's app has shared
its screen with it.

| Part | Decision | Why |
| --- | --- | --- |
| Toolkit | Kotlin and Jetpack Compose with Material 3, no cross-platform toolkit and no web view | "no flutter. native only" (Akira, 2026-12-05), see [Decisions](#decisions) |
| Modules | `marmotkit`, MarmotKit's generated Kotlin and its libraries, unpacked by the build; `core`, everything that is not a view, which corresponds to `KannuCore`; `testing`, the fakes that the tests and the pictures share; `app`, the Compose views and the system's parts, such as the service a call runs in | As `KannuCore` and `Kannu` are on the Mac. MarmotKit's Kotlin is one file of 2.5 MB, so a module of its own keeps it from being compiled again on every change to `core` |
| Lowest Android version | Android 8.0, API level 26 | MarmotKit's libraries are built for API level 26 (`android_api` in the archive's `manifest.json`). Compose UI 1.13.1 asks for 24 and WebRTC for 21 (the manifests in their archives) |
| Target version | API level 37 (`targetSdk`), compiled against 37.1 | The newest the Android plugin 9.4 supports. Compose UI 1.13.1 refuses to be compiled against anything older than 37.1 |
| ABIs | arm64-v8a, which phones have, and x86_64, which the emulator has | MarmotKit's archive also has armeabi-v7a and x86, 44 MB and 78 MB more. 32-bit phones that run Android 8 or newer are left out |
| Build tools | Gradle 9.8.1, Android plugin 9.4.1, Kotlin 2.5.0, Compose BOM 2026.12.00 (Compose UI 1.13.1, Material 3 1.5.0), JDK 21 | The newest that [Kotlin's own table](https://kotlinlang.org/docs/gradle-configure-project.html) calls fully supported together: Kotlin 2.5.0 goes up to Gradle 9.8.1 and the Android plugin 9.4.1. Gradle 9.9.4 and the Android plugin 9.5.3 are newer and past that table |
| MarmotKit | `marmotkit-android-0.21.0.zip` of the release `marmotkit-v0.21.0`, the version of the Mac's MarmotKit and Linux's Marmot C | One runtime on every platform |
| WebRTC | `libwebrtc.aar` of `webrtc-sdk/android` release v150.7871.10, with the software codecs and the package name `org.webrtc` | Built from commit `45da21b2e4`, the Mac's [18]. The release also holds a build without software codecs, which has no VP8 of its own, and one under LiveKit's package name |
| Pinned downloads | Gradle fetches both archives from their GitHub releases as dependencies, and `gradle/verification-metadata.xml` holds the SHA-256 of these and of every other file the build downloads. A file with another checksum stops the build. The wrapper checks Gradle itself against the checksum in `gradle-wrapper.properties` | Gradle's own mechanism does what `CMakeLists.txt` does on Linux, for every dependency and with no code of Kannu's |
| Icons | Google's Material Symbols, as vector drawables under `app/src/main/res/drawable/`, under the Apache License 2.0. `app/src/main/assets/licenses/material-symbols.txt` names the files and holds the licence, and travels inside the app | The system's own style, with no icon library to add |
| Where it builds | In a container, `src/android/container/`, with the JDK, the Android SDK, the emulator and one system image, Android 17 without Google's services. Android Studio opens `src/android` with the same files | Nothing is installed on Akira's desktop |

### Accounts and storage on Android

- `KannuClient` in `core` is the one class that talks to MarmotKit, behind `ChatService`, with the
  names, models and errors of the Mac's. Each call runs on a background thread, since several of
  MarmotKit's calls read the database before they return.
- MarmotKit aborts most calls whose coroutine is cancelled, and Compose cancels a screen's
  coroutines when the screen goes away. So a call that changes something runs to its end in
  `KannuClient`'s own scope, and a view starts what a person asked for with `rememberCommands()`,
  which belongs to the process. A view's own scope carries only what draws that view.
- The key is kept by MarmotKit's own store for Android: an AES key inside the Android Keystore,
  which the app can use and not read, encrypts the account's key, and the result lies in the
  app's preferences. Kannu adds no store of its own, as on the Mac, where MarmotKit uses the
  keychain.
- The databases are in the directory Android leaves out of every backup, and backups and transfers
  to a new phone are off for the whole app: a copy without the Keystore's key could not be opened.
- The view models are in `core`, one per screen, as on the Mac. They hold Compose's snapshot
  state, which comes from Compose's runtime and draws nothing, as the Mac's use Observation.
- MarmotKit takes its storage for one process and keeps it until it is closed, and a call has to
  outlive the screen it was joined on. So the session and the voice room belong to the process,
  `KannuApplication`, and an activity only shows them. The activity handles a rotation and a change
  of theme or font size itself, so no draft is lost to one.
- Signing out follows [Signing out](#signing-out), its later rules included. The question waits
  until every chat's admins are read, and says so when some could not be read.
- The mark of a sign-out is the file `marmot.sign-out` beside the storage's directory `marmot`, a
  JSON object with what could not be done. It names no account and no chat. One that cannot be read
  counts as a sign-out that was cut off. Where the first mark cannot be written, as on a full disk,
  the sign-out does not begin, and Kannu says that nothing was changed.
- The storage is erased in one place, where it is opened, and never by the sign-out itself: signing
  out closes the storage and opens it again, so an app that is ended in between does the same at its
  next start. A key MarmotKit could not delete has an entry in `.pending-credential-cleanups`
  inside the storage, and MarmotKit deletes it at a later start. Until then the storage stays. Both
  were seen in the emulator on 2026-12-23, with a key store that refuses to delete. A temporary file
  MarmotKit left there, whose name starts with a dot, is no entry.
- What counts as an account's directory, for the rule in [Signing out](#signing-out) on a start that
  finds no account: every one under `accounts` that MarmotKit does not list, apart from an empty one
  and one that holds the setup record of the next point alone. A plain file there is none. With such
  a directory, or an `accounts` that cannot be read, Kannu deletes nothing, says that the account on
  the device could not be read, and offers to try again. Listing the accounts, making one and
  signing in refuse in the same way, so the welcome screen never stands for an account that is there.
- MarmotKit takes a key in, or makes one, by writing `.account-setup.json`, then the key, then the
  account's record. An app ended before the last leaves a key that no account names, beside that one
  file. Kannu then writes the missing record itself, as that of an account that is signed out, and
  has MarmotKit remove the account, which deletes the key with it. Where that fails, the storage
  stays for the next start. All of it comes before MarmotKit's `start()`, which would go on by
  itself with an account that was being made. Both cases, a key made and a key taken in, were run in
  the emulator on 2026-12-23 with MarmotKit 0.21.0, and so was that a finished sign-out, a cancelled
  sign-in and a removed account leave `accounts` empty.
- A sign-in that was cancelled closes the storage and opens it again when no account is left, as
  signing out does: the checks leave the key's id, npub and name in the cache that is not encrypted.
- An OK on the notice of a sign-out counts also when the storage is not open at that moment. The
  mark then goes when the storage opens, without the notice coming back.
- MarmotKit counts a device's own group of one among the groups it could not leave. Kannu reads
  every chat's members before the call and leaves such a group out of the count. A chat whose
  members could not be read counts as not left.
- MarmotKit reports a group that stays because of the account's other device where the account is an
  admin, by the reasons in its library. Seen with two devices of one key over the test relay on
  2026-12-23, after another admin made that account one. What it reports where the account is a
  plain member was not tried.
- A new group and an invitation keep their screen until it is known who could not be added, since
  only that screen says so: Back waits while they run.
- An open chat's model, with its draft and a message that is going out, stays with the chat list
  after the chat is closed. A message that then fails is said by a dialog with the chat's name, and
  its text is back in the chat's field.
- Unread messages are counted from the moment a group is made or its invitation is accepted, which
  Kannu tells MarmotKit then. Without that MarmotKit counts none until the chat is first marked as
  read. A message the account itself sends marks everything before it as read, which is MarmotKit's.
- A chat list that breaks says so in a line above the list, and is read again after a second.
- A chat's messages are one stop for a keyboard, which Page Up and Page Down scroll, and Tab goes on
  from there to the field and out of it again. Each message's text can take the focus, for selecting
  it by touch or mouse, so without this Tab passes every message of the chat before the field, and
  the field, which has several lines, takes Tab as text.
- The dialog that shows the key is left blank by screenshots and by the list of recent apps, and
  closes when Kannu leaves the screen. A copied key is marked as sensitive, so Android's own preview
  of the clipboard hides it.
- A debug build started with the extra `KannuTestRelay` uses that relay alone, with a storage root
  and key names of its own, as on the Mac.

### The voice room on Android

The events and the rules are those of [The voice room](#the-voice-room). What Android adds, Claude,
2026-12-23:

| Part | Decision | Why |
| --- | --- | --- |
| Where it is | The rules in `VoiceRoomModel` and WebRTC in the one file `calls/WebRtcCallEngine.kt`, both in `core`, as on the Mac. One room model per account, beside the session | The rules are tested against a fake engine, and a call goes on whatever is on screen |
| While Kannu is not on screen | A foreground service of the microphone type runs from the join until the leave is sent, or for 10 seconds when it cannot be. Its notification opens the chats, has a Leave button, and says what the others hear: that the microphone is on, muted or not working, that the room is on hold, or that nobody else is there yet | Android silences the microphone of an app that is off screen without one, and stops an app soon after its last service |
| Permissions | The microphone and, from Android 13, notifications are asked for together at the first join. Only the microphone is needed to join. Refused, the device does not join and says why | The notification is where a person sees that the microphone is on and leaves the room from another app |
| The local network, from Android 17 | Asked for with the other two, after a dialog of Kannu's own that says what it is for, once: to connect directly to members of the room, such as one on this device's own network. The dialog's other button, "Join without it", joins and never asks for it, and Back or a tap outside does not join. Refused, the device joins all the same, and until every link is connected the room says that a member on that network may not connect, and to allow nearby devices in the settings, with a button to them, then leave the room and join it again | Android 17 blocks an app built for it from sending to and receiving from addresses on the local network, UDP included, until the person allows [ACCESS_LOCAL_NETWORK](https://developer.android.com/privacy-and-security/local-network-permission). Its question speaks of devices nearby and gives no reason |
| Swiping Kannu away from the recent apps | The device leaves the room | A microphone that stays on in an app someone closed is a surprise |
| Leaving while a join is under way | Counts as soon as the step the join waits for ends: nothing is sent, and the microphone goes off again or never comes on | The Leave of the notification, a swipe and signing out can all come before the join is through |
| Sound | Android's communication mode, on a headset when one is connected and on the loudspeaker otherwise. Other apps' sound pauses for the call | As on the iPhone: a room people drop into is used hands-free |
| A phone call, or another app that takes the sound for a while | The room is on hold until the sound comes back: nothing of it is played, nothing from the microphone is sent, and the route is left alone. The room says so. It goes on where it was, muted or not | Android gives the sound to the phone call, and neither call's people should hear the other's |
| Another app that takes the sound for good, such as music someone starts | The room goes on beside it | Android never gives the sound back after that, so a room on hold would stay so |
| A microphone that does not open, or that Android gives to another app | The device stays in the room, and the room says that the others do not hear it | The person can still listen, and must not talk to nobody |
| The addresses in the first offer or answer | WebRTC's watch over the device's networks starts with the join, before the first link. A gathering that ends without any address counts as not ended, so the device waits the whole 2 seconds of [Events](#events), since WebRTC reports the end only once | WebRTC starts that watch with the first link otherwise, knows no network for some 70 milliseconds, and calls the gathering complete with nothing gathered. In the emulator on 2026-12-23, 5 of 7 first links of a started app did not connect for it |
| Video section | Offered and answered open both ways with VP8, rtx, red and ulpfec and nothing else. Not built yet, Claude, 2026-12-23: H.264 after VP8, without the mark, on a phone whose decoder takes level 5.1, once a phone has drawn a card's share of 1920 by 1080. The app's own two factories then name that one entry, with no encoder behind it, read in the library's source and not run | [Video format and quality](#video-format-and-quality). A card's share then reaches the phone in H.264, and a Mac still sends it VP8, by [Which format goes which way](#which-format-goes-which-way) |
| A pause | `PauseWatch`, as on the Mac, on Android's `SystemClock.elapsedRealtime()`, which goes on while the phone sleeps and which nobody can set | In the emulator on 2026-12-23 Android did not pause the app: 5 minutes with the screen off, on battery and in Doze, it ran on beside its foreground service, the link stayed connected on both devices, and Android's sound system held a wake lock. With the process stopped by hand for 75 seconds the link failed on both, and 5 seconds after it ran again it sent its join and the two were linked anew. Not seen on a phone, whose maker may stop apps by rules of its own |
| Who shares a screen | Nobody. Android watches only, as the iPhone does | Round one. Sharing a phone's screen is not built |
| Drawing a shared screen | The engine keeps the newest picture of each link and draws it on the surfaces the view gives it, with WebRTC's own `EglRenderer`. A surface has as many pixels as the picture, and Android scales it to the view, which has the picture's shape, so the keyboard changes nothing for the renderer. In an upright window the view lies in a black band as wide as the window, 16:9, at most 360 dp high and at most half of the height the messages have, between the room's bar and the messages. A surface that comes later, as when the screen fills the display, shows the newest picture at once, and one that gets another size, since the shared picture did, is drawn anew | WebRTC stays in the one file that imports it. A still screen sends one picture a second, which a new surface would otherwise wait for. `EglRenderer`, given no aspect ratio, stretches a picture to its surface. In the emulator on 2026-12-23 it also went on drawing at the size its surface had first, which cut the picture off |
| Which screen | The first sharing device in the room's list, as on the Mac. Its row says that it shares | Choosing between two shares is not built |
| A phone on its side | In a window under 480 dp high and at least 600 dp wide, the room's bar and the shared screen stand beside the messages and the message field while this device is in the room, and the bar does outside of it too once the keyboard leaves under 160 dp. The screen gets half of the width and the height that the bar leaves. In every window the message field keeps its height, and what stands above it gives way: a screen left with less than 48 dp, as with the keyboard open, is not shown until there is room again | One above the other, the bar and the screen left nothing for the messages and pressed the field to a line |
| Filling the display | A tap on the screen fills the display with it, without the system's bars, and a tap there or Back closes it. Only one finger that stays where it came down is a tap, so a drag or a pinch does nothing. After 3 seconds without a picture the chat is back, and a picture within the next 10 seconds fills the display again, unless the person left the chat meanwhile. The phone turns when Android's auto-rotate is on, and stays awake while it shows a screen | As on the iPhone. A computer's screen is wide, and a watcher does not touch the phone. At 400 kbit/s a page at rest left up to 4 seconds between two pictures, see [Video format and quality](#video-format-and-quality) |
| Signing out | The sign-out's mark is written first, then the device leaves the room, then the account is removed. A mark that cannot be written leaves the device in the room, its microphone and its notification as they were | The others see the leave, which needs the account's key. An app ended in between asks at its next start whether to finish. The text says that nothing was changed |

Not built on Android: sharing the phone's screen, choosing between two shares, and zooming into a
screen.

## Big files

Akira, 2026-12-10, in another session, about sending a file to a contact: "no i mean sending big
files like gigabytes of worth like croc does". Then "b, iroh", when asked whether Kannu moves big
files between two devices over iroh or over WebRTC as calls do. Nothing of it is built. It is
built after the guest rooms, see [Order of work](#order-of-work).

- One member sends a file of gigabytes to another member while both are online, as croc does.
- The offer is a custom event in the group, so the group's encryption vouches for its sender:
  the sender's iroh endpoint id, the file names, their sizes and their hash.
- The file then streams over an iroh connection, which is QUIC, between the two devices: direct
  where hole punching works and through an iroh relay where it does not [26]. iroh-blobs checks
  what arrives against a BLAKE3 hash and resumes an interrupted download, and the connection is
  encrypted with TLS, by the README of sendme, the tool its makers built on it [27].
- Small files are a separate matter. MarmotKit's `uploadMediaFiles` and Marmot C's
  `marmot_upload_media_files` encrypt a file, upload it to a Blossom media server and send the
  message that points to it. Which media server Kannu names is open, see [Open](#open).

Why not the other ways, with figures read on 2026-12-10 in the session Akira decided in and not
checked again for these notes:

| Way | What speaks against it |
| --- | --- |
| A WebRTC data channel on the link a call makes | In a thread of June 2026, Chrome's data channels did over 500 Mbit/s between two machines on one network but at best 6.8 MiB/s with a delay of 20 ms, four connections in parallel included, where QUIC in Rust did about ten times that. A reply there puts it down to SCTP's congestion control [30]. Kannu's own data channel speed is not measured |
| Nostr relays | A croc built on relays alone in that session measured about 0.9 MB/s, 20 MB in 23 seconds over five public relays, which already limited its rate. A GiB is 32,768 events of 32 KiB |
| A media server | Primal's web app caps an upload at 100 MB, and at 1 GB with Premium, and Primal's terms give a free account media files that are images and videos, and delete the older ones once new uploads pass its storage limit [32] |

For scale, croc itself settled around 54 MB/s with files of 5 to 10 GB over the internet in one
write-up of 2023 [31].

What iroh offers, read the same day:

- iroh v1.6.0 of 2026-12-02: QUIC, hole punching and fallback relays [26].
- iroh-blobs v0.104.1, with 0.105.0 on its main branch, so not at 1.0 [27].
- iroh-ffi v1.2.0 has bindings for Swift, Kotlin, Python and Node, none for C or C++, and leaves
  iroh-blobs out of its scope [28].
- The public relays of iroh's makers are free, limited in rate, carry no uptime guarantee and are
  meant for development and testing. For production their page offers paid shared relays,
  dedicated relays, or running the relay program oneself [29].

Proposed by Claude, not decided: one small Rust crate with a C interface over iroh and
iroh-blobs, which the Swift app and the Linux app in C++ both call.

For whoever builds the receiving side: croc published four advisories of medium severity in August
and September 2026, in which a sender's file names, paths or symlinks reached files on the
receiver's machine that a transfer should not touch [63].

Not checked: the licences of iroh and iroh-blobs against the rule that a dependency allows App
Store distribution, what the crate adds to each app's size, and how a transfer behaves when the
iPhone app goes to the background.

## Guest rooms

Akira, 2026-12-08: "can we make it so that we can just give cs random players a link and they
can join a temporary channel for only during the match and they can join from browser?" The
players are strangers a Counter-Strike match puts on the group's team. The Mac and iPhone apps
have the room and the group's side of it since 2026-12-14, see The Mac and iPhone build below,
and the Linux app since 2026-12-16, see [Guest rooms on Linux](#guest-rooms-on-linux), and the
Windows app since 2026-12-23, see [Guest rooms on Windows](#guest-rooms-on-windows). The page a
guest joins from is built since 2026-12-16, see [The guests' page](#the-guests-page), and GitHub
Pages serves it at `https://kaikille.github.io/kannu/` since the same day. No test has run it
on the public relays yet.

Decided:

- Links are direct, as in the group's room, with no relay server for the sound. Akira,
  2026-12-08: "Yes, direct is fine", when asked "May random players in a guest room see your IP
  address?". So every person in a guest room sees the address of every other, and a stranger
  who has an address can flood that connection. A guest room and a group's room also share the
  open item on devices that cannot reach each other directly, see
  [Not built](#not-built).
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
  from the days of CS:GO describes a copy by right click and says Ctrl+C does not work [38].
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
  [39]. The page's source is kept under `src/`, as everything here is, so its files are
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
  in, see [The Pi relay](#the-pi-relay); until then rooms run on the public relays alone.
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

### A guest room's events and rules

Every rule and row in this section: Claude, 2026-12-14, on Akira's decisions above. It is a spec
that the apps and the page implement alike, as [The voice room](#the-voice-room) is for a
group's room, and where it says nothing the voice room's rules hold. The Mac and iPhone apps
implement it since 2026-12-14, which added the sentences marked "since the first build" below,
and the Linux app and the guests' page since 2026-12-16. The sentences marked "since
2026-12-16" carry Akira's answers on mutes and on names of that day, which the Linux app and
the page implement since that day and the Mac and iPhone apps since 2026-12-23. Those marked
"since 2026-12-23" are Claude's, from the Mac build. The Mac and iPhone apps, the Linux app and
the page implement them since that day, but where a sentence says that one does not yet.

A host is a device of a member of the group, in the app. A guest is a device on the page. A
device is in one room at a time, a group's or a guest room.

#### The room's key and the code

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

#### In the group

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

#### Events in the room

Each event is a Nostr event of kind 24810, which is in the range relays treat as ephemeral and
which the registry of kinds lists for nothing (read on 2026-12-14) [40].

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

#### Rules in the room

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
  app's view goes away. Before the Mac's window closes it asks too, see [The chat](#the-chat). The
  Linux app asks too, since that day, and not when its window closes. Claude's, that day: one value,
  `leavingEndsRoom`, holds what a leave would be, and the leave reads it again when it runs, so the
  two differ only when another host comes or goes, or the 30 seconds end, in between. It turns by
  itself when the 30 seconds end, for which the time the device sleeps counts. A pause of more than
  60 seconds begins the time anew. The question goes away when the value turns while it is up. A
  host whose join no relay has taken yet sends a `leave` and never an `end`, since it has not heard
  who is there.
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
  ninth. Claude's judgement, as the call's size in [Decisions](#decisions) is. Since the first
  build: a failed link is not counted among the 8. The review of 2026-12-23: a device whose link has
  failed keeps its row while the room is full, so a host can still silence it or put it out. A join
  or an offer from it then opens no link and closes none, and a host says its decisions at such a
  join once for each failed link. Linux, whose library Windows shares, the page, the Mac and the
  iPhone do so.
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
  by [Which format goes which way](#which-format-goes-which-way), stay out of its list, so no
  browser gets them and the guests' page needs no change.

#### What is authenticated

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

#### Relays

`wss://relay.primal.net`, `wss://nos.lol` and `wss://nostr.mom`, the three that delivered
fastest in the test above, and the Pi relay, `wss://raspi5.tailfe8ffc.ts.net`, whose write
policy takes kind 24810 by its shape since 2026-12-16, limited for each room as kind 445 is for
each group, see [The Pi relay](#the-pi-relay).

Not built, and not in this spec: screen sharing in a guest room, more than one open guest room
in a group, a host that hands the room on when its app quits, and a guest's own volume for
each device.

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

### The Mac and iPhone build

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
| Test relay | Started with `-KannuTestRelay`, a debug build sends a guest room's events to that relay alone | No test event reaches a public relay. Not run in the app |

Not built: a notice to the user when a room's `end` arrives, which closes the room without a
word; and Finnish for the new texts, which are in the catalog in English.

### What the tests showed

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
  [its tests](#what-the-tests-showed). A host said its decisions again to a device that joined a
  second time after its link had failed, and not to one whose link lived.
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

### Guest rooms on Linux

Built on 2026-12-16: Claude, on the spec above, as the Mac and iPhone build has it, apart from
where a row says otherwise. Every row is Claude's but the first, whose source it names. A
member's app is always a host. The guest's role exists in `kannu_core` too, where the tests use
it. The rules of 2026-12-23 are built since that day, those from the review of that day too.

| Part | Decision | Why |
| --- | --- | --- |
| Curve | Bitcoin Core's libsecp256k1 0.7.1, the release's source archive, which CMake downloads from its tag on GitHub into `src/linux/build/deps`, checks against the SHA-256 that Homebrew's formula of that release lists, and builds into `kannu_core` with only its `extrakeys` and `schnorrsig` modules. One file includes it, `core/src/guest_room.cpp`. Akira, 2026-12-16: "a, build it in", the answer to "How should the Linux app get libsecp256k1?", whose answer a was this, with no sudo and nothing installed on the system, and b pacman's `libsecp256k1` 1:0.7.1-1 | As Marmot C and WebRTC are fetched. Its licence is MIT. 0.7.1 is the version pacman builds; 0.8.0, released on 2026-08-03, was not tried |
| PBKDF2, SHA-256 and AES-GCM | The system's OpenSSL, `libcrypto`, through its EVP calls | Installed already, under the Apache-2.0 licence, so nothing is added |
| Relays | `RelayGuestRoomTransport` in `kannu_models`, over Qt WebSockets' `QWebSocket` on a thread of its own, behind `GuestRoomTransport` in `kannu_core`, with the same connections, retries, pings and 10 seconds as on the Mac. It hands on only an event of the room's subscription whose id, signature, kind, time and tag hold, and one dated within 120 seconds of now once. Since 2026-12-23 a message over 1 MB ends the connection, as on Windows, and the next one is opened 2 seconds later, as after any drop | Qt takes 2 GB, so a relay could fill the memory. `kannu_core` has no WebSocket client, since Marmot C talks to the chat's relays itself. Qt WebSockets comes under the LGPL as the rest of Qt the app uses; pacman: `qt6-websockets 6.12.1-1` |
| Where the rules are | `GuestRoomCall` in `kannu_core`, over the `CallEngine` the voice room uses, with an engine of its own that has no screen source. Its sends, signing and checking run on threads of its own; the models call it, and the 600000 rounds, from Qt's thread pool. Since 2026-12-23 a room's time limits wait on one thread, in the voice room too | As the voice room's calls, see Threads in the models under [The Linux build](#the-linux-build). A thread for each limit gave every new link one for 30 seconds, and a guest can offer links without end |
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
| Views | `GuestRoomBar.qml` in a group's chat under the voice room's bar: make a guest room, its link with a copy button, join, and in the room the devices with their names, a mark on members, mute and remove on guests. `GuestRoomControls.qml` below the chat list while the device is in a guest room: the microphone, leave and end. A device whose name has not arrived shows as "A member" or "A guest" | As on the Mac, sound alone |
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
- On the four relays of [Relays](#relays-1) at 14:44, with the chat on `relay.primal.net`: all
  three guest room relay tests passed, each in under 5 seconds, and every send was taken. In
  the group's test `wss://nostr.mom` and `wss://nos.lol` refused Bob's connections with HTTP
  status 429, Too Many Requests, and the room ran over the other two.

Not shown: the app started with a guest room, whose views only the pictures of
`kannu_view_shots` show; a microphone, and whether a silenced device is in fact not heard; a
guest room between Linux and the Mac; and more than two devices in a room.

Known and not put right yet, 2026-12-23: a host that lost its network says its join again for 60
seconds. When no relay takes it in that time, it says none until the next pause or lost link, and
until then a leave of its is a `leave`, also when it is the only host.

### Guest rooms on Windows

Built on 2026-12-23: Claude, on the spec above, with the rules of `kannu_core`, as the Linux app
has them, apart from where a row says otherwise. Every row is Claude's, 2026-12-23. A member's
app is always a host, as on Linux.

| Part | Decision | Why |
| --- | --- | --- |
| Rules, keys and codes | `GuestRoomCall`, `GuestRooms` and `guest_crypto_windows.cpp` of `kannu_core`, unchanged | One set of rules for both apps |
| WebSocket | WinHTTP's, in `win_http_relay_socket.cpp`, behind `RelaySocket`, whose one other implementation is the tests' | It ships with Windows since Windows 8, so nothing is added |
| Relays | `RelayGuestRoomTransport` in `kannu_win_models`, plain C++ over `RelaySocket` on a thread of its own, with the connections, retries, resend and checks of its Linux namesake. The 10 seconds of a send count from the call, also while a connection is still being opened. It asks a socket for the next message only once it has dealt with the last | The protocol is tested with a relay in memory and no network. A relay that sends without end is left waiting, so it fills no memory and holds up no send |
| Ping | WinHTTP has no call that sends a ping or reports a pong. Every 30 seconds the transport asks a relay for the room again, by the same subscription id, and drops a connection on which nothing arrived since the ask before. NIP-01 has such an ask replace the subscription, and a relay ends the stored events it sends for it with `EOSE` [51] | WinHTTP sends a keep-alive packet every 30 seconds by itself, but [WinHTTP's option flags](https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags), as read on 2026-12-23, name no answer to it and no error without one. An event a relay hands over again is dropped by its id. strfry and nostr-rs-relay keep the old subscription until the new one stands, by their code on the same day |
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
| Signing out | As on Linux, by the rules of [Signing out](#signing-out): the question behind "Sign out" under "Your key", then a screen that shows nothing else of the account, then what could not be done, and at a start after one that was cut off, whether to finish it. A device in both kinds of room leaves them beside each other, so that the voice room's microphone goes off while a guest room's last signal still waits for its relays, and the other way round. The copied key carries the three marks by which Windows keeps a text [out of the clipboard's history and of other devices](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats), and while the key is on screen Windows is asked to leave the window out of screen pictures: before the key is shown, and until a frame without it was drawn. Beside the key Kannu puts a format of its own, `app.kannu.secret-key`, which holds nothing, and hears of each change of the clipboard: while that format is there, the key is the last one Kannu copied. So "Your key" says as on Linux to paste it somewhere safe before Kannu closes and then to copy something else, also once the key is hidden again. The mark `marmot.sign-out` and the lock `marmot.lock` lie beside the storage in `%LOCALAPPDATA%\kannu` | The same library does the work. The account in a removed test version stays on the PC, so the uninstaller's page says to sign out first |
| Closing while signing out | Claude, 2026-12-23, as on Linux: the window stays, says that Kannu closes by itself once it is done, and does so when the account and its data are gone and the storage is open again. It stays open when signing out failed or could not delete everything, and while the clipboard still holds a key Kannu copied: then it asks to paste that somewhere safe first, names it as that of an account signed out of earlier where it is one, and "OK" leads to the welcome screen, where the window is closed by hand. The words are Linux's, but for the one on the clipboard, which says that the key stays there only until something else is copied or the PC is turned off, and to paste it now, since on Windows it outlives Kannu and not the sign-in. After 60 seconds it also offers "Close anyway", says that the key and the messages may still be on the device, and ends the app at once. The mark is written before the rooms are left, so the next start asks also when Kannu ended there. Signing out, closing the storage, deleting it and opening the next one are one job off the window's thread, so Windows shutting down waits for all of it, with no limit of Kannu's own and Windows' "Shut down anyway" beside the reason | An app that ended with its window left the storage until the next start, and for good where the person removed Kannu. A window that never closes would be as bad, and the next start asks to finish |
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

Not checked, with what would settle it:

- Firefox's page of a guest in a room with the Windows app: a room with one on the public relays.
- A real microphone and speakers, and a microphone that is unplugged during a room and comes back:
  a PC with a microphone that hears sound, and someone to listen at the other end.
- Two devices on different networks, Narrator itself, and the app by keyboard alone.
- A relay whose certificate a public authority signed: every relay of the app is one, and the tests
  used an authority of their own.
- A PC that really sleeps: the test stopped Kannu's process and not Windows.
- When a message counts as read with the window minimised, with Windows locked, after the window
  changed its size, and after sending from further up: `15-read.sh`, which stopped before them.
- A few pages above the end of a long chat, among short messages, 2 percent of the chat's picture
  differed after a message came, which was unread. Whether the text moved is not known:
  `18-long-chat.sh` takes a picture before and after since then.
- Whether an account is gone after Windows shut down in the middle of its sign-out: Windows was not
  started again after that test, `19-real-shutdown.sh`.
- The first page of the setup since its empty line came back, and a removal without a window:
  `22-first-page.sh`, whose setup did not show in time, and `17-silent-removal.sh`, never run.
- A Release build with the evening's changes, and any build with the shared engine and Linux files
  newer than 18:45: the next build in Windows, with the whole `ctest`.

### The guests' page

Built on 2026-12-16 on the CachyOS desktop: Claude, on the spec above, with the rules of that
day on mutes and names. Every row is Claude's but where it names another source. The page is
always a guest. It is published since the same day. The rules of 2026-12-23 are built since that
day, those from the review of that day too as far as they concern a guest: its answers carry the
guest's name, it takes a name from an answer, it drops a decision against a device that proves to be
a host, it shows a name as one line, it refuses the JSON and the times that the apps refuse, it
takes at most 8 new links from one device in 30 seconds, and it plays one audio stream of a link.
The published page has none of this until `publish.sh` runs again.

| Part | Decision | Why |
| --- | --- | --- |
| Where | `src/guest-page/`: `index.html`, `page.css` and one module for each part, `signal.js` with the code, the keys and the events, `schnorr.js` with BIP-340, `relays.js` with the relays, `room.js` with the rules, `engine.js` with the browser's WebRTC and `main.js` with the page itself. No framework and no build step | The decision above that guests join from a page written by hand |
| Curve | `schnorr.js`, secp256k1 and BIP-340 written with JavaScript's `BigInt`, 170 lines, checked against BIP-340's test vectors. It is not constant time | No file of someone else's to vendor and keep current. A key on the page signs a few events of one stay and is thrown away, which Claude judged too little for a timing attack to read it from |
| PBKDF2, SHA-256 and AES-GCM | The browser's `crypto.subtle` | Every browser with WebRTC has it. It needs a secure context, which `https` and `127.0.0.1` are |
| Relays | `relays.js`, one `WebSocket` for each relay of `DEFAULT_RELAYS`, the four of [Relays](#relays-1), with the apps' subscription, resends, new connection 2 seconds after a drop and 10 seconds for a relay's `OK`. It hands on only an event of the room's subscription whose id, signature, kind, time and tag hold, and one from the last 60 seconds once | As the apps. No ping every 30 seconds: a browser's `WebSocket` has no call that sends one |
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

## The live map

A member shares where they are with a group, and the whole group sees it on a map. Akira,
2026-12-23: "also implement mismeet there". Mismeet is Akira's own location sharing app, and Kannu's
map follows it. Every rule, row and figure in this section is Claude's of that day, drawn from those
words, and "Judgement" marks one with no source. It is a spec that every platform implements alike,
as [The voice room](#the-voice-room) is for a group's room. Built on 2026-12-23: the rules in
`kannu_core`, which Linux and Windows share, behind interfaces for the relays and for where the
shares are kept. Built and tested on Linux; the Windows build has the files on its list and was not
run with them. No app shows a map or sends a position yet.

Four choices were open. Doing as Mismeet does [67] settles the first two and part of the others. The
rest are Claude's:

| Question | Decision | From |
| --- | --- | --- |
| How a position travels | Outside the group's messages, encrypted with a key the group hands out. Relays are asked to keep only the newest one and to drop it after a day | Mismeet |
| For how long a share runs | 1 hour, until the end of the day or until the person stops it | Mismeet |
| Where the map comes from | OpenStreetMap everywhere: from OpenFreeMap on Android, iPhone and Mac, and as pictures from OpenStreetMap's own server on Linux and Windows | Akira, 2026-12-23, for the iPhone and the Mac, where Mismeet has Apple's map: "yes, switch iphone and mac to openstreetmap". Mismeet's Android app draws OpenStreetMap's pictures with osmdroid 6.1.20, whose repository is archived [90], so Android takes a library that is kept up. Linux and Windows have no map of their own that is free of an account or a key |
| Which devices share | Phones share, computers watch | Mismeet has phones only. That computers watch is Claude's, for the reasons under [What a person sees and does](#what-a-person-sees-and-does) |

### Why a position is no group event

The plan of 2026-12-05 was one group event for each position. Read in MDK's code at 0.21.0, that
works badly:

- The event that carries a group message may have only the group's tag and an expiration, and the
  expiration comes from the group's own message retention, never from one event [64] [65]. To
  expire positions, Kannu would have to expire the chat.
- A custom event is a row of its own in the chat [2], and Kannu reads the last 200 rows. At one
  position every 10 minutes, Mismeet's pace on Android, one person makes 144 rows a day, so the
  chat would be pushed out of those rows in about a day and a half, and every member's device
  would keep everyone's movements for good.

What this costs: MLS changes its keys as the group goes on, while a share's key stays until the
share gets a new one. The relays, and anyone who asks them for this kind as the events come, can
keep every encrypted position. Whoever has them and later gets a member's device can read the whole
track of each share whose key is among that device's messages. A new key for every share, at every
change of members and at least every 7 days, limits that and does not remove it.

### What a person sees and does

On a phone:

1. A group's chat has a map button in its header. While anyone shares, it shows how many.
2. It opens a full screen map with a sheet of the members at the bottom, as in Mismeet, and two
   buttons within reach of a thumb: fit everyone on the screen, and go to my own position.
3. The sheet's first row is "Share my location" with a switch, off in every group until the person
   turns it on. Turned on, it asks for how long: 1 hour, until the end of the day, which is the
   next midnight on the phone's own clock, or until I stop. Turning it on is off with Join, by the
   rule on `canSend` in [The voice room](#rules), and with no text about it, which would flash each
   time a chat is opened. Stop is never off.
4. Before the system's own question for the permission, Kannu shows a page of its own: who will
   see the position, that it goes on while Kannu is closed, and how to stop it.
5. Below are the members who share, each with a name, the age of the position and the distance
   when this phone's own position is known. A tap shows a circle for the accuracy and a button for
   directions, which hands that position to the system's maps app. Members who do not share are
   listed without a position. Nobody is told who opened the map.
6. While a share runs, a bar on every screen of Kannu says with which group and until when, with a
   Stop button. On Android the notification that the system requires says the same and has the
   button too.
7. The profile screen lists every group this device shares with, with Stop for each and Stop all.

The texts say it as it is:

- On an iPhone that allows the location only while the app is used, or that has Background App
  Refresh off: that others see the person move only while Kannu is open.
- On a phone that gives only a rough position: that others see only roughly where the person is.
- On Android after a restart, an update or a stop by the system: that sharing is paused, with a tap
  to go on. On an iPhone, on the page before the system's question: that after a restart sharing
  may wait until Kannu is opened.
- On Android with notifications refused: that Android will not show the notice with the Stop button,
  so that sharing is stopped in Kannu.
- On that same page: that Stop in Kannu ends sharing at once, and that taking the permission away
  in the system's settings does so only when Kannu next runs.
- When the group's relays gave no answer at the last send: that no relay answers and the others get
  no new position until one does. It goes away by itself with the first send that gets through.
- When a start got no answer: "Could not start sharing. No relay of this group answers. Try again."
  When it could not send the event that announces the share: "Could not start sharing. Try again."
- When no relay has taken a position for 30 minutes, Judgement: since when the others see an old
  one, and to look at the phone's date and time when a relay's answer speaks of `created_at`.
- After a Stop that has not reached everyone yet: "Your last position can stay readable to the group
  for up to a day".
- After a Stop that the phone could not write down, such as with a full disk: that sharing has
  stopped, and that it may start again if Kannu is closed before there is room.
- Of a share with no position for 24 hours: "No position for a day". An older position is never
  shown.

On a computer the same button opens the map in a panel beside the chat. It shows positions and
shares none: a desktop computer stands where it stands, Linux finds its place only through a
service that is not installed on Akira's desktop, and a wrong guess on the map is worse than none.
Stop works there for a share that the person's phone runs.

Left out of the first build, Judgement: a street address or a place's name beside a member, an
estimate of where a moving person is now, a history, alerts for arriving and the battery level.
Shops and other places are in [Places on the map](#places-on-the-map).

### A share and its end

- A share belongs to one account, one group and one device, and goes to the whole group.
- A person has at most one share in a group. Starting one on a second phone ends the first.
- A share ends at its time, by Stop on any device of the same account, when the person leaves the
  group or is removed from it, when the device that shares signs out or is taken out of the group,
  and when that device loses the permission.
- A share that has ended stays ended, also when the person comes back to the group with a new
  invitation.
- So a device ends its own shares in a group the moment Marmot tells it that it is out,
  `MARMOT_GROUP_EVENT_KIND_LOCAL_GROUP_COPY_TERMINATED` in Marmot C, and not once it has looked at
  the group: by then it can be back in it.
- A group that an admin disbanded, which another Marmot app can do, counts as one that this device
  is not in, although Marmot still calls the account a member: `lifecycle_state` in its roster is
  `Disbanded`. Marmot tells of it with `MARMOT_GROUP_EVENT_KIND_GROUP_STATE_CHANGED` and the change
  `group_disbanded`, and repeats that once at most, at the next start, so it can be missed. A device
  that hears it ends its share there at once, and one that did not looks at each wake, before a
  start and before a send. The share ends, the closing events go and then the keys, and it sends no
  position and no 4841, since nothing can be sent to that group. That Marmot tells it, and once more
  at the next start, was run on Linux on 2026-12-23. The rest was read in MDK's code at 0.21.0 and
  not run.
- This device is in a group only when three things hold: `self_membership` in the group's roster is
  `Member`, the invitation is accepted and the group is not disbanded. The account's name among the
  members is not enough, since another device of the account can be in the group without this one.
  The group's record is read after its roster, so that it is never the older of the two.
- A group whose invitation is not accepted yet, `pending_confirmation` in the group's record, counts
  as one that this device is not in: nothing is shared there, and a share from before is over.
- Before a device tells Marmot that an invitation is accepted, it ends its own shares in that group.
  Any that it still has there is from before the invitation, taken out and invited again while the
  app was closed. It writes that down, sends nothing and waits for no relay, so that accepting is
  not held up, and what is still to be told goes at the next wake or start. When it cannot write it
  down, the person's answer goes on, and the shares have ended until a restart.
- A share whose phone is lost or wiped can send no end. So the event that announces it counts for
  7 days at most, Judgement, and a phone that shares longer sends a new one before that.
- A guest of a guest room never gets the map, a share's events or its key.
- Whoever joins the group later sees each person from that person's next position on.

### A share's events in the group

Two custom events in the group, sent and read as the voice room's are: no tags, a JSON object with
its keys in alphabetical order as content.

| Kind | Name | Sent | Fields |
| --- | --- | --- | --- |
| 4840 | location share on | when a share starts, when it gets a new key, and before the last one is 7 days old | `v`, `at`, `share`, `author`, `key`, `until` |
| 4841 | location share off | when a share ends before its time | `v`, `share` |

| Field | Value |
| --- | --- |
| `v` | 1 |
| `at` | When it was sent, in whole milliseconds since 1970-01-01 UTC, from 0 to 2^53 - 1 |
| `share` | The share's id: 16 random bytes in lowercase hex, the same through every change of key |
| `author` | The public key that signs the positions, 64 lowercase hex digits. Its secret half never leaves the phone |
| `key` | 32 random bytes in lowercase hex, which the positions are encrypted with |
| `until` | The share's end in whole seconds since 1970, from 0 to 2^53 - 1. Left out when the person stops it themselves |

A 4840 reads, on one line and with every digit written out:

```json
{"at":1766480000000,"author":"9c..","key":"4f..","share":"a1..","until":1766483600,"v":1}
```

- An event of either kind with more than 1024 bytes of content is ignored before anything in it is
  read. Kannu's own have under 300.
- The keys can come in any order, and an app ignores a field it does not know. It ignores an event
  with another `v`, with a field missing or of another type, or with one outside these limits; one
  whose text is not valid UTF-8; and one with an object that has a key twice. An `until` before
  `at` is within the limits, since another phone's fast clock can push `at` ahead, see below.
- MLS vouches for the sender. A 4841 counts only for a share of the account that sent it.
- A 4840 or 4841 is sent once Marmot says that it was published, and not before:
  `MARMOT_SEND_ACCEPT_DISPOSITION_PUBLISHED` in Marmot C, `Published` of `SendAcceptDispositionFfi`
  in uniffi. Its two other answers, accepted and pending, and completion unknown, both count as held
  back here. Marmot holds an event back while the group settles, which is for a second or more after
  it took in a change of members, and drops it without another try when the settled group refuses it
  [2]. An event held back is not sent again. The device that sent it finds out at a later wake, from
  its own row in Marmot's storage: the row has a `source_epoch` once the event is published. Run on
  2026-12-23: the row of an event that was published at once has one. Read in MDK's code at 0.21.0
  and not run: that a held back one gets it later, and that Marmot does not mark the row of one it
  dropped. So a row that has none an hour after it was sent counts as refused. The hour is
  Judgement.
- A row in Marmot's storage marked `invalidated` counts for nobody. Marmot marks one so when the
  group went on without the change it was sent after. So an app judges a group's stored rows again
  when it opens the map and when the group changes, and keeps no 4840 or 4841 only because it once
  arrived.
- Of one account's 4840s in a group the one with the highest `at` counts, and of two with the same
  `at` the one with the higher `author`. An older one that arrives late, or a repeat, changes
  nothing. When the one that counts has ended, no older one takes its place.
- A device sends an `at` above the highest it knows from its own account in that group, whichever
  device sent that one, also when its own clock is behind. The guest rooms' mute has the same rule.
- A 4841 ends the share with that id under every key it had or gets, also when it arrives before
  the 4840. That is why the id is not the key: a Stop on a computer can cross a change of key on
  the phone.
- A 4840 no longer counts once its `until` is reached or its `at` is 7 days old, by the reader's
  clock. One whose `at` lies more than 7 days ahead is ignored when it is read, for `at` too.
- An app that starts later reads both kinds from Marmot's storage: `marmot_messages` with `kinds`
  in Marmot C, `messages(accountRef:groupIdHex:limit:kinds:)` in MarmotKit.

4840 and 4841 stand for nothing in the registry of kinds [40], read on 2026-12-23. Kannu uses 4810
to 4813, 4820 and 4821, the feed's design takes 4830 and 4831, [the status](#the-status) 4850, and
[money between friends](#money-between-friends) 4860 to 4863.

### A position's event

A Nostr event of kind 34830. Of kinds from 30000 to 39999 a relay must keep the newest event for
each key and `d` tag, and may drop the older ones [51]. 34830 is not in the registry [40] either.
Mismeet's 31122 is not used again, since its content differs.

| Part | Value |
| --- | --- |
| `pubkey` | The 4840's `author`, a key made for this share alone. It names neither the account nor the group |
| `created_at` | The time of sending, at least one second above the last one sent under this key |
| `tags` | Exactly `["d","position"]` and `["expiration","<seconds>"]` [66], in that order. The seconds are `created_at` + 86400, whatever the share's end is: a share until the end of the day would otherwise write the phone's midnight, and with it the phone's time zone, for anyone to read |
| `content` | Base64, in the standard alphabet and padded, of 12 random bytes, then the AES-256-GCM encryption of the text below under the 4840's `key` with those bytes as the nonce and the 32 bytes of `pubkey` as associated data, the tag of 16 bytes last, as in [Events in the room](#events-in-the-room) |
| `id`, `sig` | As NIP-01 has them, signed by the share's key |

The text is a JSON object, written with its keys in alphabetical order and filled with spaces at its
end to exactly 256 bytes, so that every `content` has 380 characters and the size does not tell a
position from an end:

```json
{"acc":12,"lat":60.169856,"lon":24.938379,"ts":1766480000,"v":1}
```

| Field | Value |
| --- | --- |
| `v` | 1 |
| `ts` | When the phone measured the position, in whole seconds since 1970, from 3600 before `created_at` to `created_at`. One that the satellites' clock dates later is written as `created_at` |
| `lat`, `lon` | WGS 84 degrees, at most 6 decimals, from -90 to 90 and from -180 to 180 |
| `acc` | The accuracy in whole metres, from 0 to 100000. A position without a known one is never sent |
| `end` | `true` in the closing event, whose text is `{"end":true,"v":1}` |

What a reader does with the text:

- It reads the keys in any order and ignores a field it does not know, so that a later version can
  add one.
- `v` has to be 1.
- With `end`, `true` makes it a closing event whatever else is there, and any other value makes the
  event invalid.
- Without `end`, a position needs `ts`, `lat`, `lon` and `acc`, each a number within its limits,
  `ts` and `acc` whole ones.
- Text that is not valid UTF-8, or an object that has a key twice, makes the event invalid.

The fields are Mismeet's [67] without altitude, speed, direction and battery level. A device writes
numbers with a point, without an exponent and without zeros it does not need, whatever language
the system is set to, and reads any number JSON allows and a double can hold, see
[Limits that stay](#limits-that-stay), whatever the language too. Both ways of
getting that wrong were there: C's `strtod` stops at the point under a Finnish locale, so 60.169856
read as 60, which `kannu_core` did until 2026-12-23, and Kotlin writes a small number as `1.0E-5`.

Two events every platform's tests can open, made with Node's own AES-GCM and the guests' page's
signing code. The share's secret key is 63 zeros and a 3, `key` is the bytes 00 to 1f, the nonce
is a0 to ab, and the 32 bytes of extra randomness of BIP-340's signing are zeros. The first is the
position above, sent at 1766480005. The second ends it a second later:

```json
{"content":"oKGio6SlpqeoqaqrnTodTibpOI5QSaW/Zg7i5EacdyGkjnpZqiIE6hDFVzvgQmnGnBpgCmawJrx6WLnIcC1wfFrgKk5xcikohkq0zZScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNCARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6lyUKdLjY1KRRMIsso70VWfmPqYysel6GpM15A=","created_at":1766480005,"id":"b672e529a87f8f566256a1020a909d9d6697a140e5236c18f31b811e32bae78b","kind":34830,"pubkey":"f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9","sig":"63e7c45612a53f568cd26a1a90f8ad8d37efae0776b7b3b25650317f28a7c0fc4e14910f72c6e0ca90d80e03c243165afb7647127ad01fe7271009ee22274aa7","tags":[["d","position"],["expiration","1766566405"]]}
{"content":"oKGio6SlpqeoqaqrnToZQyHpOMsQEOL/JQzi5EHReTCyl2JMvC4Gpl+LVSHyVmffjwJzHX+8JOgpWqPZZztmaELwOl5hfit+hFClkJScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNCARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6lyUKdLjY1KRRMIsg9o82mGapdkW8SNe6aBqmU=","created_at":1766480006,"id":"ed7fa35d4745c04a9bb19a770250d149885ea01b66732b5b7bd4f6ab30a2f7d4","kind":34830,"pubkey":"f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9","sig":"d5818f186909e8228c7fd175468032758ad0d4a667c73fe89d13af7eaa63f2d278dcb945ff4ec0555dcebfa9718229746c7271bfc33f5bdec836a4719d906707","tags":[["d","position"],["expiration","1766566406"]]}
```

### What the device that shares does

When it sends:

- When the share starts, when Kannu comes to the front and when the person asks. On an iPhone when
  the phone leaves a circle of 150 m around the newest position it measured, sent or not, on a
  significant change of location, and in a background refresh asked for 4 hours after the last send,
  or at the share's end when that comes first. While Kannu is on an iPhone's screen, ordinary
  location updates run too, and it sends 150 m from the last position it sent. On Android every 10
  minutes, as near as the system lets it, moved or not, so that the times say nothing of movement.
  The figures are Mismeet's [67], except that the ordinary updates are Claude's.
- Never twice within 60 seconds under one key, apart from the closing event. So the first position
  under a new key is not held back. A send that no relay took does not count.
- One look at the groups serves every share of the account, at most once in 60 seconds, so that two
  shares never have the phone connect to the same relay twice in a minute. Shares started at
  different times go out together from their second position on, which can hold one back for up to a
  minute more. These look for themselves at once: a start, the first position of a share, the first
  one under a new key, and a send that has a refused 4840 to send again.
- After a look in which a group's relays gave no answer, every share there waits until 60 seconds
  after that look, the first position and a refused 4840 included. Only a start always looks for
  itself.
- A position that the 60 seconds held back, or that no relay took, goes when they are over or at the
  next chance, as the newest position known by then. Otherwise a person who drives off within the 60
  seconds would stand at the start until the next wake, hours later.
- With shares in several groups, one position goes out as one event for each group, each under
  that share's own key.
- Before each send, and before a start, the group's relays have to answer in that very call, see
  [Proof that a relay answered](#proof-that-a-relay-answered). Then it looks at the share events of
  its own account and at the group's roster: the members, the number of devices of each, and the
  group's epoch, which Marmot gives in one answer, `marmot_group_roster` in Marmot C and
  `groupRoster` in MarmotKit. If any of this fails for a group, it sends nothing there, and the
  share says that no relay answers when that was why.
- A position goes out only within 10 seconds of the relays' answer, Judgement, looked at right
  before it leaves. With several groups in one send, one whose turn comes later than that has got no
  answer. A position that has become more than an hour old while the relays were asked goes nowhere.

When the share gets a new key:

- When the roster is not the one saved before its last 4840: a member, a number of devices or the
  epoch differs. Devices count, not only accounts: an account's new device cannot read an old 4840,
  and a device taken out still has the key. Every device that comes or goes raises the epoch, so a
  lost device swapped for a new one between two looks shows too. Marmot's own upkeep raises it as
  well, which costs one more 4840 each time.
- When its last 4840 is 6 days old, or dated more than 7 days ahead of the phone's clock, which a
  reader ignores.
- When the phone's clock was set back, so that it shows more than 600 seconds less than the last
  event under that key: a `created_at` above that one would be too far ahead for a reader.

A new key goes in this order, and each step waits until the one before it is done:

1. Save the new keys, with the roster looked at.
2. Send the position under the new key. One relay is enough.
3. Send a 4840 with the same `share` and `until` and the new `author` and `key`, and wait until it
   is published.
4. Send the closing event under every older key that may still have a position out, and delete that
   key. First look again whether the group still has the newest key, or the share has ended: another
   send may have made a newer one meanwhile.

Until the 4840 comes, nobody can ask for the new position and the old one counts. Once it comes, the
new position is there. So a phone put to sleep at any point leaves the person on every map, one
opened before it and one opened after it, and goes on from the saved keys at the next wake. When the
roster changed again before the 4840 was published, it makes the keys anew, since someone who has
left may get the 4840 that waits. The keys it gives up belong to step 4 too.

A 4840 that Marmot holds back is not sent a second time while it waits, and the next positions go
under the new key all the same. One that was refused or is marked `invalidated` goes again at the
next send: under the same keys with a higher `at` when the roster is as it was, else under new ones.

A share's first 4840 goes before the first position, which can take up to 45 seconds to measure, so
that the group sees the share at once. A start that has a position in hand sends it in the same
call, right after the 4840, by the relays' answer that the start already waited for. It does so only
when:

- Marmot published the 4840 in that call.
- The roster, read again, is the one that the answer gave, its epoch too, and the device is still in
  the group.
- At most 10 seconds have passed since the answer, Judgement. A removal that reaches the relays in
  those seconds, and not yet the phone, is not seen, as one is not that comes right after the answer
  to any send.
- No Stop and no signing out came in between.

Else the position goes with the next send, which is due at once and asks the relays itself.

So a removed member can read nothing sent after the group's relays could have told the phone of the
removal. What is left is under [Proof that a relay answered](#proof-that-a-relay-answered).

A start ends in one of three ways:

- No relay answers. Nothing was sent and nothing is shared, and the app says so.
- Sending the 4840 fails. The app ends the share at once and says that it could not start. The 4840
  may have gone out all the same, so a 4841 is owed as after any Stop.
- Marmot published the 4840 or holds it back. The share runs.

How a share ends:

- Stop, in this order: note on the device that the share has ended; end the watching or the service
  when no other share needs it; send the 4841 and, at the same time, the closing event under each
  key that may still have a position out, since the group's relays can be silent while the
  positions' answer; delete the keys and then the note. All this waits for no look at the group.
  Beside it the app looks whether another device of the account has a newer share there, which the
  Stop ends too. What is left goes at the next wake or start.
- Stop and signing out wait for no start and no send that is under way. Each of those looks again,
  after every wait and right before each thing that leaves the phone, whether the share was stopped
  meanwhile, and sends nothing more if so.
- Stop says how far it came: the group was told and no position is left on a relay; it ended here
  and the rest goes later; or something is left and the phone could not write that down, which every
  later step tries again. After the last one the app must not say that all is done. The first one
  is never said of a 4841 or a closing event that did not go out, whatever the clock shows.
- The 4841 is done when it is published. A closing event is done when every relay in the list has
  taken it: one relay is enough for a position, and the other would go on handing out the old one.
  After a Stop both are tried until they went out, whatever the phone's clock says, since that clock
  can be ahead: a closing event whose position has expired by it is dated one second after the last
  event, and dated now when no relay takes that. After any other end, and after a restart of the
  app, each is given up once it changes nothing by the clock: a closing event when the last position
  under that key has expired, a 4841 when its 4840 no longer counts.
- Until the note is gone, one way to wake stays: the background refresh request on an iPhone, and a
  job that waits for a network on Android.
- A start whose 4840 could not be sent is stopped the same way, at once and by the app, since the
  4840 may have gone out all the same.
- At its own time a share ends without a 4841, since every reader knows `until`. The last position
  has up to a day left on the relays, so the closing event goes at the next wake: on an iPhone the
  refresh asked for at the share's end, on Android the next alarm. It does not go at the second of
  the end, which would write the phone's midnight again.
- A newer 4840 of its own account with another `share` ends its share: it sends the closing events
  and deletes the keys. It sends no 4841, since the newer 4840 has taken the share's place.
- A 4841 for its share has it do the same, its own one too from the moment Marmot has it, sent or
  still held back.
- Leaving a group: Stop first, then leave, since nothing can be sent after it.
- Being removed, or this device being taken out while the account stays: the closing events, which
  need no group, then the keys go. The 4841 cannot be sent, so the note stays, without a key, until
  the 4840 no longer counts. When the device is in the group again before that, it sends the 4841.
  Otherwise the old 4840 would show the person as sharing after a new invitation, with no device
  that shares. Where the account stays, Stop on another device of it does the same at once.
- The permission taken away: a Stop, made when Kannu next runs, since an iPhone tells only an app
  that runs [68] and starts none without it, and Android ends the app. Until then the others see the
  share and its last position. A change from Always to While Using, or to a rough position, ends
  nothing.
- Signing out: write the mark of [Signing out](#signing-out), and right after it end every share on
  the device, so that no position leaves from then on. Telling the groups and the relays runs beside
  leaving the voice rooms, neither waiting for the other, before the library's call and for at most
  10 seconds in all. Then the keys, the notes and the map's pictures go in any case, and the
  iPhone's circle, significant changes and refresh request end, so that nothing wakes the app. What
  was not taken back is named in the notice: "Your last position can stay readable to the group for
  up to a day". A share on another device of the account goes on.
- Deleting the app sends nothing. Relays are asked to drop the last position after 24 hours. Not
  checked: whether the shares' keys stay in the iPhone's Keychain after that, and what a start does
  with shares it finds there without the group's storage.

### Proof that a relay answered

A phone that has not heard of a removal goes on sending under a key that the removed member has. A
connection can be open and silent, after a change of network or when a relay hangs, and then nothing
on the phone says so. Run on 2026-12-23 on the CachyOS desktop, Marmot C 0.21.0, with a proxy that
kept the connection open and let nothing back: `marmot_catch_up_accounts` said OK after 0.11
seconds, `MarmotRelayLiveness` called the relay connected, and a member taken out during the silence
could read the next position. So `catch_up_accounts` alone is not enough on any platform.

Before a position or a share's first 4840 goes out, every platform takes these steps, and sends
nothing to a group that does not get through them:

| Step | Marmot C | MarmotKit's uniffi, for Swift and Kotlin |
| --- | --- | --- |
| 1. Read the relays of each group that is due. A group with none is out. Wait for the start of a second of the system's clock, at most its first 0.1. Then reconnect each relay once, and keep the `url` that this answers: step 4 looks for that spelling. A group with a relay that Marmot refuses to reconnect is out | `marmot_group_details`, `marmot_reconnect_relay` | `group_details`, `reconnect_relay` |
| 2. Every 0.1 seconds, ask for something that the account's worker has to answer itself. Within 0.5 seconds, what steps 3, 5 and 8 read is new; later or with an error, it may be old | `marmot_linked_devices` | `linked_devices` |
| 3. Read the recovery status of the account that sends, and of no other. It lists a group until each of its relays has answered on the new connection | `marmot_account_recovery_status` | `account_recovery_status` |
| 4. Read which of the account's relays are connected | `marmot_account_relay_liveness` | `account_relay_liveness` |
| 5. Read the state of each group. It takes in what others change only while its `lifecycle_state` is `Stable` and `convergence_parked` is false | `marmot_group_mls_state` | `group_mls_state` |
| 6. The first time that a group passes steps 2 to 4 and not step 5, tell Marmot that the connection works again, so that it sends what waits at once | `marmot_notify_connectivity_restored` | `notify_connectivity_restored` |
| 7. Look at the list alone every 5 to 20 ms until it named each group once, counted from step 1 on and not from a listing that was there before. For the groups it has not named within 2 seconds, do step 1 once more, and never a third time | `marmot_account_recovery_status` | `account_recovery_status` |
| 8. Go on with a group once the list named it since step 1 and it then passed steps 2 to 5 in every round for 3 seconds on end: the worker answered in time, `catching_up_group_ids_hex` did not name the group, all its relays were connected, its state was the right one and its epoch the same. Only then read its roster. The seconds begin again after each round that fails and after two rounds more than 1 second apart. A group that has not got there 10 seconds after step 1 is out. When over 5 seconds lie between two rounds, by a clock that counts sleep, the device slept and every group is out | `marmot_group_roster` | `group_roster` |

The uniffi names were read at MDK's 0.21.0 tag and not called.

Each step closes a gap that was seen in a run, or in the code where that is said:

- Step 2: Marmot answers steps 3, 5 and 8 from a copy that the account's worker renews only when it
  is free. While it sends a chat message to a silent relay, about 12 seconds, no group is listed and
  the roster is the old one. Read in MDK's code at 0.21.0, and run with two messages that waited for
  such a relay.
- Step 4: the reconnect answers OK as soon as it dials, and Marmot lists a group only once the
  connection is made. When nothing answered that dial, or the relay closed it at once, a position
  went out over the dead connection.
- Steps 5 and 6: Marmot renews this device's own keys in a group it joined 75 to 105 seconds after
  the last change there, and then every 24 to 36 days, which is a change like any other. While such
  a change waits for a relay, Marmot stores what the others change without a look at it. After a
  silence the relay had answered, no list named the group, and 15 seconds later the roster still
  held a member who had been taken out: a position went out under a key of theirs. Marmot sends the
  waiting change again after 30 seconds, then after twice as long each time, up to an hour
  (`crates/marmot-session/src/runtime.rs` at the 0.21.0 tag). Without step 6 the group had no
  position for the 2 minutes that the run waited.
- Step 7: not being on the list is no sign of an answer. Before Marmot looks at a group again after
  a reconnect it reads each relay's information document, one relay after another and for up to 10
  seconds each, and until then the old, empty list stands. It asks again when the document is 60
  minutes old, or 5 after a try that failed. And it never lists a group whose relay refused it or
  gave it no progress six times in a row, one whose copy it calls unrecoverable, or one whose
  missing change it gave up looking for (`recovery_runner.rs` and `recovery_runner/select.rs` of
  `crates/marmot-app` at the 0.21.0 tag). The document was run on 2026-12-23, with a relay that
  takes 8 seconds for it and is silent on the new connection: nothing went out. The three kinds of
  group are read, not run; they get no answer. Read too: a relay that says nothing cannot bring its
  group to the second kind within a proof, since a request without an answer does not count as one
  without progress.
- The 3 seconds: Marmot takes a change of a group in once no other came for a second, at most 5
  seconds later (`crates/cgka-engine/src/canonicalization.rs` at the 0.21.0 tag).

Measured with the same setup, at a load of 22 to 38 on that desktop:

| What | Time |
| --- | --- |
| Until the reconnect returned | 1 to 190 ms |
| From then until a group with a silent relay was listed | 9 ms to 0.85 s |
| From then until a group with a relay that works was off the list | 36 to 160 ms |
| From then until a removal missed in the silence was in the roster | 1.1 to 1.7 s |

It costs, for each send, one new connection to each relay of the groups that are due, or two when a
group was not listed, two requests and at times one read of the relay's information document on
each, and about 3.2 seconds, or 10 with a silent relay. The wait for the start of a second adds up
to 0.9, half a second on average. While the account sends chat messages to a silent relay, the
reconnect waits for each of them, about 12 seconds, and the last question of step 2 for up to 10:
about 20 seconds with one message, longer with more. Of 15 chat messages sent during 12 such
reconnects all arrived, none slower than 15 sent without. The cost in battery on a phone is not
measured.

The first position of a share, on 2026-12-23, over the core and Marmot with a relay on the same
desktop and a load of 20 to 27, from the tap until the relays had it: 3.2 seconds, the median of 12
starts 40 seconds apart, and 8.1 at worst, before step 1 waited for the start of a second. The other
member's map showed it at 3.2 and 8.1 too. The app has a position in hand there when the person taps
and hands it to the start. A start without one leaves the position to the next send, which asks the
relays again: 6.6 seconds, the median of 6 starts, and 16.1 at worst. The relays of the positions
were a fake in memory, so what the network takes comes on top.

How often the list names a quiet group after a reconnect, measured on 2026-12-23 on the CachyOS
desktop with a relay on the same machine that held each answer back for the time given. Each row
counts every group after every reconnect; the load was 8 to 34, with other builds beside it, where
nothing else is said:

| Time to the relay | Reconnects apart | Never named |
| --- | --- | --- |
| None | 1 s | 501 of 900 |
| None | 61 s | 95 of 210 |
| 1 ms | 1 s | 105 of 280 |
| 2 ms | 1 s | 43 of 280 |
| 5 ms | 1 to 3 s | 71 of 780 |
| 10, 20 and 100 ms | 1 s | 0 of 840 |
| 40 ms | 1 to 3 s | 12 of 3,600 |
| 40 ms | 61 s | 0 of 210 |
| 40 ms, at a load of 24 to 58 | 61 s | 12 of 360 |
| 300 ms | 3 s | 0 of 600 |

Marmot names a group only when it looks at it between the new connection and the relay's answer, so
the time to the relay decides. With no time to the relay, telling Marmot that the connection works
again or two or three reconnects at once made a listing likelier at best, never certain.

What this does not cover, with what was run and what was only read in MDK's code at 0.21.0:

- A relay that answers but holds the removal back. The phone cannot tell, and goes on under the old
  key until another relay or a later answer brings the removal. Not run: it follows from the steps.
- A removal that comes after the last round is seen at the next send. The roster is never older than
  that round, also when the account began to send something since.
- A group with a relay that is not on the account's own lists. Marmot refuses to reconnect it,
  "relay is not configured for this account", so such a group gets no proof and shares nothing. Run.
- A busy account gets its positions late. While chat messages wait for a silent relay its groups get
  none. After a silence the worker was also busy for about 12 seconds with messages of its own that
  had waited, by Marmot's audit log. And step 6 asks every account that runs on the device, so
  another busy one can hold that send up. The position goes with a later send. The last of these is
  read, not run.
- A group with several relays needs an answer from each. While one of them is down, this device
  sends no position to that group, also when the others answer, and one that is away for good stops
  the sharing until the group's list of relays is changed. Kannu's own groups have one relay today,
  `Configuration::defaultRelays`, so this takes a group that another Marmot app made, or a Pi relay
  beside the public one. Accepted for now, Claude, 2026-12-23: a removal may lie on the relay that
  does not answer. Read, not run.
- A relay that states no `max_limit` in its information document. Marmot may then not count its
  answer as whole and lists the group on, so that nothing goes out. Read, not run.
- A relay less than about 5 ms away, on the same machine or in the same house, often counts as one
  that does not answer, by the table above, and the send is lost. So the relay tests for the map put
  20 ms each way before the test relay. A relay a group reaches over the internet is farther. A Pi
  relay in the house of one of the members reaches that member through Tailscale Funnel, whose time
  was not measured.
- A member who joined less than about 15 seconds ago gets no answer, and the start says that no
  relay does: Marmot does not list a group in that time (`MAINTENANCE_POST_EOSE_GRACE_SECS` in
  `crates/marmot-session/src/runtime.rs` at the 0.21.0 tag). Run: 10 of 10 reconnects in the first
  15 seconds were not listed, and all later ones were.
- A relay that refuses the request on the new connection counts as one that answered, since it did,
  until Marmot has given it up. Read, not run.
- A sleep of under 5 seconds during the proof starts the 3 seconds again and nothing more. A listing
  that begins in the milliseconds between the look before step 1 and the reconnect counts although
  it is from before it.
- A removal that Marmot fails to apply. The group stays `Stable`, with `convergence_parked` false,
  between its tries, and only the 12th failure in a row parks it, after waits of 1 second that
  double up to 300 (`crates/cgka-engine/src/distributed_convergence.rs` at the 0.21.0 tag). Until
  then the removal is not in the roster, and nothing that Marmot C or uniffi gives tells of it.
  Read, not run.
- A phone so slow that the list names the group more than 2 seconds after both connections: it gets
  no answer. The slowest seen on the desktop was 0.85 after the reconnect.
- A group that changes more than once a second for longer than the wait. Read, not run.
- One group with a silent relay holds the shares in the account's other groups up for the 10
  seconds, at every send while it lasts.
- The notices on history that Marmot may lack, `notices` in the same answer, are not judged.

Open: positions that are lost although the relay answered. Marmot then lists the group on, for 5
seconds or until the next reconnect, so the proof gives no answer and nothing goes out. That is safe
and leaves the others with an older position. With 40 ms to the relay and reconnects 61 seconds
apart, as in a real share, 135 of 210 groups were off the list within 0.2 seconds, 41 after about 5
and 31 not within 10. One part of it is understood: Marmot counts in whole seconds what a relay
owes, and when the new connection and the answer fell in two different seconds 6 of 9 groups stayed
listed. So step 1 waits for the start of a second. That helped and did not end it: 2 of 280
reconnects made so were listed for over 0.3 seconds, against 22 of 560 made later in the second; in
a second run it was 3 of the first 140 and 19 of the last 100. At 61 seconds apart and a load of 24
to 58 it was 11 of 48, against 19 of 48 at any time of the second, and 1 against 6 were listed for
so long that the 10 seconds were not enough. With one more reconnect for a group that is still
listed after 2 seconds none was: 0 of 48, the longest 5.1. That is not built and is the first thing
to try. Still to be measured before release: how many sends of a real share get no answer, a minute
and ten minutes apart, on a phone and over the public relay. The other way is a proof that MDK
itself hands out.

Open: a start that is refused for a minute. In the relay tests of 2026-12-23, with 20 ms each way
and a load of 4 to 26, a member who had just been invited again got no answer in 10 of 30 runs, and
one who had just joined for the first time in 3 of 33, each at every try for the minute that the
test waits. Five of these runs logged what Marmot said: the relay was connected, and the group stood
on the recovery list from before the first new connection until after the last of six, 11 seconds
apart. So a further reconnect is no cure for it. Nothing goes out meanwhile, and the person can
start again later. Marmot's own code waits 30 seconds and more between two tries at what it misses,
which would fit; which of its waits it is, and how long the list stays so, was not looked at. In 3
of 5 runs a start or a send within seconds of others got no answer either.

Run too, each on its own, and nothing went out: a relay that takes the new connection and then says
nothing, one that never answers the request for it, one that closes it at once, and one that also
takes 8 seconds for its information document. With the same document and a relay that answers, a
position went out. Nor did anything go out while chat messages, sent right after the removal, waited
for the silent relay. A quiet group had an answer in 15 of 15 proofs right after one another, in
each of four runs, and in 14 of 15 before step 1 waited for the start of a second.

### What the device that watches does

- It asks the relays only while the map is open, for `{"kinds":[34830],"authors":[<the open
  shares' keys>],"#d":["position"]}`, for the shares of the group's members now and no others, and
  again when one of those has another `author` or `key`. The subscription ends with the map.
- It checks the id, the signature, the kind, the exact tags and the length of the content, opens it
  with that share's `key`, and ignores an event whose text is invalid by the rules above.
- It judges an event for every account whose counting 4840 names its `pubkey`, each with that
  4840's own `key`, and keeps what it took for each account and key apart. A member can copy
  another's `author`, with a wrong `key` or the right one, and neither may take the other person off
  the map. Nothing proves a position: MLS vouches for who sent the 4840, and a member can send any
  place as their own, another member's too.
- It ignores an event that is not newer than the last one it took from that key, where the lower
  `id` counts at the same `created_at` as in NIP-01 [51]; one past its expiration; one dated at the
  share's end or later; and one under a key that a newer 4840 replaced, a closing event too.
- One dated more than 600 seconds ahead of its own clock has to wait. It keeps the newest such event
  for each key and takes it once its date is no longer that far ahead, since a relay hands an event
  to an open subscription once.
- An event it ignored for its key is not taken: it counts when a relay hands it over again under a
  4840 that names it.
- A closing event takes the person's position away. Until the 4841 comes the share still runs,
  without a position.
- A position on the screen stays through a change of key until the first event under the new key
  comes. It goes when it is 24 hours old, by its `ts`, or its event expires. With another `share` it
  goes at once.
- The age shown comes from `ts`, never below zero.
- Only a member of the group now is shown. So the device looks at the roster and the stored 4840s
  and 4841s again each time the map opens and at each change of the group. A look that fails is
  repeated after 1 second, then 2, 4 and so on up to 64, and until one works the map stays as the
  last look had it, apart from what time ends. A look that began before this device was told that it
  is out of the group does not put it back in. Marmot tells of a change that this device made as
  `GROUP_STATE_UPDATED`, and of one that another member made only as `GROUP_EVENT` with a kind such
  as `EPOCH_CHANGED`, seen for a member who came and one who was taken out on 2026-12-23. An app
  that listens to the first alone keeps a removed person on an open map.
- Expired is judged by the device: relays "SHOULD" delete an expired event and "MAY" keep it [66].

### Limits that stay

Each of these would take a rule that costs more than it gives. Judgement, Claude, 2026-12-23:

- A 4840 that Marmot held back and then dropped is sent again only after the hour that its row is
  waited for. Until then the others get no position under the new key. Marmot tells of the refusal
  with `QueuedIntentRefused`, which names the group and not the event, and Kannu does not use it
  yet. Read in MDK's code at 0.21.0, not run.
- Every look at a group reads every 4840 and 4841 it has stored, and Marmot keeps them. A member
  with an app of their own could send thousands and slow the map, the sends and the starts of the
  whole group for good. What bounds it: an event is at most 1024 bytes, looks that come together
  become one, and a Stop's closing events wait for none; its 4841 waits for one such read. How slow
  it gets was not measured. An app that reads only what came since its last look would not have
  this.
- A new key that the first phone makes by itself, in the seconds in which the person starts a share
  on a second phone, can get the higher `at`. The first phone's share then goes on and the second
  one's ends, which the bar on each phone shows. A start brings the groups up to date first, so it
  takes a crossing of seconds.
- A 4840 dated over 7 days ahead is ignored, and counts for an app that reads it once its date is
  nearer than that. It takes a phone whose clock is more than a week ahead and a relay that takes
  its events all the same.
- An event is ignored as a whole when any number in it is one that a double cannot hold, such as
  `1e999` or `1e-999`, or when a value in it lies inside more than 32 objects and lists, also in a
  field that the app does not know. Kannu writes neither.
- When a phone cannot write a stop down, it first tries to keep an empty list of shares in place of
  the one that has the share running, which a full disk may still allow. An app closed then has
  forgotten its shares in other groups too: they send nothing more, and count for the group until
  their `until` or for 7 days at most.
- When not even that works and Marmot does not have the 4841 either, an app that is closed before a
  later step succeeds runs the share again at its next start. It says so at the Stop. A Stop that
  was written down and did not reach anyone goes on after a restart, but then the clock decides, and
  one that is far ahead gives it up.
- After a restart, a share whose Stop could not be written down and whose 4841 Marmot still holds
  back is listed as running until the first look at the group. So an app goes on with what is left
  before it shows its own shares.
- A removal, or an invitation's acceptance, that this device could not write down before it was
  closed: the share runs again after the next start until the first look at the group. That look
  ends it while the invitation still waits for its answer, and no longer once it is accepted.
- Kannu sets no retention of messages. In a group where another Marmot client turned one on that is
  shorter than a share, Marmot deletes the 4840 with the messages, so an app that starts later shows
  nobody until the next 4840. Read in MDK's code at 0.21.0, not run.
- A phone whose clock is far ahead shows nobody its position. A relay may refuse such an event, at
  15 minutes in the settings strfry comes with [92], and the text for a position no relay takes
  helps.

### The relays for positions

A fixed list in `Configuration`, as guest rooms have, never taken from a 4840: a member could
otherwise point the others at a server of their own and learn their addresses. It is
`wss://relay.primal.net` and `wss://nos.lol`. A device sends each event to both, and it asks both. A
position is sent once one of them took it, and a closing event once both did, see
[What the device that shares does](#what-the-device-that-shares-does). A refusal that begins with
`duplicate:` or `replaced:` counts as taken, since that relay has the event or a newer one of the
same key. A send waits for the relays for at most 5 seconds in all, Judgement.

The connection for positions is Kannu's own, apart from Marmot's, and never signs in. nos.lol and
nostr.mom open one with a NIP-42 challenge, which stays unanswered: an answer signed by the account
would tell the relay whose the share's key is.

What relays do with kind 34830, tested on 2026-12-23 from the CachyOS desktop, one run each: four
events of one key made for the test, with 284 random bytes as content.

| Relay | What happened |
| --- | --- |
| `relay.primal.net`, `nos.lol`, `nostr.mom` | Took the first event and gave it to a query by author and `#d`. Took a newer one, handed it to a waiting subscription, and gave a query that one alone. Refused an older one: "replaced: have newer event". Refused one already expired: "invalid: event expired". Still gave the newer one 595 seconds after the test began and no longer at 620, with an expiration of 600 |
| `relay.nostr.net` | No answer to three events within 15 seconds each, and a query gave nothing. Refused the expired one in the same words |
| The Pi relay | Refused: "blocked: this relay only stores its owner's and members' events", and the expired one as the others did |

- nos.lol and nostr.mom name one key as their operator's in their own descriptions, so a third
  relay would add no other operator, and one more place that sees when a share's phone sends.
  `wss://relay.nostr.net`, Mismeet's second choice, had answered for its kind on 2026-11-09 [67].
- Mismeet's record says that nos.lol answered no event from 2026-11-05 on [67]. It has taken Kannu's
  own on several days from 2026-12-05 to 2026-12-23. While one of the two is away, positions go on
  through the other, and closing events wait for it. The test is repeated on several days before
  release.
- NIP-40 asks a client not to send expiring events to a relay that does not support it [66].
  relay.primal.net, nos.lol and nostr.mom name it in their descriptions, read on 2026-12-23. A
  relay added later is looked at the same way.
- The Pi relay needs a row in its write policy first: kind 34830 with exactly the two tags, an
  expiration 86400 seconds after `created_at`, 380 characters of content, and a limit for
  each key and each address.
- relay.primal.net is also the group's own relay, so one company sees both, see
  [Who learns what of a share](#who-learns-what-of-a-share).

### Sending while Kannu is closed

On an iPhone:

| Part | How |
| --- | --- |
| Permission | "While Using" first, then "Always". Only Always lets the system start a closed app for a significant change or a region, and an app can ask for it once [68] |
| Waking | Significant changes, after 500 m or more and at most every five minutes [69], and one circle of 150 m around the last position with `CLMonitor`, made again under the same name at every start [70]. A `CLServiceSession` for Always, made again at once when the system starts the app [71] |
| Time at a wake | About 10 seconds, more with `beginBackgroundTask`, by Apple's archived guide [72]. Whether that is enough to open MarmotKit, catch up and send is measured first |
| Background App Refresh | With it off for Kannu or the whole phone, the system wakes no app for a region [72] or a significant change, and hands over neither while the app is open [85]. Low Power Mode turns it off too [86]. So Kannu reads `backgroundRefreshStatus` when a share starts and when it comes to the front. While that is denied or restricted, the share's row says that others see the person move only while Kannu is open, which the ordinary location updates see to. For denied it says where the setting is. For restricted it asks for nothing, as Apple's page has it [86] |
| After a restart | The circle is gone [70], and Apple's page on significant changes says nothing of a start after one [69]. Kannu makes the circle again when it next runs. Tested on the phone before the texts are final |
| Rough position only | With Precise Location off, circles cannot be watched [73]. Significant changes and the refresh are what is left |
| A phone that stays put | `BGAppRefreshTask` [74]. The system picks the time |
| Settings | `UIBackgroundModes` gets `location` and `fetch`; `BGTaskSchedulerPermittedIdentifiers`; the two texts for While Using and Always |
| Keys | In the keychain, readable after the first unlock and on this device only, as MDK keeps the account's [41] |

An iPhone sends when it moves, so a relay can see from the times that this share's phone moves.
Mismeet names the same leak [67]. If a wake proves too short, a share with an end can run on a
`CLBackgroundActivitySession` [75] in place of the wakes, which needs no Always and keeps the
location running all that time.

On Android:

| Part | How |
| --- | --- |
| Service | A foreground service of type `location`, started by the person's tap while Kannu is on the screen, which Android counts as location in the foreground [76]. `START_NOT_STICKY` |
| Permissions | `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`, `FOREGROUND_SERVICE_LOCATION`, `RECEIVE_BOOT_COMPLETED`, `WAKE_LOCK`, and `POST_NOTIFICATIONS`, asked for with the location at the first share from Android 13 on. Not `ACCESS_BACKGROUND_LOCATION`: without it Android refuses to start such a service from the background [77], so a share pauses after a reboot, an update of Kannu and a stop by the system, with a notification to tap |
| Notifications refused | The share runs all the same. Its notice then stands only in the system's Task Manager and a paused share gets none [87], so the page before the question says so, and a paused share is shown at the top of Kannu when it opens |
| Stop in the Task Manager | Android ends the whole app without telling it [88]. The next start reads `ApplicationExitInfo`, and `REASON_USER_REQUESTED` [89] counts as the person's own Stop. Any other reason leaves the share paused |
| Position | The system's `LocationManager`, satellites and network at once, no Google services. A network answer good to 100 m is taken after 10 seconds, else up to 45, then the last known one if it is at most an hour old. Judgement on the 100 m and the 10 seconds |
| Timer | `AlarmManager.setAndAllowWhileIdle` for each send, and a wake lock from the alarm until the relay answers. In Doze such an alarm comes at most once in nine minutes and can come late [78] |
| Network in Doze | Android's page on Doze names no exception for a foreground service [78], and its code has one, read and not run. Tested before release with `dumpsys deviceidle force-idle` |
| Keys | In a file under `no_backup`, encrypted with a key of the system's key store |

Android's own page names a family's lasting share as a feature that needs the background permission
[76]. If Google's review or the tests say so, "until I stop" goes on Android, or that permission
comes.

The battery's cost is not measured on either phone, and no store text gives a figure before it is.

### Drawing the map

| Platform | Drawn with | Pictures from |
| --- | --- | --- |
| Android | MapLibre Native 13.8.1, the OpenGL build, BSD with two clauses [80] | OpenFreeMap's vector tiles, free and without a key [81], in styles of Kannu's own made from its Liberty and Dark |
| iPhone | MapLibre Native 7.1.0 for iOS [93] | The same |
| Mac | MapLibre Native 7.0.0 for macOS [94], once [the first try on the Mac](#the-first-try-on-the-mac) has held | The same |
| Linux | Kannu's own code: which pictures to show, their store and the maths in `kannu_core`, drawn by an item in C++ as `ScreenView` is | OpenStreetMap's own server, 256 pixel pictures [82] |
| Windows | The same core, drawn on a WinUI canvas | The same |

None is a web view. Google's Maps SDK needs a key, a project with billing and Google Play services;
WinUI's map control needs an account at Azure Maps; Qt Location would serve Linux alone. MapLibre's
Qt version needs Qt Location for its ready item [124], and for Windows it has only its bare core
[125].

Until 2026-12-23 the iPhone and the Mac were to have Apple's map [79], see [Decisions](#decisions).
What is lost with it: its satellite pictures, Look Around and its 3D view [126]. The two archives
for Apple have the same file name, so each is to be a binary target of its own in
`src/apple/KannuCore/Package.swift`, by address and checksum, as MarmotKit's two are. Not tried:
MapLibre on an iPhone or a Mac, and whether Swift Package Manager takes two whose archives hold a
framework of the same name.

| | iPhone | Mac |
| --- | --- | --- |
| Address | `https://github.com/maplibre/maplibre-native/releases/download/ios-v7.1.0/MapLibre.dynamic.xcframework.zip` | `https://github.com/maplibre/maplibre-native/releases/download/macos-v7.0.0/MapLibre.dynamic.xcframework.zip` |
| SHA-256 | `a1b648c78f3a226fbf3c615da67a1abcafa793f7f66cf9835c51808499647e6b` | `0379312ae349e362c2a70a65e69963fc61440c40387b8c98bd06040b013fcd3e` |
| Archive | 166,524,092 bytes | 114,139,281 bytes |
| In the app | 8.0 MB | 15.9 MB, for Apple's and Intel's processors |
| Runs from | iOS 15.5 | macOS 14.3 |

- On Mac and iPhone only MapLibre's dynamic framework is used, never the static archive, and nothing
  in Kannu links `sqlite3`. MarmotKit's library holds an encrypted SQLite under the usual names, and
  its makers warn that an app with a second one can end up with the wrong one and no encryption,
  without an error [127]. The dynamic framework takes SQLite from the system inside itself. The
  static archive leaves 31 of its functions to the app's linker. Both read from the archives on
  2026-12-23, not run.
- The styles are carried in the app. Out of Liberty come its layers of places, and names show in the
  local language, where it prefers English. Dark needs more: OpenFreeMap calls it not yet complete
  and abandoned by its makers [128], and it prefers English names too.
- MapLibre asks OpenFreeMap for the letters of each text it draws. So the names of people and places
  are drawn by the app's own views and never handed to MapLibre, and Kannu's icons are in the app.
- The credit is always visible on the map, with the real copyright sign in place of (c). On Android,
  iPhone and Mac it reads "OpenFreeMap (c) OpenMapTiles Data from OpenStreetMap", whose last two
  parts the licences ask for [81]. MapLibre's own shows it only behind an icon, so Kannu draws a
  line of its own. OpenStreetMap's guideline would allow it to fold away after five seconds [129];
  that it stays is Kannu's choice. On Linux and Windows it reads "(c) OpenStreetMap contributors",
  with a "Report a map issue" link, and may not be hidden [82].
- What OpenStreetMap's server asks for [82]: a `User-Agent` that names Kannu and its page, no
  `Referer`, each picture kept as long as the server's headers say or 7 days, only pictures that are
  on the screen, and an address that can be changed without a new version, so it is a setting. An
  old picture is asked for with its `ETag` in `If-None-Match` or its `Last-Modified` in
  `If-Modified-Since`, so both are stored with it, and an answer of 304 keeps the one there is.
- When no picture comes, the map still shows the people on a plain ground with a scale, and says
  that the map did not load.
- No picture is fetched before the person opens the map, and none because a message arrived. The
  first view is framed on the people and never closer than a few streets. Opened on a place, it
  follows [the rule of the square](#who-learns-what-of-the-map).
- The pictures on Linux and Windows are kept in a folder of Kannu's own that only the user can read,
  `~/.cache/kannu/map` and `%LOCALAPPDATA%\kannu\map`, at most 50 MB. MapLibre's own store gets the
  same limit. A sign-out empties it, on Android with `OfflineManager`, on iPhone and Mac with
  `MLNOfflineStorage`, whose `resetDatabaseWithCompletionHandler:` does it. There it is
  `Library/Application Support/<bundle identifier>/.mapbox`, and MapLibre's requests leave nothing
  in the system's cache of web requests, by its code at both releases.

#### The first try on the Mac

MapLibre's release for the Mac is the first since 2021, and its guide calls the platform "not
actively maintained" [130]. By its file it does not start as released: for Apple's processors it
asks for `libpng16.16.dylib`, `libjpeg.8.dylib` and `libwebp.7.dylib` under `/opt/homebrew/opt`. A
Mac without Homebrew's three libraries refuses to load it. With them macOS is expected to refuse
too, since the hardened runtime wants them signed by the same team. It uses none of the three: they
come from three flags in its build file [131]. Read on 2026-12-23 on Linux, not run on a Mac.

So the Mac gets one sitting of its own before its map is built. It opens a window, so Akira is asked
first:

1. A bare window outside the checkout, built with Kannu's Xcode, sandbox, hardened runtime and
   signing, with one `MLNMapView` on the centre of Helsinki and the Mac's archive as a binary
   target.
2. If it does not start, for the trial alone: an empty library put in place of the three with
   `install_name_tool -change`, and the framework signed again.
3. OpenFreeMap's Liberty, then Dark, and one mark that can be tapped.
4. The memory with `footprint`: the empty window, the map at rest, and after a minute of moving it.
5. MarmotKit linked into the same window: `otool -L` names no `libsqlite3` for the program, and the
   database of an account made there does not begin with `SQLite format 3`. `shared.sqlite3` is
   never encrypted and proves nothing.

It has held when 1 or 2, and 3 and 5 work, and the map takes under 300 MB more than the empty
window, Judgement. The app then takes a framework built from the source at that tag without the
three flags, about 10 GB of disk and 1 to 2 hours by one user's account [132], or a later release
without them.

If it does not hold, the Mac draws OpenStreetMap's pictures as Linux and Windows do, by the same
rules, through `MKTileOverlay` [133]. Not checked: whether Apple's map view then still asks Apple
for the area. If so, a view of Kannu's own draws them. The iPhone stays on MapLibre either way.

### The map on the device

Planned, not built, as of 2026-12-23. Akira, 2026-12-23, to the question where the weekly copy of
OpenStreetMap's places should lie: "lol what then just do it like comaps does so download to
device". Claude's reading: a person downloads the map and the places once, and then they work
without a connection.

CoMaps does it with files it makes from OpenStreetMap's data, one for each area. The app asks a
server of CoMaps' which map servers have them, and fetches them from there [151]. All of Finland is
8 files, 853 MB in the version 261105 [152]. So the device needs no server after the download, and
the download needs one. Kannu does the same in two parts. The rules are Claude's:

| | The places | The map under them |
| --- | --- | --- |
| What | All of Finland in one file, 4.1 MB packed: names, hours, phones, the search | The streets, buildings and water of an area the person picks |
| From | Kannu's own release on GitHub, see [Places on the map](#places-on-the-map) | OpenFreeMap, which lets an app do it [81] |
| On | Every platform | Android, iPhone and Mac. Not yet Linux and Windows |

- The map's first opening offers "Download Finland's shops and places, 4 MB". Without it the map
  works and has no cards and no search. After the first press newer files come by the rule under
  [Places on the map](#places-on-the-map).
- "Download this area" saves what is on the screen, by MapLibre's own offline download. OpenFreeMap
  allows at most 3,000 tiles and 50 MB for one download, each started by the person, with
  MapLibre's default settings and a `User-Agent` that names the app [81]. The app counts the tiles
  before it starts and asks the person to zoom in when there are more.
- That is a square of about 55 km a side in the south of Finland. From samples of OpenFreeMap's
  tiles on 2026-12-23, zoom 12 to 14 of 57 km around Helsinki is about 42 MB in 2,929 tiles, and
  around Tampere about 17 MB. The saving itself was not tried in an app.
- MapLibre stops at 6,000 saved tiles unless the app raises that [153], so Kannu raises it: two
  towns would fill it.
- A list shows each saved area with its size and date, to fetch again or remove. Nothing is fetched
  again by itself. The limit of 50 MB under [Drawing the map](#drawing-the-map) is for areas that
  were only looked at.
- A sign-out removes the areas and the file, as it does the map's other data.
- It also tells less: OpenFreeMap sees which area was saved, once, and not what is looked at there
  afterwards.

**Linux and Windows**

They have the places on the device, with the search and the hours, and the pictures under them only
online. OpenStreetMap's own server forbids any "download for offline" button [82]. A saved map there
means drawing OpenFreeMap's data in place of ready pictures, which MapLibre does on Linux through Qt
[124]. On Windows nothing was tried. It is a step of its own after the first version of the map.

**Turned down**

- CoMaps' own files: its guide has a fork set up servers of its own [151], and its format is read
  by its own map engine.
- One file with the whole map of Finland, made by Kannu. It is what CoMaps has, and could lie on the
  same release, where a file may be up to 2 GiB [150]. The desktop would make hundreds of
  megabytes each week and every phone fetch them, for towns a person may never open. It can come
  later if areas prove too small.

### Places on the map

Planned, not built, as of 2026-12-23. No app shows a place, no program in the repository makes the
file, and its weekly job is neither built nor scheduled. The map's panel with the people of
[the live map](#the-live-map) comes first, see [Order of work](#order-of-work). Publishing the file
also waits for its repository, see the first of
[the map's open questions](#the-maps-open-questions).

The first part of the map that [Decisions](#decisions) names: shops, places to eat and other
places, with what OpenStreetMap knows of each. Reviews, photos, routes, timetables, traffic and
addresses come after it, see [What else the map can show](#what-else-the-map-can-show). Every rule
here is Claude's of 2026-12-23, and "Judgement" marks one with no source. The figures come from a
trial file of Finland made that day.

**Why there is a file at all**

Akira, 2026-12-23: "lol what shouldnt that be data in openstreetmap", to the question whether to
create a public repository for this file. It is: the file is OpenStreetMap's data, a weekly copy of
Finland's part, cut down to what a card needs. Kannu adds no place of its own, and who finds a
mistake mends it in OpenStreetMap. The apps do not read it live, for these reasons:

- OpenStreetMap's own editing API is not for projects that only read [154].
- The public Overpass servers, which answer questions on the data, discourage apps that only use it
  [155] [156].
- The map tiles of OpenFreeMap, which Android, iPhone and Mac load anyway, hold a place's name and
  kind but no opening hours and no phone [143].

So the hours, the phone and the search need a copy, which each device downloads whole, see
[The map on the device](#the-map-on-the-device).

**What a person sees**

- People are always on top. Under them come at most about 60 places, the more useful kinds first and
  no two on top of each other: from a view of 930 m on a phone supermarkets, malls, department
  stores, hospitals, pharmacies, museums, libraries, theatres and cinemas; from 460 m places to eat,
  bakeries, kiosks, fuel, post, police, hotels and sights; from 230 m every shop; from 120 m the
  rest.
- On Android, iPhone and Mac Kannu draws every mark from the file. On Linux and Windows the pictures
  hold places that nothing can take out: a hospital has an icon there from zoom 15; museums,
  libraries, theatres, cinemas, supermarkets and department stores from 16; pharmacies from 17; and
  most shops and cafes only a dot until 18 [134]. So Kannu draws its marks there up to zoom 17,
  apart from those kinds, and from 18 only the place that was found or tapped.
- A tap opens the card of the nearest place within a finger's width, found in the file by position.
  Places close together open a short list, with the floor beside each name.
- The card has the name, the kind, whether it is open, the week's hours, the street, the town, the
  floor, wheelchair access, the distance to oneself and to members who share, the phone, the
  website, directions on a phone, and a link to the place at openstreetmap.org. A line with nothing
  known is left out, apart from the hours, whose absence is said. A town that was guessed from its
  neighbours reads "near Helsinki". Phone and website show the number or address before they open,
  and only `tel`, `http` and `https` are opened, since anyone can edit OpenStreetMap.
- The card says how old the hours are by their own check date. Without one it says "No check date
  for the hours", and names a check of the place as that. Of 24,380 places with hours 2,024 have the
  first.
- A search by name, brand, kind, street, district or town, in Finnish, Swedish and English, sorts by
  distance from the middle of the map. Every word has to be found. A whole word of the place's own
  name, street or area counts as four times nearer, a hit only inside a word as ten times farther,
  Judgement.
- Three buttons, Open now, Food and Shops, narrow the marks. On Linux and Windows they cannot hide a
  shop that a picture shows, so there Kannu marks the ones that fit at every zoom.

**Open or closed**

- The app never reads OpenStreetMap's text for hours. The file holds for each place a normal week
  and the days that differ in the next 56 days, as minutes of the wall clock in the file's time
  zone.
- Hours past midnight belong to the day they began, also when the next day has hours of its own.
- On Finland's 13 public holidays, Midsummer Eve, Christmas Eve and New Year's Eve a place whose
  entry says nothing of holidays gets its usual hours with "hours may differ", and never "open". The
  card says so the day before too. Only 448 of the 24,380 entries say anything of holidays.
- A text with a remark, or one that could not be read, is shown as it was written, with no open or
  closed. A file over 56 days old says open or closed of no place.

**The file**

Plain text in UTF-8, a line for each thing, tabs between columns. No SQLite, on any platform, for
the reason under [Drawing the map](#drawing-the-map). The first line is `kannu-places` and the
number 1. Then come lines of a name and its value: `country`, `zone`, `made` in Unix time, `from`,
`days`, `credit` and `licence`. Then the sections in this order, each opened by its name in
brackets, a tab and its number of lines:

| Section | Columns |
| --- | --- |
| `holidays` | The date, `h` for a public holiday or `e` for an eve, its name |
| `kinds` | OpenStreetMap's tag, how useful from 1 to 4, the name in Finnish, Swedish and English, the search words |
| `areas` | The town, the districts, both as search text |
| `hours` | Seven days from Monday, split by a bar, each with its intervals as minutes such as `420-1260`; the days that differ, such as `20261225:` |
| `find` | The search text of each place, in the order of `places` |
| `places` | `n`, `w` or `r` and OpenStreetMap's number; latitude and longitude times 100,000; the line of its kind, of its area and of its hours, from 0; the hours as written, where they are shown; the month the hours were checked; the month anything was; the name, and in Finnish, Swedish and English where it differs; the brand; street and number; postcode; floor; phone; website; wheelchair access; kitchen; one letter for each of outdoor seating, takeaway, delivery, internet, vegan, vegetarian, gluten-free and a guessed town |

- Search text is in lower case without accents, by one table that every platform has.
- A reader skips a section whose name it does not know and columns after the ones it knows, so other
  kinds of data can be added and an older app goes on reading. The number goes up only when an older
  app would read the file wrongly, and the program then makes both files until every app is new.
- A reader trusts nothing in it. A known section that is missing, twice or out of order, a number
  out of range or a cut last line refuses the whole file.
- 84,201 places take 12.5 MB, 4.1 MB with gzip. On the CachyOS desktop with a load of 42 to 51 on 12
  threads, on 2026-12-23: 11 ms of processor time to check the whole file, 3.9 MB of memory beside
  the file, and 1.3 to 5.4 ms of processor time for a search, at most 18 ms of waiting. Not
  measured: a reader in Swift or Kotlin, and a phone.

**How it is made**

Akira's CachyOS desktop is to make it each Monday, and does not yet: Akira, 2026-12-23, "yeah", the
answer to "Can this desktop make the map's weekly shop file, downloading 782 MB each Monday?". A
program in Rust, not written yet, reads Geofabrik's file of Finland [135] with `osmpbf` [136],
works the hours out with `opening-hours` [137], both under MIT or Apache-2.0, and takes the kinds'
names from iD's list, ISC [138]. The holidays are Kannu's own list, since that crate counts two
eves as public holidays. A run that gives fewer than nine tenths of last week's places stops,
Judgement, and a failed run or a file over 10 days old is reported.

**How it is fetched and trusted**

- It lies on GitHub as a release, and the first download is the person's press, see
  [The map on the device](#the-map-on-the-device). After that it is never fetched in the background
  or because a message arrived: only when a person opens the map, the file is over 14 days old and
  nothing was asked in the last 24 hours. The app then reads a short description of the newest
  file, and the file when it is newer.
- The description is text too: the line `kannu-places-list` and 1, then `country`, `file`, `made`,
  `bytes`, `sha256` of the packed file, `key` and `sig`, a name, a tab and a value on each. `sig` is
  a signature by BIP-340 [139] over the SHA-256 of every byte before its line, which every app can
  check since guest rooms or positions need the same. The app carries two public keys: one in use,
  and a spare whose secret half lies elsewhere, for the day the first is lost.
- An app refuses a file that neither key signed, one made earlier than the one it has or more than a
  day ahead of its clock, one over 64 MB packed or 256 MB unpacked, and one whose SHA-256 differs.
  The old one stays until the new one has been read whole.
- It goes at a sign-out, see [Signing out](#signing-out).

**Licences**

The file is a derivative of OpenStreetMap's database and stays under the Open Database License 1.0
[140], which its lines `credit` and `licence` say. Its section 2.3(a) keeps programs out of it. The
Free Software Foundation calls that licence incompatible with the GNU GPL for software and sees "no
reason to avoid using data released this way" [141]. So the data stays a file of its own that the
app fetches, never compiled in. That is a reading: no lawyer was asked.

**Turned down**

Asking a server at each tap or letter: it would learn the place, and the free one, Nominatim,
forbids completing words as they are typed and collecting the places of an area [142]. The places in
the map's tiles alone: they have a name, a kind and a floor, and no hours or phone [143]. They
are what the map has until the person downloads the file.

**A meeting place in the chat, a later step**

Built once every app has its map and card. Until then a member could only open it as a web address,
and that server would learn where the group meets.

- It is an ordinary chat message, kind 9, with one line that holds only a `geo:` address [144], such
  as `geo:60.16920,24.94169;osm=n1985595324`: latitude and longitude with five decimals, and
  OpenStreetMap's number where the spot is a place in the file. `osm` is Kannu's own name. The
  button puts it into the message box under "Let's meet here:", the name and the street, and the
  person adds what they like.
- An app draws a card in place of that line when exactly one line has that form, with a latitude
  from -90 to 90 and a longitude from -180 to 180, the number is in its own file and the file has it
  within 100 m, Judgement. The card's name comes from the file, never from the message, and the rest
  of the message stays as written. In every other case the whole message is text, with a button to
  show the spot on the map.
- The card asks for nothing, and a tap on it opens Kannu's map by the rule of the square.
- A long press on the map offers a bare spot. Before it goes into the message box a sheet says that
  it stays in the chat for everyone, also after the sender leaves.

### What else the map can show

Planned, not built, as of 2026-12-23. Akira, 2026-12-23: "by shop i meant like literally all data
that gmaps would otherwise show". This is how near open sources come to it, read and counted that
day. Nothing was compared with Google's own data, no layer was drawn and nothing here was run in an
app. The choices are Claude's, apart from [the open questions](#the-maps-open-questions). It comes
after the card of [Places on the map](#places-on-the-map).

Two parts have no open source: what people think of a place, and how busy it is. Of the rest:

| Google Maps shows | Kannu's map can show | From | Who learns what |
| --- | --- | --- | --- |
| A place's hours, phone and website | Partly. In the trial file 47% of shops, 53% of restaurants and 45% of cafes have hours, and 42% of all places a website | The file of places; phones and websites also from Overture, question 5 | Nobody |
| Outdoor seating, kind of food, wifi, menu link, booking | Partly, as OpenStreetMap has them: 49% of cafes have at least one such line | More columns in the file of places | Nobody |
| Reviews, stars and photos | Partly, question 3. Mangrove's open reviews are 117 for all of Finland [166], so they are not shown | The group itself, or Google | By the answer |
| Stops and planned departures | Yes, for all of Finland. 83% of the places lie within 500 m of a stop with a departure on an ordinary Wednesday | The national timetable, made new every night, CC BY 4.0 [174] [175] | Nobody, with a weekly file of 1.4 to 1.8 MB |
| Delays | The Helsinki region [159] and all trains [176] | One live answer for the whole region or country | HSL and Fintraffic: that somebody looked |
| Directions by bus, tram and train | Yes in kind, not tried | Transitous, no key, run by volunteers who may stop at any time [160] | Transitous: start, destination, time and address, kept up to 2 days [161] |
| Directions on foot, by bicycle and by car | The phone's own maps app, or worked out on the device later | Valhalla, MIT [168] | That app, or nobody |
| Chargers for electric cars, with free ones and prices | Yes: 5,633 sites | Fintraffic, no key [158]. Most prices come without value added tax, so the app adds the rate the list gives, and shows none where it cannot | Fintraffic: that somebody looked |
| Traffic, road works | Road works and accidents on main roads, and 520 measuring points. No colours for city streets | Fintraffic [162] | The same |
| Search for a street address | For the 1,121,009 objects with a house number in OpenStreetMap [165] | A file of its own, about 10 MB, an estimate | Nobody |
| Satellite pictures, hills | On phones, about 10 m to a dot | Mapterhorn, no key [163] | Mapterhorn: address and area, kept up to 30 days [164] |
| Street View | No. Google forbids its pictures beside any map for a customer in the European Economic Area [169] | - | - |
| Weather and air quality | By town | The Finnish Meteorological Institute, CC BY 4.0 [167] | The Institute: that somebody looked |
| A paragraph and a photo of a sight | For 2,876 places with an article | Wikipedia, and Wikimedia Commons after a tap | Wikimedia: which photo |
| Saved places | Yes | The group's own messages | The group |

Every live server also learns the device's address and the time. A live layer is off until the
person turns it on, and asks only while it or its card is open.

"Open in Google Maps" is the last line of every card. Google allows such a link without a key or a
permission [157]. Before the tap Google learns nothing; at the tap it learns the place, the time,
the address and, for someone signed in, who they are. Google finds the place by its name, so it can
open another branch. No link was tried.

The steps, after the seven of [Order of work](#order-of-work). Each is built on Linux first,
Judgement:

- A. The fuller card, and the line to Google Maps. Small. After step 2.
- B. Stops and planned departures. After step 2 and an answer to question 4.
- C. What stands still: car parks, toilets, bike stations, chargers' places and addresses in
  search. After step 3.
- D. Phones and websites from Overture. After step 2 and an answer to question 5.
- E. What happens now: delays, free chargers, road works, weather. After step 3 and an answer to
  question 2.
- F. The group's reviews and saved places. Large. After steps 4 to 6 and an answer to question 3.
- G. Sights: the paragraph, a photo on a tap and Helsinki's events. After step 3.
- H. Directions by public transport. Large. After steps 4 to 6 and an answer to question 2.
- I. Satellite pictures, hills and cycling routes on phones. After steps 4 and 5.

Each further kind of data is a file of its own in the form of the file of places, signed, checked
and deleted at a sign-out as that one is. Data from others stays in sections of its own, with its
source named on the card. A planned time says "planned", since outside the Helsinki region and the
trains a cancelled bus still stands there, and a file over 56 days old shows no times.

Not designed: places outside Finland.

Not checked: the national timetable was read in parts, 18% of its stop times; whether the live
answers match the cut timetable trip by trip; Transitous was sent nothing, since it asks for an
app's name and contact; how many of Overture's numbers are right; and the terms of several of the
smaller sources.

### The map's open questions

The first is answered but for one yes. The other four are Akira's to settle, and none has an answer
as of 2026-12-23. The recommendations are Claude's, and the recommended answers fit together.

1. Where does the weekly copy of OpenStreetMap's places lie? Asked on 2026-12-23 as "Shall I create
   the public repository kaikille/kannu-places for the weekly OpenStreetMap copy?", and answered
   with "lol what then just do it like comaps does so download to device". So each device downloads
   it, and as with CoMaps it lies ready on a server of the app's. Which server is Claude's pick, a.
   What is left is Akira's yes to making that public repository, asked for once the weekly job is
   built and not before. The ways that were weighed:
   - a. A repository of its own under `kaikille`, as a release. Free, without a limit
     on traffic [150], and the data stays apart from the code under its own licence. It is one more
     public repository under the association's name, and GitHub sees who fetches the file.
   - b. The app's own repository, as a release. Nothing to set up, but the app's releases and a
     weekly data file stand in one list, and "latest release" would often be the data. GitHub sees
     the same.
   - c. The Raspberry Pi of [the Pi relay](#the-pi-relay). GitHub sees nothing, and members'
     devices are to connect to it for the chat anyway. Tailscale limits the traffic through Funnel
     without saying how much [34], and no new file comes while the Pi or its line is down.
   - d. No copy at all. iPhone, Mac and Android then show the names and kinds that their map tiles
     hold, Linux and Windows what the map's pictures show, and nothing shows hours, a phone or a
     search.
2. May the map ask other servers for live data, and for a route when Directions is pressed? Steps E
   and H wait for it.
   - a. Yes, both. Recommended. A live answer covers the whole country or region, so its server
     learns that somebody looked. Two exceptions come only on a press: a road camera's picture, and
     Directions, where Transitous learns start, destination and time. More than 720 route requests
     a day for the whole app take the volunteers' consent first, in Akira's own words, since their
     rules ask people not to write to them with an AI [177].
   - b. Live data yes, routes worked out on the device from planned times. The most work, in five
     apps.
   - c. Live data yes, directions by the phone's maps app. None on Linux, Windows and Mac.
   - d. No, only what lies in the weekly files.
3. Where do the reviews and photos of a shop come from? Step F waits for it.
   - a. The group: stars, a line and a photo that only members see. Recommended. On every platform,
     and empty until members write. Google's own are one tap away.
   - b. Google's Places UI Kit inside Kannu, on Android and iPhone alone [172]. It takes an account
     with billing, a closed library that breaks the project's rule on licences, a key that may not
     lie in an open source repository [173], and terms of service for Kannu. 10,000 loads a month
     are free, then 1 US dollar for each 1,000 [171].
   - c. Both.
   - d. Only the line to Google Maps.
4. Where do departure times outside the Helsinki region come from? Step B waits for it.
   - a. A weekly timetable of all Finland, made on the desktop. Recommended. Works without a
     connection, and nobody learns which stop was opened. Planned times only, apart from trains.
   - b. Transitous, asked for each stop that is opened. It learns which stop.
   - c. Both, with a button "Live times".
   - d. None.
5. May Overture, an open list of places [170], fill in missing phones and websites? Step D waits
   for it.
   - a. Yes, marked as from Overture, and only for places already on the map. Recommended. Some
     numbers will be old, so a hundred are compared with the shops' own pages first.
   - b. Yes, and add the shops that OpenStreetMap lacks, marked "not confirmed". Closed and doubled
     shops come with them.
   - c. No: whoever notices adds it to OpenStreetMap.

#### Who learns what of the map

What is typed, what is tapped, the distances and "open now" stay on the device. The ground under a
place does not, since the server hands it out in squares. At Helsinki's latitude:

| | Android, iPhone, Mac | Linux, Windows |
| --- | --- | --- |
| Server | OpenFreeMap, through Cloudflare [145] | OpenStreetMap |
| Smallest square it is asked for | 1,217 m, at any zoom: its tiles stop at 14 [143] | 152 m at zoom 17, 76 m at 18, 38 m at 19 |
| Its logs | Access logs without address or square. Error logs may hold both, for 7 days. In an attack or a fault addresses may be kept for up to 30 days [145] | Address, square, time and app name [146] [147]. For how long was not found |
| What it publishes | Nothing found | Each square asked for at least 10 times from at least 3 addresses in a day, without them [147] |

- Every request names Kannu: OpenStreetMap's rules ask for it [82], and MapLibre sends the app's
  name by itself [148].
- So when several members open one place within minutes, the server sees as many addresses that name
  Kannu ask for the same squares: a circle of friends, a place and roughly a time. Counted from the
  trial file, half of all places share their square with at most one other at zoom 18 and two at 17.
  In a square of 1,217 m the same middle figure is 34 places, and the centre of Helsinki has 1,514.
- **The rule of the square.** When the app itself opens the map on a place, for a search result, a
  card opened from elsewhere or a meeting place, it shows the whole square of zoom 14 that the place
  lies in, centred on the square and not on the place, with the place marked. That is zoom 15 for
  pictures. Only the person's own hand zooms closer. Pictures that are stored are used again for at
  least 7 days. 7 of 100 places are alone in their square all the same.
- Cards and lists draw no map of their own and fetch nothing. The map's first opening says in a line
  that its server sees the area one looks at.
- The host of the file learns an address, a time and that Kannu is there, since nothing else fetches
  it. If it is GitHub, which logs those [149], anyone also sees how often it was fetched.
- A shop's website or phone, openstreetmap.org and the maps app for directions get what any visit,
  call or route tells them, once the person presses. Several members who ask for directions to one
  place show the maps app that same circle, with the exact place.
- Never logged: a place tapped, searched for or proposed, and the address of a picture.

### Who learns what of a share

| Who | Learns | Does not learn |
| --- | --- | --- |
| A relay for positions | That some key sends an encrypted event of one size, when and from which address; for a device that watches, which keys it asks for, so which addresses belong to one circle. It may keep every event for good | The position, the account and the group |
| Anyone who asks those relays for the kind | Each key's times, as they come, and so when it starts and stops. They can keep every event too | The same, and the addresses |
| Whoever has or had one of a person's 4840s: a member, one who was removed, a lost device | Whose key it is, and so the person's times. A new key starts within seconds of the old one's last event, so the times can be followed through every change of key. Shares in several groups send in the same second, so a member of one group can see that the person shares with another | A position under a key they were not given, and which other group |
| nos.lol, which also answers the lookup of an existing key's relay lists | The account behind a share's key, when that phone signed in with an existing key from the same address | The position and the group |
| The group's own relays | A new connection from the phone's address about 3 seconds before each position, see [Proof that a relay answered](#proof-that-a-relay-answered), and so that this account's device shares and when it sends | The position and the share's key |
| relay.primal.net, which is also the group's relay | It can put the above beside the group's messages and the public profiles that come from the same address at the same time, and so work out which account and group a key belongs to | The position |
| The maps app a person opens for directions | The exact position of the member it was opened for | Who that is |
| OpenFreeMap or OpenStreetMap | The part of the map on the screen, the device's address and that Kannu asks, see [Who learns what of the map](#who-learns-what-of-the-map). The map starts framed on the people, so that is a hint of where they are | The members, and that these points are people |

A member's device, or one of a former member, together with events that a relay or anyone else kept,
gives the positions sent under each key it was given, see
[Why a position is no group event](#why-a-position-is-no-group-event).

What a device keeps: the two share events in Marmot's encrypted database like any message, which
hold keys and times and no position; on the phone that shares, the share's keys, its group, its
end, the members' device counts, the group's epoch and the time of its last event; on a device
whose Stop for another one's share has not reached the group yet, that share's id, group and end;
positions in memory only, others' and its own; the map's pictures; and the file of places. Never
logged: a position, a share's keys, the address of a picture, and a place someone tapped, searched
for or proposed.

### What the stores ask of a share

- Apple: background services only for their purpose, and location only where it is directly
  relevant, with notice and consent [83]. The page before the question, a privacy policy and the
  review notes made from Mismeet's, which Apple approved with the same use.
- Google: a foreground service of type location is declared with a video, and "User-initiated
  location sharing" is one of the listed uses [84]. The page before the question says what is used,
  why and that it goes on when the app is not in use.
- Google again, from 2027-01-27 for an app that targets API level 37, as Kannu does: a second
  declaration, of why `ACCESS_FINE_LOCATION` is needed in place of a rough position or the system's
  location button [91]. The reason: friends look for each other on foot, where a rough position is
  too far off, and a share goes on for hours without a press.
- Kannu has no privacy policy yet. Mismeet's is the base.

## The feed

Planned, not built, as of 2026-12-23: no app has any code for it. It comes after
[the live map](#the-live-map), whose work changes the same files of `kannu_core`, and after
[the status](#the-status), which brings sending with a token and what a row says of a send, see
[Order of work](#order-of-work). Posts of text need nothing else first. Pictures and videos need a
media server, which is not chosen, and the public feed needs the group's feed and someone who
answers reports, see [The feed's open questions](#the-feeds-open-questions).

Members post for their group, and everyone in it reads, reacts and comments in one list. Akira,
2026-12-23: "also implement mismeet there and social media feed like a mix of text and media stuff
like primal does", then "everyone also", to the question whether only the group should see the
posts. Claude read that as two feeds kept apart: the group's, encrypted for its members, which this
section specifies, and after it a public one, see [The public feed](#the-public-feed).

It is a spec that every platform implements alike, as [The voice room](#the-voice-room) is for a
group's room. Every rule, row and figure is Claude's of that day. "Judgement" marks one with no
source. "Tested" means run that day with Marmot C 0.21.0, throwaway accounts and a relay on the
same computer, see [What the feed's tests showed](#what-the-feeds-tests-showed).

Text posts are built first and need nothing new on any server. What depends on the media server
stands under [Pictures and videos in a post](#pictures-and-videos-in-a-post) alone.

| Question | Decision | Why |
| --- | --- | --- |
| How many lists | One over all the person's groups, each post with its group's name, and a filter for one group | A person with four groups would otherwise look in four places. The cost is a post sent to the wrong group, which [Sending a post](#sending-a-post) guards against |
| What carries a post | A Nostr comment, kind 1111 [95], with a number of Kannu's own that says it belongs to the feed | Marmot lets an author edit such an event and send files with it, which it does for no kind of Kannu's own, and one without a lowercase `e` tag stays out of the chat's unread count, preview and notifications [96]. A chat message with a mark would show in every member's chat, and in other Marmot apps |
| Who can post | Every member of the group | A small private group |
| Which device posts | Any, phone or computer | Nothing in it needs a phone |

### What a person does in the feed

1. On a phone two tabs at the bottom switch between Chats and Feed. On a computer a row "Feed"
   above the list of chats opens the feed where a chat would be. Either has a dot while there is a
   post the person has not seen on this device.
2. At the top are a filter, "All groups" or one group by name, and the button "New post".
3. A post shows its author's name, its group, its time as the chat list shows times, and "Edited"
   when it was. Then come the text, the first 300 characters and "Show more", the post it quotes,
   the reactions with the number of each, and the number of comments.
4. A press on a post opens it, in place of the list and with a way back to where the list was, with
   its comments and a field for a new one.
5. A menu on each post and comment: Edit and Delete on one's own; Mute, Block and Report on
   another's; Quote on a post, Answer on a comment, and Copy text on both; and for an admin "Hide
   for everyone" on another's.
6. A quoted post stands in a box with its author, its time, "Edited" when it was, and the first 300
   characters of its text as it is now, and a press opens it. A quote inside it is not shown.
7. In the editor Enter starts a new line, and Ctrl+Enter, on a Mac Cmd+Enter, posts. The field for
   a comment works as the chat's does.
8. A web address in the text is a link that opens in the browser when pressed: `https://` or
   `http://`, in capitals or not, and what follows up to the next space or line end, without any of
   `.,;:!?)]}'"` at its end. Every other text stays text, such as `file:` or another program's
   address. Kannu fetches no preview of a page, which would tell that site who reads the post.
9. Two groups can have the same name. Then who is in it stands after the name wherever a group is
   named or chosen, in the roster's order and without oneself: "Cabin, with Anna, Bob and 3
   others".

Left out of the first build, Judgement: notifications, mentions, sending a post on to another
group, polls, search, and who has seen a post. A name typed with `@` stays plain text.

### The feed's events

A post, a comment and a hide are custom events that the app makes, with the tags below. Marmot
makes the others from a call, and adds the id, the author and the time to every one. An event's id
is Marmot's `message_id_hex`, 64 lowercase hex digits, the same on every member's device. It is
never `source_message_id_hex`, which names the relay's event around it. The same id can stand in
two groups, when one person sends the same text to both in one second. So an app keeps and looks up
every row by its group's id and its own together.

| What | Kind | Content | Tags |
| --- | --- | --- | --- |
| Post | 1111 | The text, up to 5,000 characters | `K` 4830, `k` 4830, `v` 1; when it quotes a post, `q` with that post's id; with files, those of [Pictures and videos in a post](#pictures-and-videos-in-a-post) |
| Comment | 1111 | The text, up to 2,000 characters | `E` the post's id, `K` 1111, `P` the post's author as 64 lowercase hex digits, `k` 1111, `v` 1; when it answers another comment, `q` with that comment's id |
| Hide by an admin | 4831 | A JSON object with four required fields. `at`: when it was sent, in whole milliseconds since 1970-01-01 UTC, from 0 to 2^53 - 1. `hidden`: true or false. `post`: the id of a post or a comment in the same group. `v`: 1 | None |
| Reaction | 7 | One emoji | Made by `marmot_react_to_message` |
| Edit, own | 1009 | The new text, whole | Made by `marmot_edit_message` |
| Delete, own | 5 | Empty | Made by `marmot_delete_message`: an `e` tag with the id |
| Report | 1984 | The explanation | Made by `marmot_report_message` |
| Report settled by an admin | 1985 | An explanation, left empty | Made by `marmot_dismiss_reports` |

A post, a comment that answers another, and a hide, with the ids cut short:

```json
{"kind":1111,"content":"First snow at the cabin","tags":[["K","4830"],["k","4830"],["v","1"]]}
{"kind":1111,"content":"How deep?",
 "tags":[["E","5e.."],["K","1111"],["P","9c.."],["k","1111"],["v","1"],["q","77.."]]}
{"kind":4831,"content":"{\"at\":1766480000000,\"hidden\":true,\"post\":\"5e..\",\"v\":1}","tags":[]}
```

- 4830 is no event of its own. It is the number that tells a post of the feed from another app's
  comment. Neither 4830 nor 4831 is in the registry of kinds [40], read on 2026-12-23.
- Kind 1111 is used outside its own rules. NIP-22 wants every comment to name a root with `E`, `A`
  or `I` and its parent with a lowercase `e`, `a` or `i` [95]. A post here has no root, and neither
  a post nor a comment has a lowercase `e`, `a`, `i` or `p`: with an `e` Marmot counts it as an
  answer in the chat [96]. So an app writes the tags as the table has them, never with a library's
  helper for comments.
- The text is plain, not JSON as in Kannu's other events, so that Marmot's own edit works on it. It
  is shown as it is, never as Markdown or HTML.
- A character here is a Unicode code point, counted alike on every platform: `unicodeScalars` in
  Swift, `codePointCount` in Kotlin, and in C++ the bytes of the UTF-8 text outside 0x80 to 0xBF. A
  flag counts as two. Before counting and sending, U+0000 is taken out everywhere, and these at the
  start and the end: U+0009 to U+000D, U+0020, U+0085, U+00A0, U+1680, U+2000 to U+200A, U+2028,
  U+2029, U+202F, U+205F and U+3000. No system's own trimming is used, since they differ. At least
  one character has to be left, unless a post has a file, and a reader counts what is left the same
  way.
- Limits, Judgement: 5,000 characters fill several screens of a phone, and 2,000 one. A text at the
  limit fits the relays the group may use, see
  [What the feed's tests showed](#what-the-feeds-tests-showed).

What a reader does with them:

- A post is an event of kind 1111 with each of `K`, `k` and `v` exactly once, with the values
  above, and with no `e` or `E`. A comment has each of `E`, `K`, `P`, `k` and `v` exactly once,
  with the values above, and no `e`. Any other event of kind 1111, one with another `v` too, is not
  the feed's and is not shown there.
- Tags can come in any order. An app ignores a tag it does not know, and whatever stands in a tag
  after its second part.
- `P` is written for other Nostr software. A reader does not compare it with the post's author.
- A comment counts when its `E` names a post, by the rule above, of the same group. While the
  device does not have that post, the comment is not shown, and it is judged again when the post
  comes.
- `q` in a post names a post of the same group, and in a comment another comment on the same post.
  When it names anything else, or stands there twice, the text is shown without a quote. When it
  names an event that is not among the rows read so far, the app reads every row of kinds 5 and
  1111 of that group before a box in the quote's place says that it is not on this device. Until
  then the box says "Loading posts...". A quote never crosses groups, since it would hand one
  group's words to another.
- A text over the limit, from another program, is cut at it and ends in three dots. A post with
  neither text nor a file is not shown.
- In a hide the keys can come in any order, and an app ignores one it does not know. It ignores a
  hide with another `v`, with a field missing, of another type or out of its range, with a `post`
  that is not 64 lowercase hex digits, with a key twice, or whose text is not valid UTF-8. A hide's
  tags are ignored.
- MLS vouches for the sender of each. Marmot lets a delete count only from the account that sent
  the post or comment, and refuses an edit by anyone else.
- A row that Marmot marks as invalidated counts for nobody, whether a post, a comment, a hide, an
  edit, a delete or a reaction. Its own author alone still sees what became of it, see
  [Sending a post](#sending-a-post). Marmot marks one when it gives up on sending it, or when the
  group went on without the change it was sent after, and may do so later. So an app keeps no
  result of its own from a row, and judges the rows again when the feed opens and when a group
  changes.

### Sending a post

The button names the group: "Post to Cabin". With one group there is nothing to choose, and with
the filter on a group that one is chosen. Otherwise none is, and the button says "Choose a group"
until the person picks one, so that no post goes to a group nobody chose.

1. The app checks the limits and makes a token, 16 random bytes in lowercase hex.
2. It sends with `marmot_send_custom_event_with_client_token`, `sendCustomEventWithClientToken` in
   MarmotKit. The answer comes within a moment, 8 to 49 ms when tested, with a relay or without
   one, and gives the event's id. It means that Marmot has the post in its own queue, which
   outlives the app. It does not mean that the post was sent.
3. Then the editor closes. When the call fails, the editor stays open with the text and says why,
   see [The feed's texts](#the-feeds-texts). The button does nothing while the call runs.
4. The post stands in the list at once, from its row in Marmot's timeline, and that row says how it
   went:

| State | The row has | What the author sees |
| --- | --- | --- |
| Waiting | No `source_message_id_hex`, `recipient_confirmed` false and no `invalidation_status` | "Sending..." until 10 seconds after its `timeline_at`, Judgement, then "Not sent yet. Kannu keeps trying." |
| Sent | `source_message_id_hex`, or `recipient_confirmed` true, and no `invalidation_status` | Nothing |
| Not sent | Any `invalidation_status` | "This may not have reached everyone", with Try again and Discard |

- "Not sent" never means that nobody has it. A relay can take an event and answer that it did not:
  the others then had it, tested with a post, an edit, a delete, a hide and a report.
- Only the row's word counts. `marmot_local_send_status` says completed for a post that no relay
  has, tested. `invalidated` in `marmot_messages` stays true for a post that a member's reaction
  has shown to be sent, also tested.
- The token belongs to the group, the text and the tags. When the call fails and the person presses
  the button again, the app makes the same call with the same token: Marmot then answers with the
  first post's id in place of a second post, also after a restart, tested. Any change to the text,
  the quote or the group makes a new token, since Marmot refuses the old one with other content.
- The same text and tags from the same account to the same group twice within one second is one
  event to Marmot, which refuses the second: "message identity collision", tested. It has no status
  of its own for that, only the general `MARMOT_STATUS_RUNTIME`. So the app looks for those words
  in the error, waits a second and sends once more with a new token. A test holds the words to the
  Marmot release in use.
- About 256 events can wait. After that the call fails with "local submission queue is full",
  tested.

An app can be ended between a press and Marmot's answer. A text would then be lost, and an edit or
a delete can leave a row that looks as if it waits and never goes out, tested. So on every platform
the app writes a note before the first call that sends or removes anything: what was asked and
when, the group, the text and tags or the id it is about, and the token. The note goes once Marmot
has answered, with yes or no. A start that finds one makes its calls again, for Discard and Try
again from step 3 below:

- A post, a comment and a hide go with the token of the note, so Marmot never sends them twice.
- An edit, a delete, a report and "Nothing wrong" have no token. They are sent again unless the
  account has a row of that kind about that post, no older than the note, with a `source_epoch`.
  One sent twice does no harm.
- When a call fails then, the note goes as well, and the text of a post or a comment stands in its
  editor the next time the person writes there.

Discard and Try again. From the press until the last step has answered, both do nothing:

1. Read the row again. When it is sent by now, the app says so and stops. When it is gone, it stops
   without a word.
2. Write the note, for Try again with the text as it is now, from the timeline, the tags, from
   `marmot_messages`, and a new token.
3. Call `marmot_delete_message` with the post's id. The row goes here, and whoever got the post
   after all no longer sees it, both tested. Members who never got it receive a delete that names
   nothing they have. When the call fails, as with a relay that refuses it, call
   `marmot_discard_failed_send`, which takes the row away here alone, tested. When the post is
   still there after both, nothing is sent and it keeps its buttons.
4. Try again sends the text and the tags, the quote's too, as a new post with the new token, since
   Marmot answers the old one with the old id and sends nothing, tested. When that call fails, the
   editor opens with the text.

Marmot's docs advise the discard alone, so that the group does not hear of a post nobody has. Kannu
calls the delete first, since no device can know that nobody has it.

While a post waits:

- Nothing is lost when the app or the computer is closed: the post goes out when Kannu runs again
  and a relay answers, by Marmot's docs [97]. With the app open, one went out 6 seconds after the
  relay came back, tested.
- It cannot be called back: Marmot's discard answers that nothing failed. It can be edited, and
  both go out. It can be deleted, and goes out followed by its delete: the others never see the
  text in Kannu, and it stays in their databases. So the question before that delete says that the
  post was already on its way.
- It is encrypted when it goes out, for whoever is a member then.

A comment is sent the same way and has the same states. A hide is sent with a token too, and the
rest with calls of their own. Their state is in their own row of `marmot_messages`: with
`invalidated` true it is marked not sent, also when it has a `source_epoch`, which was read and not
run; else it is sent with a `source_epoch`, which can be 0, and waits without one, tested, "Nothing
wrong" only while it waits. The post or comment it is about then has a line, for this person alone:

| Kind | While it waits | Marked not sent |
| --- | --- | --- |
| Edit, 1009 | The new text, and "Edit not sent yet" | The text before it, and "This edit may not have reached everyone" with Try again |
| Delete, 5 | In place of the post: "Deleted here. The others may still see it until this device is connected." For a post that waits itself, or was marked not sent, nothing at all | The post, and "This delete may not have reached everyone" with Try again |
| Report, 1984 | "Report not sent yet" | "This report may not have reached everyone" with Try again |
| "Hide for everyone", "Show again" and "Keep hidden", all 4831 | "Not sent yet" | "This may not have reached everyone". On a post that is shown, with both Hide for everyone and Show again. On a hidden one the two buttons after Read it do the same, see [Deleting, hiding and muting](#deleting-hiding-and-muting) |
| "Nothing wrong", 1985 | "Not sent yet" | "This may not have reached everyone" with Nothing wrong |

- Only the account's latest of each kind about a post counts here, by `recorded_at` and then by id,
  and of hides the one with the highest `at`. An earlier one can look as if it waits for good, see
  the notes above. A post that waits or is marked not sent itself has its own line alone. The line
  of a hide also ends when a hide with a higher `at` counts, whoever sent it.
- While one waits and the feed is on the screen, the app reads these rows again every 10 seconds,
  since the subscription brings only the post's own row, tested.
- Try again makes the same call anew, with the text and the reason of its row. A call that fails
  and leaves a row shows only the line. One that leaves none says "Could not change this. Try
  again."
- A reaction has no line and no note. One that did not go out is gone from the post again.

A post being written stays in memory on a computer, and Kannu asks before it closes with one. A
phone may end the app at any time, so there the text, its group and its quote are kept in the app's
own notes until it is posted or thrown away, and stand in the editor the next time the person
writes in that group.

### The list and its order

An app keeps no list of posts of its own. It reads Marmot's storage at every start and whenever the
feed opens:

| Read | With | For |
| --- | --- | --- |
| The feed's groups | The list of chats, `marmot_presented_chat_list` with the archived ones: the rows whose `self_membership` is member and whose `pending_confirmation` is false | The filter, the names, and whose rows count at all |
| The admins of each of them | `marmot_group_roster` | Whose hides count |
| Changes from now on | `marmot_subscribe_timeline_messages` without a group, opened before the reads below, and then `marmot_timeline_subscription_next_update`, `nextUpdate()` in MarmotKit | New rows, and each change of one: an edit, a reaction, a delete, a report, a sending that went through. One subscription covers every group, tested |
| The newest 200 rows of kinds 5 and 1111 | `marmot_messages` with `kinds` and without a group, `messages(accountRef:groupIdHex:limit:kinds:)` in MarmotKit | What is a post and what a comment, by the first tags, and which are deleted |
| All rows of kind 4831 | The same call, without a limit | The hides, see [Deleting, hiding and muting](#deleting-hiding-and-muting) |
| All of the account's own rows of kinds 5, 1009, 1984 and 1985 | The same call, without a limit | Which of them wait or were marked not sent |
| The row of each shown post and comment | `marmot_timeline_messages` with its group, `since` its `recorded_at`, `until` one second later and `limit` 200, then found by id. While it is not there and the page is full, the next page by `before` and `before_message_id` | The text as it is now, the edits, the reactions, the state of sending, `deleted` and `has_reports` |
| The reports of a post that has some | `marmot_content_reports`, page after page | Whether a report is open |

- The two lists differ, tested. `marmot_messages` gives what was sent: the first text, also after
  an edit or a delete, and every tag. The timeline gives what holds now, and for a deleted row an
  empty text without tags. So the tags come from the first and the text from the second.
- A group whose invitation the person has not accepted is not one of the feed's groups. Marmot
  joins it at once, brings its rows and even lets the device post there, tested. Its posts are in
  no list, number, dot or filter, it cannot be posted to, and no file of it is fetched. Once the
  person accepts, the app reads everything again as at the start.
- `marmot_messages` has no place to go on from, only a number of rows. The app shows 20 posts at a
  time. While the rows it has hold too few and as many came as it asked for, it asks again for
  twice as many.
- Those rows come by the sender's clock, and the list goes by another time, below. So while not
  every row has been read, the app shows only posts whose time is not before the oldest
  `recorded_at` it has read. Otherwise older posts would come in between later.
- Before it shows a post's comments, the app reads every row of kinds 5 and 1111 of that group. In
  the list, the number of comments comes from the rows read so far.
- A row is deleted when its row in the timeline has `deleted` true. `marmot_messages` tells the
  same before that is read: a row of kind 5 from the same account, in the same group and not
  invalidated, has an `e` tag with its id.
- A post is not shown when it is deleted, but for its author's line while the delete waits, hidden,
  invalidated and not one's own, or from someone the person muted, unless the person is an admin
  and it has an open report, when its group is not one of the feed's groups, and when its
  `retention_expires_at` is reached. That field is there when another Marmot app turned
  disappearing messages on in the group. Marmot clears a row whose time is up only when the group's
  next message is sent or received, tested, so the feed looks at the time itself.
- A hide and a delete count as long as their row is there, also past a `retention_expires_at` of
  their own.
- An update from the subscription is of one of two kinds. A projection names one group and the rows
  that changed: each replaces the one the app has, and a row it takes away leaves the list. A page
  comes when Marmot cannot say what changed, such as after a block and its end, both tested, or
  when the app was slow to ask. Then the app reads everything again as at the start, and so it does
  when the subscription ends. The page itself is not used, since it holds only the latest rows.
  `marmot_timeline_subscription_next` does not tell the two apart.
- A row of kind 4831 or 1210, or a change in the list of chats, has the app read the feed's groups
  and their admins and judge the hides again. Rows of kind 1210 are Marmot's word that a group
  changed. The app takes them only as a reason to look, and never reads who is an admin from them.
- Every call here can wait on Marmot, so none runs on the thread that draws.
- When the group the filter names is one the account is no longer in, the filter goes back to "All
  groups".
- `ChatService.groupEvents()` is not enough for the feed: it brings new events and no edit,
  reaction, delete or change of state.

The order is newest first, by the earlier of two times of the row: `recorded_at`, which is the
sender's clock, and `received_at`, which is this device's. Posts of the same second go by their id,
the higher first. That time is also the one shown.

- A post from a clock that is ahead stands where it arrived, and does not stay on top until its
  date comes.
- A post from a clock that is behind stands further down, at the time that clock said. Two devices
  can show two such posts in a different order.
- Reactions, comments and edits do not move a post.
- New posts never move what is being read. A button at the top says "1 new post" or "3 new posts"
  and counts every post that arrived since, wherever it belongs, with a filter on only that
  group's. A press puts them in their places and goes to the topmost of them. One's own post goes
  in at once.
- The dot is there while a post of another member that would be shown has a `received_at` later
  than the one noted. The app notes one for each group: the latest among its posts that are in
  their places while the list is on the screen, scrolled to or not. A post still behind the button
  is not, nor one of a group the filter leaves out. Before a group's first note every such post
  counts.

### Comments and reactions

- The comments on a post are one list, oldest first, by the same time and then by id, the lower
  first. There are no levels. An answer shows the first 100 characters of the comment it answers.
- A comment is not shown for the same reasons as a post. A deleted one leaves the line "Comment
  deleted" in its place, until its time is up. Comments on a post that is not shown are not shown
  either.
- The number on the post counts only comments whose text is shown, or covered by a report. It
  leaves out a deleted one, a hidden one, for an admin and its author too, and one of the person's
  own that was not sent.
- While the comment that an answer names is not among the rows read, the same holds as for a quoted
  post, see [The feed's events](#the-feeds-events).
- A comment has no files in the first version.
- One press on the heart gives a heart, U+2764 U+FE0F. A longer press, or the menu, opens a row
  with that, thumbs up U+1F44D, tears of joy U+1F602, open mouth U+1F62E, crying U+1F622 and party
  popper U+1F389, and the system's own emoji picker. Judgement.
- A post shows each emoji once with its number, and a press on the number lists who. The emoji a
  person has given is marked, and a press on it takes it back with `marmot_unreact_matching`. One
  person can give several different ones.
- Marmot lets any short text through as a reaction, words too, tested, and nobody could report or
  hide those. So the app draws and counts only one emoji, and the heart. Everything else is left
  out: words, `-`, which NIP-25 calls a dislike [98], and a name between colons, another app's
  picture. One emoji is one character as a reader sees it, a grapheme cluster, of at most 16 code
  points, that holds U+FE0F or begins with a code point of Unicode's general category So. Every
  system can tell both, Android from version 8 on. Of the 1,193 emoji of one code point in Unicode
  17 the rule leaves out seven, counted with Node 26: two small squares and the five skin tones by
  themselves.
- `+`, a like in NIP-25, and U+2764 without U+FE0F count as the heart, and one person's hearts
  count once. Taking the heart back calls `marmot_unreact_matching` once for each form that the
  row's `user_reactions` has from the person.
- With no relay, a reaction, an edit or a delete goes to the others later, see
  [Sending a post](#sending-a-post). The call itself can take half a second to 13 seconds to
  answer, tested, so the app shows the change before that.

### Editing

- One's own post or comment can be edited at any time with `marmot_edit_message`, within the limits
  of a new one. Marmot refuses an empty text. Files and a quote stay as they were.
- Everyone sees the newest text and "Edited". The earlier texts stay in each member's database, and
  Kannu shows them in one place, to an admin, under a post or comment with an open report, see
  [Reports](#reports).
- An edit neither settles a report nor lifts an admin's hide.

### Deleting, hiding and muting

Delete is for one's own, after a question, with `marmot_delete_message`.

- The post leaves every member's feed, with its comments and reactions, as soon as their app hears
  of it. A post that quotes it shows "Deleted post" in the quote's place.
- The words do not leave the devices. Marmot keeps the row in each member's encrypted database, and
  gave the first text back after the delete on every device, tested. The relays keep the encrypted
  event as long as they like, and nobody can take back what a member has copied. The question says
  so in short.

An admin can hide another member's post or comment for everyone, and show it again. Marmot lets an
admin delete only chat messages [99], so this is Kannu's own event, and it hides without deleting.

- A hide counts only for a post or comment of the group it was sent in, and only while its sender
  is an admin of that group now, by `marmot_group_roster` on the device that reads it.
- Of the hides that count for one post, the one with the highest `at` holds. Of two with the same
  `at`, one with `hidden` true holds, and then the higher id. With `hidden` false the post is shown
  again.
- A device sends the time now as `at`, or one more than the highest it knows when that is not
  lower, and never above 2^53 - 1. The highest is that of the hides that count for the post and of
  all the account's own, those marked not sent too.
- While the roster cannot be read, a post that any hide with `hidden` true names stays hidden.
- What is shown follows from these rules alone, also while one's own hide waits. A hidden post
  leaves the list with its comments, and one that quotes it shows "Hidden post". A hidden comment
  is treated the same way.
- Its author still sees it, with "Hidden by an admin" and no button, also when the author is an
  admin.
- Every other admin sees "Hidden by Bob", or "Hidden by you", in its place, with Read it. That
  opens the post on this device until the app closes, with its earlier texts as under a
  [report](#reports), since its author can have changed it. Only there are the buttons "Show again"
  and "Keep hidden", so no admin decides about a text they have not seen. "Keep hidden" sends a new
  hide, also after one's own, for a member who was away.
- A hide of a post the device does not have does nothing until the post comes.

Claude's choice, 2026-12-23: who is an admin now decides, and not who was one when the hide was
sent. The list of admins is the one thing that Marmot makes the same on every member's device. Who
was an admin earlier stands only in rows of kind 1210, which a member with a changed app can write,
by Marmot's code, which can be invalidated, and which are missing after a time away or a block.
Devices that judged by them would show different posts. And an admin who is taken off the list for
misusing it takes their hides with them.

What it costs: when an admin steps down, leaves, is taken out or signs out, the posts that only
they hid are shown again, and a post they had shown again can be hidden by an older hide of another
admin. When the same account becomes an admin again, its hides count again. So before an admin
steps down, leaves, signs out or is taken off the list or out of the group, the question adds
"Posts you hid may be shown again", or "Posts Bob hid may be shown again". It does so when a hide
of theirs counts on this device, or when this device has blocked them and so has none of their
hides. "Keep hidden" is for another admin to press before that.

Mute hides one person's posts and comments in the feed on this device. They are not told, and their
chat messages stay. The list is in the app's own notes, and "Muted and blocked people" in the
filter's menu shows both lists, each name with a button that takes it off.

Block is Marmot's own, `marmot_block_user`, and goes further: the person's messages, posts,
comments and reactions vanish from every group, and come back after an unblock, tested. It writes
the account's list of blocked people to the relays, encrypted: they see whose list changed and
when, and not who is on it. It needs a relay, and the app says so when none answers.
`marmot_unblock_user` ends it and `marmot_get_blocked_users` gives the list. The person is not
told.

### Reports

- Report sends one of seven reasons with an explanation of up to 1,000 characters, Judgement, which
  may be empty. The reasons are "Nudity", "Harmful link or file", "Rude or hateful", "Illegal",
  "Spam", "Pretends to be someone else" and "Something else", for Marmot's nudity, malware,
  profanity, illegal, spam, impersonation and other.
- Marmot gives a report to every member, not to the admins alone [99]. So the page before sending
  says that everyone in the group can see who reported the post and why.
- A report is open while its `dismissed` in `marmot_content_reports` is false. `has_reports` on the
  post's row says only that there was one, and stays true after it is settled, tested.
- A post or comment with an open report is covered: "Reported: Spam", with Show, which uncovers it
  until the app closes. With several open, the reason is that of the one with the latest
  `reported_at`, then the higher id. Its author sees it uncovered, with that line above it. In a
  quote's box the line stands in place of the text.
- An admin also sees who reported it, when and in which words, with two buttons: "Nothing wrong",
  which settles every open report with `marmot_dismiss_reports`, up to 100 in one call, and "Hide
  for everyone". Under their own post they have neither, unless the group has no other admin, and
  then "Nothing wrong" alone. Until that is sent, the report stays open on their own device too,
  tested. Someone can report the post again.
- When what was reported has been edited, an admin sees every earlier text under it too, oldest
  first and each with its time, so that nobody can change the words after a report: the first from
  the row of kind 1111, the others from `marmot_message_edit_history`.
- Removing a member, changing who is an admin and leaving a group are in no Kannu app yet, by its
  code on 2026-12-23. Until they are, only signing out asks what this section has it ask, and an
  admin who wants a member out needs another Marmot app.
- Reporting to Kannu's makers comes before a store release, see
  [What the stores ask of a feed](#what-the-stores-ask-of-a-feed).

### Pictures and videos in a post

This part waits for the media server, which is [open](#open). Until an app has it, a post with
files from another app shows its text and "1 file this version of Kannu cannot show", which counts
no picture that stands for a video. Nothing here was run: it is read in Marmot's code and docs at
0.21.0.

Marmot encrypts a file on the device, puts it on the media server that the group names, and the
event points to it. A group that was made before Kannu named a server is "text-only for life", as
Marmot's code puts it, and nobody can add one later [113]. The app sees that in the group's
`encrypted_media`, whose `required` is false. In a group that has a server, an admin can put
another in its place with `marmot_replace_encrypted_media_blob_endpoints`.

A post then has up to ten more tags `imeta`, each made with `marmot_build_media_imeta_tag` from one
uploaded file, and these two of Kannu's own:

| Tag | Second part | Third part |
| --- | --- | --- |
| `media-alt` | The place of a file among the post's `imeta` tags, from 0, as a decimal number | Its description, up to 1,000 characters |
| `media-poster` | The place of a video | The place of the picture that stands for it until it plays. That picture is not shown by itself |

- Places count every `imeta` tag, one that Marmot rejects too. Of two tags for one place the first
  counts. A tag whose place is no such number, or names no file, is ignored, and so is a
  `media-poster` whose third part names anything but a picture.
- A file that Marmot rejects shows "This file cannot be opened", and the rest of the post stays.
  Any `imeta` after the tenth is ignored.
- A file is called `picture-1.jpg`, `video-2.mp4` and so on, never by its own name, which can hold
  a date.
- The post has to fit in one event. So the content and the tags together, written as JSON without
  spaces, are at most 40,000 bytes of UTF-8. An `imeta` is made only once its file is uploaded, so
  the app counts twice: before the upload with 1,500 bytes in place of each, Judgement, to be
  measured on real ones when this part is built, and before the sending with the tags as they are.
  A quotation mark, a backslash, a tab and a line end count two bytes each there, any other
  character below U+0020 six, and everything else its bytes in UTF-8. That makes about 54,300 bytes
  at the relay, whose usual limit is 65,536 in strfry [92]. Text alone cannot come near it, so the
  check starts with this part.

| | Limit, Judgement | Why |
| --- | --- | --- |
| Files in a post | 10, with the pictures that stand for videos | |
| Picture | 2,048 pixels on the longer side, and 10 MB | Sharp on a phone and a laptop, and mostly well under 1 MB |
| Video | 100 MB | The reader fetches it whole before it plays |

- A picture is decoded, turned upright, made smaller and written anew from its pixels, as JPEG at
  quality 85, or as PNG where parts are see-through. So the position, the camera, the time and any
  other hidden field are never copied. The original stays as it was. A moving GIF goes as its first
  picture, and the editor says so. The tools are the system's: ImageIO on Apple's, `ImageDecoder`
  on Android, `BitmapDecoder` and `BitmapEncoder` on Windows, `QImageReader` and `QImageWriter` on
  Linux.
- Kannu never asks for the whole photo library, nor for `ACCESS_MEDIA_LOCATION` on Android. The
  system's picker hands over what the person picked.
- A blurred placeholder and the size go in the picture's `imeta`, so that the list keeps its place
  while pictures load. `thumbhash` is the ThumbHash [100] of the picture as it is sent, its bytes in
  lowercase hex, the form that Marmot's command line names. `dim` is `<width>x<height>` in pixels,
  such as `2048x1536`. Marmot hands both on unread. The source has the code in Swift, Java and Rust
  and none in C++, so Linux and Windows port it, and the first app that has it puts one picture's
  bytes and hash here for the others' tests. A value that does not decode is drawn as a grey box in
  the shape `dim` gives, and without a valid `dim` as a square.
- One picture stands in its own shape, up to 5 high for 4 wide. Two or three stand side by side,
  and four or more in a grid of four with the number of the rest.
- A picture of up to 10 MB loads by itself when it comes on the screen, and everything else on a
  press. The media server sees that, see [Who learns what of a post](#who-learns-what-of-a-post).
- Nothing loads by itself from a server that is not the group's own. The address of a file is its
  sender's choice, and Marmot tries that before the group's server, by its code. Otherwise a member
  could put a picture on a server of their own and learn the address of everyone who reads the
  post, and when. So before `marmot_download_media` the app compares the scheme, host and port of
  each of the file's `locators` with the group's `default_blob_endpoints`, and hands Marmot a copy
  of the reference with only those that match. With none left it fetches nothing: "This picture is
  on another server: example.com" stands in its place, with a button Load, and beside it that the
  server will see this device's address. Only that press hands Marmot the reference whole.
- Videos come after pictures: MP4 with H.264 and AAC, without the position in its metadata. None
  starts by itself. How one plays from Marmot's encrypted store without an open copy on the disk is
  not settled, and no way was tried.

How a post with files goes out. A file's key belongs to the epoch in which it was uploaded, and
Marmot checks that the epoch is still the same for a chat message with files and not for a custom
event [114]. Without a check of Kannu's own, a change in the group between the upload and the
sending gives a post whose pictures nobody can open:

1. Prepare the files, and keep the text, the prepared files and a token in the app's own notes, see
   [What the feed keeps](#what-the-feed-keeps).
2. Upload with `marmot_upload_media_files` and `send` 0. Each file comes back as a reference with
   its `source_epoch` and `source_epoch_identity`, and the notes keep the reference whole.
3. Read the group's epoch with `marmot_group_roster`. When it is not the files' own, go back to 2.
4. Send the post with its token.
5. Wait until the row is sent and compare its `source_epoch` with the files'. When they differ,
   delete the post and go back to 2 with a new token, at most three times. Then it is not sent,
   with Try again and Discard.
6. After a restart, go on at the step the notes show. Try again goes on at step 3. Once step 5 has
   passed, or on Discard, the notes and the prepared files are deleted.

Two members can change the group in the same moment, which gives two branches with the same number.
Step 5 cannot see that. It is rare, and only Marmot can close it.

### Descriptions for a screen reader

- Every picture and video has a field "Describe this for people who cannot see it", never required.
  A screen reader says the description, or "Picture 1 of 3 from Anna, no description".
- A post is one thing to a screen reader, read in this order: the author, the group, the time,
  "edited", the text, the number of files, reactions and comments. Its buttons and its menu are
  reached from it.
- A covered post says "Reported post" and the reason, and never its text.
- A reaction says its emoji's name, its number and whether the person gave it. The button for new
  posts and each change from sending to not sent are announced and never take the focus.
- The dot has words too: "Feed, new posts".

| Platform | Set through |
| --- | --- |
| Linux | `Accessible.name` and `Accessible.description` in QML, and `Accessible.announce` for what is announced |
| Windows | `AutomationProperties.Name`, and `LiveSetting` for what is announced |
| Android | `contentDescription`, and `liveRegion` in the semantics |
| Mac and iPhone | `accessibilityLabel`, and an announcement through `AccessibilityNotification` |

### What the feed keeps

| What | Where | For how long |
| --- | --- | --- |
| Posts, comments, reactions, edits, hides and reports | Marmot's encrypted database, on every member's device | As long as the chat: until signing out. When another Marmot app turned disappearing messages on in the group, until the group's next message after their time is up |
| The same, encrypted | The group's relays | As long as each relay likes. relay.primal.net names no limit |
| The app's own notes: the latest post seen in each group, the people muted, a note of each send under way, with its files, and on a phone the post being written | One folder `feed` beside Marmot's, and in it a folder for each account, named by its public key in hex, with the notes and the prepared files and nothing of theirs anywhere else: `~/.local/share/kannu/feed` on Linux, `%LOCALAPPDATA%\kannu\feed` on Windows, `Application Support/Kannu/feed` on the Mac and iPhone, kept out of backups, and `no_backup/feed` on Android. Only the user can read the folder | Until signing out, also one that was cut short. The note of a send goes once Marmot has answered, and a post being written when it is posted or thrown away |
| Pictures and videos | The media server, encrypted, and copies on each device in Marmot's store, encrypted too | On the server one year from the upload, which the choice in [Open](#open) may change; then the post says "This picture is no longer on the server". On a device six months, which the person can change. Judgement |

- The form of the notes is each app's own, since no other app reads them. They name the account by
  its public key and hold nothing a member wrote but what this person is writing or sending. No log
  holds a post, a name or an id of a post.
- A deleted post's file stays on the server, encrypted, until its time is up. Marmot has no call
  that deletes it.

### Several devices, leaving and coming back

- Each device of an account gets the posts from when that device joined the group. A new one starts
  with an empty feed. One's own posts from another device are one's own there too, to edit and to
  delete.
- What was seen and who was muted stay on each device. Blocks belong to the account.
- Someone who joins a group sees posts from then on, and no earlier post, comment or hide, tested.
  A comment on an earlier post is not shown to them.
- A member who is removed, or leaves, no longer sees that group's posts in the feed, as its chat
  leaves the list of chats. With [A group's members](#a-groups-members) the chat stands among the
  groups one is no longer in, folded, and the feed still leaves its posts out. The rows stay in the
  device's database until signing out, or until Delete chat there. Once the device has heard of it,
  Marmot refuses a post there with `MARMOT_STATUS_GROUP_REMOVED`, tested. A post from before that
  shows as sent although nobody in the group can read it, seen once.
- When they are invited again and accept, the earlier posts are there again on the same device,
  those from the time away are missing, and new ones arrive, tested. A delete, an edit and a hide
  made meanwhile are missing too, the first two tested, so that device shows a post the others no
  longer have.
- The others keep the posts of someone who left, with their name.
- Signing out deletes everything here, by the rules and with the one mark of
  [Signing out](#signing-out). In that order: the mark is written, the location shares are stopped,
  the account's folder in `feed` is deleted, then Marmot is called. Never another account's folder.
  An app that is ended before the call has lost only its notes, such as who was muted.
- A start deletes from `feed` each folder whose account Marmot neither lists nor has a directory
  for under `accounts`, which has the same name, seen in a test. While that cannot be read it
  deletes nothing. When no account is left, the whole of `feed` goes with the storage's directory.
- What still waits when signing out is lost, a delete too, and then the post stays for good:
  tested, the other member still had it 25 seconds after the relay was back. So the question at
  signing out counts, for each post and comment, the account's latest row of each kind that waits,
  as in [Sending a post](#sending-a-post): first the deletes, but not of a post that waits itself,
  then everything else together, see [The feed's texts](#the-feeds-texts). Leaving a group asks the
  same for that group.

### The feed's texts

In English, as every text of the apps. An app puts the group's or the person's name in the place of
Cabin and Anna.

| When | Text |
| --- | --- |
| The account is in no group | "No groups yet. Create one or ask a friend to invite you, and your group's posts show up here." |
| No post in any group | "No posts yet. Write the first one." and below it "Posts from before you joined are not shown." |
| No post with the filter on a group | "No posts in Cabin yet." and the same line below |
| Two groups have the same name | "Cabin, with Anna, Bob and 3 others" wherever the group is named |
| Reading takes longer than a second | "Loading posts..." |
| The storage could not be read | "Could not load the feed." with Try again |
| No relay answers | A line above the list: "No connection. You see what this device already has." |
| Under the button of the editor | "Everyone in Cabin can read this, and only they can." |
| The text is within 200 characters of the limit, or over it | "150 left", or "20 too many", and the button does nothing |
| With files, the event would be too large | "This post is too long. Shorten the text or a description." |
| The same words twice in a second, also after the second try | "You just posted the same text. Wait a moment and try again." |
| The queue is full | "Too many messages are waiting for a connection. Try again once some are sent." |
| The account is not in the group any more | "You are no longer in Cabin. Your text is still here." |
| Any other failure of the call | "Could not post. Your text is still here, try again." |
| Discard or Try again for a post that did go out | "This was sent after all." |
| Something waits, or was marked not sent | The lines in the two tables of [Sending a post](#sending-a-post) |
| Closing with a post being written | "Throw this post away?" with Throw away and Keep writing |
| Delete, for a post that was sent | "Delete this post for everyone in Cabin? It goes from Kannu, but a copy stays in each member's app storage, and someone may have saved it." |
| Delete, for one that waits | "This post is already on its way. It will be sent and deleted right after, and a copy stays in each member's app storage." |
| Any other change of a post failed and left no line | "Could not change this. Try again." |
| A post with files, until an app can show them | "1 file this version of Kannu cannot show", or "3 files this version of Kannu cannot show" |
| A deleted comment | "Comment deleted" |
| A quote whose post is not there | "Deleted post", "Hidden post", "A post from someone you muted" or "This post is not on this device" |
| Hide for everyone | "Hide this for everyone in Cabin? Anna will see that an admin hid it. It stays hidden while you are an admin, and an admin can show it again." |
| A hidden post, for its author | "Hidden by an admin" |
| The same, for another admin | "Hidden by Bob", or "Hidden by you", with Read it, and then Show again and Keep hidden |
| Before an admin steps down, leaves or signs out | "Posts you hid may be shown again." |
| Before another admin is taken off the list or out of the group | "Posts Bob hid may be shown again." |
| Signing out or leaving a group while a delete waits | "1 post you deleted may still be visible to the others. After this you can no longer delete it. Connect first, and wait until it is sent." |
| The same while anything else waits | "3 posts, comments, edits, hides or reports have not been sent yet and will be lost." |
| Before a report | "Everyone in Cabin can see that you reported this, and why." |
| After it | "Reported. The admins of Cabin see it once it is sent." |
| Mute | "You no longer see Anna's posts on this device. Anna is not told." with Undo |
| Block | "Block Anna? You no longer see Anna's messages, posts and comments in any group. Anna is not told." For an admin also: "You see no reports about Anna either." |
| Block with no relay | "Could not block Anna. Check the connection and try again." |
| With files, before the post is in Marmot's queue | "Preparing..." and "Uploading...", with no percentage, since Marmot says that its count of bytes is none |
| The upload failed | "Could not upload the files. Your post is still here, try again." |
| A picture the device cannot read, or one over the limit | "Kannu cannot read this picture." or "This file is too large. The limit is 100 MB.", with the limit that holds |
| A picture on a server that is not the group's | "This picture is on another server: example.com" with Load, and below it "That server will see this device's address." |
| A file in a group without a server | "This group is text only. It was made before Kannu could send pictures. A new group can." |

For a comment the texts say comment in place of post. A new text comes into this table first, so
that four apps say the same.

### Who learns what of a post

| Who | Learns | Does not learn |
| --- | --- | --- |
| The group's relays, and anyone who asks them | The group's id, the time and the size of each event. A post is about 1,000 bytes and four thirds of its text and tags, tested, so a long one can be told from a short one. A relay also sees the address of the device that sends, and which account changed its list of blocked people, and when | The words, who wrote them, and that it is a post and no chat message |
| Every member | Each post, comment, reaction, earlier text and deleted text, who reported what and why, and who hid a post, though the apps show only some of it. With a file on a server of their own: the address of whoever presses Load, and when | Who read a post, who muted or blocked them |
| Someone who was removed, or a lost device | All that was sent while it was in the group. A lost device goes on getting posts until it is taken out | What is sent after the removal has reached the sender's device |
| Someone who joins | What is sent after that | The earlier posts |
| The media server, once there is one | The account's public key at each upload, the size, the time, the address, and the address of everyone who fetches it and when. So it can tell who shares pictures with whom | The picture, the text and the group |
| One who runs both a relay of the group and the media server, or can read both logs | The two together: by times and addresses, which account posted a picture in which group, and who its members are | The words and the pictures |

Nothing makes a relay or a media server delete what it was given, whatever Kannu asks. They promise
neither to keep an event nor to deliver it soon.

### The feed's limits that stay

Each would take a rule that costs more than it gives. Judgement, Claude, 2026-12-23:

- A device that was out of the group for a time has no rows of what changed meanwhile. It goes on
  showing a post that was deleted or hidden, or its text from before an edit. An admin can send a
  hide once more with "Keep hidden". For a deleted post only its author could help: a second delete
  took it away there, tested, but the first version has no button for it.
- What an admin hid is shown again when nobody who hid it is an admin any more, see
  [Deleting, hiding and muting](#deleting-hiding-and-muting). A group's only admin who signs out
  stays on the list, tested, so what they hid stays hidden and nobody can show it again.
- An admin with a changed app can send a hide with the highest `at` there is. No "Show again" beats
  it until they are off the list.
- A block removes all of the person's rows on the device, an admin's hides among them. So whoever
  blocks an admin sees what only that admin hid, and an admin who blocked someone sees no report
  about them.
- With disappearing messages on, Marmot clears a hide when its time is up, tested, and keeps a
  delete, by its code. So a post from before they were turned on, hidden after it, is shown again.
- What a relay took and answered for with an error, or not at all, holds for the others while the
  author's device says otherwise. After Discard or Try again they have the first post until its
  delete arrives. When a relay refuses that delete too and nobody gets it, they keep it, and its
  author no longer has it to delete.
- A reaction given right before the app is ended can look given on that device and never go out.
  Read, not run.
- One member can cover any post by reporting it. It takes a press to read it, and the report has
  their name.
- A post's time is the word of its author's device. One dated back, by a clock that is behind or on
  purpose, stands at that time with no sign, and can lie so deep in the list that nobody finds it.
  The button for new posts counts it all the same.
- A device whose clock is far ahead may not get its posts out: strfry's own settings refuse an
  event dated more than 15 minutes ahead [92]. The chat has the same limit.
- A comment sent by a device that has not heard of a new member yet cannot be opened by that
  member.
- No relay promises to keep an event until every device has fetched it, so a device that was off
  for long can miss posts, as it can miss messages.
- A post, a comment and a hide are rows of the group beside its messages. The chat skips them, and
  they still count among the latest 200 rows it reads, so a busy feed shortens the chat until the
  chat can page back.

### What the stores ask of a feed

Kannu's chat already carries other people's words, so most of this holds without a feed. It has to
be there before a store release, not before the first build:

| Store | Asks | Kannu's answer |
| --- | --- | --- |
| Apple, 1.2 [83] | A way to keep objectionable material from being posted, a way to report with timely answers, blocking, published contact information, and that the developer removes what breaks the rules. It does not take apps for random or anonymous chat | Reported posts are covered until pressed, and an admin hides; a list of words on the device that cover a post; report; block; an address in the app and on its page. Kannu's makers cannot take a group's post away from outside, so Apple is asked before a release, about that and about guest rooms |
| Google Play [101] | Terms accepted before the first post, what is not allowed, reporting and blocking of posts and people in the app, and action on what is reported. An app that allows incidental sexual content also needs a filter that takes two presses to turn off, and an age screen | The same, and one page with the rules before the first post or message. The filter and the age screen are needed only if those rules, not written yet, allow such content |
| Google, child safety [102] | Published standards, a way to give feedback in the app and a named contact, from an app declared Social or Dating, or one "whose core functionality" is random or anonymous chat | Kannu is declared under Communication. By the page's words a guest room, which a member's link opens, does not make it an anonymous chat app. Google was not asked |
| Microsoft, 11.12 [103] | The rules in the app and on a page, reporting to the developer for review and removal, or finding such content without a report, respect for the person's safety, parental and content settings, and taking content away when Microsoft asks | The same. Microsoft is asked before a release about removal, as Apple is, and which of Windows' settings are meant |

- Reporting to Kannu's makers: Marmot can send them an encrypted report about a person,
  `marmot_submit_moderation_report`, once Kannu names a key and someone reads what arrives. Until
  then a published mail address does. Neither exists, see [Open](#open).
- The list of words, the page with the rules and the address to write to are not made yet.
- No store was asked whether covering posts on the device is enough in an encrypted app.

### What the feed's tests showed

2026-12-23, on the CachyOS desktop: seven runs of a small program over the Linux library's own
client and Marmot C 0.21.0, with one to three throwaway accounts and nostr-rs-relay [23] in a
container on loopback. For a relay that takes an event and answers that it did not, a small proxy
stood before it. Seven more runs, made when these rules were checked, are counted in below.

Run, and seen as the rules above say:

- An event of kind 1111 with `K` and `k` 4830 and `v` arrived with its tags and changed neither the
  chat's unread count nor its preview. A reaction, an edit, a report and a delete of it worked as
  on a chat message, and an admin's delete of another's was refused.
- Sending: the row's fields while it waits, is sent and is not sent, for a post, a comment, a hide,
  an edit and a delete. The queue without a relay, the full queue, the same text twice in a second,
  the same token twice and after a restart. Discard for a post that waits, one that was not sent,
  one that did go out and one that is gone. A delete of a post marked not sent, before and after
  its discard, with a relay that is well, refuses or is gone. An app ended during a delete and an
  edit, and the same call after the start.
- Reading: the two lists after an edit and a delete, one subscription for every group, its
  projections, and its pages after a block and its end.
- An invitation that was not accepted: its posts came in, and the device could post there.
- A member who joined, was removed and came back, with a delete and an edit made meanwhile. A
  second delete of the post, which took it away there. Expiring rows, and the message after them
  that clears them, a hide among them. Signing out with a delete and with a report that waits, and
  by the only admin.
- Marmot C refuses to send a row of kind 1210: "reserved for Marmot protocol use".
- Size at the relay: 5,000 emoji, 20,000 bytes, made an event of 27,672 bytes. The largest text,
  5,000 characters that JSON writes in six bytes each, makes about 41,000. So a text at the limit
  fits the 65,536 that strfry comes with [92]. What the Pi relay and relay.primal.net are set to
  was not read.
- Speed on the loaded desktop: 261 rows of `marmot_messages` in 2 ms, and one second of the
  timeline with about a hundred posts in it in 51 ms. Not measured: thousands of rows, and a phone.
- A device that started again got what it had missed, the first post after 16 seconds in one run.
  In another it had not heard of a removal for more than 10 seconds, and its post showed as sent.

Read in Marmot's code and not run:

- A row of kind 1210 that a member with a changed app sends, and how it is received.
- A row invalidated because the group went on without the change it was sent after, and a delete of
  it, and the discard that answers "Still sending".
- A subscription's page when the app is slow to ask, and the earlier texts from
  `marmot_message_edit_history`.
- That a file's own address is tried before the group's server, and every other row about files.

Not run at all: the rules for hides and for the notes as code, of which only the rows, the roster
and the single calls were seen, two devices of one account, and MarmotKit, of which only the names
of the calls were read.

### The feed's open questions

These are Akira's to settle, and none has an answer as of 2026-12-23. The first build, with text
alone, waits for none. The recommendations are Claude's.

1. Where do the encrypted pictures and videos go? What each way costs is under [Open](#open). A
   group made before a server is named has to be made again to get pictures, in the chat too.
   - a. A server of Kannu's own on the Raspberry Pi, recommended if a device in the Pi's own
     Tailscale network can use it, which has to be tried first.
   - b. A rented server.
   - c. The two public servers that the White Noise app uses.
2. Who reads what people report to Kannu's makers, and who answers for the public feed? Needed
   before a store release and before the public feed is built.
   - a. A mail address made for Kannu, read by Akira. Recommended: it works at once and in every
     store's form. It costs the time to read and answer.
   - b. A key of Kannu's own that takes encrypted reports from inside the app. Someone has to build
     and look after that inbox, and the stores still ask for an address.
   - c. Nobody. Then the public feed is not built, and a store release of the group's feed is at
     risk.
3. How long do files stay on the server? Only with a or b in the first question.
   - a. One year from the upload. Recommended, and what the spec has.
   - b. For good.
   - c. 90 days.
4. One feed, or one for each group?
   - a. One list over all the person's groups, with a filter. Recommended, and what the spec has.
   - b. One inside each group: no post in the wrong group, and several places to look.

### The public feed

Built after the group's feed. Akira, 2026-12-23: "everyone also". What stands here is settled as
far as it goes, by Claude the same day, and is no full spec yet: fields, limits, texts and tests
are written before the first line of its code.

- A person can post in public on Nostr, where anyone can read it with any Nostr app, for good. It
  is off until the person turns it on and makes a public name.
- Its key is one of its own, new unless the person brings one. It is never the Kannu account's:
  that key is in every group and on the relay's list of members, so a public post under it would
  tie the person's groups to all they say in public. It is no Marmot account and has no KeyPackage,
  so nobody can invite it to a group. It lies in the same keychain as the account's under a name of
  its own, and has its own copy to save and its own place in the question at signing out.
- A person who signs in there with a key they already have can use any but that of a Kannu account
  on the device, which is refused. The other way round, Kannu refuses to sign in as a member with
  the key that is the public one on the device.
- Whom the person muted there goes out only in the encrypted part of the list of kind 10000, which
  its rules allow [115], and never in its tags, which anyone can read.

| What | Kind | From |
| --- | --- | --- |
| Post, and an answer to one | 1 | [104] |
| Pictures and their descriptions | `imeta` with `alt` in the post | [105] |
| Sending on, like, delete, report | 6, 7, 5, 1984 | [14] |
| Name, people followed, relays, muted people, media servers | 0, 3, 10002, 10000, 10063 | [14] |

What everyone sees, and the page before the first post says it: every word, picture and time, whom
the person likes and follows, and that all of it is one person's. A relay and a picture's server
also see the device's address and what it reads. Deleting is a request that others may ignore
[106].

How the two are kept apart, so that nothing private goes public by mistake:

- They are two places in the app, "Feed" for the groups and "Public" for the other, never one list.
  No filter mixes them.
- The public side has its own colour, and a line that stays at the top: "Public. Anyone can read
  this, for good."
- An editor belongs to the side it was opened on. It has no switch between them, and no text or
  file moves from one to the other.
- The button reads "Post to everyone", with the public name beside it, and the first post asks once
  more.
- Nothing of a group can be quoted, sent on or shared to the public side: those menus have no such
  row.
- In the code the two have separate types, stores and connections. What sends in public takes no
  group and no Kannu account, and tests hold that.
- A group's posts, members or name never stand in a public event. The Pi relay stays for groups,
  and the public relays are others than the group's: a relay that serves both could match the two
  keys by the device's address. relay.primal.net is the group's today, so the public side starts
  with `wss://relay.damus.io` and `wss://nos.lol`. Both also answer a sign-in's lookup of the
  account's lists, and nos.lol carries guest rooms and positions, so this narrows what one server
  can match and does not end it. relay.damus.io answered neither of Kannu's tests, see
  [Relays](#relays), so the list is tried before it is built. The person can change it.

Its pictures go to a media server that takes them as they are, since nothing hides them. Which one
is part of its full spec.

What it shows at first: posts of the people the person follows, newest first. No trending, no
strangers' answers by default, and pictures load by themselves only from people the person follows.
True counts, search and suggestions need a server that reads all of Nostr, as Primal runs one, and
Kannu has none.

What it brings with it:

- Strangers' words come into Kannu, so the duties in
  [What the stores ask of a feed](#what-the-stores-ask-of-a-feed) fall on Kannu's makers in full:
  someone reads the reports and answers in time. Who that is is [open](#open).
- The age rating in each store is answered anew, and the privacy policy names the public relays.
  What the law asks of whoever publishes such an app is not checked.
- A client for public relays, a list of people followed, handling of spam, and a second key to look
  after.
- Its events are the first thing Kannu sends that anyone can read on purpose. `src/CLAUDE.md` has
  the exception.

## The status

Planned, not built, as of 2026-12-23: no app has any code for it. It comes after
[the live map](#the-live-map), whose work changes the same files of `kannu_core`, and before
[the feed](#the-feed), see [Order of work](#order-of-work). It needs nothing new on a server. It is
built with what the feed needs too: sending with a token, and what a row says of a send. The offer
from a Focus or Do Not Disturb is a step of its own after it.

A member says in one line what they are doing, with an emoji if they like. The group sees it, and
it ends by itself. Akira, 2026-12-23: "also way to share status like what youre doing. iphone could
also tell if dnd is on etc". Claude's reading: the first sentence asks for a line that a person
types and sends, the second that a Focus, one of Apple's modes such as Do Not Disturb, can become
one.

It is a spec that every platform implements alike. Where the status and [the feed](#the-feed) do
the same, it links to the feed's rule, so that an app has one piece of code for both. Every rule
and figure is Claude's of that day. "Judgement" marks one with no source, and "tested" means run
that day, see [What the tests of the status showed](#what-the-tests-of-the-status-showed).

Claude's choices, 2026-12-23, not put to Akira:

| Question | Choice | Why, and what it costs |
| --- | --- | --- |
| How a status travels | As a group message, a custom event | It needs no server, key or file of its own. The cost: every member's device keeps each status as it keeps a message, and who joins later sees only the next one. The way of [a position](#why-a-position-is-no-group-event) would keep only the newest, and needs a key handed out again at each change of members. Nostr's own status, NIP-38 [116], is no message for a group |
| How long it lasts | Until an end the person picks, 7 days at most | An old status misleads, Judgement. The cost: a longer one is set again each week |
| A Focus on an iPhone or a Mac | Kannu offers the person's own words for it when they open Kannu, and they press Set | An iPhone suspends an app shortly after it leaves the screen [117]. Whether Kannu can still tell both the start and the end of a Focus by itself waits for a test on a real iPhone, see [Open](#open) |
| Do Not Disturb on Android | The same offer, and nothing by itself | Android tells a closed app of a change only when that app has Do Not Disturb access, with which it could also change the setting [118] |
| The game a computer runs | Not told | Kannu would have to read the list of running programs, and a Flatpak cannot see other programs [119] |

### What a person does with a status

1. A row of people stands above a group's chat: one's own entry first, then each current member who
   has a status or [the voice room's mark](#the-voice-rooms-mark), by name and then by public key.
   An entry shows the emoji and as much of the text as fits. A press on another's shows all of it
   with the name and the end, and Report and Block, see [Reports](#reports).
2. A person has one status at a time, the same in every group that sees it. Their own entry says
   "Set a status" while this device knows of none in that group. A press opens the status sheet,
   which starts with the status they have, the one with the highest `at` if groups differ, else
   empty: an emoji, a line of text, an end, the groups that see it, and the buttons Set and Clear.
3. The emoji is none, one the person picks, or one of eight, Judgement: game controller U+1F3AE,
   laptop U+1F4BB, books U+1F4DA, fork and knife U+1F374, sleeping face U+1F634, person walking
   U+1F6B6, face with thermometer U+1F912 and palm tree U+1F334.
4. The end is in 1 hour, in 4 hours, at the end of the day, which is the next midnight on the
   device's own clock, or in 7 days, which is 604,800 seconds, also when the clocks change in
   between. The end of the day is chosen at first, and from 20:00 to 3:59 the 4 hours, so that a
   status set at 23:40 does not end 20 minutes later. When the sheet starts with a status that has
   not ended, that status's own end stands first among the choices, such as "until Friday 12:00",
   and is chosen. Once that end has passed, the choice goes, and the end chosen at first takes its
   place.
5. Ticked at first are the groups the last status went to: among all the statuses of the account in
   the rows the app has read, clears left out, those with the highest `at`. Without any, it is the
   group the sheet was opened from. So a group joined later is never ticked by itself.
6. Set needs a ticked group, and an emoji or a text. Clear can be pressed while any group shows a
   status of one's own.

There is no online mark and no last seen. A new status rings nowhere, writes no line in the chat,
and changes neither its unread count nor its preview, tested.

### The status event

One custom event of kind 4850 without tags. Neither the registry of kinds [40] nor another part of
this file has that number, both read on 2026-12-23. Its content is a JSON object with these five
fields, all required, written in this order:

| Field | Value |
| --- | --- |
| `at` | When Set or Clear was pressed, in whole milliseconds since 1970-01-01 UTC, from 0 to 9007199254740991. It can be later than the clock, see [Setting and clearing](#setting-and-clearing) |
| `emoji` | One emoji by the rule of [Comments and reactions](#comments-and-reactions), or empty |
| `text` | One line of at most 80 characters, counted as in [The feed's events](#the-feeds-events), or empty |
| `until` | The end, in whole seconds since 1970-01-01 UTC, from 0 to 604800 more than `at` / 1000 rounded down |
| `v` | 1 |

An event with an empty `emoji` and an empty `text` is a clear, and its `until` is 0. A status for
four hours and a clear, without the spaces that follow each:

```json
{"at":1798016000000,"emoji":"","text":"Playing a game","until":1798030400,"v":1}
{"at":1798020000000,"emoji":"","text":"","until":0,"v":1}
```

A sender writes:

- The text cleaned as a name is in [Events in the room](#events-in-the-room): each run of white
  space, direction marks and control characters becomes one space, none stays at either end, and a
  text with nothing visible left is empty. The field takes no character past the 80th.
- In a string only the quotation mark and the backslash escaped, each with one backslash.
- After the closing brace spaces, until the content's bytes in UTF-8 plus the number of quotation
  marks and backslashes in it are exactly 512. Marmot puts the content into another JSON text,
  where each of those takes one byte more. So a clear and every status have the same size at the
  relay, tested. The longest possible one takes 470.

A reader:

- Ignores an event with another `v`, a field missing, of another type or out of its range, a key
  twice, or text that is not valid UTF-8, and takes fields in any order and unknown ones, as for a
  hide in [The feed's events](#the-feeds-events). It checks neither the tags nor the length.
- Cleans the text in the same way, and cuts one of more than 80 characters there, with three dots.
  It does not draw an `emoji` that is not one emoji. When nothing is left of either, the event is a
  clear, whatever its `until`.
- Takes, for each group and account, the event with the highest `at`. At the same `at` a status
  goes before a clear, and then the higher id. So an event that arrives late changes nothing, and
  one that has ended gives its place to no older one.
- Shows a status until the first of three times: its `until`, 7 days after the row's `received_at`,
  and the row's `retention_expires_at` when it has one.
- Counts only the feed's groups, see [The list and its order](#the-list-and-its-order), and in each
  only the members its roster lists now. A row marked `invalidated` counts only on the device that
  sent it, see [What became of it](#what-became-of-it).

The app keeps no status beside Marmot's rows:

- At its start it asks `marmot_messages` for every row of kind 4850, without a group and without a
  limit, as the feed does for the hides. A limit goes by the sender's clock, and the event that
  ends a status can have a `recorded_at` far from its `at`: one pressed while a clock was behind,
  or one whose `at` had to go above a highest that lies ahead.
- Changes come through the feed's one subscription, a friend's new status and each change of one's
  own row alike, tested. A row of kind 4850, a page, the end of the subscription and a change in
  the list of chats each have the app read and judge the rows again.
- It judges them again too 10 seconds after the `recorded_at` of each of its own rows that waits,
  whatever sent it, when the next status ends, also one that only a line is about, when the app
  comes to the front, and when the computer wakes up.
- Each time it judges the rows, it asks `marmot_content_reports` for every status it shows, with
  the group and the row's id, page after page, since a row of `marmot_messages` does not say that
  it was reported. A new report and its settling each bring a row of kind 4850 through the
  subscription, read in Marmot's code. While a report is open, the emoji and the text in the entry
  are covered, as a post is in [Reports](#reports).

### Setting and clearing

Set sends the status to every ticked group, and a clear to every other group that shows one of the
person's. Clear sends a clear to every group that shows one, whatever is ticked. A group shows one
here also while the row waits or was marked not sent.

1. All events of one press have the same `at`: the clock, or the highest `at` of the account's own
   events in any group, those marked not sent included, plus a random number from 1 to 1000,
   whichever is higher. The random step makes it unlikely that two devices pick the same `at` while
   the highest lies ahead of their clocks. `until` is counted from the same reading of the clock,
   rounded down to a whole second, and not from an `at` that is higher than the clock. An end kept
   from the status before stays as it was.
2. The app sends the clears first and then the statuses, each as [Sending a post](#sending-a-post)
   sends a post: with `marmot_send_custom_event_with_client_token` and a token of its own for each
   event, and with the feed's rules for the same content twice within a second and for a full
   queue. No note is written.
3. The sheet closes once every call has been answered with yes. Otherwise it stays open and names
   each group whose call failed. Set and Clear do nothing while the calls run. Pressing again is a
   new press with a new `at`, for every group.

One more rule keeps it at one status when a press was cut short, or when an older status arrives
late, such as one set on a phone without a connection. When the app starts, when it comes to the
front, and when an event of the account's arrives from another device, it waits 10 to 20 seconds,
picked at random, Judgement, and reads the rows. Each group that then shows a status of the account
with an `at` lower than the highest of the account's events in any group gets a clear with exactly
that highest `at`.

- That clear can do no harm to a status of the newest press that is still on its way to the group:
  at the same `at` the status goes before the clear.
- It ends by itself: after it, the group shows nothing older than the highest `at`. Two devices
  that both send one change nothing either.
- When the call fails, or the app is closed during the wait, the next such moment does it. A moment
  during a wait starts no second one.

When the person accepts an invitation to a group that already holds events of the account, the app
sends one clear there with exactly the highest `at` of the account's events in any group, whatever
that group shows. An event sent after the removal and before the device had heard of it reached
nobody and still shows as sent, and a status changed in other groups meanwhile left the old one
here. A current status is not lost, since it goes before a clear with the same `at`. The app sends
it before it tells Marmot of the acceptance, which works, tested with a comment on a first
invitation: closed in between, it sends one again at the next press on Accept. A call that fails
holds up no acceptance.

### What became of it

One's own row says it, as for a hide in [Sending a post](#sending-a-post): with `invalidated` true
it is marked not sent, also when it has a `source_epoch`; else it is sent with a `source_epoch`,
which can be 0, and waits without one. `marmot_local_send_status` is never asked: its state was
completed for a status that no relay had, and still engine-owned for one that had been sent after a
restart, both tested.

- For the person's own entry, the rows this device sent, whose `direction` is sent, count also when
  they are marked not sent, since the others may have them. What follows is about the event that
  counts by the reader's rule with these rows in it. When several rows have its `at` and its
  content, as after Try again, it is sent when one of them is, else it waits when one waits. A
  clear with the same `at` says nothing of a status.
- Every state has a way out. A relay that never answers leaves a row waiting, and Marmot sends it
  again by itself: in one run it was sent 4 seconds after the relay answered again, in the other
  33. One whose app was killed before the answer was sent once the app ran again. All tested.
- A line for this person alone stands under the row of people in that group's chat, and under the
  group's name in the sheet. It stands while that event is not sent and the others could see a
  status that has not ended. They could see the event itself, the newest of the person's events
  there that was sent, and each one between the two:

| The event | Waits | Marked not sent |
| --- | --- | --- |
| Any, until 10 seconds after its `recorded_at` | "Sending..." | The line below |
| A status that has not ended | "Not sent yet. Kannu keeps trying." | "This may not have reached everyone" with Try again |
| A clear, or a status that has ended, when one of the others has not | "The others may still see your last status until this device is connected." | "The others may still see your last status" with Try again |

- Try again sends the same content once more, with the same `at` and a new token. So it never goes
  before a later press on another device.
- Kannu does not try again by itself after Marmot gave up. Each try is one more row in every
  member's storage, and a relay that refuses would be asked for days.

### The status's texts

In English, as every text of the apps. An app puts the group's or the person's name in the place of
Cabin and Anna.

| When | Text |
| --- | --- |
| No status of one's own | "Set a status" |
| The offer, see [The offer from a Focus](#the-offer-from-a-focus) | "Tell your friends "At work"?" with Not now |
| The end of a status, on the reader's own clock | "until 22:00" when it is today, "until midnight" when it is the next midnight, "until Friday 12:00" on one of the six days after today, and from the seventh day on the date, "until 30 December 14:00" |
| The ends in the sheet | "1 hour", "4 hours", "End of the day", "7 days" |
| Under the groups in the sheet | "Everyone in the groups you tick can read this. Their devices keep it, as they keep a message." |
| In the sheet on an iPhone and a Mac | "To be offered a status while a Focus is on, add Kannu's filter to that Focus in the system's settings." |
| Kannu's Focus filter in the system's settings | "Offer a status", and its field "What to tell your friends" |
| A call failed | "Could not set it in Cabin. Try again." or "Could not clear it in Cabin. Try again." |
| The queue is full | "Too many messages are waiting for a connection. Try again once some are sent." |
| The account is not in the group any more | "You are no longer in Cabin." |
| The voice room's mark | "Joined the voice room at 20:10" |
| One entry, to a screen reader | "Anna, Playing a game, until 22:00", with the emoji's name before the text: for the eight the name above, for another the system's where it has one |

### Several devices, joining, leaving and signing out

- An event is one's own by its sender, whichever device sent it. So a status set on the computer is
  shown and cleared on the phone, tested with two devices of one account. Which of two presses was
  the later one is judged by the clocks of the two devices.
- A new member, and a new device, sees nobody's status until the next one is set, and nobody sends
  theirs again for them. That holds for one's own status too: the others go on seeing one that was
  set before the new device joined, while the new device says "Set a status" and has no Clear for
  it. It ends at its own time, when a new status is set in that same group, or when an older device
  of the account runs and has heard of a later press.
- Once the device has heard that the account was removed, Marmot refuses the call and leaves no
  row, tested. The others show nothing of someone who is not on the roster. When the person is
  invited again, a status from before that has not ended is there again, and those set meanwhile
  are missing on their device, tested. Accepting ends that status when it is not the account's
  newest. One set after the removal and before the device had heard of it shows on that device
  alone, without a line, until its end or the next press.
- Signing out sends no clear. An account that leaves its groups is no longer shown, and where
  another device keeps it in them, that device can clear. An event that still waits is lost, and
  the question at signing out does not count it. What the offer remembers goes too.
- A block takes a person's statuses out of `marmot_messages`, and its end brings them back, both
  tested. Muting someone in the feed hides their posts and not their status.
- Marmot takes a report of a status as of a post, tested, and [Reports](#reports) holds for it,
  apart from "Hide for everyone": a status ends by itself.

### The voice room's mark

A member without a status has the mark "Joined the voice room at 20:10" while they may be in
[the voice room](#the-voice-room). Nothing is sent for it: it comes from the stored events of kinds
4810 and 4811.

- A session counts while its latest join is less than 4 hours old, Judgement, and the group has no
  leave of it. Of a member's several sessions the one that joined last counts.
- The time shown is that of the session's first join, since a device can send its join again after
  a pause. The time of a join is the earlier of its `recorded_at` and `received_at`.
- The app reads these rows with a call of their own: the newest 500 without a group, and twice as
  many while as many came as it asked for and the oldest `recorded_at` is less than one day old.
- The mark says when somebody came and never that they are still there. A device that crashed keeps
  it for up to 4 hours, and it goes after 4 hours though the person may still be talking. One's own
  entry has none.

### The offer from a Focus

Kannu looks when it comes to the front and when the sheet opens, and at no other time. While no
group shows a status of the person's, their entry then has the offer, with Not now beside it. A
press on it opens the sheet with the words filled in. Nothing is sent before Set, and what is sent
is a status like any other: it ends when the person said, not when the Focus does.

| Platform | What Kannu reads | What it offers |
| --- | --- | --- |
| iPhone and Mac | Its own Focus filter, with `SetFocusFilterIntent.current` [120]. The person adds Kannu's filter to a Focus in the system's settings [121] and types the words there | Those words, cleaned and cut to 80 characters. Nothing for a Focus without the filter or without words, or when the call fails |
| Android | `getCurrentInterruptionFilter()`, for which the page names no permission [118] | "Notifications silenced" for priority, alarms and none. Nothing for all and unknown |
| Linux and Windows | Nothing | Nothing |

- After Not now or a Clear, the entry offers nothing for 12 hours, Judgement, or until Kannu has
  looked and found nothing to offer, whichever comes first. The sheet still has the words as a
  choice. The app keeps only the time of that press, among its settings.
- On Android the sheet has a switch, "Offer this when notifications are silenced", on at first. On
  an iPhone and a Mac the filter is that switch, and a line in the sheet says how to add it.
- The filter says which words the person chose and not whether notifications are silenced, so there
  Kannu never says so. Apple's other way, the Focus status, says only yes or no, and needs the
  person's permission for it and for notifications [122].

### What others learn, and limits that stay

- An end hides a status and deletes nothing: each one stays in every member's encrypted database,
  and at the relay for as long as it keeps events.
- The relay sees of a status what it sees of any message, the group's id, the time and the size,
  see [Where people's information lives](#where-peoples-information-lives). The even size can tell
  that it is a status, and not whether it was set or cleared. One press sends to several groups at
  the same moment, which can tie them together for someone who watches the relay.
- A device with a wrong clock sends a wrong end. When it is behind, the others see the status end
  early or never see it. When it is ahead, they see it for longer, and 7 days after it arrived at
  most. Its own device can show it for longer than the others do.
- Such a clock makes `at` wrong too. After a press with a clock that was ahead, and until that time
  has passed, chance decides which of two presses counts when neither device had heard of the
  other's, and a new device that never got that event sets a status the others do not see.
- A status that was marked not sent, or a press cut short by a crash, can stand in fewer groups
  than were ticked. The sheet shows in which.
- When another Marmot app turned disappearing messages on between two of a person's events, Marmot
  deletes the newer one first, and the older status shows again until its own end or the next
  event, tested with a clear.
- Each event is a row of the group, and counts among the latest 200 that the chat reads, as
  [the feed's](#the-feeds-limits-that-stay) do. Five friends who each set and clear a status once
  or twice a day write 10 to 20 rows a day, and each start reads all there are, which was not
  measured.

### What the tests of the status showed

2026-12-23, on the CachyOS desktop: two runs of a small program over the Linux library's own client
and Marmot C 0.21.0, with two throwaway accounts, one of them on two devices, and nostr-rs-relay
[23] in a container on loopback. A proxy before the relay refused an event and kept it, kept one
without an answer, lost one, or cut every connection.

Run, and seen as the rules above say:

- Kind 4850 arrives on a friend's device and on the account's other device with its content
  unchanged, spaces included.
- The row of a status that was sent, refused, never answered, lost, or made without a connection.
  The refused one was marked not sent at once, and the friend and the other device had it all the
  same. A status and a clear made without a connection were still waiting after a restart, and were
  sent within 7 seconds of the relay's return.
- An app killed 3 seconds after the call, with one status given to the relay and one waiting behind
  it: both were sent within 21 seconds of the next start, whether or not the relay had kept the
  first.
- The same content sent again after a refusal is a new row, and is sent. Within the same second
  Marmot refuses it with "message identity collision".
- The size at the relay: 1,192 characters of encrypted content for a clear, a one-letter status,
  and texts of 80 emoji, 80 quotation marks, 80 backslashes and 80 slashes. Without the spaces a
  one-letter status had 628.

Read in Marmot's code or on the makers' pages and not run: that `marmot_messages` counts its limit
after the kinds and the blocks, newest first by the sender's clock [123], and all of
[The offer from a Focus](#the-offer-from-a-focus).

Run as a model of the rules in Python, not as an app's code: two devices of one account, a friend
and three groups, in random orders of presses, crashes, lost connections, late events, removals and
new invitations. 20,000 orders had clocks that were right or 500 seconds off, and 20,000 began with
a press by a clock two hours ahead. In 1 of the 40,000 two presses had the same `at` and both their
statuses stood, against 290 with a step of 1 in place of the random one. In every order the friend
and both devices ended with the same in each group and with nothing older than the highest `at`,
apart from a status that reached nobody after a removal. No clear took the newest status away, and
none was still being sent. With the clear at an acceptance sent after the word to Marmot, the
friend still saw an older status in 8, and without that clear in 3,690.

Not run at all: the rules of this section in an app, that clear on a real group after a removal,
the voice room's mark, a row that Marmot invalidates because the group went on without it, more
than two members, a phone, and MarmotKit.

### The status's open question

Nothing here waits for Akira. One question is open, and a test answers it: whether an iPhone can
set and end a status by itself when a Focus turns on and off. The two ways:

- a. Kannu offers the words when the person opens it, and they press Set. Recommended, and what
  this section has until the test under [Open](#open) passes.
- b. Kannu sets and ends the status by itself, once that test has passed on a real iPhone.

### Tests the status needs

- One file of contents that every platform's rules judge alike: an unknown field, another order, a
  key twice, another `v`, each field missing and of another type, `until` one second past its
  range, 80 and 81 characters, a line break and a direction mark in the text, a text of spaces
  alone, a word and two emoji in `emoji`, and an emoji of 16 and of 17 code points.
- The content byte for byte for a clear, and for a text with quotation marks, a backslash, a slash
  and letters outside ASCII.
- What counts: an old event that arrives last, a status and a clear with the same `at`, two
  statuses with the same `at`, a sender a day ahead, an ended status over one that still runs, a
  member removed and invited again, an `invalidated` row of one's own and of another's, and more
  than 500 rows with a clear whose `recorded_at` is 60 days back.
- Setting: two groups on one device and a clear on another, a group unticked, a group joined later,
  a call that fails for one group of two, a clock set back between two presses, two devices that
  press without having heard of each other after a clock was ahead, 7 days over the change to
  winter time, a new text for a status that still runs, with its end kept, one whose end passes
  while the sheet is open, and the end chosen at first at 19:59, 20:00, 3:59 and 4:00.
- The end's text: today, the next midnight, the sixth day after today and the seventh.
- The late status: one that arrives after a later press, a press cut short after the clears, a
  clear that crosses a status with the same `at`, an invitation accepted after a clear that nobody
  got, and after a new status in another group, and that nothing more is sent afterwards.
- Every cell of the table in [What became of it](#what-became-of-it), a row with both a
  `source_epoch` and `invalidated` true, a refused status beside another device's clear with the
  same `at`, that the line goes when the earlier status ends, and that a status from before a clear
  that was sent brings none.
- A reported status after a restart, and after the report was settled.
- The voice room's mark: a crash without a leave, a second join after a pause, two sessions of
  which one leaves, and a leave that arrives before its join.
- The offer: each of Android's five values, a Focus with words, without words and without the
  filter, Not now, a Clear, and 12 hours later.

## Money between friends

Planned, not built, as of 2026-12-23: no app has any code for it, no account was made, no money was
moved and nothing was tried on a phone. First come [the live map](#the-live-map), which brings
[the proof that a relay answered](#proof-that-a-relay-answered), then [the status](#the-status) and
the group's [feed](#the-feed), see [Order of work](#order-of-work). Which steps wait for an answer
from Akira is under [The open questions on money](#the-open-questions-on-money).

Akira, 2026-12-23: "kannu shoudl also ahve mobilepay like bitcoin wallet you can send money to
friends", and later that day "maybe lightning/cashu and mobilepay", the answer to a question about
a wallet inside Kannu on Spark, another network for bitcoin. Akira has decided no more than that.
It reads two ways: friends pay from their own apps, or Kannu gets a wallet inside. The common part
below serves both, since a wallet would be one more way to pay on the same sheet.

Everything else here is Claude's of 2026-12-23 and not put to Akira, the texts on screen among it.
"Judgement" marks a figure with no source, and "read" means the page's own text that day. In every
reading:

- Kannu never holds friends' money and runs no mint. In the common part it has no key to any money,
  sees no balance and starts no payment.
- A person asks for money in the chat, and each one who owes pays in an app of their own.

The words used: **Lightning** is the network that most bitcoin wallets pay each other over. A
**Lightning address** looks like an email address and belongs to one person's wallet. An
**invoice** is a payment code for one sum that runs out. A **sat** is the smallest unit of bitcoin.
**Cashu** is bitcoin as digital coins, and the **mint** that issues them keeps the real bitcoin and
promises to pay it out. A **bill** is one request or one split.

### What each way can do

| Way | What Kannu can do | What it cannot |
| --- | --- | --- |
| MobilePay | Show whom to pay and how much, open the app on Android, and take the payer's and the receiver's word | Fill in the receiver or the sum, see that a payment went, or hold euros. MobilePay's terms say that third parties' services may start payments between private people [178]. No public way to become one was found, and nobody has asked Vipps MobilePay |
| Lightning | Fetch an invoice for the exact sum from the friend's address [179] [180], hand it to the payer's own wallet app or show it as a QR code, and pass on "paid" from the friend's wallet server where that answers it [181] | Pay by itself, prove a payment, stop it or call it back |
| Cashu | Reach a friend's Cashu app through its Lightning address, if it has one. Minibits has [182] | Pay a Cashu app without one. Hold money without a keeper: whoever runs the mint has the bitcoin [183] |

Kannu cannot turn euros in MobilePay into bitcoin. Someone who has only MobilePay cannot pay a
friend who takes only Lightning.

A button for Cashu alone is left out until a friend needs it. Cashu has a format for asking for
money, which few wallets take [184], and it would cost a value more in each bill and a test with
each of those apps.

MobilePay becomes Vipps on 12 January 2027, and existing codes keep working [185]. So the name
stands in one place in each app and changes by that date.

Its worth, said plainly: MobilePay's own groups already hold shared costs, who owes whom and a mark
for what was paid outside the app [186] [187]. Kannu adds something when someone has no MobilePay,
when the tally should be in this chat, or when Lightning is used. The sheet for asking says so:
"All on MobilePay? Its own request fills in the sum, and its groups keep the tally."

### What a person does with a bill

**Ask or split** is a button beside the message field: who, the total, a note, and "How can they
pay you?" with MobilePay, Lightning or neither. One name is a request. Several are a split in equal
parts, which can be changed, and cents that do not divide stay with the asker: 100 euros by three
is 33.33, 33.33 and 33.34 for the asker. Under the button: "Everyone in this chat sees this, and it
cannot be deleted from their devices."

How to pay travels with the bill and is no standing entry in the group. So a new member never lacks
an address, signing out has nothing to withdraw, and a phone number goes only where money was
asked.

With MobilePay the asker is found in one of three ways, the first one chosen at the start:

1. "Friends find me from their own contacts." Nothing about the person is sent.
2. "Show my MobilePay code." The code in a person's MobilePay holds a web address. Kannu takes only
   the kind that begins with `https://qr.vipps.no/p/`, where the phone number is not in the clear,
   though a shop with MobilePay's keys can turn it into the number [188]. A Norwegian code has the
   number in the clear [189], so Kannu refuses it and says why. Hidden until it has been tried on a
   phone.
3. "Show my phone number in this chat." Off, and asked for each chat: "Everyone here will see your
   number. It stays on their devices, also if you change it later." Whether it is there at all is
   [open](#the-open-questions-on-money).

The row in the chat reads "Anna asks for 37.50 for pizza", with each name and its state, and for
those who owe the buttons **Pay**, **Paid another way** and **I do not owe this**.

**Pay** opens a sheet that shows whom, how much and the asker's ways before anything is sent. The
first time ever it says: "Your own app makes this payment. Kannu cannot stop it or call it back,
and it cannot always see whether it went. If you did not expect this request, ask Anna in person or
in a call first: someone else may have their phone."

- MobilePay: "1. Open MobilePay. 2. Choose Anna. Check that the name is Anna's. 3. Send 12.50
  euros", with a button that copies the sum and one that copies the number, if it was given. Above
  400 euros to one person in a day the sheet names MobilePay's charge of 1 percent on the part
  above [178], and for a number outside Finland the one of 4 percent [190]. When the person comes
  back: "Did MobilePay say 12.50 euros went to Anna?" with "Yes", "No, I did not send it" and "I
  cannot tell".
- Lightning: "12.50 euros, 28,286 sat, to anna@wallet.example. The server wallet.example will see
  the sum and your network address." Then "Open my wallet app", "Copy the payment code" and the QR
  code. When the person comes back: "What does your wallet show?" with "Paid", "It failed, or it
  shows no such payment" and "Still waiting, or I cannot tell".

The asker has **It arrived** and **Another sum arrived** beside every name that is not settled,
whatever its state, since a payer may hand over cash or never come back to Kannu. **Not arrived**
stands beside a payment that waits or is said to be paid. **Let it go** ends one person's part,
**Cancel** all of them.

**Money**, under the profile, lists what is open and what is settled, and has **Export of your
payments**: the date, euros, sat, the price used, to whom, the way, and both payments where one
part was perhaps paid twice. It says that a tax return also needs what the bitcoin cost when it was
bought, which Kannu does not know.

| Platform | MobilePay | Lightning |
| --- | --- | --- |
| Android | Opens the app by its package name, `fi.danskebank.mobilepay` [191]. Below Android 11 a code is offered only when the app that would open it is MobilePay | Opens `lightning:` with Android's own list of apps to choose from [192] |
| iPhone | MobilePay's address `vipps://` is not for others to open by themselves [191], so the steps stand as text, with buttons to copy | Opens `lightning:`. With two wallets the system does not say which one opens [193], so "Copy the payment code" stands beside it, as large |
| Mac, Linux, Windows | The name and the sum to type on the phone, or the code to scan with it | The QR code for the phone, and Copy for a wallet in the browser |

The QR codes are to be drawn with Nayuki's QR-Code-generator 1.8.0, under the MIT licence, which
has C++ and Java [194].

### The bill's events

Custom events without tags, whose content is a JSON object with its keys in alphabetical order. The
registry of kinds [40] has none of these numbers, read on 2026-12-23. Each has `at`, the
milliseconds since 1970-01-01 UTC, and `v`, which is 1.

| Kind | Meaning | Other fields |
| --- | --- | --- |
| 4861 | A bill | `bill`, 32 random hex digits; `cents`, the total, from 1 to 1,000,000; `from`, a list of `cents` and `who` with each person once; `lightning` and `mobilepay`, how to pay, or empty; `note`, at most 140 characters; `old`, the bill it replaces, or empty |
| 4862 | My payment | `asker`; `bill`; `cents`; `dev`, 16 random hex digits, this device's own for this bill; `state`, one of `paying`, `paid`, `failed`, and `wrong` for the wrong person; `try`, from 1 up; `way`, one of `lightning`, `mobilepay` and `outside`; `word`, `payer` or `server`; for Lightning also `id`, the payment's number, `rate` and `sat` |
| 4863 | An answer | `asker`; `bill`; `what`, one of `arrived`, `not-arrived`, `declined` and `cancelled`; `who`. For the first two also `dev` and `try`, empty and 0 when Kannu knows of no payment. For `arrived` also `cents`, all that has come from that person for this debt so far. An empty `who` cancels for everyone |
| 4860 | How to pay me unasked, one chat at a time. Empty withdraws it. Built last | `lightning`, `mobilepay` |

A bill and a payment, with the ids cut here:

```json
{"at":1798020000000,"bill":"9f2c...","cents":3750,"from":[{"cents":1250,"who":"a1..."},{"cents":1250,"who":"b2..."}],"lightning":"anna@wallet.example","mobilepay":"contacts","note":"pizza","old":"","v":1}
{"asker":"c3...","at":1798020060000,"bill":"9f2c...","cents":1250,"dev":"5e1d...","state":"paying","try":1,"v":1,"way":"mobilepay","word":"payer"}
```

- A reader ignores fields it does not know. A missing or wrong field or a key twice drops the
  event, apart from the unknown values named below.
- **One debt.** A bill is the asker's account and its number together, so nobody can take over
  another's. Bills of one asker tied by `old` are versions of one debt: the highest `at` counts,
  then the higher event id, and only that one can show Pay. Payments and answers for any version
  count for the whole debt, so a payment that hangs on the old version keeps Pay away from the new.
  Only a `declined` holds for its own version alone.
- **A number sent twice.** Any change takes a new number. Two bills of one asker with the same
  number and other contents get no Pay on either: "Two versions of this bill came. Ask Anna."
  Devices can receive the two in different orders, so "the first one counts" would differ between
  them.
- **One payment** is `bill`, `dev` and `try`. Its newest event counts. `failed` and `wrong` end it,
  and another device of the same person may send them. `wrong` is a state of its own, so that
  nothing says "failed" of money that went. An `arrived` that names the payment ends it too, so the
  rest can be paid.
- **Who may say what.** Only the asker cancels and says arrived. Only the one asked declines and
  pays. Anyone else's event counts for nothing. What someone sent while a member counts after they
  leave too.
- **Dates only order the events of one account.** No bill, payment or answer is dropped for its
  date. A sender's `at` is above the highest it knows of its own account on that debt. Only a 4860
  more than 7 days ahead is refused, judged once when it arrives.
- **Rows Marmot invalidated** count for nobody, with one exception: a person's own `paying` or
  `paid` takes Pay away on that person's devices until a `failed`. The device that sent it sends it
  again, with a higher `at`.
- **Newer apps**, from the first version on: an unknown `way` or `state` counts as a payment, shown
  as "Paid in a newer Kannu". Otherwise a later wallet would make older apps offer Pay twice. An
  unknown value of `lightning` or `mobilepay` hides that one way and keeps the bill. The known ones
  of `mobilepay` are empty, `contacts`, a phone number that begins with `+`, and exactly
  `https://qr.vipps.no/p/` and a code. Nothing else is ever opened, so no member can plant a web
  address.
- An event that comes before its bill is kept. A new device gets no old bills and says so, and no
  Pay stands on a bill that came by a copy of the history.
- Never in an event: a balance, a key, an invoice or a coin. An event cannot be taken back.
- **Sent** means that the event's own row in `marmot_messages` has a `source_epoch` and is not
  invalidated, as in [Sending a post](#sending-a-post). "Not sent" never means that nobody has it.

The state of one person's part is the first of these that fits:

| State | When | Pay |
| --- | --- | --- |
| Arrived | The asker's newest `arrived` reaches the part | No |
| Cancelled | The asker cancelled it, unless a `paid` still waits for an answer | No |
| Disputed | A `not-arrived` for a payment that has not ended | No |
| Paid | A `paid` that has not ended | No |
| Waiting | A `paying` that has not ended | No |
| Declined | The person said they do not owe it | No |
| Failed | The last payment ended in `failed` or `wrong` | Yes, for what is still owed |
| Open | None of the above | Yes, for what is still owed |

Nothing ends by time. A payment over Lightning can hang for hours or days [195], and the bill then
stays Waiting without Pay. Kannu never offers by itself to pay again.

These rules were run on 2026-12-23 as a small model of the states, 30 cases in every order of
arrival, with none wrong. It is a model and not Kannu's code.

### The order before every payment

Two devices of one person must not both pay, and a payment cannot be called back. So Kannu takes
these steps before each one, MobilePay included:

1. As the Pay sheet opens, and again when the app wakes or the sheet has stood for a minute, Kannu
   gets [the proof that the group's relays answered](#proof-that-a-relay-answered), as before a
   position. Pay is grey until then: "Checking your other devices".
2. The person picks a way and presses Pay. For Lightning Kannu fetches the invoice and checks its
   sum. It writes the try to disk as "ready", sends `paying`, and waits at most 60 seconds,
   Judgement, until that is sent.
3. It gets the same proof again and then reads the debt again. If another device is paying, or the
   debt is paid, settled, cancelled or replaced, it stops.
4. It marks the try "handed over" on disk, and only then shows or opens anything that can pay.

A device that stops has paid nothing and says so. While its disk says "ready" it sends `failed` for
its own try: at once, at the next start after a crash, or as soon as it is online again. Two
devices that stop each other both do this, and Pay comes back.

Two gaps remain. A relay that answers and delivers late can let two devices pay, for as long as it
holds an event back. And a person can pay in MobilePay without Kannu. Only people looking at their
accounts catch these.

### When something is off with a payment

| Case | What Kannu does and says |
| --- | --- |
| None of the asker's ways is among the payer's | Seen before Pay: "Anna takes only MobilePay. Pay in cash or by bank and press Paid another way." |
| The proof gives no answer | "Kannu cannot tell whether you already paid this on another device. Nothing was opened. Try again" |
| The group is on a relay this account does not use, so there is no proof | Once: "Kannu cannot check your other devices in this chat", with Paid another way |
| Another device of the payer is paying | "Being paid on your other device", no Pay, and "I no longer have that device", which asks what the app shows for this payment |
| The address does not answer | "Anna's address does not answer. Nothing has left your wallet." The asker presses "Change how to pay me", which sends a new version of the bill |
| A new or changed address or number | Compared with every one that account gave on this device: "You have not paid this address before", or "Anna gave another address on Monday. Ask Anna in a call first" |
| The invoice is for another sum | Refused: "The server asked for another sum. Nothing has left your wallet" |
| The two sources of the price differ by more than 2 percent, Judgement, or are old | No Lightning payment, and the sheet says why. MobilePay goes on |
| Marmot says that the history may lack something | On bills older than that notice: "This device may lack messages. Check in MobilePay or your wallet that you have not paid this", then "I checked, pay" |
| The payer says failed though it went | "You may pay twice if your wallet is wrong." While the invoice has 5 minutes left, Judgement, the same one is handed over again |
| The asker says not arrived | "Anna says it has not arrived", with the sum, way and time. Then "I did pay", "I did not pay" or "I paid the wrong person", after which Pay comes back and the note stays |
| Another sum arrived | The rest stays open, with Pay for the rest. Too much: "Ben sent 112.50 euros too much" to both |
| Two payments for one part | "Ben may have paid this twice, by two devices. Check, and send one back" |
| The asker has left the chat | "Anna is no longer in this chat." No Pay. Paid another way stays, and each person can put the bill away on their own device |
| The payer has left or was removed | The asker can still press It arrived or Let it go. The payer's Money screen keeps the notes and says "You are no longer in this chat. Settle with Anna directly" |
| Signing out | Names each payment that still waits, then offers the export, since the notes go with the account |

"Paid" from a server is the server's word. That server made the payment's secret together with the
invoice, so the secret proves nothing of who paid [181]. The row says "Anna's wallet server says it
is paid", it does not take the place of It arrived, and the payer can press "I did not pay this".
Which wallets' servers answer this was not tested with any of them.

### Who learns what of a payment

| Who | What they learn |
| --- | --- |
| Everyone in the chat, whether they owe or not | The bill, who owes, the ways to pay it holds, and each payment and answer, for good. Whether all may see who paid is [open](#the-open-questions-on-money) |
| The group's relay | The time and size of each event, encrypted |
| The server of the friend's Lightning address | The sum, the time and the payer's network address, and only after a press on Pay. Kannu asks it over https alone, never at a private address, with at most one redirect and 64 kB |
| Kraken and mempool.space, for the price of bitcoin [196] [197] | The device's address and that a money screen is open |
| MobilePay or the payer's wallet | What it learns of any payment made in it. Kannu sends it nothing else than the code |

The app keeps a file of notes of its own beside Marmot's databases: the tries with how far each
came, the answer to "What can you pay with?", and the bills and addresses seen. Its name and form
are not specified yet. It holds no key and goes at a sign-out. No log holds a bill, a sum, an
address or a phone number.

### A wallet inside Kannu

Not part of the common part, and built only if Akira picks it, see
[the open questions](#the-open-questions-on-money). Claude advises against both kinds as a real
wallet:

- **Lightning inside** leaves the money with the person. The first payment received costs at least
  0.49 euros on 5 euros at Phoenix, by its list of 1 percent and 1,000 sat [210] and bitcoin's
  price that day, before mining fees. A phone has to wake up to receive. One wallet on two devices
  can have its channels closed [211].
- **Cashu inside** leaves the money with the keeper of the mint. The project's own FAQ calls such
  wallets custodial [183]. Of the four mints asked on 2026-12-23 two are closing: Coinos [198] and
  Voltz [199]. Coins left alone for about a year can expire, by the terms of Minibits [200]. And
  the coins' rules are being rebuilt [201].

What would be defensible is a small purse on Cashu, as pocket money, with these limits:

- At most 20 euros, Judgement. A coin that would go over it is not taken in.
- One mint, which the person picks. Kannu shows who runs it, its terms and whether its name is in
  the EU's register, calls none safe and has none chosen beforehand.
- Every coin sent is locked to the receiver's key and comes back after 7 days, Judgement.
- One device, and off until it is turned on behind a screen that says: "This is pocket money. The
  mint you pick holds the bitcoin, not you and not Kannu. If it closes, cheats or is hacked,
  everything in here is gone."

It is not built before four things hold: Google Play's rules for wallets in Finland can be met
truthfully [202]; the common part has been used for about a month; a release of the library and at
least one mint use the new kind of coins with both locks; and Finanssivalvonta's free help desk
[203] has been asked whether an app with no mint of its own needs a permit.

### Law and stores for money

Read by Claude on 2026-12-23. No lawyer was asked, and no authority.

- The EU's law on crypto-assets asks a permit of those who hold or move them for clients as a
  business [204]. Its law on payments leaves out technical helpers that never have the money, but
  not those who start a payment for someone [205]. The common part has no key, no money and no
  access to an account, and starts no payment, so on its face it is outside both. That is Claude's
  inference.
- The law on payments is being replaced. Parliament passed the new regulation on 15 December 2026,
  and it is not published yet [206]. It has to be read before anything is built that starts a
  payment.
- Vero counts each payment in bitcoin as a taxable event, with an exception for small sales [207].
  It has no example of splitting a bill.
- Google wants its declaration of financial features from every app, also one with none [208].
  Microsoft can require a company account for an app that starts crypto payments [103]. Apple lets
  a gift of money between people go outside its own payments when all of it reaches the receiver,
  and does not mention paying back a debt [83]. What a reviewer will say is not known.

### The order of building money

1. The core, three times: shared C++ for Linux and Windows, Kotlin and Swift. The events, split
   sums, states, notes, the order before a payment, and unknown ways.
2. Ask, split, Paid another way, It arrived, and Money with its export, on Linux and Windows.
   Useful alone. Waits for the first open question.
3. The MobilePay sheet there, then steps 2 and 3 on Android, iPhone and Mac. Google's declaration
   comes before the release. Waits for the second.
4. Lightning on all five: the address, the prices, the invoice, the QR code and the server's
   "paid". Waits for the third.
5. Sending unasked from a friend's name, kind 4860.
6. A wallet inside, only if the third answer asks for one.

Steps 1 to 3 are the common part.

### The open questions on money

All three are Akira's to settle, and none has an answer as of 2026-12-23. The recommendations are
Claude's. Step 1 waits for none.

1. When someone asks for money in a group, may everyone there see who has paid?
   - a. Yes. Recommended: a split is then one shared tally. All see who is late, for good.
   - b. No, each request goes to a chat of two. There is no shared tally, and a chat of two with
     each friend comes first.
2. May a phone number for MobilePay be written into Kannu?
   - a. Only when its owner turns it on for that chat. Recommended. At the start friends find each
     other in their own contacts. A number once shown stays on the others' devices.
   - b. Never. A friend without the number has to ask for it.
3. Where is the money itself?
   - a. In the friends' own apps. Recommended. Kannu asks, splits and hands over to MobilePay or to
     any Lightning app. It takes two apps for each payment, and Kannu often has to ask whether it
     went.
   - b. The same, and later a small purse on Cashu in Kannu, at most 20 euros, that also pays any
     Lightning address. The mint's keeper can lose it all, no mint was found that is both open and
     in the EU's register [209], and Google Play may refuse it in Finland.
   - c. The same, and later a real Lightning wallet in Kannu. The first payment received is dear,
     it lives on one device, and it is the most work.
   - d. MobilePay and cash only, with nothing of Lightning built, if none of the friends has
     bitcoin. Building then stops after step 3.

### Tests money needs

None with real money, and none over a public network unless Akira asks for it:

- One file of cases that all three cores judge alike: splits for 1 to 50 people add up; the states
  in every order of arrival; two devices that stop each other; 60 seconds that run out and a
  `paying` that lands later; a lost device; a payment that hangs on a replaced bill; two
  replacements; an unknown way; a reader's clock 8 days behind; a number used twice; an event
  before its bill; a sum too small and too large; a member who left.
- A `mobilepay` with another web address, `qr.vipps.no.example`, another path and a script: the way
  is hidden, the bill stays and nothing opens.
- A second device that slept through a payment with the Pay sheet open, a relay that keeps the
  connection open and says nothing, and one that delivers a minute late.
- The app killed after each of the four steps, an invalidated `paying` read on the other device,
  and a notice of missing history.
- A fake address server: another sum, slow, huge, a redirect to a private address, and "paid" for a
  payment never made.
- Prices old, missing and 2 percent apart. The name on 11 and on 12 January 2027.
- Two throwaway accounts over the test relay: ask, split, pay, dispute, arrive, cancel and leave,
  and a third who joins late.
- On real phones, by a person: whether a friend's MobilePay code opens the app with the friend
  chosen, scans from a computer's screen and is the same a week later; which wallet opens when two
  are installed; and what a wallet does with an invoice it has already paid.

Not checked beyond that: whether a wallet's server says "paid" today; what a payment from a Cashu
mint over Lightning costs; the proof in Swift and Kotlin and with a group's relay added to the
account's own list; and what a block in Marmot does to the bills of the person blocked. For
[the status](#several-devices-joining-leaving-and-signing-out) it hides them, so a bill may go too.

## The web version

Akira, 2026-12-14: "yes and kannu should also have a web version", in the answer that allowed the
guests' page of [Guest rooms](#guest-rooms). Nothing of it is built.

What it holds: Kannu itself in a browser for the group's members, with chat, the voice room and
watching a shared screen, beside the native apps and in place of none. It is built on the CachyOS
desktop after the guests' page, which is its first part and is written so that it can grow into it,
and it stands in for a Windows app until one exists, which it does since 2026-12-16. Akira,
2026-12-14: "sure", the answer to "Is the web version Kannu for the group's members in a browser,
built after the guests' page?", put with those parts and with two costs: a second Marmot library,
and a member's key kept in the browser.

What it could stand on, read on 2026-12-14 and not tried:

- `marmot-ts`, a TypeScript implementation of Marmot in the Marmot project's own GitHub
  organisation, under the MIT licence, last pushed on 2026-12-11 [35], with a reference web chat
  built on it, last pushed on 2026-10-28 [36]. MDK's releases, which the native apps take
  MarmotKit and Marmot C from, hold nothing built for a browser [15].
- A browser runs on Windows, where the group plays and for which MDK releases no library, see
  [Open](#open). So a web version would reach Windows before a native app can (Claude,
  2026-12-14).

Not checked: whether an account in `marmot-ts` and one in MDK 0.21.0 can share a group, where a
browser would keep an account's key, and whether a page can share a game's picture as the
native apps share a screen.

## Order of work

Akira, 2026-12-08: "linux and windows are the biggest ones, then android and ios. no need for mac
app but since were building it here too why not for testing purposes".

1. Linux and Windows, the platforms the group uses most. Linux is built first: Akira,
   2026-12-08, "Linux first", when asked which. MDK's releases hold a library built for Linux
   and none for Windows, see [Open](#open).
2. Android and iPhone. Akira has no working Android phone, so Android is tested in an emulator.

The Mac app is for testing: every part is built and tried there first, beside the iPhone app
that shares its code, and nobody needs it for itself. Chat and the voice room were built for Mac
and iPhone under the order of 2026-12-05, which put them first, then Android, then Linux, and
planned no Windows app.

Which machine builds what: Akira, 2026-12-14, on the Mac, "also we should only probably build
kannu ios and mac here and fable since i have max claude at home either way". Claude's reading,
the same day: the Mac builds the Mac and iPhone apps alone, and the Linux app, the guests' page
of [Guest rooms](#guest-rooms) and [the web version](#the-web-version) are built on the CachyOS
desktop at home. What every platform shares, such as a room's events and rules, is still
written into this file first, from either machine. So a part is tried on the Mac first only
where the Apple apps have it.

The Windows app is built and tested on the CachyOS desktop too, in Windows 11 inside a Docker
container: Akira, 2026-12-16, "Windows in a container", the answer to "Which machine should
build and test the Windows app?", whose other options were the Windows PC on an ASUS TUF Z690
board and Windows on a drive of its own in the desktop. The container is dockur/windows, which
downloads Windows from Microsoft, installs it unattended and runs it on QEMU with KVM; it gives
no Windows licence [49]. Visual Studio Community builds in it, free for open-source projects
[50]. The container has no graphics card of its own, so sharing a game's picture is tried on a
Windows PC with one.

Within a platform: chat first, then voice, then screen sharing, then the map, then the status, then
the group's feed, first with text alone, then the common part of
[money between friends](#money-between-friends), and the public feed last. The places of the
status, the two feeds and money are Claude's, 2026-12-23. The status comes before the feed because
it is smaller and brings what the feed needs too: sending with a token, and a row's state. Its
offer from a Focus or Do Not Disturb is a step of its own after it. Money follows the feed because
its payments need the map's proof that a relay answered and the feed's rules on what a row says of
a send. How far it goes waits for [three answers](#the-open-questions-on-money).

[A group's members](#a-groups-members) go in by steps of their own beside these: the list first,
removing someone and leaving a group last. That too is Claude's, 2026-12-23.

The map is built in these steps, Claude's of 2026-12-23. No test opens a window, asks a public
server or uses a real position:

1. Linux: the panel with the people of [the live map](#the-live-map) on OpenStreetMap's pictures,
   which show shops already, by name from zoom 18. It needs the transport for the two relays, the
   store of shares, `resume` and `stopAll` in their places, the fetching of pictures with its store
   and rules, an item that draws them, and the credit. It needs no file of places.
2. Linux: a tap to a card. It needs the program that makes the file and its weekly run, the reader,
   the signature and its two keys, zlib in `kannu_core` for gzip, the marks and the card, and to
   publish the file its repository, see [the first question](#the-maps-open-questions).
3. Linux: search and the three buttons. They need the middle of the map to sort from, the districts
   and the kinds in Finnish, all in the file of step 2, and the rule of the square.
4. Android, with the same parts in Kotlin and MapLibre, and
   [an area saved on the device](#the-map-on-the-device).
5. The iPhone, and beside it the Mac after [its first try](#the-first-try-on-the-mac), both with
   saved areas too.
6. Windows, on the core of steps 1 to 3.
7. The meeting place in the chat, once every app has its map and card.

None of the seven is done as of 2026-12-23. Steps 4 and 5 wait only for the file's format, since
other machines build them. The rest of what [Decisions](#decisions) aims at follows in the lettered
steps of [What else the map can show](#what-else-the-map-can-show). Whether steps 2 and 3 come
before or after [the status](#the-status) is not decided: the order above names the map as one
part.

Sending big files is built after the guest rooms: Akira, 2026-12-10, in another session, "Yes,
after guest rooms", when asked "Should Kannu build big file sending after the guest rooms?". The
guest rooms are built once the Linux app has its voice room, see [Guest rooms](#guest-rooms).

The web version is built after the guests' page, on the CachyOS desktop: Akira, 2026-12-14,
"sure", see [The web version](#the-web-version). Whether it comes before or after big files was
not asked.

The Windows app comes next: Akira, 2026-12-16, on the CachyOS desktop, while the Pi relay was
being made to take guest room events, "also we should probably prioritize making the native
client for windows. cs2 games first then guest access second". So the Windows app is built
before the web version and before big files, and within it what the group uses while it plays
Counter-Strike 2 comes first, chat and the voice room, and a member's side of guest rooms
second: Claude's reading, which Akira confirmed on 2026-12-16 with "Yes, that order", the
answer to "Should Windows come before the web version and big files, with guest rooms after
voice?". Its toolkit is WinUI 3 in C++, see [Decisions](#decisions).
It is built and tested in a container on the CachyOS desktop, as above. Sharing a game's picture
from Windows comes after chat and the voice room: Akira, 2026-12-16, "Yes, after voice", the
answer to "Should sharing a game's picture from Windows wait until chat and voice work?". It
also comes after a member's side of guest rooms: Akira, 2026-12-17, "no that is secondary like
i said", the answer to "Shall I build screen sharing in the Windows app next?", asked once chat
and the voice room were built and tested, then "does linux and windows voice connection work
already?". Claude's reading: what comes next on Windows is a voice room between Linux and
Windows shown to work, then guest rooms, the second part of "cs2 games first then guest access
second", and screen sharing after both.

Linux, Windows and Android are built side by side: Akira, 2026-12-23, on the CachyOS desktop,
"we should continue working on kannu linux and windows version here. probably also android at the
same time. go on. its ok to ask questinos about design but do keep working on whole the time
though". Claude's reading, not put to Akira: this ends the wait of 2026-12-17, "dont build
anything yet. lets wait for the duns", for building the Windows app, where a member's side of
guest rooms comes first and screen sharing second, as above. What still waits for the
association's D-U-N-S number is the Microsoft Store: the account, the name reserved there and the
first submission. Android starts then too, in the order every platform follows, chat first.

Akira, 2026-12-14, on the Mac, in the same answer: "as soon as this mac/ios thing is finished
archive. like i said major development happens on desktop since we dont have duns yet". Claude's
reading, not checked that day and not put to Akira: "we" is Taitoa Kaikille ry, and the D-U-N-S
number is the company number Apple asks an organisation for before it can join the Apple
Developer Program, so the association cannot publish the Mac and iPhone apps yet. They are
signed with Akira's own team, see `src/docs/development.md`, and the work that reaches the group
first is on Linux and in the browser.

The Mac and iPhone apps are built on the Mac beside the other three: Akira, 2026-12-23, on the
Mac, "we should work on the kannu iphone and mac app here now that desktop claud ekeeps working
on linux, windows and android". Claude's reading, not put to Akira: this ends the wait of
2026-12-16, "no we wont do kannu here until we have duns cuz macos is not the target group
really, iphone is", for building the Apple apps, and the second half of those words still
stands, so the iPhone comes before the Mac wherever the two ask for different work. What still
waits for the association's D-U-N-S number is its own Apple Developer account and a release
under its name.

## Round one

A Swift app on Akira's Mac and iPhone XR (iOS 18):

- create a group, invite someone and send text;
- a voice room for the group, encrypted end to end;
- screen sharing from the Mac, watched on the iPhone.

Calls run on the home network in this round, where devices reach each other directly.

Missing after round one: the live map, the Android app, the Windows app, the Linux app, screen
sharing from the iPhone, ringing and notifications for calls, a relay for network pairs that
cannot connect directly, store releases, and what [The voice room](#the-voice-room) and
[Screen sharing](#screen-sharing) list as not built.

## Open

- When the Pi relay replaces `relay.primal.net` in `defaultRelays`, and whether a public relay
  stays beside it. Akira picked the Pi on 2026-12-12, see [The Pi relay](#the-pi-relay), and the
  relay test passed on it alone the same day. As the default, it would refuse a new account until
  its npub is on the member list, and the relay tests would need the list opened for them. On 2026-12-08 `relay.primal.net` took
  events so slowly that the voice room could not link two devices, see
  [What the tests showed](#what-the-tests-showed).
- The web version: whether an account in `marmot-ts` and one in the native apps can share a
  group, where a browser keeps a member's key, and whether it is built before or after big
  files, see [The web version](#the-web-version).
- The name. `kannu.app` belongs to another program named Kannu, a Mac app that shows AI coding
  agents in the MacBook's notch, published by the GitHub organisation YANC-Kannu (the page and
  its download address, read on 2026-12-14) [37]. This Kannu's identifiers `app.kannu.ios`,
  `app.kannu.mac` and `app.kannu` read as that domain turned around. Not checked: whether either
  name is a registered trademark, and whether an app store takes a second app named Kannu. The
  guests' page cannot be served from that domain.
- Which media server pictures and small files go to, in the chat and in [the feed](#the-feed).
  MarmotKit and Marmot C send them as encrypted Blossom attachments, and with no media server named
  a new group is text only [2]. Such a group stays so for good [113], so every group made before
  the choice has to be made again to get pictures. Big files go another way, see
  [Big files](#big-files). Not chosen, and the group's feed starts without it. What each way costs,
  prices and pages read on 2026-12-23:

  | | A server of Kannu's own on the Pi | A server of Kannu's own, rented | The two public ones White Noise uses |
  | --- | --- | --- | --- |
  | Money | No new monthly fee, and the Pi's disk | From 5.49 euros a month before VAT [107], and 6.49 more with 1 TB of storage [108] when its disk is too small | None |
  | How long files stay | As Kannu sets | As Kannu sets | Neither page promises any time [109] [110] |
  | Largest file | As Kannu sets | As Kannu sets | Not stated. Whether they take Kannu's files was not tried |
  | Who can upload | The keys on a list, such as the Pi relay's | The same | Anyone who signs with a Nostr key [109] [110] |
  | Against it | The Pi is meant to become the groups' relay too, and whoever can read its logs could then match each upload with a group by its time and address. It stands on a home connection and Funnel's limits [34], and nothing copies the Pi's data elsewhere yet. A device in the Pi's own Tailscale network may be given the Pi's private address, which Marmot refuses: not tried | A bill, and a machine to keep updated | Others can delete files or close it at any time. blossom.divine.video calls itself a beta, runs on Cloudflare, scans every upload and can ban a file, and its page offers a list of a key's files with no word of a sign-in [109]: not tried |

  For the first two there is blossom-server, under the MIT licence, which can hold uploads to a
  list of keys and delete a file a set time after its upload [111]: read, not run. Space, an
  estimate: ten posts a day with three pictures of 0.6 MB each make 6.6 GB a year, and one video of
  50 MB a day 18 GB a year. blossom.primal.net is no fourth way: its code refuses files of an
  unknown type, as an encrypted one is [112]. A later move is a change by an admin in each group
  and a copy of the files.
- For [the feed](#the-feed): whether files stay on the media server for a year, as its spec has it,
  for good or for a shorter time.
- Whether an iPhone can set and end [a status](#the-offer-from-a-focus) by itself when a Focus
  turns on and off. It takes a test on a real iPhone, with a test build whose Focus filter runs in
  an extension that sends one encrypted event to a relay at each call: 20 times on and off with
  Kannu in the background, 20 with Kannu swiped away, and 20 after a restart with Kannu not opened
  since. All 120 changes have to reach the relay within 60 seconds, Judgement, since friends would
  read a Focus that is over when an end is missing. Until it passes, Kannu only offers.
- For [money between friends](#money-between-friends): who sees who has paid, whether a phone
  number may be written into Kannu, and where the money itself is, see
  [The open questions on money](#the-open-questions-on-money). Not checked: whether Vipps MobilePay
  would let an association's app start a request between two friends.
- Who reads what is reported to Kannu's makers, at which key or mail address, and how soon they
  answer. The stores ask for it before a release, and the public feed cannot open without it, see
  [What the stores ask of a feed](#what-the-stores-ask-of-a-feed).
- For big files: which iroh relay Kannu uses where two devices cannot reach each other
  directly, which could sit beside the Nostr relay Akira may host; Rust in each platform's
  build, for the crate Claude proposes; and the speed on Kannu's own devices, which nobody
  has measured.
- What chose the whole display on 2026-12-10, when the picker closed with it chosen though
  nobody clicked, and why pictures of the whole display then stopped arriving for 42 seconds,
  see [Screen sharing](#screen-sharing). A test the same day ruled out the picker closing by
  itself, Return, Space and a moving pointer, and did not make it happen again. The picker
  keeps offering the display, so the risk of a pick nobody made stays.
- Whether an account publishes its events again to a relay that lost them, such as the Pi's after
  a restore: the Linux app's second start on 2026-12-12 published nothing to an emptied relay in
  63 seconds, see [What the Linux tests showed](#what-the-linux-tests-showed).
- Two messages of one second can show in either order, and the chat list can preview the older
  one, as Marmot orders a chat by whole seconds, see
  [What the Linux tests showed](#what-the-linux-tests-showed). Not checked: whether MarmotKit
  orders the same on the Mac, and which order the chat view should show.
- A group's members, removing one, admins and leaving a single group: specified on 2026-12-23 and
  not built, see [A group's members](#a-groups-members), which names the order and the tests. What
  it says of MDK was read and not run, what a leave answers with no relay reached among it. Not
  checked: whether a chat in Marmot's list `LEFT` opens like any other in the apps.
- Whether the voice room's events should stay in each member's message database, where MarmotKit
  stores a custom event like a message. Every join leaves a join there, and an offer and an answer
  of about 1.3 kB each for every device already in the room. Not checked: how to keep one out or
  remove it.
- Why nothing the iPhone sent in the voice room reached the Mac in the iPhone app's first run
  after it accepted the invitation, on 2026-12-07. It did not happen again in three tries the
  same day, see [What the tests showed](#what-the-tests-showed). Ruled out: the relay, which
  carried the relay tests in the same minutes; the Mac app's receiving side, which showed a chat
  message from a simulator's account sent right after that account accepted an invitation; an
  account new to the group, since one made with the iPhone app's button joined at once and
  linked; and a group that is not the first the Mac app created in a run. Not tested again:
  an account made by a test run that quit the app the moment the account existed, as the
  iPhone's was that time. A guess no log shows: MarmotKit held the iPhone's events back.
  `sendCustomEvent` answers `published`, `acceptedPending` or `completionUnknown`, and Kannu
  takes all three for sent. The debug log now keeps that answer for every event, and each
  group's joins, epoch changes and faults as MarmotKit reports them, so the next time both
  logs are read first.
- What the room does when MarmotKit answers a join, an offer or an answer with
  `acceptedPending` or `completionUnknown`. Today it shows the device in the room as if the
  event went out. On 2026-12-08 every event answered `completionUnknown` arrived, 39 to 43
  seconds after its timestamp and once after 176. Not checked: what `acceptedPending` leads
  to. Also open: whether the 30 seconds of a link should run from the offer's arrival, or be
  longer, so that a slow relay delays a link without failing it.
- Not checked: whether the Mac asks for the local network as the iPhone does.
- How Linux and Windows share code. `kannu_core` uses no Qt, and the Windows app takes it from
  `src/linux/core`: `src/windows/CMakeLists.txt` builds it with Visual Studio's compiler,
  beside the call engine as `kannu_webrtc.dll` and the tests. For that, since 2026-12-16,
  `kannu_core` resolves links with `std::filesystem::canonical` in place of `realpath`, zeroes
  secrets through `wipe`, which is `SecureZeroMemory` on Windows and `explicit_bzero`
  elsewhere, keeps its storage root on Windows in `kannu` under `LOCALAPPDATA`, where it sets
  no mode bits, and takes a guest room's PBKDF2, SHA-256 and AES-GCM from Windows' own CNG in
  `guest_crypto_windows.cpp` and from OpenSSL elsewhere. The engine has no screen capture on
  Windows yet, so there `WebRTCCallEngine` shares nothing by default. After the change the
  Linux tests passed, 173 of 173, and the 13 files a Windows build takes compiled for Windows
  with the clang 23.1.8 of the image `mstorsjo/llvm-mingw:20261215`, syntax only. The guest
  relays' WebSocket is Qt's, in `kannu_models`, so the Windows app brings its own. Windows 11
  Pro 26200 lets only SYSTEM, the Administrators group and the user into `LOCALAPPDATA`, by
  `icacls` in the container on 2026-12-16. On 2026-12-16 MSVC 19.52 of Visual Studio Community
  2026 built the library, the engine and the tests there, and 117 of the 120 tests passed on
  Windows: the two relay tests skip without `KANNU_RELAY_TESTS`, and
  `aRootReachedThroughALinkIsRefused` skips on Windows, see Storage in
  [The Linux build](#the-linux-build). WebRTC leaves starting Winsock to the program, which the
  engine does on Windows since then: before, every offer there carried no candidates and 11 of
  the engine's 14 tests failed. `kannu_webrtc.dll` exports 17 of the 21 functions of
  `kannu_webrtc.h` and nothing else; the other 4 are the desktop portal's, on Linux alone.
- How the Linux app reaches other people, such as a Flatpak, and whether such a package ships
  `libmarmot_c.so` beside the app, as the install in [The Linux build](#the-linux-build) does,
  or links Marmot C's static library of 687 MB instead.
- What `libwebrtc.a` brings into the Linux app's licence. Its `LICENSE.md` lists FFmpeg,
  OpenH264, libvpx, libaom, dav1d, BoringSSL and others, and the FFmpeg part opens with the text
  of the GPL version 2. Since 2026-12-23 the app links nothing of FFmpeg or OpenH264. Not
  checked: the licences of the parts it does link, and what follows for a store release.
- The Windows app. Its toolkit is WinUI 3 in C++, see [Decisions](#decisions), and it is built
  and tested in a container on the CachyOS desktop, see [Order of work](#order-of-work). On
  rootless Docker the container gives Windows user-mode networking through passt, which for
  Windows forwards only port 3389, so SSH into it needs `USER_PORTS=22` (dockur 6.06's
  `/run/network.sh`, read on 2026-12-16). For the voice room the container gives Windows a
  sound card through dockur's `ARGUMENTS`, QEMU's `ich9-intel-hda` with an `hda-micro` codec on
  `-audiodev none`, whose microphone records silence, and Windows' time zone is UTC, which the
  test of 2026-12-17 below explains. MDK's releases
  0.21.0 to 0.23.0-rc.1 hold nothing built for Windows: MarmotKit is for Swift and Kotlin, and
  Marmot C is one archive for Linux on x86_64, with `libmarmot_c.so`, `libmarmot_c.a` and
  `marmot.h` (read on 2026-12-08) [15]. Marmot C is a C interface over the same runtime as
  MarmotKit, by its guide [3]. It has every call Kannu makes, see
  [Marmot C against MarmotKit](#marmot-c-against-marmotkit). The group plays Counter-Strike 2 on
  Windows (Akira, 2026-12-08), so sharing a game's picture from there is a use to design for:
  30 pictures a second and 1920 pixels are Claude's guess for a Mac's desktop, not for a game.

  Marmot C builds for Windows from MDK's source, as found on the CachyOS desktop on 2026-12-16:
  - MDK is written for Windows too. On Windows Marmot keeps account keys in its Credential
    Manager, through `windows-native-keyring-store` [21] [41]. "Windows filesystem contracts", a
    job that every full run of MDK's CI requires, runs the tests of its storage, account and
    audit crates on Windows [42]. Marmot C's own build scripts name no Windows target.
  - Built at the tag `marmotc-v0.21.0` for the Rust target `x86_64-pc-windows-gnullvm`, in the
    image `mstorsjo/llvm-mingw:20261215`, with the Rust 1.97.1 and the Odin compiler dev-2026-10
    that MDK pins [43], by MDK's release command, `cargo rustc --release --locked -p marmot-c
    --lib --crate-type cdylib,staticlib,lib`. Odin builds Marmot's Markdown parser and refuses
    to target Windows without `-windows-sdk-root`, yet its object build reads nothing there, so
    an empty folder in `ODIN_WINDOWS_SDK_ROOT` does [44]. The build took 12 minutes 26 seconds
    and made `marmot_c.dll` of 102 MB and `libmarmot_c.a` of 639 MB. The DLL exports the same
    718 functions as `libmarmot_c.so` of the Linux release. It imports Windows' own libraries,
    the Universal C Runtime and llvm-mingw's `libunwind.dll`, which ships beside it.
  - MDK's C smoke test, `crates/marmot-c/examples/smoke.c`, passed against the DLL and against
    the static library, under Wine 11.23 on the desktop with no display: 108 checks each. Its
    one relay step reached no relay at `relay.example.org`, as the test allows.
  - `src/windows/build-marmot-c.sh` makes that build in Docker, takes `marmot.h` from the
    Linux release, and writes an import library for Visual Studio's linker with llvm-mingw's
    `llvm-dlltool`, from the functions the DLL exports.
  - On Windows itself Visual Studio's linker takes that import library, and the library's tests,
    built with Microsoft's compiler, ran Marmot C in Windows 11 Pro 26200 in the container on
    2026-12-16. Not checked: a build for the target `x86_64-pc-windows-msvc`, which needs
    Microsoft's C runtime and SDK.

  LiveKit's WebRTC of the Linux app's release has a Windows build, `webrtc-win-x64-release.zip`
  of 114 MB [16], made with Visual Studio 2022 and `is_clang=true` [45]. Its `webrtc.lib` of
  89 MB is built for Microsoft's ABI and C++ library with the static C runtime: it names
  `libcmt.lib` and `libcpmt.lib` and records `RuntimeLibrary=MT_StaticRelease`. So the call
  engine on Windows is built with Microsoft's compiler or clang-cl, and a MinGW compiler cannot
  link it. As on Linux it can stay sealed in a library of its own behind the C functions of
  `kannu_webrtc.h`, which frees the strings it hands out itself, so the app around it may use
  another C runtime. `webrtc.lib` defines what `call_engine.cc` calls, such as
  `CreatePeerConnectionFactory`, `CreateAudioDeviceModule` and libvpx's VP8. It has
  Windows' window and screen capture through Windows.Graphics.Capture and DXGI, as
  `WgcCapturerWin` and `ScreenCapturerWinDirectx`, which would take the place of the Linux
  app's desktop portal. The engine compiles against it with MSVC 19.52, and its tests link
  engines over loopback on Windows, on 2026-12-16. libsecp256k1 0.7.1 documents a build with
  Visual Studio 2022 [46], and builds with Visual Studio 2026 too.

  How the app itself is built, Claude's choice of 2026-12-16, not put to Akira:
  - The app is an MSBuild project in `src/windows/app/`, made from Visual Studio 2026's C++
    template for a WinUI 3 app with one project, since only MSBuild runs WinUI's XAML compiler.
    It links `kannu_core` and the view models from the CMake build, which writes their paths
    into `kannu-app.props` for the project to import, and the build puts `marmot_c.dll`,
    `libunwind.dll`, `kannu_webrtc.dll` and the Visual C++ runtime that CMake's
    `InstallRequiredSystemLibraries` finds beside `Kannu.exe`. It is self-contained, so no
    Windows App Runtime is installed for it: the build's folder runs as it is, unpackaged, and
    the same app packed as MSIX, below, runs from its package. Its packages are pinned in
    `packages.config`, as the template does: of nuget.org's latest releases on 2026-12-16, the
    Windows App SDK 2.7.2, C++/WinRT 3.1.261203.4, the Windows SDK build tools 10.0.28000.3231
    and the Windows Implementation Library 1.0.260126.7. The SDK's package
    `Microsoft.WindowsAppSDK` pulls in its AI, ML, search and widget parts too, so the project
    takes WinUI's package alone with the ones its package names, Base, Foundation,
    InteractiveExperiences and WebView2 1.0.3719.77, and the SDK's Runtime package, by their
    `.nuspec` files read in the container on 2026-12-17.
  - The view models are plain C++ in `src/windows/models/`, one per screen over `ChatService`,
    as `kannu_models` holds them in Qt on Linux. CMake builds them with GoogleTest tests against
    `FakeChatService`, which open no window.
  - The views are built in C++ over the view models, one class per screen, and hold no rule:
    they show the models' values and call into them, as the QML views do on Linux. Claude's
    choice of 2026-12-17: no view is a XAML page, so `App.xaml`, which loads WinUI's styles and
    holds Kannu's own, is the one file the XAML compiler reads and no type of the app needs an IDL
    file. A list of
    chats or messages fills each row it shows from the model's rows, and follows which rows the
    model appended, changed or, past the newest 200 messages, dropped. Every text a person reads is
    in the views and in `texts.cpp`, which turns the models' typed values into words, with the
    wording of the Linux app's `Texts.qml`.
  - When a message counts as read, Claude's choice of 2026-12-23: once the end of the chat was on
    screen. [The chat](#the-chat) has the rule for every app, which goes further than Windows does
    so far: it marks more rows than the newest, and asks that the app is in front. The view gives `ConversationModel::see` two facts, the chat's
    last row when its end is on screen and whether the window is shown, and the model marks the
    newest message. The window is not shown while it is minimised, the screen is off or Windows is
    locked. One that lies behind another program's window counts as shown. The list stays at its end
    as messages come, also when one is taller than the window, until the person scrolls up. Then it
    stays where they read, until they scroll back or send one from here, also while the oldest of
    the 200 messages go. Once none of the rows it showed is left, it stands at the first one, never
    at the end. The model's part has tests, and most of the view's was tried in the container on
    2026-12-23.
  - The icon is the Mac app's: `tools/make-icon.cpp` packs five of its pictures, 16 to 256
    pixels, into `kannu.ico` during the CMake build, and `Kannu.exe` carries it as its first
    icon resource, which Explorer and the window's title bar show.
  - Built on 2026-12-16 as `kannu_win_models`: `SessionModel`, `SignInModel`, `ChatListModel`,
    `ConversationModel`, `NewGroupModel` and `InviteModel`, with the rules of their Linux
    namesakes, and on 2026-12-17 `VoiceRoomModel`, below. Each gives typed values and a `changed`
    signal, never sentences. Its work runs through a `Dispatcher`, which hands each call to
    `ChatService` off the app's thread and brings the answer back to it, and drops the answer
    when the screen's model is gone by then; the app is to make one on WinUI's
    `DispatcherQueue`, and the tests make one that keeps the answers until the test runs them.
    A list of rows reports which rows it appended or changed, so a list on screen keeps its
    place when a message arrives. 29 tests, ported from the Linux model tests, passed on
    Windows in the container with the library's, 146 of 149 run and 3 skipped, and on Linux
    with AddressSanitizer and UndefinedBehaviorSanitizer.
  - Built on 2026-12-17 as `Kannu.exe`: the window and chat's views, the welcome screen, the
    sign-in with a key, the list of chats and invitations, a conversation, and the dialogs for a
    new group, an invitation and the account's key, over the models above. It compiled at
    warning level 4 with no warning in the container, and the 149 tests ran there again, 146
    passed and 3 skipped.
  - Built on 2026-12-17 for the voice room: `VoiceRoomModel` in `kannu_win_models`, which runs
    the library's `VoiceRoom` for the signed-in account, as `VoiceRoomModel` runs it on Linux,
    and in `Kannu.exe` the room's bar in a group's chat, with join, who is here with each
    device's link and who was seen in a room the device is not in, and below the chat list,
    while the device is in a room, its name, the microphone and leave, as `VoiceRoomBar.qml`
    and `VoiceRoomControls.qml` show them. The app makes `WebRTCCallEngine` with its default
    options, so a join opens the default microphone and speakers and tells the STUN servers of
    `Configuration::defaultStunServers()` the machine's address. 4 tests, 3 of the room's
    model ported from Linux and one that an account gets a voice room only with an engine,
    passed on Linux with AddressSanitizer and UndefinedBehaviorSanitizer and in the container,
    where 150 of the 153 tests ran and 3 were skipped, and the app compiled at warning level 4
    with no warning. Not checked: a real microphone and speakers on Windows, since no test
    opens them. A member's side of guest rooms is built since 2026-12-23, see
    [Guest rooms on Windows](#guest-rooms-on-windows). Not built on Windows: sharing a screen or
    watching one, see [Order of work](#order-of-work).
  - First started on 2026-12-17, at Akira's "Yes, start it", in the container, on the desktop
    of its signed-in user: the window showed the welcome screen, with the app's icon in its
    title bar and on the taskbar, and the app made `%LOCALAPPDATA%\kannu\marmot`, ran a
    minute at 79 MB and left no fault in Windows' Application log.
  - Tried with a group on 2026-12-17, at Akira's "Yes, test it", the answer to "Shall I test
    chat and the voice room in the VM with throwaway keys on the public relays?". The app in
    the container made a key, and a throwaway account on the CachyOS desktop, in a program with
    no window that ran `KannuClient`, `VoiceRoom` and `WebRTCCallEngine` with the silent device
    and no STUN server, invited it to a group over `relay.primal.net`. UI Automation drove the
    app from a task on Windows' desktop, and QEMU's monitor took its pictures. The invitation
    showed, Accept opened the group, a message from the app reached the desktop and showed
    Sent, and the desktop's answer showed under its sender's name. Before a join the room's bar
    showed "In the room:" with the desktop's account. Both sides reported the link connected
    within 4 seconds of Join, though Windows sat behind two address translations, QEMU's
    user-mode networking inside rootless Docker, and neither side asked a STUN server: a rule
    of Windows' firewall kept `Kannu.exe` from ports 3478, 5349 and 19302. The packets of the
    silent microphone reached the desktop at 50 a second. Mute stopped them and turned the
    button red, Unmute started them again, and Leave emptied the desktop's room. Not checked:
    sound arriving in Windows, which the app does not count, and a real microphone and
    speakers.
  - Found by that test: Windows in the container ran 8 hours ahead, since its setup chose
    Pacific time and read QEMU's clock, which runs on UTC, as local time. The relays refused the
    first account's events, Marmot reported its publication as retried, then deferred, for
    `transport`, and the app went on saying it was publishing, still a minute after a restart
    once the clock was right. With Windows on UTC the library's relay test of chat, the voice
    room and a shared screen passed there in 12.5 seconds, the first relay test run on Windows,
    and a new key in the app was published within 8 seconds. Each row of the app's lists gave
    UI Automation, and so a screen reader, the group's or the message's id as its name, and
    neither list had a name. Since 2026-12-17 a row is named by the texts it shows, in order,
    and a list by the heading above it: in that group's history UI Automation read "Kannu
    Windows test, 11:53 AM, Stellar Kingfisher: Hei Windows 0987ede8" for the chat, "Hello
    from Kannu on Windows, 11:53 AM, Sent" for the app's message and "Stellar Kingfisher, Hei
    Windows 0987ede8, 11:53 AM" for the answer, and "Chats" and "Kannu Windows test" for the
    two lists. Not checked: Narrator itself, and moving through the app with the keyboard
    alone.
  - Voice between Linux and Windows both ways, on 2026-12-17, at Akira's "does linux and windows
    voice connection work already?": the app counts no sound that arrives, so a windowless
    program in the container, built beside the tests, made a throwaway account and accepted the
    invitation of the CachyOS desktop's, both running `VoiceRoom` and `WebRTCCallEngine` with
    the silent device and no STUN server over the default relays. Both offered at once, the
    offer of the lower device stood, and the link connected a second after the joins. In 60
    seconds 3008 packets reached Linux and 2998 reached Windows, 50 a second each way. Windows
    logged "failed while negotiating: WebRTC failed" for its own offer, which the room had
    closed while the engine still made it; nothing failed. Not checked: real microphones and
    speakers, the Linux app's views in such a call, and two devices on different networks,
    since both ran on the CachyOS desktop.
  - What the app's folder needs from outside it, on 2026-12-17, at Akira's "so can windows
    users now run kannu?": of the DLLs that its 34 programs and libraries import, `dumpbin
    /dependents` found every one but three in the folder or among Windows' own in System32.
    The three were the Visual C++ runtime's, which Kannu.exe alone imports and which were in
    System32 only because Visual Studio had installed them. The build now copies the runtime
    into the folder, 8 files, and a Kannu.exe started from it loaded `VCRUNTIME140.dll`,
    `VCRUNTIME140_1.dll` and `MSVCP140.dll` from the folder. Not checked: a start on a Windows
    that never had the runtime installed.
  - How the app reaches the group's Windows players: the Microsoft Store, as an MSIX package,
    under a free Company account of Taitoa Kaikille ry. Akira, 2026-12-17: "Store, as
    association", the answer to "Which route should the Windows installer take?", asked after
    "why not just exe? installer would be good. is it signed so people dont get virus reports
    from windows and or their browser". `Kannu.exe` cannot travel alone, since it loads 41
    other files from its folder. A download nobody signed gets SmartScreen's "Windows protected
    your PC" until it builds a reputation, which "can take several weeks and hundreds of clean
    installs" [58], and Chrome and Edge may warn about an uncommon download [59][60]. The Store
    signs an MSIX package itself after certification, free, and Windows then shows no warning
    [61]. A Company account is free and covers non-profits, verified with a D-U-N-S number or
    the organisation's documents, which may take a manual review of 2 to 5 business days [62].
    The routes left aside, as read on 2026-12-17: the Store under Akira's own Individual
    account, verified with Akira's ID and a selfie [62]; an unsigned installer on a GitHub
    release; and Azure Artifact Signing, about $9.99 a month, open to organisations in the EU
    but not to individuals outside the USA and Canada, with warnings until the app builds a
    reputation [61]. Defender found no threat in the app's folder that day, with signatures
    1.467.39.0.
  - Before the Store, a test version. Akira, 2026-12-23: "also can we make a testable version like
    simple exe on windows before we launch it to windows store withduns from taitoakaikille", and
    of 2026-12-17 "why not just exe? installer would be good", above. Claude's
    reading: one file, `Kannu-test-setup-<date>-<commit>.exe`, that a member of the group downloads
    and double-clicks. It installs the app's folder for that Windows user alone, with no
    administrator's question, puts Kannu in the Start menu and under Windows' installed apps,
    where it is removed, and starts it. A removal leaves the account's data where it is and says
    so. The file holds the licence texts of everything in it and is made from a build with no
    H.264, see [Video format and quality](#video-format-and-quality). Nobody signs it, so
    SmartScreen warns, as above, and the person picks "Run anyway"; a PC with Smart App Control
    on [blocks an unknown, unsigned program](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/overview).
    The Store's app is to take over the account the test version made: on 2026-12-17 the packaged
    app used the one in `%LOCALAPPDATA%\kannu`. Akira is asked before the file is given out.
  - The test version's installer, built on 2026-12-23 in `src/windows/installer/`, and Claude's
    choices in it. NSIS 3.11 makes it on Linux in a container. NSIS and the bzip2 compression used
    are under the zlib and bzip2 licences; its better LZMA module is under the Common Public License
    and is left unused. The file is 59 MB and puts 157 MB in `%LOCALAPPDATA%\Programs\Kannu\app`.
    An update is unpacked beside that folder and takes its place by two renames, so one that is cut
    short, or finds the disk full, leaves the Kannu that was there. The next setup or removal takes
    away what it left. A setup refuses an ARM processor, a Windows before 10 version 1809, a second
    setup at the same time, and a Kannu that is newer than its own. One that finds
    Kannu open, and a removal too, asks and then closes its window as the close button does, so a
    room is left, and waits 30 seconds for it; on Cancel nothing changes, and nothing ends Kannu by
    force. A removal that finds a file open in another program names the file, and keeps Kannu's
    entry in Windows' settings when the person gives up. Its page says that the account, its key and
    the messages stay, and that signing out first deletes them. The folder `licences`
    in it holds the texts of Kannu, MDK and the 360 Rust packages in `marmot_c.dll`, SQLCipher and
    OpenSSL among them, Rust's standard library, Odin, mingw-w64, LLVM's libunwind, WebRTC,
    libsecp256k1, C++/WinRT, the Windows Implementation Library, WebView2, the Windows App SDK and
    the Visual C++ runtime. The last two are not free software: Microsoft lets an app hand on the
    files its build puts beside it, and asks that whoever gets them agrees to terms that protect
    them as much. So the installer's first page holds those terms, and its button says Agree.
    Kannu's own licence has a permission for these two and WebView2 since 2026-12-23, in
    `LICENSE-WINDOWS-EXCEPTION`. The AGPL asks whoever passes a program on to offer the source of
    all of it but its System Libraries, and the Free Software Foundation
    [counts Microsoft's runtime as one](https://www.gnu.org/licenses/gpl-faq.html#WindowsRuntimeAndGPL)
    only while its DLLs do not come with the program. That condition is the foundation's reading:
    version 3's own definition of the term does not hold it. The copyright holder
    [is not bound](https://www.gnu.org/licenses/gpl-faq.html#DeveloperViolate) and may give the file
    out all the same; a person who passes it on is. Kannu's source, and a build without Microsoft's
    libraries, anyone could pass on before too. Taitoa Kaikille ry, which the installer and the
    Store name as the publisher, is not the copyright holder, so it needs the permission as anyone
    else does.
  - What an installer is made of: `collect.ps1` lists each source of the build with the name git has
    for its content, and `build-installer.sh` makes an installer to give out only when a commit on
    the public main branch holds the same sources, since the AGPL asks for the source of that very
    program. The file's name and its first page name that commit. With `--trial` it takes any
    build, for a test on one's own machine, and the first page says that it is a trial and not to be
    given to anyone.
  - That installer tried on 2026-12-23 on Linux, under Wine 11 on a screen nobody sees, in 19 runs,
    most of them with small files in place of the app's: a first install, an update and one to an
    older version, a second setup at the same time, Kannu open, one that takes 12 seconds to leave,
    a file locked, too little space, the disk full half way, a setup ended half way, on a first
    install and on an update, and Kannu's folder as a link to another drive. Then with the real
    files: the first page with its new text, each file as it was packed, the licence for Microsoft's
    libraries among them, and a removal that left nothing of the program.
  - The same installer in the container that day, a trial one with the Release build in it: the
    first page showed its whole text, 269 files with 157 MB came with the program and the licence as
    they were packed, it installed over itself, and a removal left nothing of the program. The Kannu
    it installed was never started, since it talks to public relays.
  - The installer's first design, which wrote over the program's folder, tried on 2026-12-23 in the
    container, with a build kept off the public relays: marked as downloaded, it got SmartScreen's
    "Windows protected your PC" with an unknown publisher, and started from More info, then Run
    anyway. No administrator's question came. Kannu started from the last page with the account that
    was there, and stood in the Start menu and under Installed apps. An update over an open Kannu
    asked, closed it and went through. A removal left the account's data and a file a person had put
    in the folder. A build for a test relay, installed the same way, sent a message and joined a
    voice room with a partner. That was with H.264 still in the engine. The installer made of the
    engine without it was then marked, installed, started, installed again over an open Kannu and
    removed the same way. Not checked, of either design: a Windows account that is no administrator,
    Smart App Control turned on, a download through a browser, Windows 10, and a screen scaled above
    100 percent.
  - Built on 2026-12-17: with `-p:KannuPackage=true` the project builds the same app as an MSIX
    package in `src/windows/build/package`, from `Package.appxmanifest`, unsigned, since the
    Store signs it. Identity's Name and Publisher, `Kannu` and `CN=Kannu`, stand in for the ones
    Partner Center gives once the association's account reserves the name. The manifest asks
    for the microphone and for `runFullTrust`, the restricted capability a desktop app runs
    with in a package. Its logos are the Mac icon's 512-pixel picture, which
    `tools/scale-picture.cpp` scales with the Windows Imaging Component during the CMake build,
    and the sizes the taskbar and the Start menu take are unplated. The package was 65 MB, and
    261 files, 172 MB, once installed. In the container it was signed
    with a certificate of its own for `CN=Kannu`, which Windows was told to trust, installed in
    the desktop's session, since `Add-AppxPackage` over SSH was refused with access denied, and
    started through its app id, as the Start menu starts it: the window showed the test
    account's chats, the logo stood on the taskbar and the Application log held no fault. The
    Windows App Certification Kit 10.0.26100.9457 passed it overall. Its two failed tests are
    optional ones, on WinUI's own files and on names it found in the libraries: General
    metadata correctness, for two of WinUI's types that share a GUID with Windows' own, and
    Blocked executables, for `CreateProcessW` in the Windows App Runtime and the strings "DNX"
    in `kannu_webrtc.dll` and "reg" in `libunwind.dll`. The packaged app used the account in
    `%LOCALAPPDATA%\kannu`, which the unpackaged app had made before the install. Not checked:
    where it keeps its data on a Windows with no such folder, where a packaged app's new files
    in AppData go to its package's own folder, and whether the Store's certification accepts
    it.
  - Open: the association's account in Partner Center, which waits for its entry in the
    register and its D-U-N-S number, the name reserved there, and the first submission. Until
    then a Windows player builds the app as above, or gets the test version once Akira says so.
- Which relay serves network pairs that cannot connect directly, such as a phone on mobile data
  [4], and how a group names it. Not checked: whether Akira's iPhone on mobile data reaches the
  Mac directly.
- Not checked on a device: screen capture on the Mac feeding a WebRTC video track. The code is
  written, see [Screen sharing](#screen-sharing).
- Four questions on what the map shows, and the yes to the repository for the file of places, see
  [The map's open questions](#the-maps-open-questions).
- How Linux and Windows draw a map that is saved on the device, see
  [The map on the device](#the-map-on-the-device).
- Whether MapLibre holds on the Mac, see [The first try on the Mac](#the-first-try-on-the-mac), and
  where the framework built without the three flags lies.

## Background

- Encrypted Discord-style communities already run on Nostr: Soapbox's Armada on the Concord
  protocol, with LiveKit voice encrypted on each device [8]. Kannu does not compete there.
  Armada also makes peer-to-peer calls over iroh, a library for direct links with public
  fallback relays [8] [7]. For Kannu it is a candidate for the fallback relay, not the call
  engine: it carries data only.
- MLS suits small groups: every join or leave is a change all members process. The Marmot spec
  sets no member limit, and one invite fits about 1,900 members [9].
- Discord's own calls work the same way as Kannu's: keys from the group, audio encrypted on each
  device, a server that forwards what it cannot read [10].

## Sources

1. https://github.com/marmot-protocol/mdk
2. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-uniffi/README.md
3. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-c/README.md
4. https://webrtc.org/getting-started/turn-server
5. https://github.com/livekit/webrtc-xcframework
6. https://github.com/webrtc-sdk/android
7. https://github.com/n0-computer/iroh
8. https://github.com/soapbox-pub/armada/blob/main/README.md
9. https://github.com/marmot-protocol/marmot/blob/master/transports/nostr.md#nip-44-and-event-size
10. https://discord.com/blog/meet-dave-e2ee-for-audio-video
11. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-uniffi/DISTRIBUTION.md
12. https://github.com/stasel/WebRTC
13. https://developers.cloudflare.com/realtime/turn/
14. https://github.com/nostr-protocol/nips/blob/master/README.md#event-kinds
15. https://github.com/marmot-protocol/mdk/releases
16. https://github.com/livekit/rust-sdks/releases/tag/webrtc-a6e4448
17. https://github.com/livekit/rust-sdks/blob/webrtc-a6e4448/webrtc-sys/libwebrtc/.gclient
18. https://github.com/webrtc-sdk/webrtc-build/blob/53945b3410b403cdcd1a96cd691102932d94fae6/VERSION
19. https://github.com/webrtc-sdk/webrtc/compare/a6e44487fb...45da21b2e48019b9b7c4ef158e73aad7cfb7793e
20. https://github.com/livekit/rust-sdks/blob/webrtc-a6e4448/webrtc-sys/libwebrtc/build_linux.sh
21. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/Cargo.toml
22. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-app/src/sqlcipher.rs
23. https://github.com/scsibug/nostr-rs-relay
24. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/transport-nostr/src/safety.rs
25. https://invent.kde.org/plasma/plasma-integration/-/blob/v6.8.4/qt6/src/platformtheme/kdeplatformtheme.cpp
26. https://github.com/n0-computer/iroh
27. https://github.com/n0-computer/sendme
28. https://github.com/n0-computer/iroh-ffi
29. https://docs.iroh.computer/concepts/relays
30. https://groups.google.com/g/discuss-webrtc/c/NCZLRRMmb1s/m/3W7D36n0AwAJ
31. https://www.jeffgeerling.com/blog/2023/my-own-magic-wormhole-relay-zippier-transfers/
32. https://primal.net/terms
33. https://github.com/marmot-protocol/marmot/blob/5befe84/transports/nostr.md
34. https://tailscale.com/kb/1223/funnel
35. https://github.com/marmot-protocol/marmot-ts
36. https://github.com/marmot-protocol/marmots-web-chat
37. https://kannu.app
38. https://steamcommunity.com/sharedfiles/filedetails/?id=2492386178
39. https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site
40. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
41. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/src/keyring.rs
42. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/.github/workflows/ci.yml#L2048-L2116
43. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/scripts/install-odin.sh
44. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-markdown/build.rs
45. https://github.com/livekit/rust-sdks/blob/webrtc-a6e4448/webrtc-sys/libwebrtc/build_windows.cmd
46. https://github.com/bitcoin-core/secp256k1/blob/v0.7.1/README.md#building-on-windows
47. https://github.com/microsoft/WindowsAppSDK/releases/tag/v2.7.2
48. https://github.com/microsoft/cppwinrt/releases/tag/3.1.261204.4
49. https://github.com/dockur/windows/blob/v6.06/readme.md
50. https://visualstudio.microsoft.com/vs/community/
51. https://github.com/nostr-protocol/nips/blob/master/01.md
52. https://developers.cloudflare.com/realtime/turn/faq/
53. https://docs.github.com/en/pages/getting-started-with-github-pages/what-is-github-pages
54. https://www.rfc-editor.org/rfc/rfc8445
55. https://webrtc.googlesource.com/src/+/refs/branch-heads/7871/p2p/base/p2p_constants.h
56. https://webrtc.googlesource.com/src/+/refs/branch-heads/7871/p2p/base/stun_port.h
57. https://github.com/gortc/gortcd
58. https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation
59. https://support.google.com/chrome/answer/6261569?hl=en
60. https://support.microsoft.com/en-us/microsoft-edge/how-can-smartscreen-help-protect-me-in-microsoft-edge-1c9a874a-6826-be5e-45b1-67fa445a74c8
61. https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options
62. https://learn.microsoft.com/en-us/windows/apps/publish/partner-center/open-a-developer-account
63. https://github.com/schollz/croc/security/advisories
64. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/transport-nostr-peeler/src/event.rs
65. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/traits/src/peeler.rs
66. https://github.com/nostr-protocol/nips/blob/master/40.md
67. https://github.com/zululima/mismeet
68. https://developer.apple.com/documentation/corelocation/requesting-authorization-to-use-location-services
69. https://developer.apple.com/documentation/corelocation/cllocationmanager/startmonitoringsignificantlocationchanges()
70. https://developer.apple.com/documentation/corelocation/monitoring-the-user-s-proximity-to-geographic-regions
71. https://developer.apple.com/documentation/corelocation/handling-location-updates-in-the-background
72. https://developer.apple.com/library/archive/documentation/UserExperience/Conceptual/LocationAwarenessPG/RegionMonitoring/RegionMonitoring.html
73. https://developer.apple.com/documentation/corelocation/cllocationmanager/accuracyauthorization
74. https://developer.apple.com/documentation/backgroundtasks/bgapprefreshtask
75. https://developer.apple.com/documentation/corelocation/clbackgroundactivitysession-3mzv3
76. https://developer.android.com/develop/sensors-and-location/location/permissions
77. https://developer.android.com/develop/background-work/services/fgs/restrictions-bg-start
78. https://developer.android.com/training/monitoring-device-state/doze-standby
79. https://developer.apple.com/documentation/mapkit/map
80. https://github.com/maplibre/maplibre-native/releases/tag/android-v13.8.1
81. https://openfreemap.org/
82. https://operations.osmfoundation.org/policies/tiles/
83. https://developer.apple.com/app-store/review/guidelines/
84. https://support.google.com/googleplay/android-developer/answer/13392821
85. https://developer.apple.com/library/archive/documentation/UserExperience/Conceptual/LocationAwarenessPG/CoreLocation/CoreLocation.html
86. https://developer.apple.com/documentation/uikit/uiapplication/backgroundrefreshstatus
87. https://developer.android.com/develop/ui/views/notifications/notification-permission
88. https://developer.android.com/develop/background-work/services/fgs/handle-user-stopping
89. https://developer.android.com/reference/android/app/ApplicationExitInfo
90. https://github.com/osmdroid/osmdroid
91. https://support.google.com/googleplay/android-developer/answer/16909972
92. https://github.com/hoytech/strfry/blob/1.1.3/strfry.conf
93. https://github.com/maplibre/maplibre-native/releases/tag/ios-v7.1.0
94. https://github.com/maplibre/maplibre-native/releases/tag/macos-v7.0.0
95. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/22.md
96. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/docs/marmot-architecture/overview/thread-messages.md
97. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-uniffi/LOCAL-SENDS.md
98. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/25.md
99. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/docs/marmot-architecture/overview/content-moderation.md
100. https://github.com/evanw/thumbhash
101. https://support.google.com/googleplay/android-developer/answer/9876937
102. https://support.google.com/googleplay/android-developer/answer/14747720
103. https://learn.microsoft.com/en-us/windows/apps/publish/store-policies
104. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/10.md
105. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/92.md
106. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/09.md
107. https://www.hetzner.com/cloud/
108. https://www.hetzner.com/storage/object-storage/
109. https://blossom.divine.video
110. https://blossom.ditto.pub
111. https://github.com/hzrd149/blossom-server/blob/15077dd9ef87b22ed88cccfa2497346d73d8e33e/README.md
112. https://github.com/PrimalHQ/primal-server/blob/24373e53dee48a6bcd96f3640951ceb88afe2dde/jobs/lib_media/blossom.ml
113. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-app/src/groups.rs
114. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-app/src/client/mod.rs
115. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/51.md
116. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/38.md
117. https://developer.apple.com/documentation/uikit/extending-your-app-s-background-execution-time
118. https://developer.android.com/reference/android/app/NotificationManager
119. https://docs.flatpak.org/en/latest/basic-concepts.html
120. https://developer.apple.com/documentation/appintents/setfocusfilterintent/current
121. https://developer.apple.com/documentation/appintents/defining-your-app-s-focus-filter
122. https://developer.apple.com/documentation/usernotifications/handling-communication-notifications-and-focus-status-updates
123. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/storage-sqlite/src/app/account_projection.rs
124. https://github.com/maplibre/maplibre-native-qt
125. https://github.com/maplibre/maplibre-native/blob/main/docs/mdbook/src/platforms/README.md
126. https://www.apple.com/ios/feature-availability/
127. https://discuss.zetetic.net/t/important-advisory-sqlcipher-with-xcode-8-and-new-sdks/1688
128. https://github.com/hyperknot/openfreemap-styles
129. https://osmfoundation.org/wiki/Licence/Attribution_Guidelines
130. https://github.com/maplibre/maplibre-native/blob/macos-v7.0.0/docs/mdbook/src/platforms/macos/README.md
131. https://github.com/maplibre/maplibre-native/blob/macos-v7.0.0/platform/default/BUILD.bazel
132. https://github.com/maplibre/maplibre-native/issues/4088
133. https://developer.apple.com/documentation/mapkit/mktileoverlay
134. https://github.com/openstreetmap-carto/openstreetmap-carto
135. https://download.geofabrik.de/europe/finland.html
136. https://crates.io/crates/osmpbf
137. https://crates.io/crates/opening-hours
138. https://github.com/openstreetmap/id-tagging-schema
139. https://github.com/bitcoin/bips/blob/master/bip-0340.mediawiki
140. https://opendatacommons.org/licenses/odbl/1-0/
141. https://www.gnu.org/licenses/license-list.html#ODbl
142. https://operations.osmfoundation.org/policies/nominatim/
143. https://tiles.openfreemap.org/planet
144. https://www.rfc-editor.org/rfc/rfc5870
145. https://openfreemap.org/privacy/
146. https://osmfoundation.org/wiki/Privacy_Policy
147. https://github.com/openstreetmap/tilelog
148. https://github.com/maplibre/maplibre-native/blob/ios-v7.1.0/platform/darwin/core/http_file_source.mm
149. https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement
150. https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases
151. https://codeberg.org/comaps/comaps/src/branch/main/docs/DEPLOY_OWN_MAP_SERVER.md
152. https://codeberg.org/comaps/comaps/src/branch/main/data/countries.txt
153. https://github.com/maplibre/maplibre-native/blob/android-v13.8.1/platform/android/MapLibreAndroid/src/main/java/org/maplibre/android/offline/OfflineManager.kt
154. https://operations.osmfoundation.org/policies/api/
155. https://wiki.openstreetmap.org/wiki/Overpass_API
156. https://dev.overpass-api.de/overpass-doc/en/preface/commons.html
157. https://developers.google.com/maps/documentation/urls/get-started#terms-and-policies
158. https://www.digitraffic.fi/en/road-traffic/afir/
159. https://www.hsl.fi/en/hsl/open-data
160. https://transitous.org/api/
161. https://transitous.org/privacy/
162. https://tie.digitraffic.fi/api/traffic-message/v1/messages
163. https://mapterhorn.com/faq/
164. https://mapterhorn.com/privacy-policy/
165. https://taginfo.geofabrik.de/europe:finland
166. https://api.mangrove.reviews/geo?xmin=19&ymin=59.5&xmax=31.6&ymax=70.1
167. https://en.ilmatieteenlaitos.fi/open-data-licence
168. https://github.com/valhalla/valhalla/blob/3.9.3/COPYING
169. https://cloud.google.com/terms/maps-platform/eea/maps-service-terms
170. https://docs.overturemaps.org/attribution/
171. https://developers.google.com/maps/billing-and-pricing/pricing
172. https://developers.google.com/maps/documentation/places/android-sdk/places-ui-kit-overview
173. https://developers.google.com/terms
174. https://www.fintraffic.fi/fi/digitaalisetpalvelut/fintrafficin-datapalvelut/kayttoehdot
175. https://mobility.mobility-database.fintraffic.fi/fi
176. https://rata.digitraffic.fi/api/v1/live-trains
177. https://github.com/public-transport/transitous/blob/main/AI_POLICY.md
178. https://vippsmobilepay.com/terms-and-conditions/fi/private-user
179. https://github.com/lnurl/luds/blob/luds/16.md
180. https://github.com/lnurl/luds/blob/luds/06.md
181. https://github.com/lnurl/luds/blob/luds/21.md
182. https://github.com/minibits-cash/minibits_wallet
183. https://docs.cashu.space/faq
184. https://github.com/cashubtc/nuts
185. https://developer.vippsmobilepay.com/docs/knowledge-base/brand-change/
186. https://help.vippsmobilepay.com/fi-FI/articles/what-is-a-group
187. https://help.vippsmobilepay.com/fi-FI/articles/can-we-settle-outside-the-app
188. https://developer.vippsmobilepay.com/docs/APIs/qr-api/api-guide/personal-qr/
189. https://developer.vippsmobilepay.com/docs/APIs/epayment-api/api-guide/features/personal-qr/
190. https://help.vippsmobilepay.com/fi-FI/articles/does-it-cost-anything-to-send-money
191. https://developer.vippsmobilepay.com/docs/knowledge-base/app-flow/
192. https://developer.android.com/training/basics/intents/sending
193. https://developer.apple.com/documentation/xcode/defining-a-custom-url-scheme-for-your-app
194. https://github.com/nayuki/QR-Code-generator/blob/v1.8.0/Readme.markdown
195. https://phoenix.acinq.co/content/faq-3-lightning.md
196. https://api.kraken.com/0/public/Ticker?pair=XBTEUR
197. https://mempool.space/api/v1/prices
198. https://mint.coinos.io/v1/info
199. https://mint.lnvoltz.com/v1/info
200. https://minibits.cash/terms
201. https://github.com/cashubtc/nuts/tree/main/legacy
202. https://support.google.com/googleplay/android-developer/answer/16329703?hl=en
203. https://www.finanssivalvonta.fi/en/financial-market-participants/banks/fintech--financial-sector-innovations/innovation-help-desk-advises-on-licence-issues/
204. http://publications.europa.eu/resource/celex/32023R1114
205. http://publications.europa.eu/resource/celex/32015L2366
206. https://oeil.europarl.europa.eu/oeil/en/procedure-file?reference=2023/0210(COD)
207. https://www.vero.fi/syventavat-vero-ohjeet/ohje-hakusivu/48411/kryptovarojen-verotus/
208. https://support.google.com/googleplay/android-developer/answer/13849271?hl=en
209. https://www.esma.europa.eu/sites/default/files/2024-12/CASPS.csv
210. https://phoenix.acinq.co/content/faq-1-general.md
211. https://phoenix.acinq.co/content/faq-6-limitations.md
