# Design

What Kannu is, what was decided, by whom and from which source. Nine parts have a file of their
own, which their headings here link, since GitHub shows no Markdown file as long as all of them
together. Dates are when the decision was made. A decision changes here first, then in the code.

## What it is

A voice room for playing with friends, with screen sharing, encrypted chat and a live map of the
members. It runs on computer and phone.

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
  "One private space for a small group", and wrote "Everything with your friends, in one app", which
  stood until 2026-12-28. A group still holds a few dozen members at most, and a person can be in
  several.
- 2026-12-28: "kannun kuvaus on epätarkka. pyritään ensisijaisesti kuvaamaan sitä discordin
  korvikkeena puhekanavalle yms pelejä varten" (Kannu's description is inaccurate, describe it first
  of all as a replacement for Discord, for a voice channel and the like, for games), then "no ei nyt
  tarvii discordia erikseen mainita mutta siis tuollainen äänikanava juttu eniwei ekana" (no need to
  name Discord, but the voice channel first anyway). Claude wrote the line at the top of this file
  from that. "Voice room" in it is what the apps call the channel.

## Decisions

| Part | Decision | Source |
| --- | --- | --- |
| Group size | Small private groups, a few dozen members at most | Akira, above |
| A group's members | Every app shows who is in a group. An admin removes someone and makes or unmakes an admin, anyone leaves a single group, and the only admin picks another one first, see [A group's members](members.md). Not built | Claude, 2026-12-23, on what MDK 0.21.0 allows |
| Protocol | Marmot (MLS over Nostr) through MDK's app runtime | [1] |
| Toolkits | Each platform's native one, no cross-platform toolkit. A page that a browser runs is not ruled out, see Web below | Akira, above, and 2026-12-14 |
| Mac and iPhone | Swift and SwiftUI, one codebase, MarmotKit for Swift | [2] |
| Android | Kotlin and Compose, MarmotKit for Android | [2] |
| Linux | A native app in C++ on Qt 6 with QML, on Marmot C. Akira, 2026-12-08: "i assume qt since ill be using kde", when asked to pick between Qt 6 with QML and GTK 4 | Akira, [3] |
| Windows | A native app in C++ on WinUI 3, over the Linux app's `kannu_core`. Akira, 2026-12-16: "WinUI 3 in C++", the answer to "Which toolkit should the Windows app use?", whose other options were Qt 6 as on Linux, which the rule native only rules out as written, and WinUI 3 or WPF in C#. Akira, 2026-12-08: "windows native app is also crucial because we play there cs2". Until then no app was planned (Claude, 2026-12-05) | Akira, [39] [40] |
| Web | A web version of Kannu, run in a browser, beside the native apps. Akira, 2026-12-14: "yes and kannu should also have a web version", the answer to "May guests join a guest room from a plain web page, though Kannu is native only?". The guests' page of [Guest rooms](guest-rooms.md) is its first part. It is Kannu for the group's members in a browser, and it comes before any more work on guest rooms: Akira, 2026-12-31, "members version first", see [The web version](#the-web-version) | Akira |
| Voice and screen sharing | WebRTC, device to device: each device in a call connects directly to every other one, with no call server (Akira, 2026-12-05: "livekit server? cant we do that serverless?", then "Yes, go serverless") | [4] [5] [6] |
| Call encryption | WebRTC's own encryption of each direct link. The two devices exchange the link's certificate fingerprints inside the Marmot group, so only a member can be at the other end | Claude, 2026-12-05 |
| Call size | About 4 to 6 people: every device uploads to every other one, and a screen share is encoded once per viewer | Claude's judgement, 2026-12-05, not measured |
| Call setup | An offer and an answer per pair of devices are custom events in the group, each a complete session description with its network candidates and its certificate fingerprint. [The voice room](#the-voice-room) has the events and the rules | Claude, 2026-12-05 |
| Screen sharing's video format | VP8, for now, with a choice of quality for the person who shares, see [Video format and quality](#video-format-and-quality) | Akira, 2026-12-23: "vp8 for now though there should be option to stream higher quality with the cpu/gpu hit. or even nvidia/amd own codec or just worse quality but better perf", the answer to "Should Kannu keep H.264 for screen sharing while only your group uses it?" |
| Face cam | A camera picture beside the voice and a shared screen, off until the person turns it on, in a second video section of each link, see [The face cam](#the-face-cam). Not built | Akira, 2026-12-31: "Yes, add face cam", and "Yes, show them", to faces that show without a click. The other rules are Claude's |
| Encoding on the graphics card | A choice for the person who shares. AV1 on a card that encodes it, and H.264 through NVENC on an older NVIDIA card such as the RTX 3060, see [Encoding on the graphics card](#encoding-on-the-graphics-card) | Akira, 2026-12-23: "yes av1 but cant rtx 3060 use hevc", then "sorry i meant nvec on rtx 3060". That this means H.264 is Claude's reading: NVENC makes H.264 or HEVC on that card, and few could watch HEVC |
| Testing calls | One program without a window plays a person in a call. It runs between platforms on one machine, between made-up networks in a container and between two computers over the internet, always started by hand, and people make one real call for each release, see [Testing calls](call-tests.md) | Lari, 2026-12-27: "The goal is to conduct as few as possible real calls and to test the app in deterministic way". How it works is Claude's, approved by Lari that day, not put to Akira |
| Call signalling | Joining and leaving a group's voice room are custom events in the group. Nothing announces a call and nothing rings | Claude, 2026-12-05 |
| Live map | A location share is announced in the group with a key of its own. Positions travel outside the group's messages, encrypted with that key, in one relay event that each new one replaces and that relays are asked to drop after 24 hours. Phones share, computers watch, see [The live map](map.md). Until 2026-12-23 the plan was a custom event in the group for each position | Akira, 2026-12-23: "also implement mismeet there". The rest is Claude's reading of that, the same day |
| The map itself | OpenStreetMap on every platform, with the shops and other places on it and what is known of each, such as opening hours. The aim is everything Google Maps shows of a place, an area and a way there, as far as open sources have it, see [What else the map can show](map.md#what-else-the-map-can-show). The places come from a file that holds OpenStreetMap's own data for Finland and that Akira's Linux desktop is to make anew each week, see [Places on the map](map.md#places-on-the-map). Both the places and the map are downloaded to the device and work there without a connection, on Linux and Windows the places alone at first, see [The map on the device](map.md#the-map-on-the-device). The iPhone and the Mac leave Apple's map for it, and with that its satellite pictures, Look Around and 3D view: MapLibre Native draws it there from OpenFreeMap, as on Android. Built on Linux alone, without the places, see [The map on Linux](map.md#the-map-on-linux) | Akira, 2026-12-23: "the map should be also openstreetmap but better like there should be info on shops etc", "yes, switch iphone and mac to openstreetmap", and "by shop i meant like literally all data that gmaps would otherwise show", and "just do it like comaps does so download to device" |
| Repository | Public, on GitHub as `kaikille/kannu`, in the organisation that GitHub names Taitoa Kaikille ry. Until 2026-12-14 it was `zululima/kannu`, under Akira's own account, and GitHub sends that address on to the new one | Akira, 2026-12-08: "Public now", after asking "why private?"; 2026-12-14: "Yes, move it", when asked "Shall I move the kannu repository to github.com/kaikille and serve the page from it?" |
| The specs as pages | The files in `src/docs/` are also made into web pages, where a click on a link opens the spec behind it under the text, level by level. The specs alone, with no list of tasks, by the program in `src/spec-pages/`, at `kaikille.github.io/kannu/specs/`. Published since 2026-12-26, and again only with Akira's yes each time | Akira, 2026-12-25: "we should also make a linear alternative as in markdown but you can click the text to go deeper into specs recursively in github pages", and 2026-12-26 the answers "Kannu's specs first", "Specs alone", "Kannu's repository" and "Yes, publish", in words Claude offered |
| Relay | Akira's own strfry relay on their Raspberry Pi 5, which every member's device reaches through Tailscale Funnel at `wss://raspi5.tailfe8ffc.ts.net`. It stores what a Kannu group needs from the keys on its member list, see [The Pi relay](#the-pi-relay). Not in `defaultRelays` until the relay test passes on it alone | Akira, 2026-12-12: "ill use this relay for kohina" (Kohina is Kannu), then "a, Funnel", when asked how the group's other members reach it |
| Guest rooms | A temporary voice room that people outside the group join from a browser by a link, with direct links as in the group's room, see [Guest rooms](guest-rooms.md). The apps are to show nothing of them until the web version for members is built: Akira, 2026-12-31, see [The web version](#the-web-version) | Akira, 2026-12-08, below |
| The first key | An app started on a device with no account makes a key and opens the chats, with no question. Signing in with another key is a choice inside the app, and that key replaces the one Kannu made, see [The first key](#the-first-key). On Linux and Windows since 2026-12-25 | Akira, 2026-12-25: "kannu should also generate key and sign in by default and only offer changing npub if they so want", then "yes", the answer to "Should your own key replace the one Kannu made, or should Kannu keep both?", which Claude read as the first of the two, the one its question recommended |
| After signing out | Kannu makes a new key at once and opens the empty chats, see [The first key](#the-first-key). On Linux and Windows since 2026-12-25 | Akira, 2026-12-25: "b", the answer to "After signing out, should Kannu show the start screen (a) or make a new key at once (b)?" |
| Voice as in Discord | The voice features follow how Discord does them, in four rounds: the basics of a call, screens, the microphone, then Android, the Mac and the iPhone, see [Voice as in Discord](#voice-as-in-discord) | Akira, 2026-12-25: "also kannu should follow how discord is made per at least the voice features"; 2026-12-26: "Call basics first", the answer to "Which part of Discord's voice features should Kannu get first?", which stood for all four rounds in this order. On the Mac the microphone comes before the screens: Lari, 2026-12-26 |
| Signing out | Removes everything from the device, in every app: the account leaves its groups, and its key and messages are deleted, after a warning to save the key first, see [Signing out](#signing-out) | Akira, 2026-12-23: "yes", the answer to "Should signing out delete everything from the device in every Kannu app, as on Android?", whose other option kept everything on the device |
| Feed | Posts of text, pictures and videos, as Primal shows them. Two feeds, kept apart: the group's, encrypted for its members, first, and a public one on Nostr after it, see [The feed](feed.md). Not built | Akira, 2026-12-23: "also implement mismeet there and social media feed like a mix of text and media stuff like primal does"; then "everyone also", to the question whether only the group should see the posts, which Claude read as both feeds |
| Money between friends | Asking a friend for money and splitting a bill in the chat, paid in each person's own MobilePay or Lightning app. Kannu never holds friends' money and runs no mint. Whether a wallet comes inside later is [open](money.md#the-open-questions-on-money), see [Money between friends](money.md). Not built | Akira, 2026-12-23: "kannu shoudl also ahve mobilepay like bitcoin wallet you can send money to friends", and "maybe lightning/cashu and mobilepay". How it works is Claude's, not put to Akira |
| Status | What a member is doing, in one line that ends by itself, shown to the group. Kannu offers one on an iPhone and a Mac while a Focus with Kannu's filter is on, and on Android while Do Not Disturb is on, and the person sets it, see [The status](status.md). Not built | Akira, 2026-12-23: "also way to share status like what youre doing. iphone could also tell if dnd is on etc" |
| Big files | A file of gigabytes goes from one device to another over iroh, with its offer as a custom event in the group, see [Big files](#big-files). Not built | Akira, 2026-12-10: "b, iroh" |
| Licence | The code AGPL-3.0-or-later with an app store exception, in `LICENSE` and `LICENSE-APP-STORE-EXCEPTION`, both as Mismeet has them, and since 2026-12-23 a permission in `LICENSE-WINDOWS-EXCEPTION` to pass the Windows app on together with Microsoft's Visual C++ runtime, Windows App SDK and WebView2 libraries, whose source Kannu cannot offer; the rest, such as the docs and the pictures, CC BY-SA 4.0 in `LICENSE-PROSE`. MDK is MIT, and MarmotKit's generated Swift keeps MDK's licence beside it. The repository of the WebRTC build for Apple platforms is MIT [5], and the framework in it carries WebRTC's own licence, BSD with three clauses (the `LICENSE` file inside the framework archive). The speech detector that `KannuCore` compiles has the same, RNNoise in it BSD with three clauses, one of its files with two, and pffft a permissive licence of the BSD kind, each beside its files. The Mac and iPhone apps show none of these texts yet, which they have to once they are given to others; the Android build's licence [6] is not checked. White Noise's Mac and iPhone apps are AGPL-3.0; Kannu holds no code of theirs | Akira's licence for their own repositories, with the public repository of 2026-12-08. The permission: Akira, 2026-12-23, "yes" to adding it. The AGPL asks whoever passes a built program on for the source of all of it but its System Libraries, and the Free Software Foundation [counts Microsoft's runtime as one](https://www.gnu.org/licenses/gpl-faq.html#WindowsRuntimeAndGPL) only while it does not come with the program |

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
  [Why a position is no group event](map.md#why-a-position-is-no-group-event).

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
[A guest room's events and rules](guest-rooms.md#a-guest-rooms-events-and-rules).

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
| 1 | Chat, the voice room's join, leave, offer and answer, a guest room's open and closed, invitations; from a phone that shares, once an app has that, a location share's start and end; later the posts, comments and reactions of [the feed](feed.md), [statuses](status.md), the bills and answers of [money between friends](money.md), and big file offers | Marmot group events through the group's relay, see [Relays](#relays). The Pi relay is to replace it, at a time still [open](#open) | The group's members, by MLS. An account's profile, relay lists and KeyPackage are public |
| 2 | A guest room's join, leave, offer, answer, mute, remove and end | Ephemeral events of kind 24810, each sent to every relay of [the room's list](guest-rooms.md#relays) | Whoever has the room's code, by AES-GCM under a key derived from it |
| 3 | Sound and shared screens of a group's voice room | WebRTC, device to device, every device in the room to every other | The two ends, by WebRTC's own encryption; the certificate fingerprints arrive in line 1 |
| 4 | Sound of a guest room, between members and guests alike | WebRTC, device to device | The two ends; the fingerprints arrive in line 2 |
| 5 | Files of gigabytes. Not built | iroh, QUIC between the two devices, through an iroh relay where hole punching fails, see [Big files](#big-files) | The two ends, by TLS |
| 6 | Pictures and small files. Not used yet: Kannu names no media server, so a group is text only | An encrypted Blossom attachment and a group message or a post of [the feed](feed.md#pictures-and-videos-in-a-post) that points to it | The group's members. The server sees the account's key at an upload, sizes, times and addresses |
| 7 | Positions of the members who share where they are. Linux asks for them while its map is open. No app sends one yet | One event of kind 34830 for each share, which the next one replaces, at every relay of [a fixed list](map.md#the-relays-for-positions) | The group's members, by AES-GCM under the share's key, which arrives in line 1 |
| 8 | The map's pictures or their data, while a person has the map open or saves an area. Built on Linux | HTTPS from OpenFreeMap on Android, iPhone and Mac and from OpenStreetMap on Linux and Windows, see [Drawing the map](map.md#drawing-the-map) | That server sees which area is on the screen and that Kannu asks, and no member and no position, see [Who learns what of the map](map.md#who-learns-what-of-the-map) |
| 9 | Posts of [the public feed](feed.md#the-public-feed), built after the group's. Not built | Nostr events signed by a key of their own, at public relays the person can change | Anyone, for good: they are not encrypted |
| 10 | The file of places, the same for everyone, when a person opens the map and the one on the device is old. Not built in any app yet | HTTPS from a release on GitHub, checked by a signature, see [Places on the map](map.md#places-on-the-map) | Anyone: the file is public. Its host sees that the device has Kannu, and nothing of what is looked at |
| 11 | A payment over Lightning, after a press on Pay, and bitcoin's price while a money screen is open. Not built | HTTPS to the server of the friend's Lightning address, and to Kraken and mempool.space. The money itself goes from the payer's own wallet app and never through Kannu | That server: the sum, the time and the payer's network address. The other two: that somebody looked, see [Who learns what of a payment](money.md#who-learns-what-of-a-payment) |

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
| A member's keychain | The account's secret key: in the Keychain on the Mac; on the iPhone for that device only, so neither iCloud nor a backup moves it to another [38]; in the Secret Service on Linux and in Credential Manager on Windows; on Android in the app's preferences, encrypted by a key in the Android Keystore. Kannu uses no recovery service | That device alone |
| A member's database | Groups, members and messages, once an app has [the feed](feed.md) its posts, also the first text of an edited or deleted one, once it has [the status](status.md) every status a member set, also an ended one, once it has [money between friends](money.md) every bill, payment and answer, and the voice room's joins, offers and answers, which hold the public address of each device that was in a call. Under `Application Support/Kannu/marmot` on the Mac and iPhone, kept out of backups; under `~/.local/share/kannu/marmot` on Linux; under `%LOCALAPPDATA%\kannu` on Windows; under `no_backup/marmot` in the app's own directory on Android, kept out of backups | That device alone: each database's key is derived from the account's secret key [22]. Whether the call events should stay there is [open](#open) |
| A member's browser, once [the web version](#the-web-version) is built | The account's secret key, the group's keys and the chat's text, encrypted with a key the page cannot read out, see [A member's key in a browser](#a-members-key-in-a-browser) | The page itself, for whoever uses that browser |
| A sharing phone's own store, once an app has [the live map](map.md) | The keys of the shares this phone runs, the group and end of each, the members' device counts, the group's epoch and the time of the last event, and no position. In the iPhone's Keychain for that device only; on Android in a file under `no_backup`, encrypted by a key in the Android Keystore. A computer runs no share. When its Stop for a share of the phone has not reached the group yet, it keeps that share's id, group and end and no key, beside the account's key: in the Keychain on the Mac, for that device only, in the Secret Service on Linux and in Credential Manager on Windows | That device alone |
| The map's stored pictures, on Linux and once another app has the map | The areas the person looked at, at most 50 MB: under `~/.cache/kannu/map` on Linux, `%LOCALAPPDATA%\kannu\map` on Windows and in MapLibre's store in the app's own directory on Android, iPhone and Mac | Whoever can read that user's files |
| The file of places, once an app has it | 12.5 MB of shops and other places from OpenStreetMap, the same for everyone, and nothing of the person: under `~/.cache/kannu/places` on Linux, `%LOCALAPPDATA%\kannu\places` on Windows, `no_backup/places` on Android and `Application Support/Kannu/places` on the Mac and iPhone, kept out of backups | Anyone: the file is public |
| The feed's own notes, once an app has [the feed](feed.md) | The latest post seen in each group, the people muted, what is being sent, with its files, and on a phone the post being written: in a folder `feed` beside Marmot's, see [What the feed keeps](feed.md#what-the-feed-keeps) | Whoever can read that user's files |
| The notes of changes to a group, once an app has [A group's members](members.md) | Which group, what was done to whom, when and how far it came, until the change is settled, see [When a change does not go through](members.md#when-a-change-does-not-go-through). Where they lie is not specified yet | Whoever can read that user's files |
| The notes on money, once an app has [money between friends](money.md) | The payments tried and how far each came, what the person can pay with, and the bills and addresses seen, with a phone number where someone showed theirs. No key and no balance. A file beside Marmot's databases, whose name is not specified yet | Whoever can read that user's files |
| A guest's browser | Nothing: the page uses none of the browser's storage. The room's code is in the page's address after `#`, which the browser never sends to GitHub; the page leaves it there, so the browser's history may keep it | The guest |
| The group's relay, open | Each account's profile with its name, its follow list, relay lists and KeyPackage, which every account publishes when it is made, and the account each invitation names | Anyone who asks the relay |
| The group's relay, encrypted | Messages, invitations and every group event: the voice room's joins, offers and answers, a guest room's open and closed, and later [statuses](status.md) too | Messages and events: the group's members, by MLS. An invitation: the account it names. Anyone sees the group's id and each event's time and size. The relay's information document names no limit on how long it keeps them |
| The guest relays | A guest room's events: each device's name, its offers and answers with its addresses, and a host's mutes and removals | Whoever has the room's code, by AES-GCM. The Pi relay deletes them after 300 seconds. NIP-01 says relays are not expected to store such ephemeral events [43], and on 2026-12-17 none of the three public ones handed out a stored one when asked for kind 24810 |
| The STUN server | The public address of each device that asks it, at each call | Cloudflare. Its docs say nothing on how long it keeps them [44] |
| GitHub Pages | The address of each guest who loads the page | GitHub, which logs and stores it for security purposes [45] |
| The relays for positions, once an app shares by [the live map](map.md) | Each position of a location share, under a key that names nobody. The relays are asked to keep only the newest and to drop it after 24 hours, and may keep them all [43] [51] | The group's members, by AES-GCM. Anyone sees when that key sent |
| The map's server, on Linux and once another app has the map: OpenFreeMap on Android, iPhone and Mac, OpenStreetMap on Linux and Windows | The part of the map on the screen, the device's address and the app's name | That server, see [Who learns what of the map](map.md#who-learns-what-of-the-map) |
| GitHub, which hands out the file of places, once an app has it | The device's address, the time and that Kannu asked | GitHub |
| The server of a friend's Lightning address, once an app has [money between friends](money.md) | The sum, the time and the address of the device that pays | Whoever runs that server |
| The media server, once Kannu names one, see [Open](#open) | Pictures and videos, encrypted, with the public key of who uploaded each, its size and time, and the address of everyone who fetches it | The files: the group's members. The rest: whoever runs the server, who can match it with the group's relay by times and addresses when they run both |
| The public relays, once an app has [the public feed](feed.md#the-public-feed) | Public posts, likes, the people followed and the public name, under a key that is not the account's | Anyone |

Every relay also sees the address a device connects from, and the Pi relay lets anyone read what
it stores, see [The Pi relay](#the-pi-relay). Sound and shared screens are kept nowhere: they go
device to device, and Kannu records no call. With a VPN on, the addresses above are the VPN
server's, see [VPNs](#vpns).

### The first key

A person who opens Kannu for the first time gets a key without being asked, and one who has a key of
their own can use it instead. The rules below are Claude's, 2026-12-25, from Akira's answers in
[Decisions](#decisions). Linux and Windows follow them. Android, the Mac and the iPhone do not yet:
they ask at the first start.

- An app that finds no account makes a key, signs in with it and opens the chats, which say that the
  account is still being published. A sign-out goes on the same way at once, while the app is open,
  and its question says so. Neither needs a connection: the key and the account are made on the
  device, in 0.7 seconds on Linux with no relay reachable, run on 2026-12-25 with Marmot C 0.21.0,
  and are published once there is one.
- No key is made where an account may still be there, since the new one would take its place:
  - another Kannu has the storage open, or it does not open for another reason, such as an account
    whose record cannot be read;
  - the keys cannot be read, as with a password store that is locked or missing;
  - a start finds the mark of a sign-out, whether that one finished or not, see
    [Signing out](#signing-out). The mark does not say whether another key was to follow, so with no
    account there the welcome screen asks, and the start after it makes a key;
  - a sign-out could not delete everything: only a start that finds no account deletes the rest;
  - a sign-in with another key is still going on, which the start goes on with.
- Nor is one made where the window was closed while signing out ran: whoever leaves gets no new
  public account on the relays. The next start makes it.
- The welcome screen, with "Create a new key" and "Sign in with an existing key", is left for those
  cases, for a key that could not be made, whose error it shows, and for a cancelled sign-in.
- "Use another key" stands beside "Sign out" under "Your key". A device holds one account, so it
  signs out by the rules of [Signing out](#signing-out) and then signs in with the other key. Its
  question says so, names the chats that would stay without an admin and leads to the key the device
  has now, as the one before signing out does.
- The other key is typed into that question and checked before anything is deleted: it has to be a
  secret key, and not the account's own.
- What the sign-out has to tell comes first, and so does a key that only the clipboard still holds:
  the new key is made, or the sign-in with the other one begins, once the person has read it. Until
  that sign-in has begun the mark of the sign-out stays, so an app that ends in between makes no key
  at its next start.
- Where the sign-out fails the account stays and the other key is forgotten. Where the sign-in cannot
  begin the welcome screen shows the error, and no key is made.
- A window closed meanwhile closes once the sign-in has begun, and the next start goes on with it.
- The other key is kept in memory alone until Marmot has it, and is wiped from there. What the
  toolkit keeps of the typed text is not.

### Signing out

Signing out leaves nothing of the account on the device, on every platform. The rules below are
Claude's, 2026-12-23, from that answer and from MDK's docs at 0.21.0:

- It is MarmotKit's `signOutAndWipe`, in Marmot C `marmot_sign_out_and_wipe`, never the sign-out
  that keeps the account's data. It leaves the account's groups, deletes the device's KeyPackage
  from the relays, and deletes the databases and the secret key. A joined voice room, a group's or
  a guest room, is left first, and beside that a location share is stopped, see
  [What the device that shares does](map.md#what-the-device-that-shares-does). What the app keeps
  outside that directory goes too: a share's keys and notes, in the iPhone's Keychain, on Android
  in their file under `no_backup` and on a computer beside the account's key; the map's pictures,
  on a computer as well, under `~/.cache/kannu/map`, `%LOCALAPPDATA%\kannu\map` and in
  MapLibre's store; the file of places, under `places` beside them; the notes on
  [money](money.md); the feed's notes, in the folder `feed` beside Marmot's, see
  [What the feed keeps](feed.md#what-the-feed-keeps); and a file that names an account, such as the
  debug log on the Mac and iPhone, the one of a debug build on Linux and
  [the log of calls on Windows](windows.md#the-log-of-calls).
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
- Once an app has [the feed](feed.md), the question also says how many posts, comments, edits,
  hides and reports have not been sent yet and will be lost, that a post whose delete still waits
  can stay visible to the others for good, and that posts this admin hid may be shown again. The
  account's folder in `feed` is deleted after the mark below is written and before the library's
  call, and a start deletes what an ended sign-out left there. The rules are in
  [Several devices, leaving and coming back](feed.md#several-devices-leaving-and-coming-back).
- Once an app has [money between friends](money.md), the question names each payment
  that still waits and offers the export of one's payments, since the notes on them go with the
  account.
- Once an app has [the public feed](feed.md#the-public-feed), the question names the public key as a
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

Android has these, see [Accounts and storage on
Android](android.md#accounts-and-storage-on-android), and so do Linux and Windows. The Mac and the
iPhone do not yet. A review of Android's code on 2026-12-23, by reading, led to the rules below.
They are Claude's too. Android, Linux and Windows follow them:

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
  the welcome screen or [the first key](#the-first-key), unless `.pending-credential-cleanups` in it
  still lists a key to delete. No account at all means that `accounts` in the storage holds no
  account's directory either: the library's list leaves out an account whose record it cannot read
  and reports no error, so the list alone would delete every chat of an account that is still there.
  Then nothing is deleted, and the app says that the storage could not be opened. Run on 2026-12-23
  with Marmot C 0.21.0, with a record cut short and with one it may not read.
- An app that ends while a new account's key is being written leaves a directory with
  `.account-setup.json` alone, which the library neither lists nor removes. That one, and an empty
  one, count as no account: the start removes them with their key, and where the key cannot be
  deleted the storage stays. Anything else beside that file makes it an account. Run on 2026-12-23
  with Marmot C 0.21.0.
- An account the library lists as signed out or unlinked, such as one left by a cancelled sign-in,
  is removed at the start: Kannu never keeps one. If one still holds the directory in place after a
  sign-out, the notice says that not everything was deleted.
- The library closes an account's databases and then moves its directory away, once. Its task that
  fetches the block list can open a database there again in between, and Windows moves no directory
  with an open file in it: the sign-out of a new account did not finish there. So Linux and Windows
  ask for the removal again while the account is still listed, up to ten times with 0.3 seconds
  between, and each time the library closes the databases first. The leaves and the KeyPackage's
  deletion are not repeated. A cancelled sign-in is removed the same way. Run on 2026-12-25 with
  Marmot C 0.21.0: in Windows a sign-out 12 seconds after the account was made was refused with
  the databases open in Kannu's own process, and on Linux, with the move held back 0.4 seconds and
  refused while a file was open, the first new try went through.
- A group with no other member is named neither in the question nor in the notice.
- With the same key on a second device, the other device stays in the groups and goes on receiving
  invitations. So the texts speak of this device alone, and a group that lists the account because
  of its other device gets a sentence of its own.

### VPNs

A member or a guest may run a VPN on their device. Akira, 2026-12-17: "some people can use vpn
if they so choose to". With a VPN on, what the device sends goes through the VPN's server: to
the relays, to the STUN server and to the other devices alike, which see the server's address
instead of the device's. Without one, every device in a call learns the public address of every
other from the offers and answers, a guest's too, see [Guest rooms](guest-rooms.md). Not tested:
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
| Group events | One stream in, `groupEvents()`, and one call out, `sendGroupEvent`, both on `ChatService` | The voice room's events travel this way, and a location share's start and end. Positions do not, see [The live map](map.md). The feed's posts, comments and hides, and [statuses](status.md), go another way, since they need a token and every change of a row, see [The list and its order](feed.md#the-list-and-its-order) |
| Storage | MarmotKit's databases under `Application Support/Kannu/marmot`, kept out of backups. The app keeps no store of its own, apart from the choices for the sound of calls, see [The Mac and iPhone build](#the-mac-and-iphone-build), the keys and notes of the shares this device runs and of the Stops still to be told, in the Keychain, once it has [the live map](map.md), the notes on [money](money.md), the few notes of [the feed](feed.md#what-the-feed-keeps), which hold no post but one being written or sent, and those of [changes to a group](members.md#when-a-change-does-not-go-through) | A second store drifts from the first. The database keys stay on the device, so a restored copy could not be read |
| Privacy manifests | MarmotKit's own, and since 2026-12-28 the app's, `src/apple/Kannu/PrivacyInfo.xcprivacy`: it tracks nobody, and it reads and writes its own `UserDefaults`, Apple's reason `CA92.1`. Not in it: what data the app collects, which its first submission to the App Store has to answer too | App Store Connect takes no app that uses such an API without giving the reason, and MarmotKit's manifest does not speak for the app's own code [80] |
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
- The store can be ahead of its events: a row may have moved, or be gone, before the app hears of it.
  So the app remembers each row it placed others by in the meantime, and reads the older ones again
  once an event names it. Without that, rows between its old and its new place could stay out of the
  chat. A row that is gone by the time its event is read is no failure to tell the person of. Every
  app does both since 2026-12-24.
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
- Linux and Windows follow the same rules through one piece of code, `message_text.h` of
  `kannu_core`, whose tests take their texts from the Mac's (Claude, 2026-12-25). It holds the
  Unicode tables it needs, so it adds no library.
- A link there is underlined. On Linux its colour lies half way between the desktop's link colour
  and the text's: the link colour alone had a contrast of 3.1 to 4.3 to 1 against a message in
  Breeze's light and dark colours, and the mixed one 5.7 to 7.4.
- On Linux Tab goes from link to link in a chat and selects each, the chat scrolls to it, and Return
  opens it. A screen reader finds each as a link by its address.
- On Windows a link has the colours WinUI gives one in the theme, whose contrast against a message
  measured 6.5 to 11.5 to 1. Tab goes from a message to its links, one after the other, Return opens
  one, and a screen reader finds each as a link by its address. An address that Windows' own `Uri`
  refuses stays text.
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

On 2026-12-24, on the M5 Mac, after `MessageHistory` was changed to read the older messages again
when the store had moved or deleted one before the app heard of it, as Android and Linux do:

- The new tests, the last one below aside, came from those two ports. Before the change, ten tests
  of single faults and both random tests failed. After it, the 350 unit tests passed, with the relay
  tests among them skipped.
- One random test has a store that always answers, the other one that fails now and then. Each
  passed 1,000,000 seeds in an optimised run. Of 400,000 seeds each, the code before showed a
  message twice in 3,283 and 13,724, and was still wrong at the end in 167 and 501.
- `ChatRelayTests` and `RelayIntegrationTests`, 9 tests, passed against nostr-rs-relay in a
  container with MarmotKit 0.21.0, and the unit tests passed on a simulator of iOS 27. Both ran
  before the last test was added, on the same code.
- That last test deletes a message between two reads of one change. It fails where the mark on that
  message is taken away before the reads are done. The shared core for Linux and Windows did that:
  when the message went at the second read of four, the one placed by it was missing from the chat
  after the deletion was told of, until the chat was opened again. Later that day the mark stays
  there too. The test was added to the shared core, where it failed before, and to Android, where it
  passed with no change.
- Not shown: older messages in either app's window with this change.

#### What the other apps lack in the chat

Read on 2026-12-23 in `src/linux/core`, `src/linux/models`, `src/windows/models`, the views beside
them and `src/android`, and not run. The rows on the read marker and on a new message were read at
bfb3cd4, after Linux and Windows had changed both, and brought up to 4e993e6 from its changes:

| Rule | Linux and Windows | Android |
| --- | --- | --- |
| Older messages | Built on 2026-12-24, `MessageHistory` and `OpenChat` in the shared core. Tested over a relay on Linux. Seen in a Windows VM: scrolling up loads more, by a jump and by steps, and the place holds, also as a message comes | Built on 2026-12-24, `MessageHistory` and `OpenChats`. Not run on a device or over a relay |
| Lost message | Built on 2026-12-24, `mapping::delivery` | Built that day, `Mapping.delivery` |
| Send again, Copy and Delete | Built on 2026-12-24, `ChatWriting` in the shared core. All three seen in a Windows VM, with a relay that refuses messages | Built that day, `ConversationModel` |
| A failed text goes back in front of what was written since | Built that day, there too | Built, and in the order they were written since that day |
| No relay connected | Built on 2026-12-24, `ConnectionWatch` in the shared core and a `ConnectionModel` in each app. Seen in a Windows VM with the way to the relay cut: the line stood in the chat list and the open chat after 14 seconds and was gone 2 seconds after the way was back. Not seen in Linux's window yet | Built that day, `ConnectionModel`. Seen in the emulator with the test relay stopped and started again: the line came after 16 seconds and was gone 8 seconds after the start |
| Drafts | Built that day, in Marmot's store, with "Draft:" in the chat list. Seen after a restart in a Windows VM | As there, in MarmotKit's store |
| Closing the app waits for the draft and the messages on their way | Built on 2026-12-24, `finish` of `ChatWriting` and of each `SessionModel`, 5 seconds at most, the leave of a room among it. The window goes at once. An app opened meanwhile waits for it. As Windows shuts down only the leave is waited for. Tried in a Windows VM that day: a text typed right before the window closed was a draft at the next start, one sent as it closed was in the chat with the field empty, also with the way to the relay cut | Missing: where Android ends the app right after MarmotKit took a message, before the draft is stored without it, the text can stand in the field although it goes out. No wait on the network lies between the two, as Kannu's code and MDK 0.21.0's read. As the app leaves the screen the draft is stored |
| Whose group lines are drawn | Built on 2026-12-24, in the chat and the chat list, `mapping::content`. One Marmot took back is hidden since the evening before | As there, `Mapping.content` |
| Reading a last row that is no text | Missing: the model marks a text only, so the number stays | Missing, as there |
| The read marker passes own rows over | Missing: the newest text is marked, an own one too | Missing, as there |
| The read marker waits for the end of the chat | Built | It waits until the newest message is the lowest one on the screen, also when that message goes on below it |
| The read marker waits for the app to be in front | Linux waits for a frame that shows the chat, with the focus or without. Windows waits while the window is minimised, the screen off or Windows locked, and takes a window behind another one for one that is seen | Missing: the view does not ask |
| A new message moves nothing for a reader further up | Built | One whose lowest message is the newest or the one before it is taken to the end, also from inside a tall one |
| Unread from the start | Built that evening, `KannuClient::countUnread`, and run over a local relay | Built |
| The number read aloud | Windows says "3 unread messages", Linux the chat's name and "3 unread" | Built |
| Opening again | Missing: a list or chat that Marmot closes stays as it is, and one that fails says so and stays | The list opens again after a failure, and a chat once the error is read. Neither does after a close |
| Links and days | Built on 2026-12-25, `message_text.h` in the shared core. Seen in a Windows VM: a screen reader's click and Return each gave the browser the address, and the date stood above the first message after midnight | Missing |

What was built on 2026-12-24 passed its tests on Linux and Android, and the Windows view models'
tests on Linux. Over a local relay that refuses messages, on Linux, a text Marmot reported as failed
was taken from the chat, and the chat list showed the draft stored beside it. The table says what
was seen in a Windows VM after that. Not run: the Android app on a device.

A limit of Marmot, so likely one on every platform, found on 2026-12-23 by the relay test of the row
"Unread from the start": someone who has just joined misses a message whose sender's device had not
yet taken in that they joined. With two texts sent at once, the one who joined had neither after 60
seconds in 12 runs of 13, while the group's maker had both. Sent once the sender's member list named
the new member, both came in 7 runs of 7. That fits MLS, where a message is encrypted to the members
its sender's device knows of (Claude's reading). No app says so to either of the two. Run on Linux
alone, with Marmot C 0.21.0.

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

Since 2026-12-25 the tests of the Linux and Windows apps run on strfry 1.1.3 [59] there, the
program of every relay Kannu uses by default. After 2 of 4 starts of the shared core on
nostr-rs-relay, a group's new messages reached it only after 24 to 27 seconds, by Marmot's audit
log because it counts what a relay hands it as complete only when that is less than the
`max_limit` of the relay's information document. nostr-rs-relay names none, while
relay.primal.net, nos.lol, nostr.mom and the Pi all name 500. On strfry a message sent up to 7
seconds after the start came back in 0.15 to 0.24 seconds, 20 of 20, and on relay.primal.net in
0.11 to 0.42 seconds, 15 of 15. The voice room was slow to join in the same way in the tests on
Windows, which had not run on strfry yet. A relay that a person's own account names and that has
no `max_limit` may still cause the wait, which was not tried. The Mac's relay tests
still run on nostr-rs-relay, and [the calls between platforms](call-tests.md) on strfry.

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

What it stores for Kannu, from Marmot's Nostr binding [33] and the spec of [guest rooms](guest-rooms.md).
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
[The relays for positions](map.md#the-relays-for-positions).

A guest room's event is taken from any key for the same reason: a device signs it with a key it
makes when it joins, and a guest has no account, see
[Events in the room](guest-rooms.md#events-in-the-room). strfry 1.1.3 hands an ephemeral event to
the write policy as it does any other (`src/apps/relay/RelayIngester.cpp` and `RelayWriter.cpp` at
the tag), refuses one older than 60 seconds and deletes it after the 300 seconds of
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

The list of members, admins, removing someone and leaving. All of it, and what of it is built, is
in [members.md](members.md).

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
| 4810 | join | when the device has entered the room, and again after a pause or for a lost link, see [Rules](#rules) | `v`, `session` |
| 4811 | leave | when the device leaves the room | `v`, `session` |
| 4812 | offer | to open a link to one device | `v`, `session`, `to`, `link`, `sdp` |
| 4813 | answer | once, by the device an offer names | `v`, `session`, `to`, `link`, `sdp` |
| 4814 | here | since 2026-12-26, by a device in the room: at a switch of its hearing and every 5 minutes, see [Voice as in Discord](#voice-as-in-discord) | `v`, `session`, `deafened`, `n` |

| Field | Value |
| --- | --- |
| `v` | 1. A device ignores an event with any other value |
| `session` | The sending device's name for this stay in the room: 16 lowercase hex digits from 8 random bytes, new at every join |
| `to` | The device the event is for: `{"account": "<its account's public key in hex>", "session": "<its session>"}` |
| `link` | The link's name: 16 lowercase hex digits, picked by the offering device. The answer repeats it |
| `sdp` | The WebRTC session description, complete: the device first waits for its network candidates, 2 seconds at most, so no candidate travels as an event of its own. 32768 bytes at most |
| `deafened` | `true` while the person hears nobody and nobody hears them, else `false` |
| `n` | The number of this `here` in the sender's stay, an integer from 1 to 9007199254740991. Of two, the higher one is the newer |

A join reads `{"session":"3f9a02c41be07d55","v":1}`.

The kinds are numbers MarmotKit keeps for nothing of its own: `sendCustomEvent` refuses a
kind it reserves, and the relay test sent the first four. The table of kinds in the Nostr NIPs
repository lists none of those [14]. An app from before 2026-12-26 passes over a `here`. The events carry no tags, so nothing in them can pass for a
mention.

### Rules

A device in a room is the pair of its account and its session. The account is the event's sender
as MarmotKit reports it. The session is the device's own claim.

What a device ignores:

- an event it cannot parse, and an event of its own account under a session it used itself. On the
  Mac and the iPhone an event with an account of more than 64 bytes in `to` does not parse, for the
  reason in [Events in the room](guest-rooms.md#events-in-the-room);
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
- It keeps links to 8 devices of one account at most, so that one member cannot make every device
  open any number. For one more it lets a failed link of that account go, and with none failed it
  opens none. The Mac and the iPhone alone so far, since 2026-12-26: Claude, not put to a developer,
  the number that of a guest room's links.
- An offer with a new `link` from a device replaces the link to it, unless all of these hold: the
  receiver is the lower of the two, it offered that link itself, the link lives, and the offer was not
  sent later than the answer that the link took, if it took one.
  - A link lives while it is being opened for the first time and while it is connected.
  - The two times are those of the events, whole seconds of the one sender's clock. An offer of the
    same second as the answer counts as the older.
  - So an offer that the higher device gave up, and that a relay hands over after its answer, changes
    nothing. It ended one of 55 test calls of three on 2026-12-27, in a link that failed 15 seconds
    later. Lari, 2026-12-27: "Yes, I do accept it, and it is sufficient", the answer to whether a
    device should ignore a late offer while the link from its own answered offer still works.
  - An offer sent after the answer is for a new link, also while this end still reads as connected, as
    a dead one does for a while after a sleep. Without the times a device that woke ignored it. In
    tests with a fake engine two devices of a guest room then had no link five minutes later, and two
    of a voice room had one again after 32 seconds. Lari, 2026-12-27: "yes, make the fix on this
    branch", the answer to whether to fix that in all the apps and the guests' page. The times are
    Claude's.

  Not put to Akira. The code of every app and of the guests' page has it since 2026-12-27, each with
  tests. What is left:
  - Android and Windows: both build with it since 2026-12-28 and their tests pass. No call was made
    with it there.
  - The guests' page: its tests pass, and the published page does not have it yet.
- It takes an answer only from the device its offer named, carrying that offer's `link`, and only
  while the offer is unanswered.
- At a leave it closes the link to that device.
- A link that has not connected 30 seconds after it was opened has failed, and so has one WebRTC
  gives up on. Since 2026-12-23, Claude's: a device closes its end of a failed link, which stays
  failed whatever WebRTC still says of it. Every app does, and Windows shares Linux's code. A
  failed link is shown and not tried again, unless its device says its join again, see the next
  two rules. Leaving and joining anew, as a new session, makes every device offer again.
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
- Since 2026-12-24, Claude's, on Linux, and on Windows by its shared code: a link that was connected
  and then failed comes back by itself. The device says its join again, under the session it has,
  and by the rule before the other one closes the dead link and offers anew. Android, the Mac and the
  iPhone do the same since 2026-12-26.
  - The first join goes out 1 second after the failure, so links that fail together cost one. While
    the link is still not back, three more follow, 10, 30 and 90 seconds after the one before. Each
    is sent at a look every 5 seconds, so up to 5 seconds late. After the fourth the device waits 30
    seconds more, then shows the link as failed and sends nothing further for it.
  - One join is for every link that failed, and counts as a try for each. The join after a pause
    counts too.
  - A link that was connected for 60 seconds or longer has its four joins anew when it fails. One
    that comes back and fails sooner goes on where it was, so a link that keeps breaking ends too.
  - A link that never connected calls for no join: two networks that cannot reach each other would
    not do so at the next try either.
  - While the app knows that it has no relay, nothing is sent and no try is used up. The join goes
    out at the first look after a relay is back, and the four begin anew.
  - A leave of the other device, its removal from the group and the device's own leave end it.
  - When both ends notice the failure, both may say their join and both may offer. The rule on two
    devices that offer at the same moment settles that as at a first join.
  - An app shows such a link as "Connecting again", until it is back or the tries are over.
- Since 2026-12-27, on Linux, and on Windows by its shared code: whoever crashed and is back has one
  row. A crash says no leave, so the old link fails, and its row stood beside the new one for as long
  as the others stayed, with "Not connected to everyone" in the bar. Now a failed link goes, with its
  row, once another device of the same account is connected whose first event was sent later than the
  last one of the device whose link failed. Lari, 2026-12-27: "yes, add the rule and fix both on a new
  branch", the answer to "Do you want me to add that rule and fix points 1 and 2 on a new branch?",
  where the rule was "removing a failed entry once the same account is connected again from a new
  session". The times are Claude's, not put to a developer.
  - A device looks at this when a link fails and when one connects. Whoever starts Kannu again at
    once is back before the others' old link has failed.
  - The times are those of the events, whole seconds by the senders' clocks, among the events that the
    device took in this stay. So the order in which a relay hands them over changes nothing.
  - An account that is in the room on two devices keeps both rows: the one that was there offers to
    the one that comes, or answers it, after that one's first event. Where the two clocks differ, a
    link that fails can take a row away too early. Any later event brings it back, a `here` after 5
    minutes at most.
  - No sound tells that the old row goes, since nobody went.
  - Whoever crashed and does not come back keeps a failed row until this device leaves the room. Open.
  - A guest room cannot have this rule: a device has a new key for each stay there, so nothing says
    that two rows are one person.

  On 2026-12-27 a member's process was killed in a call of two in the container of the call lab, with
  real Marmot and WebRTC and made-up sound, and started again with the same account. Back after 1
  second, it was connected 3 seconds after the kill, and its old row went at 17.5 seconds, when
  WebRTC gave the dead link up. The bar said "Connecting again" for the last 10 of these. Back after
  25 seconds, the old row went as the new link connected. Without the rule it stayed both times. Who
  came back saw no row of their own dead session. Not run between real apps, not built on Windows,
  and not yet on the Mac, the iPhone and Android.

One account in the room on two devices is two devices like any other two, but for the rule on one
that crashed: they link to each other and to everyone else, and each shows the other as its own
account on another device.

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

Who is speaking, since 2026-12-24, Claude's, on Linux and Windows, which share the rules, and since
2026-12-26 on Android, the Mac and the iPhone. No event says it. WebRTC writes how loud each sound packet is into the
packet, in decibels below the loudest there is, as RFC 6464 has it, and every app and the guests'
page send with WebRTC. So:

- A device reads that number of the newest sound of each connected link five times a second, while
  it is in a room and at no other time. For itself it takes the same measure of what its microphone
  sends, after echo cancellation, noise suppression and gain control.
- 45 or less, so -45 dB or louder, is speech, and a person counts as speaking for 0.8 seconds after
  the last of it. A muted person, and one whose link is not connected, does not.
- WebRTC's library for Android does not give that number, so Android measures the sound itself, see
  [Who speaks, on Android](android.md#who-speaks-on-android).
- It is only shown. Nothing a device sends, plays or draws of a screen follows from it, so a changed
  app that writes another number gains a mark by its member's name.

A sender whose packets carry no such number is never shown as speaking. The measurement behind 45
and 0.8 seconds is under [What the Linux tests showed](#what-the-linux-tests-showed).

Who is muted, since 2026-12-24, Claude's, on Linux and Windows, which share the rules, and since
2026-12-26 on Android, the Mac and the iPhone. No event says it either. A muted device on these sends no sound packet, and
an open microphone sends 50 a second, in a silent room and while its person does not speak too. So:

- A person is shown as muted once the looks have found no new sound packet on their connected link
  for a second, and something else of the link arrived meanwhile: a check of the connection, a
  report or a part of a screen's picture. The first sound packet ends it.
- That something else comes after the first look that found no sound, and one more look without
  sound follows it. When a network comes back, a check can arrive just before the sound does, and
  says nothing of a mute.
- With neither, the link itself may be dying, and nothing is shown until WebRTC says so.
- A device whose microphone is gone or was refused sends nothing either and is shown as muted. That
  nobody hears the person is true of both.
- A muted guest is not shown as muted, nor is a muted Mac or iPhone with a Kannu from before
  2026-12-26. They go on sending digital silence, 127 in every packet, and a made-up microphone that gave nothing but zeros sent the same,
  see [What the Linux tests showed](#what-the-linux-tests-showed). A headset with a switch or a
  noise gate of its own may give zeros too, which nobody has measured. A wrong "Muted" is worse than
  none. To be shown, the guests' page can stop sending while muted, as the apps do. That needs no
  event and no change here.
- Every app leaves Opus' discontinuous transmission off, WebRTC's default, which sends a packet only
  now and then while nobody speaks.

Each sound packet carries the one before it too, since 2026-12-24, Claude's, on Linux, and on
Windows by its shared code, and since 2026-12-26 on the Mac and the iPhone. A single lost packet then costs nothing: its sound comes with the next.

- It is RFC 2198's format, which WebRTC calls RED. WebRTC names it in every description it makes,
  and sends it only when the description it was given names it before Opus. So a device moves it
  there in the description it receives, before WebRTC reads it. Nothing in the events changes.
- It is each device's choice for what it sends. In its own offers and answers Opus stays first, so
  Android and the guests' page read such packets and go on sending single ones. An end that does not
  name the format gets single ones too. That is read in WebRTC's source and run between two engines
  on Linux and between two on the Mac, never between two platforms.
- It costs 31 kbit/s more for each person the device sends to, on top of 55, so 430 kbit/s up in
  place of 275 with five others. What it gains is under [What the Linux tests
  showed](#what-the-linux-tests-showed).
- Linux and Windows look for a speaker's echo up to 1952 ms back, where WebRTC looks 512 (Claude,
  2026-12-25). Past its 512 ms WebRTC takes next to no echo out, and a speaker can play later than
  that: PipeWire lets one on AirPlay play 1750 ms late, read in its `module-raop-sink.c`.
  `webrtc/src/sound_processing.h` sets it. The Mac, the iPhone, Android and the guests' page keep
  what WebRTC or the system gives them.
- Everything else stays as WebRTC has it: Opus in mono at 32 kbit/s with its own repair of lost
  packets, 20 ms in a packet, and echo cancellation, noise suppression and gain control on.

A volume for each person, push to talk and a sound when people come and go, since 2026-12-25, on
Linux and on Windows by its shared code, and since 2026-12-26 the volume and the sound on Android,
which has no push to talk yet, and on the Mac and the iPhone, and push to talk on the Mac. How the
Mac differs is under [The Mac and iPhone build](#the-mac-and-iphone-build). Akira, 2026-12-24: "yes", the answer to "Shall I also add
volume per person, push to talk and join and leave sounds to the voice room?" Every rule of the
three is Claude's. None of them sends anything of its own or needs an event. The choices are one
person's on one device, hold in every call of the app, a guest room's too, and are kept until the
account signs out, which deletes them.

The volume of a person:

- Each person in the room has one, from 0 to 200 percent, 100 at first, for this device's ears
  alone. Nobody is told.
- It goes by account: it holds in every group and in later calls, and for each device of that
  account. In a guest room nobody shows an account, so there it goes by the device's key and holds
  for the stay.
- A guest that a host silenced stays silent at any volume.
- Who is speaking is told by what the sender wrote into the packet, see above, so a person at 0
  still shows as speaking.

Push to talk:

- A choice, off at first. Off, the device sends while the person speaks, see [Sending while the
  person speaks](#sending-while-the-person-speaks). On, the others hear the person only while they
  hold a key they picked, and everything the microphone records then.
- With the key up the device sends no sound packet, so Linux and Windows show the person as muted
  to the others, which is true.
- The microphone stays open while the key is up, and what it records goes nowhere. The system shows
  it as in use, so the app says it in words. Closing it as a mute does would cut the start of what a
  person says, by what the opening took on 2026-12-23, see below.
- What is said in a time after the key is let go still goes out, so that no last syllable is cut:
  0.2 seconds at first, and from 0 to 2 by a slider, as Discord's release delay [62].
- A short note plays as the key goes down and a lower one as it comes up, to the person alone, each
  with a switch, both on at first, as in Discord [63]. None while they are muted or deafened, and
  none with nobody else in the room, where no speaker is open.
- Mute wins over the key: a muted person is not heard, held or not, and the microphone is closed.
- The app shows which of three it is. Open: heard all the time. Held: heard as long as the key is
  down. Closed: not heard, muted or with the key up.
- An app listens for the key only while the device is in a room, for that key alone, and keeps
  nothing of what is pressed. When it can no longer tell whether the key is down, as when the screen
  locks or the system ends its watch, it takes the key as let go. So does the end of a room.

The sound when people come and go:

- Two short sounds, rising for one who comes and falling for one who goes, that the app makes
  itself. A switch in the room's controls, on at first.
- They play through the speaker of the call, before the echo canceller reads what is played, so the
  others do not hear them.
- One comes when their link connects for the first time and their join was sent after the device's
  own, or in the same second, since events carry whole seconds. So no sound greets who is in the room
  already, or a link that comes back.
- One goes when their leave arrives or the group removed them, after a link to them had connected.
  A lost link alone makes no sound, since the person may be back in a moment.
- Never for the person's own coming or going.
- Several of a kind within a second make one sound.

A device outside the room keeps the same record of who joined and left, for the events that
arrive while the app runs. It is a hint: a device that dropped out without a leave stays on it for 12
minutes, see [Who is in the room, from outside](#who-is-in-the-room-from-outside).

A join costs one event, then an offer and an answer for each device already in the room. A leave
costs one.

Each link carries one audio stream each way, and since 2026-12-08 a video section for a screen, see
[Screen sharing](#screen-sharing). Mute stops the sound, not the link. A muted device
sends nothing and its microphone is closed until the person unmutes. The guests' page alone sends
silence and keeps the microphone open. On 2026-12-23, on the CachyOS desktop at a
load of 32 to 40, the first packet went out 47 to 119 milliseconds after the unmute, 30 times over a
private PipeWire with made-up devices. The time was not measured on Windows, which shares the code.

A device takes one audio section of a link and no announced streams, so that silencing the link
silences all it sends. Since 2026-12-23 it refuses a description with more than one audio section,
and takes the `a=ssrc` and `a=ssrc-group` lines out of the audio section before it gives the
description to WebRTC. With them left in, WebRTC holds a track's switch for the announced streams
alone: in a test on Linux a program that announced one number and sent under another was heard on a
link that was silenced. The sender of such a description is a guest's own program, or a changed app.
Every app and the guests' page do both, and Windows shares Linux's code.

It also takes the audio as open both ways: where a description says `a=sendonly` or `a=inactive`
for the audio, or for the whole session, the device gives WebRTC `a=sendrecv`. Offered one way,
WebRTC leaves the track the device added unused and receives on a second transceiver, which the
switch and the volume did not reach: in a test on the Mac on 2026-12-26 a device that had switched
the link off went on playing it, and showed nobody as speaking. Claude, not put to a developer. The
Mac and the iPhone alone so far. The others were read in their code on 2026-12-27, and none was tested:

- Linux, and Windows by its shared code, are to get it. `audioReceiver` in `call_engine.cc` takes the
  link's first audio transceiver, and deafening, the volume and a host's mute of a guest all go
  through it. So a guest with a changed page may still be heard by a host there who silenced them.
- Android is to get it for the volume and the mark for speaking, which read the first audio track
  alone. Its deafening mutes the whole speaker, so it holds.
- The guests' page needs no change: `setPlaying` in `engine.js` switches every audio track of the
  link, and one that comes later starts as the link stands.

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
- That the author written inside an event is its MLS sender. MDK 0.21.0 refuses any other:
  `validate_app_payload_for_sender` in `crates/cgka-engine/src/app_payload.rs`, with a test of its
  own, read on 2026-12-27 and not run.
- So nobody outside the group can open, read or alter a link, a relay included, and no member can
  send an event as another or listen without a member being listed for the link.

What encrypts a link, measured on 2026-12-27 between two links of the Mac's WebRTC build: DTLS 1.3
with `TLS_AES_128_GCM_SHA256`, and SRTP with `AES_CM_128_HMAC_SHA1_80`. The keys are made anew for each
link and never travel in an event, so an account's key that is stolen later opens no recorded call.

What is not authenticated:

- Which device of an account sent an event. MarmotKit names the account only: its received
  message has a `sender` and no device, and its README lists members as accounts with a count of
  devices [2]. Any device that holds the account's key in the group can join as that account,
  under any session.
- The timestamp. It is the sender's own clock, so a member can make an old event of theirs look
  fresh, which gains them nothing a new event would not.
- Who is in the room, for a device outside it: the hint above.
- That a fingerprint is the sender's own. A description names no account, so a member can hand on
  another's as theirs, an unknown key-share attack [71]. Mallory sends Alice's offer to Bob, and Bob's
  answer to Alice. Alice and Bob are then linked to each other, and each sees Mallory's name on the
  other's voice. Nobody outside the group hears anything by it. The same holds in a guest room, among
  those with the code. Found by reading on 2026-12-27, not run, see [Open](#open).

What every member of the group learns, in the room or not: who joins and leaves and when, and the
network addresses in each description, which are the device's addresses on its own network and,
through the STUN server, the address its router shows the internet.

Not checked: which DTLS version and ciphers a link gets on Linux, Windows and Android, with a guest's
browser or between two platforms; what a relay can tell a call's events from a chat's by, such as
their size and timing.

### The Mac and iPhone build

| Part | Decision | Why |
| --- | --- | --- |
| WebRTC build | `livekit/webrtc-xcframework` 150.7871.10 [5], a binary target of `KannuCore` pinned by the checksum of its archive | See below |
| Where WebRTC is used | One file, `Calls/WebRTCCallEngine.swift`, behind the protocol `CallEngine`. The room's rules are in `VoiceRoomModel` | The rules are tested against a fake engine, and another WebRTC build replaces one file |
| Candidates | Only UDP. A description goes out when candidate gathering is done, or after 2 seconds with those found | One offer and one answer per pair. Where the STUN server does not answer, a description waits the whole 2 seconds, measured between two Linux peers, see [What the network lab showed](call-tests.md#what-the-network-lab-showed). Not measured on the Mac |
| STUN server | `stun:stun.cloudflare.com:3478`, in `KannuConfiguration.defaultStunServers` | Two devices behind different routers can try to reach each other. Akira picked Cloudflare's on 2026-12-17, over Google's, none, or one of Kannu's own, see below |
| Session | A new random one at every join, never stored. A join sent again after a pause keeps it | MarmotKit names no device, and an event for an earlier stay in the room finds nobody |
| Where the room lives | One `VoiceRoomModel` for the account, beside the chat list | A call goes on while another chat is open, and on the iPhone while the chat list is |
| A join under way | Since 2026-12-23 leaving, or entering a guest room, ends it: the join looks after each wait whether it is still the newest tap, and stops if not. The engine starts and stops in the order asked, through `EngineSwitch`. Since 2026-12-26 entering another room goes on once the engine is stopped, with the leave on its way, and `leave()`, which the Leave button and the app's quit use, returns once every leave was sent or could not be. While a join is under way the room's bar has Cancel | The last tap wins, however late a relay, the member list or the answer about the microphone is |
| A pause | Since 2026-12-23 `PauseWatch` reads the clock every 5 seconds while the device is in a room. More than 60 seconds between two looks is a pause, whatever caused it, so also a Mac that slept | No news from the system is needed, and none has to be trusted to arrive |
| Mute and deafen | Since 2026-12-26 two choices in `CallChoicesModel`, by [Mute and deafen](#mute-and-deafen). `TalkGate` lets nothing out from the moment of the tap. The engine that runs then takes the track off each link's sender and switches the sender off, so no packet goes out and WebRTC closes the microphone. Deafened, no link's track is played, whatever `setPlaying` said of it | The engine reads the newest choice alone, so two quick taps cannot leave it with the older. Seen in 150.7871.10: a sender that only lost its track goes on sending 50 packets of silence a second. One that is only switched off opens the microphone on Android and did not here |
| A lost link | Since 2026-12-26 `VoiceRoomModel` says its join again by the rule on a link that comes back by itself. It looks at each of `PauseWatch`'s looks, and counts by `ContinuousClock`, which goes on while the device sleeps and which nobody can set | The rule |
| Who speaks and who is muted | Since 2026-12-26 `WebRTCCallEngine.sound` gives what arrived on a link, the loudness from WebRTC's `LKRTCRtpSource` and the packets from its statistics. `SoundWatch` and `SpeechWatch` hold the rules, as Android's classes of those names do. For the person's own mark the loudness is `TalkGate`'s, of what is left after the processing of the microphone, while the gate is open | The rules on who is speaking and who is muted |
| Sound that is lost | Since 2026-12-26 `WebRTCCallEngine.received` puts RED first among the formats of another device's audio section, and an answer's own formats are set back to WebRTC's order | The rule on each sound packet carrying the one before it |
| When the window closes | Since 2026-12-23 the leave runs in a task of its own, so the 4811 goes out | See the guest rooms' row [When the view goes away](guest-rooms.md#the-mac-and-iphone-build) |
| A failed link | Since 2026-12-23 the model closes the engine's link when it fails, for whatever reason, takes the device's screen off show and ignores what the engine still says of that link | The rule on a failed link |
| Join | Since 2026-12-23 off while `ConversationModel.canJoinRoom` is false, with the guest room's Join and Make. A question that is up closes then, and its button does nothing | The rule on `canSend` |
| A change of the group | Since 2026-12-23 `Mapping` passes on what another member changed as `stateChanged`, and `localGroupCopyTerminated` and the change `group_disbanded` as `ended`. A join that waits for the member list reads it again when the group changed meanwhile | The rule on members. The list read before a change may still hold a member who is out |
| A description from another device | Since 2026-12-23 `WebRTCCallEngine.received` checks and cleans it before WebRTC gets it, for the voice room and guest rooms alike. A second audio section makes the link fail | The rule on one audio stream |
| Microphone | Asked for at the first join. Refused, the device does not join and says why. Since 2026-12-23 that alert has a button beside OK: on the iPhone it opens the app's page in Settings, through `UIApplication.openSettingsURLString`, and on the Mac it opens System Settings, whose way to the switch the text names: Privacy & Security, Microphone | Nobody sits in a room unheard without knowing. Claude found no address of the Mac's microphone page in Apple's documentation: the one `x-apple.systempreferences` address in the macOS 27.3 SDK, in EndpointSecurity's `ESClient.h`, opens the page for full disk access |
| What goes out | Since 2026-12-26 `TalkGate`, which `WebRTCCallEngine` hangs behind WebRTC's processing of the microphone as `capturePostProcessingDelegate`, for the voice room and guest rooms alike. It lets each 10 ms through or puts silence in their place. With the push-to-talk key up a Mac sends silence too, so the others are not shown it as muted. Since 2026-12-26 a gap of 200 ms in the sound, a microphone that was closed, throws away what was held back and open, or a key held while the last link went would send sound at the next with the key up | The echo canceller goes on hearing the room. Handed to the initialiser of `LKRTCDefaultAudioProcessingModule` the delegate is dropped, seen in 150.7871.10, so it is set afterwards. Sending nothing would close the microphone, and opening it takes the start of what is said |
| What finds speech | Since 2026-12-26 WebRTC's own detector, `VoiceActivityDetectorWrapper` with the network `rnn_vad` in it, compiled from source as the target `SpeechDetector` of `KannuCore`. The files are those of the commit that the framework is built from [18], as they are, with pffft and RNNoise from the commit of Chromium's libraries that WebRTC names, 488 KB together. Only the parts for Arm's processors are there, since MarmotKit's binaries have no others. It is optimised in a debug build too. `SpeechFinder` asks it, and only while speech is looked for | The framework exports nothing of it. Without optimising, 10 ms of sound took 0.51 ms on the M5 Mac, 20 times as long. How it is built is Claude's, not put to a developer |
| Sounds of the app's own | Since 2026-12-26, for both kinds of room: the sounds when people come and go, and those of the push-to-talk key, which only the Mac has. `ChimePlayer` makes the notes of Linux and Windows, and `WebRTCCallEngine` adds them to what WebRTC is about to play, as `renderPreProcessingDelegate` of the module that has `TalkGate`, set after the initialiser too. The key's sound comes as the key goes down and comes up, not after the release delay, and the end of a room lets go of the key without one. A last link is closed once a sound under way or waiting has ended and the speaker had 100 ms more, 500 ms in all at most, so a second sound that waits behind one can be cut. Meanwhile nothing of the microphone or the screen goes out on it, nothing of it is played or shown, and it goes on sending silence: its sender has lost the track and stays switched on. Stopping the engine waits for nothing. Not built: what a test of the microphone plays back | WebRTC calls the delegate with each 10 ms it is about to play, plays what it leaves there, and gives the same to its own echo canceller [66][67], so the others do not hear the sounds. Once the last link is closed it asks for no more, so the sound for the last one who goes would be cut. A sender that is switched off would close the microphone, and WebRTC would change its audio engine under the sound. The wait is Claude's, 2026-12-26, not put to a developer |
| Noise suppression as a choice | Since 2026-12-26 a switch in `CallChoicesModel`, on at first, which reaches both engines through `CallSound`. `WebRTCCallEngine` sets `setAudioProcessingOptions` of the microphone's track at every start and at each switch: echo cancellation, gain control and the high-pass filter on, the noise suppression as chosen, each on `automatic`. A release build for the iPhone has no switch and takes the choice as on | The system does its echo cancellation and its noise suppression in one, and WebRTC refuses the one without the other. See [Noise suppression](#noise-suppression). With the switch on, setting the options left the same at work as setting none, seen in 150.7871.10, so they are set always. That is Claude's, 2026-12-26, not put to a developer |
| The push-to-talk key | Since 2026-12-26, on the Mac alone: Carbon's `RegisterEventHotKey`, for the picked key alone, with Shift and with Control, or for the one combination picked with Control, Option or Shift. Any key but Escape, Return, Enter and Tab, alone or with Shift, which work the window it is picked in, and none with Command. It is asked for while the device is in a room with push to talk on. It counts as let go when the screen locks or sleeps, when another session takes the screen, at the room's end and after 5 minutes. A key macOS refuses is said in the room's bar, and nobody hears the person meanwhile | No permission question, where watching the keyboard needs the one for input monitoring, and no other key ever reaches Kannu. The cost, as on KDE: the program in front does not get the key meanwhile, Kannu's own chat included, which the menu says. Lari agreed to that on 2026-12-26: "I agree with both choices", this one and [finding speech from the start](#sending-while-the-person-speaks). No mouse button can be picked |
| The keys for mute and deafen | Since 2026-12-26, on the Mac alone, by [Keys for mute and deafen](#keys-for-mute-and-deafen) and asked for as the push-to-talk key is, with what macOS refuses said beside each. Each has a button beside it that takes it away, where Windows has one switch for both. In Kannu itself ⇧⌘M mutes and ⇧⌘D deafens, from the menu Call | Shift and Command are what Mac apps use where Windows' have Ctrl and Shift, and a menu's shortcut works under an open sheet or popover too. Lari, 2026-12-26: "yes, shortcuts are fine", the answer to "Are ⇧⌘M for mute and ⇧⌘D for deafen fine with you". The button is Claude's, not put to a developer |
| Choosing devices | Since 2026-12-26, on the Mac alone, by the Linux rows Choosing devices and A chosen device that is gone: `SystemAudioDevices` lists what CoreAudio has and tells of each change, and the engine hands the pick to WebRTC's audio module by CoreAudio's own name for it. A device macOS would not take for its default is left out | WebRTC leaves those out too, such as the device Microsoft Teams installs. The iPhone picks by its audio session |
| A device that is not there | Since 2026-12-26, on the Mac alone, in the bars of a room and in the sound menu: a line for a picked microphone or speaker that is gone or does not open, and one where there is none, with the sentences of Linux. Without a microphone the bars leave out the push-to-talk line. Since 2026-12-28 a picked device that is there and did not open is tried again once the list of its kind changes or the person picks again, the same device included. Not run with a device that refuses | A call on the system's default, or one without a speaker, must not pass unnoticed. The tries are those of the Linux row A chosen device that is gone |
| Other programs' sound | Since 2026-12-26 the module's `duckingLevel` is its lowest | Apple's voice processing lowers what else plays, a game or music. Claude, not put to a developer. Not heard |
| A room that ends by itself | Since 2026-12-26 an alert says that the account is out of the group, or that the guest room was ended or the device put out of it | Or the call is gone without a word. Claude, not put to a developer |
| Volume | Since 2026-12-26 a button with the percent in each person's row, in a guest room too, which opens a slider. `CallEngine.setVolume` sets the volume of the source of the link's track | WebRTC keeps it while a host silences a guest, and gives it back after. Linux's own limit above 100 percent is not here: WebRTC's mixer limits, see [What the Linux tests showed](#what-the-linux-tests-showed) |
| Where these choices are | Since 2026-12-26 `CallChoicesModel`, one for the app, which gives both engines one `CallSound`. Kept in the app's own settings, `UserDefaults`, under `callChoices`: mute and deafen, push to talk, the three keys, the delay, the slider, the devices, the switches for the sounds and each account whose volume is not 100. A start that finds no account deletes them, and signing out is to do so once these apps have it | The volumes name people, and a headset its owner. The app on a test relay keeps none, so that it leaves the normal ones alone |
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
  own outside port [46]. The relay sees only the device's WebSocket, a TCP connection from
  another socket, so it knows the device's address but not the port a call comes in on.
- A STUN server on the Pi would carry the load. Each link asks again every 10 seconds for the
  whole call, and stops after 2 minutes only on 2G, 3G or a mobile network of unknown kind
  [47][48]. A call of 10 devices asks 9 times a second, and each answer is 60 bytes with its
  headers, as coturn 4.19.2 in Docker and Cloudflare's server both answered: 4.3 kbit/s. coturn
  answered 627,709 a second on a desktop Intel 8700K [49]; a Pi 5 is not measured.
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
- [Guest rooms](guest-rooms.md#what-the-tests-showed) has the tests of both rooms together, the
  counts and the builds.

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
- The counts and the builds are with [the guest rooms](guest-rooms.md#what-the-tests-showed).

On 2026-12-26, on the M5 Mac, for what goes out, the push-to-talk key, the devices and the volume. No
microphone and no speaker was opened:

- A made-up tone in the microphone's place, from one engine to another over loopback. With the key up
  the other played nothing and the packets went on. With it held the tone arrived, at 200 percent
  with four times the energy, which is twice as loud, and at 0 nothing did. Silenced and heard again
  the volume was what it had been. A mute let nothing out.
- `SpeechFinder` on six of macOS's own voices, four in English and two in Finnish, 11 to 13 seconds
  each, at four levels over 30 decibels, clean and with noise at -65 and -55: 0.7 percent of the
  speech was lost on average. Of 420 starts after a pause 403 lost nothing. The worst were two voices
  30 decibels down in noise at -55, with 19 and 23 percent lost. Made-up clicks of a keyboard opened
  it for 0 to 6.6 percent of the time. Noise and a hum at -60 or less never did, and at -50 and -40
  for the first 6 seconds. It takes 0.07 percent of a processor core.
- macOS gave the key F20 without a question. The presses were events the test sent its own process.
- The menu and a person's row were looked at in pictures drawn off the screen.
- The unit tests passed, and both apps build.

Not tried: a real microphone, a real voice, a real key press with another program in front, a change
of device in a call, the signed app in its sandbox, and any of it on an iPhone.

Later on 2026-12-26, on the M5 Mac, for links that come back, who speaks, who is muted, mute,
deafen and their keys. No microphone and no speaker was opened:

- Between two engines over loopback: a tone in the microphone's place 24 decibels below the loudest
  was read as 24 at the other end. Muted, no packet went out in half a second, the checks of the
  connection went on and the link stayed. Unmuted, the tone was back. An engine that was muted before
  the call sent nothing from the start, on a link it offered and on one it answered. WebRTC's audio
  module, which had no device in the tests, recorded only while the engine was not muted.
- With made-up noise a sound packet had 148 bytes, and 72 when the other end did not name RED. So
  each carried the one before it. No packet was lost in the test.
- The rules ran against the fake engine and the fake chat service: the four joins and their end, no
  relay, a leave, a removal, both ends saying their join at once, the marks, `here`, and the 12
  minutes of the record. For the most part they are Linux's tests of the same rules.
- macOS gave two keys at once without a question. The presses were events the test sent its own
  process.
- The new rules were broken on purpose in a copy, in 90 ways, one at a time. At first the tests missed
  10, among them a stay that began with what the last one knew of the others, and an unknown event kind
  read as an answer. Eight got a test, and one was a line that did nothing and is gone. The last stays
  missed: a sender that is switched off and keeps its track, which made no difference here, see Mute
  and deafen in the table above.
- 403 unit tests passed, and both apps build. The relay tests of calls and guest rooms passed against
  nostr-rs-relay on the Mac itself, with no `here` and no link that is lost in them.
- The buttons, the marks in a person's row and the menu were looked at in pictures drawn off the
  screen.

Later on 2026-12-26, on the M5 Mac, for WebRTC's speech detector in place of the `SpeechFinder`
above, which was Kannu's own. Both ran behind the same gate on the same sounds, with no noise
suppression before them. No microphone and no speaker was opened:

- The detector compiled from source against the one inside the framework, called by its place in the
  file for the test alone: 252381 pieces of 10 ms, at 16, 24 and 48 kHz, of voices, recorded sounds
  and ringtones. They differed by 0.06 of certainty at most, and 5 pieces fell on another side of a
  threshold.
- 15 of macOS's own voices, 6 in English and 9 in Finnish, at 20 to 55 decibels below the loudest,
  most with noise under them: Kannu's own lost 0.0 to 0.7 percent of the speech on average and 1.9
  at most, WebRTC's 0.3 to 0.7 and 2.9. At 60 below, Kannu's own lost 3.4 and 13.9, WebRTC's 0.5 and
  1.4.
- A whispering voice: Kannu's own lost 0 to 6 percent, WebRTC's 31 to 100.
- 40 seconds each of 13 sounds that macOS ships, such as rain, a train and many people talking:
  Kannu's own was open for 15 to 100 percent of the time, WebRTC's never for ten of them and for 2,
  4 and 5 percent for the others. Music opened both nearly all the time.
- Made-up clicks of a keyboard and a mouse opened neither. A fan that starts opened Kannu's own for
  20 percent of the time, WebRTC's never. A made-up vowel held for 15 seconds was cut after 6 by
  Kannu's own and by WebRTC's not at all.
- WebRTC's is no better at everything: a made-up hum of 100 Hz kept it open for 90 percent of the
  time, Kannu's own for 20, and a steady hiss opened it for up to 25 percent of a minute.
- 10 ms of sound took it about 0.03 ms with other work on the Mac, 0.3 percent of a processor core.
- Between two engines over loopback a made-up vowel in the microphone's place opened the gate, and
  faint noise did not.
- The rules were broken on purpose in five ways, one at a time: other thresholds, a detector kept
  when the rate changes, pieces of another length. The tests missed one at first and miss none now.
- 406 unit tests passed. The Mac app, the iPhone app for the simulator and for an iPhone build, the
  last in a release build too.

Not tried: a real microphone or voice, what the system's noise suppression makes of these sounds
first, and any of it on an iPhone.

Not tried: any of it in the running app, the shortcuts and holding one among them. Nor a real
microphone, a network that drops, a call with another platform, a real key press with a game in
front, and any of it on an iPhone.

Later on 2026-12-26, on an M3 Pro Mac, trials for what the Mac lacks beside Linux and Windows. Two
small programs of their own, not kept, linked two ends in one process over loopback, with WebRTC
150.7871.10 and no audio device:

- `renderPreProcessingDelegate`, set after the initialiser, was called 100 times a second, at 48000 Hz
  with one channel, and got the other end's sound. From 0.3 seconds after the only link was closed it
  was not called again. That a sound added there is played was read in WebRTC's source [66][67] and
  not measured, since without a device nothing gives out what is played.
- With the noise suppression off and the rest on `automatic`, WebRTC took the option during the call,
  and named its own echo cancellation and gain control as the ones at work in place of the system's.
  With all of it on `automatic` again it named the system's. The system's echo cancellation without its
  noise suppression was refused. After the last change the microphone's sound still reached the place
  of `TalkGate`.
- A renderer on the other end's track went on getting its sound, as loud as before, while the track was
  switched off and nothing of it was played. A test of the microphone needs that.

Not tried: a real microphone or speaker, the system's own processing at work, and two audio engines in
one app, which a test of the microphone during a call would need.

Later on 2026-12-26, on an M3 Pro Mac, for the state of the call, the people under a chat in the list
and the lines on devices that are not there:

- What the call says ran against the fake engine, in a voice room and in a guest room. The rule was
  broken on purpose in four ways, one at a time: a failed link looked at before one being opened, one
  being opened before one connecting again, the voice room never saying that it connects again, and
  the guest room saying it of a failed link. The tests noticed each.
- The bar at the bottom, the people under a chat and the sound menu were looked at in pictures drawn off
  the screen. With the buttons beside the title a list 280 points wide, the narrowest, showed nothing of
  the title, and one of 320 its first two letters. So the buttons stand under it.
- 407 unit tests passed. The Mac app and the iPhone app for the simulator built.

Not tried: any of it in the running app, VoiceOver, a picked device that is taken away and any of it on
an iPhone.

Later on 2026-12-26, on an M3 Pro Mac, for the sounds of a call:

- The tones ran in unit tests as a speaker takes them, 10 ms at a time. Who comes and goes ran against
  the fake engine, in a voice room and in a guest room, and the key's sounds against made-up keys.
- Between two engines over loopback with no audio device, a sound asked for while linked was taken up
  and ended. With one of 300 ms asked for right before the only link was closed, the other end got
  silence, packets that say 127, and the close took at least 350 ms. With the key's of 80 ms it took
  150 to 400 ms, so a link that carries nothing still plays. Stopping the engine did not wait. No
  sound was measured as played: without a device nothing gives that out.
- The rules were broken on purpose in 19 ways, one at a time, and the tests noticed each.
- 419 unit tests passed. The Mac app and the iPhone app for the simulator built.
- The sound menu with its new switches was looked at in a picture drawn off the screen.

Not tried: the sounds by ear with a real speaker, whether the others hear them through a real
microphone, the switches in the running app, a last link that closes while another is still being
opened, and any of it on an iPhone.

Later on 2026-12-26, on an M3 Pro Mac, for the switch for noise suppression. No microphone and no
speaker was opened. Without an audio device nothing processes a real microphone, so the tests read
what WebRTC's `audioProcessingState` names as at work on an open link:

- Setting every part on `automatic` left at work what setting none did: the system's echo
  cancellation, noise suppression and gain control, and WebRTC's high-pass filter. Setting none was
  tried with a test that was not kept.
- With the switch off, in a call and from before it, WebRTC named its own echo cancellation and gain
  control, and no noise suppression. With it on again it named the system's. Sound went on arriving
  at the other end, after a switch in the call and with the switch off from the start.
- Switched off while muted, when no link had the microphone's track, the choice took hold at the
  unmute, and the microphone was not opened for it. Tried with a test that was not kept.
- The rules were broken on purpose in 5 ways, one at a time, and the tests noticed each.
- 420 unit tests passed. The Mac app and the iPhone app for the simulator built, the iPhone app in a
  release build too.
- The sound menu with the new switch was looked at in a picture drawn off the screen.

Not tried: a real microphone or speaker, the gap at the switch, how well WebRTC's echo cancellation
does on a Mac's speakers, the switch in the running app, and any of it on an iPhone or its simulator.

On 2026-12-26 the Mac's voice room was reviewed, and what the review found was changed the same day:

- With the rule on [one audio stream](#rules) as it was, an offer with `a=sendonly` gave the answering
  engine two audio transceivers. The one that received stayed switched on after `setPlaying(false)`
  and its sound was decoded, while the app read the other and found no loudness.
- The offer and the answer of 150.7871.10 name the header extension with each packet's loudness,
  `ssrc-audio-level`, unencrypted, also with `srtpEnableEncryptedRtpHeaderExtensions` set on either
  end or both, see [Open](#open).
- 435 unit tests passed, and the Mac app and the iPhone app for the simulator built.

On 2026-12-27 a small program outside the repository linked two connections of the Mac's WebRTC
150.7871.10 over loopback, with a video section alone, so no microphone and no STUN server. WebRTC's
statistics gave the version and the ciphers under [What is authenticated](#what-is-authenticated).
The formats it lists for sound give Opus `minptime` and `useinbandfec` and no `cbr`, see
[Open](#open). The 30 tests of `WebRTCCallEngineTests` passed the same day.

Not tried: the changes to the views, by eye or with a screen reader, a closed window while it is
shared, how much other programs' sound is lowered, and any of it on an iPhone.

Not shown, since only a real phone can: whether and when iOS pauses the app in a room, what WebRTC
reports about its links after that and how soon, a second join between two devices over a relay, and
the page the alert's button opens. Nor did anyone see the alert or press its button on the Mac.

Not tested: the STUN server, two devices on different networks, a phone on mobile data, more
than two devices with sound, and a call while the iPhone app is in the background. Not checked:
which network each device was on in the test of 2026-12-07, and which addresses the link used.

### Not built

- A new path for a link that still lives when a device changes network. The link fails first.
- A leave when the iPhone app is ended or a device loses its network: the others see the link fail.
  The Mac app sends one when it quits, since 2026-12-23, see [The chat](#the-chat).
- Removing a member. The apps act on a removal, and no Kannu app can make one yet.
- Ringing, notifications and CallKit.
- A choice of microphone and speaker on the iPhone.
- Of [Voice as in Discord](#voice-as-in-discord) on the Mac and the iPhone: round 2 and the test of
  the microphone. On Android rounds 2 and 3.
- That a guest is muted by their own hand: nothing shows it.
- Push to talk on the iPhone and on Android.
- The relay for pairs of networks that cannot connect directly, a TURN server. The engine of the Mac
  and the iPhone and the one of Linux and Windows can use one, which only [the call
  tests](call-tests.md) do.

### Voice as in Discord

Akira, 2026-12-25: "also kannu should follow how discord is made per at least the voice features".
On 2026-12-26 Claude read all of Discord's support pages, compared them with the apps and asked
"Which part of Discord's voice features should Kannu get first?" Akira: "Call basics first", which
stood for four rounds, Linux and Windows before the others in each:

1. The basics of a call: deafening, mute before joining, keys for both, who is in a voice room in
   the list of chats, and the state of the call in the bar at the bottom. Below.
2. Screens: Windows shows and shares them, watching is a choice, full screen or a window of its own,
   a choice between several.
3. The microphone: sending only while the person speaks, the delay and the sounds of push to talk, a
   switch for noise suppression, a test of the microphone.
4. Android, then the Mac and the iPhone: what Linux and Windows had before, then round 1.

On the Mac round 3 comes before round 2: first the rest of round 1 and the sounds, then the switch for
noise suppression and the test of the microphone, then watching screens and the quality of a share.
Lari, 2026-12-26: "go with your picks, just update the docs", the answer to "Which options do you
choose" on this order, on [how a share starts](#the-mac-and-iphone-build-1) and on [the
iPhone](#noise-suppression). Claude had picked the microphone because voice is what Lari put first, and
because the test lets one person try a real microphone alone. If the test holds the rest up, the
screens go before it. Not put to Akira.

Left out unless Akira asks: the soundboard, voice filters, the overlay over games, the sound of a
shared screen, sharing a phone's screen, lowering other programs' sound while people speak, and an
alert when someone starts sharing. Where Discord's pages say nothing Kannu stays as it is: a person
alone in a room stays in it, nobody hears a sound at their own coming or going, a lost link comes
back by itself, and the app says before a join that it leaves another room.

The rules below are those of rounds 1, 2 and 3. Each is Claude's, 2026-12-26, for Linux and Windows,
which share them. Android has those of round 1 since the same day, apart from the keys. The Mac and
the iPhone have since that day those of round 1, [the keys](#keys-for-mute-and-deafen) on the Mac
alone, [Sending while the person speaks](#sending-while-the-person-speaks), the sounds when people
come and go and the switch for [noise suppression](#noise-suppression), on the iPhone in debug builds
alone, and the Mac the sounds of the push-to-talk key.

#### Mute and deafen

Deafened, a person hears nobody and nobody hears them. Discord's page on keybinds calls it "Toggle
your output's playback on or off. Also disables your mic" [60].

- Mute and deafen are two choices of the person on the device, like push to talk: they hold in every
  room, a guest room's too, before a join, after a leave and at the next start of the app, until the
  person changes them or signs out. Before, each join began unmuted. Discord shows both beside the
  person's name at all times, in a call or not.
- A person who joins muted or deafened is so from the first moment: the choice reaches the engine
  before a link is opened, and the microphone is not opened at all.
- Deafened, the microphone is closed as by a mute, and every link's sound is off, a link opened later
  included. The links and their packets go on, so who speaks still shows.
- Hearing again goes back to how mute was before. Unmuting while deafened ends both, since a person
  who wants to be heard wants to hear the answer. Discord's pages do not say what it does there.
- No sound says that someone came or went while the person is deafened.
- The others see "Deafened" in place of "Muted". Deafened guests and members in a guest room are
  shown as muted there, which is true: nothing in that room's events says more, and the guests' page
  would have to learn it.

What the others learn comes from the `here` event:

- A device in the room sends one a second after a switch, so that several quick ones cost one event.
- It sends one a second after its offer or answer to another device too, while it is deafened, so a
  device that joins later learns of it.
- It sends one when it has sent the room nothing for 5 minutes.
- One that MarmotKit refuses, or that is due while the app knows it has no relay, goes out at a try
  every 5 seconds.
- Each has the next `n` of the stay. A device takes `deafened` from the highest `n` it has had from
  that session and passes over a lower one, since relays keep no order.
- For its age and its sender the rules are those of a join. Like any other event, it shows that its
  device is in the room. To a link that has failed it does nothing.

#### Who is in the room, from outside

- Under a chat with people in its voice room, the list of chats names them, one on a line. In the
  room this device is in, the person is first, as "You", and each line has the marks of the room:
  who speaks, who is muted, who is deafened. In any other room there are names alone, since nothing
  tells the rest.
- A device goes on the record of a room at its join, offer, answer or `here`, if that was sent in
  the last 12 minutes by its sender's clock, and no more than 60 seconds in the future. It stays
  until its leave, or until 12 minutes have passed since the newest of them was sent. So a device
  that crashed is gone after 12 minutes at the latest, and one lost `here` takes nobody off.
- An app that starts learns of the people in a room from what Marmot brings of the last 12 minutes,
  and of the rest within 5.
- The Mac and the iPhone keep the record and name the people by these rules since 2026-12-26, in the
  list of chats and above a group's messages. They keep those of a room on record when they leave it,
  also those they had no link to, and record 8 devices of one account at most. Linux records the
  connected ones alone when it leaves, so a device listed there can go missing until its next
  `here`.
- A guest room's people are not named in the list: only the devices in it can read who they are.

A `here` costs each person in a room 12 events an hour at most. Nothing shows them in the chat.

#### Keys for mute and deafen

- In Kannu's own windows Ctrl+Shift+M mutes and Ctrl+Shift+D deafens, and each again ends it, as in
  Discord [61]. On the Mac they are Shift+Command+M and Shift+Command+D. They work in a room, and in a chat with a voice room, where the buttons show it, and
  under an open dialog or menu too.
- In a game or any other window a key for each does the same, once the person has picked one. Discord
  has none at first either. An app listens for them only while the device is in a room, by the same
  rules as for the push-to-talk key.
- A key counts when it goes down, and holding it does nothing more.
- On Linux the desktop gives the keys, so a switch in the room's controls asks it for them. On
  Windows and the Mac each is picked in those controls, as the push-to-talk key is, and no key does
  anything while the app waits for that press. One key does one thing: a key
  picked for a second one leaves the first. Only the push-to-talk key is not taken for them while push
  to talk is on, since without it nothing would keep the microphone closed.

#### The state of the call

The bar at the bottom, which shows the room whichever chat is open, says how the call is. The first of
these that is true of any device in the room:

| Shown | When |
| --- | --- |
| Connecting again | a link that was connected is lost and may come back by itself |
| Connecting | a link is being opened for the first time |
| Not connected to everyone | a link has failed for good |
| Connected | every link is connected |
| Nobody else is here yet | there is no other device |

It says so in a guest room too.

The Mac and the iPhone, since 2026-12-26, say it beside the room's name in its own chat too, and
where the list is out of sight, on the iPhone or with the Mac's sidebar hidden, another chat has the
bar at its foot. Claude, not put to a developer.

#### Watching a screen

What goes on a link stays as [Screen sharing](#screen-sharing) has it.

- Watching is a choice, as Discord's "Watch Stream" is. No shared screen opens by itself. The row of
  a device that shares has the button "Watch screen", which is also how the others see that it
  shares. While its screen is watched the button says "Stop watching".
- One screen is shown at a time. "Watch screen" on another row changes to it, in the place where the
  first one was shown.
- When the watched share ends, its picture goes, and no other opens in its place. A share that the
  same device starts later has to be watched anew. So does one the person comes back to after
  leaving the room.
- Pictures that stop are not yet the end: a picture's way may be cut for a moment, and nothing on the
  link tells that from a share that ended. The device goes on watching for 10 seconds without
  pictures, and as long as the other device is being connected again.
- A picture of a screen nobody watches here is not decoded for a view. It still arrives, since
  nothing tells the sharer who watches: each device in the room costs the sharer an encoding and an
  upload, watched or not. Open: a word of the watcher's on the link itself, which every app and the
  guests' page would have to learn.
- The picture is shown in the room, in a window of its own or on the full screen. Buttons on the
  picture change between them, and a double click goes to the full screen and back. Escape leaves the
  full screen, which goes back to where the picture was.
- While the picture is not in the room, a line there says where it is, with the button "Show it
  here". Closing its window brings it back too. The window closes when the watching ends, and stays
  as another chat is opened.
- The buttons on the picture come with the pointer or the keyboard and go 3 seconds after the last of
  either. On the full screen the pointer goes with them.
- In a window of its own the picture can stay on top of other windows: on Windows by a button on it,
  on Linux from the desktop's own menu of the window, since under Wayland no app can ask for it
  through Qt.
- Zoom works the same in all three places, and starts whole in each.
- The keys that mute and deafen in Kannu's window work in the picture's too.

#### Sending while the person speaks

Without push to talk a device sends the microphone's sound only while the person speaks, as Discord's
voice activity does [62]. Before, everything the microphone recorded went out.

- At first the device finds speech by itself, as Discord's "Automatically determine input
  sensitivity" does. WebRTC's own detector reads each 10 ms of what the echo canceller, the noise
  suppression and the gain control left. Speech begins with one of more than 80 percent certainty,
  and lasts while they stay above 50, and for 0.6 seconds after the last such.
- With that choice off, everything as loud as a slider says goes out, and what follows within 0.6
  seconds. The slider goes from 20 to 100 decibels below the loudest there is and stands at 50 at
  first. At 100 all sound goes out, also the quietest: for music, or a voice the detector misses.
- What goes out is 60 ms late, so that the start of the first word is in it. Discord names 200 ms for
  its own. With push to talk, and with everything sent, nothing is held back.
- In between the device sends packets of silence, 50 a second. So the others do not take the person
  for muted, and a phone or a guest needs to know nothing of it.
- The person's own mark for speaking shows only while their sound goes out.
- Beside the slider a bar shows how loud the microphone is, by the same measure, and whether the
  sound goes out. It moves while the device is in a room or a test runs. The microphone is never
  opened for the bar alone. On the Mac and the iPhone it moves in a room only while a link sends,
  since WebRTC records for a link alone, and the bar's text says so.

Measured on 2026-12-26, on one recorded voice of 11 seconds at four levels, 40 decibels apart, with
and without noise under it, and on both moved up and down in pitch: 0.4 percent of the speech is lost
on average and 1.2 at most. 9 of 10 words lose 10 ms of their start or less, the worst 30. Clicks of
a keyboard open it for up to 8 percent of the time. A steady hum passed for speech in some of the
made-up cases, and is then sent, as before. It was not tried on other people's voices or languages.

The Mac and the iPhone, since 2026-12-26: the rules are these, the 60 ms, the 0.6 seconds, the slider
and the bar among them. That the device finds speech by itself from the start is Lari's decision too,
2026-12-26: "I agree with both choices", the answer to whether they agree with that and with
[the push-to-talk key](#the-mac-and-iphone-build). Claude had said to try it with a real voice first,
and that sending everything is the safer start should it cut off words. The rest here is Claude's,
not put to a developer.

WebRTC's detector finds the speech there too, by the same numbers: Akira, 2026-12-26, "yes", the
answer to "Shall I build the desktop's voice detection into the Mac and iPhone app as its own pull
request?", after "shouldnt kannu use the same one on mac that i have on desktop voice detection or
is mac one better". Not put to Lari. The WebRTC build for Apple's systems hands its detector to
nobody, so `KannuCore` compiles it from WebRTC's source, see
[The Mac and iPhone build](#the-mac-and-iphone-build). Earlier that day these apps had one of
Kannu's own, which let through more of what is no speech and cut a held note after 6 seconds, but
heard a whisper, which WebRTC's mostly does not. WebRTC's reads the sound after the system's own
echo cancellation and noise suppression, and with the [switch](#noise-suppression) off after
WebRTC's echo cancellation. Both are measured under [What the tests showed](#what-the-tests-showed).

#### Noise suppression

WebRTC takes steady noise out of what the microphone records, as it did before, and a switch turns
that off, on at first, as Discord's does [64]. On Linux and Windows it holds from the next 10 ms on.
WebRTC's is not Discord's Krisp, and leaves more of a keyboard or of another voice.

The Mac and the iPhone have the switch since 2026-12-26, and there it does more. Their noise
suppression is the system's, which comes with the system's echo cancellation or not at all. With the
switch off WebRTC's own echo cancellation and gain control take over from the system's, and with it on
again the system's do. WebRTC then makes its audio engine anew, by its source [68], so a short gap in
the call's sound is to be expected. A switch made while muted holds from the unmute on. Not tried:
that gap, a real microphone, how well WebRTC's echo cancellation does on a Mac's own speakers, and
any of it on an iPhone.

On the iPhone the switch is in debug builds alone, and the
[test of the microphone](#testing-the-microphone) is to be too, until someone has tried both on a
phone. The iPhone app is installed as a debug build today, so Kannu's developers can try them, and a
release does not get them untried. Lari, 2026-12-26, in the answer under
[Voice as in Discord](#voice-as-in-discord). Not put to Akira. A release takes the choice as on, also
where a debug build before it kept it off, since it has no switch to turn it on again. That is
Claude's, 2026-12-26, not put to a developer.

#### Testing the microphone

- A button starts a test, in a room or not, as Discord's "Let's Check" does [65]. The person says
  something, pauses, and one second later hears it as the others would: after all that WebRTC does to
  the sound, after the rule for what goes out, and through the codec. Then the next sentence.
- Played back while the person still speaks, the echo canceller took 6 to 36 percent of the speech
  for an echo in a measurement of 2026-12-26, and without it a speaker howls. So it comes after a
  pause. Discord's page does not say which it does.
- A sentence is kept from half a second before it, for 10 seconds at most, in memory alone. What is
  said while it plays is not kept. Nothing leaves the device: the test is two links of its own to
  itself, on the loopback addresses.
- With push to talk on, the test takes the key as held.
- In a room nobody there hears the person during a test, and they hear nobody. The others see them as
  muted. Afterwards it is as it was before.
- A test uses the chosen microphone and speaker, and goes over to others as they are picked.
- When the microphone gives nothing but digital silence for 3 seconds, or cannot be opened, the test
  says so.
- It ends with the button, when its menu is closed, and after 5 minutes at the latest.

The menu for the microphone, the speaker, push to talk and all of this opens beside the voice room's
buttons, also before a join, so that a person can try it all alone.

Tried on 2026-12-26 in the Windows 11 virtual machine, whose microphone is silent, with a second
device in the room that counted what came from Windows in 3 seconds: 269 packets with nobody
speaking, none while a test ran and 269 after it. With push to talk none came with the key up, 259
with it held in another program's window, and none once the 1.5 seconds of the slider were over. The
test said that the microphone gives no sound. The choices were there after a restart, and in a low
window the wheel and the keyboard reached the menu's end. Not tried: a real microphone on either
platform, and the sounds of the key, by ear.

## Screen sharing

Built for Mac and iPhone on 2026-12-08: the Mac shares, both show a shared screen. Built for
Linux on 2026-12-13: it shares and shows, see [Screen sharing on Linux](#screen-sharing-on-linux).
Built for Windows on 2026-12-26: it shares and shows, see
[Screen sharing on Windows](#screen-sharing-on-windows).
Every rule and row in this section: Claude, 2026-12-08, apart from those that name another day.
Android implements the same rules.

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
2026-12-23. The Linux and the Windows app send VP8 alone since that day, and both have the three
qualities, Windows since 2026-12-26. The rest is not built yet:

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
| Quality of a share | Not built. The three of Linux's row [Quality](#screen-sharing-on-linux), with Normal at first, changed while sharing too. The capture takes the new size and rate as well as each link | One table for every app. Kannu sets no limit for the bitrate on the Mac today, and WebRTC's own for Normal's size is the same 2.5 Mbit/s. Claude, 2026-12-26 |
| Movement or sharpness | Not built: every link keeps the rate and the size, as under Busy encoder. Once there is a choice a share starts with sharpness, as it goes out today, and the person can change it while sharing | Text and code stay readable, and nothing changes for who shares now. Lari, 2026-12-26, in the answer under [Voice as in Discord](#voice-as-in-discord), not put to Akira. The other apps start with movement, which is looked at again for the Mac once it was measured there. The headers of this WebRTC build have no content hint, by which Linux and Windows tell it which of the two a share is. For movement WebRTC takes the picture for no screen's and keeps the rate [69][70], which here `degradationPreference` and a source made with `forScreenCast: false` might do. Read in the source and not tried. Claude, 2026-12-26 |
| What the picker allows | One display, one app or one window. The whole display stays on offer: Akira, 2026-12-10, "Yes, keep it", when asked "Should the Mac's sharing picker keep offering the whole display?". Changing the content from the menu bar while sharing is switched off | A full-screen game or the whole desktop is shared as a display. The running capture is not moved to new content |
| Drawing | The call engine hands the decoded pictures on as pixel buffers, and a view of the app draws them with `AVSampleBufferDisplayLayer` | WebRTC stays in the one file that imports it |
| Which screen | The first sharing device in the room's list | Choosing between two shares is not built |
| iPhone | The app also turns to landscape, a tap on the screen fills the display with it, and the phone stays awake while it shows a screen | A Mac's screen is wide, and a watcher does not touch the phone |
| Tests | A source of generated pictures stands in for the screen | A test never captures the screen and never brings up the picker |

Not built: sharing from the iPhone, the sound of what is shared, choosing between two shares,
zooming into a screen, and a choice of sharpness against smoothness.

Since 2026-12-26 a picker that is up when the room is left goes with it, a stream that says it has
stopped ends the share, the shown screen says whose it is, and its pictures are asked for anew when
its link is opened anew. A decoded picture is made into a pixel buffer only while something draws
it, in a buffer that is used again. Not tried: whether a closed window makes the stream say that it
stopped.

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
| Movement or text | Since 2026-12-23 the person who shares picks what the picture keeps when the computer or a link is too slow for both: smooth movement, which the Linux and Windows apps start with, sends smaller pictures; sharp text sends fewer. It is WebRTC's content hint of the track, `kFluid` or `kText`, changed while the share runs with no new offer. Each link's encoder gets the picture at the size it asks for itself, so a slow link makes only its own picture smaller. A link that allows about 100 kbit/s or less may keep a large picture that comes slowly: WebRTC sent it 30 kbit/s, about one picture in three seconds, and asked for no smaller one within a minute in 2 of 19 runs at 100 kbit/s, measured with the engine's tests on 2026-12-23 on the CachyOS desktop at a load of 18 to 32. At 200, 300 and 400 kbit/s it asked within 7.3 seconds in all 24, at a load of 20 to 28 | A game or a video needs the one, a page or code the other, and no source tells which is shared. WebRTC's own source gives every encoder the smallest size any of them asks for. Claude, 2026-12-23 |
| Where the two are picked | A button beside the one that shares, shown while this device shares. Both choices hold for later shares and rooms until Kannu quits, and are not written down | A choice made for one game would surprise in the next day's meeting. Claude, 2026-12-23 |
| Codec | Since 2026-12-23 VP8 alone, encoded and decoded by libvpx, with its rtx, red and ulpfec entries. An offer that names H.264 first, as the Mac's does, is answered with VP8. Until then H.264 through OpenH264 came first. Not built yet, Claude, 2026-12-23: after VP8, the format of the computer's card, with the mark when Linux cannot show it, and AV1 once it is measured | [Video format and quality](#video-format-and-quality), [Which format goes which way](#which-format-goes-which-way) |
| Drawing | The engine hands each decoded picture of a link a view watches across the C API as a plain buffer of 4 bytes a pixel, `KannuCallPicture`, and none of a link nobody watches. `ScreenFeed` in `kannu_models` keeps the newest as a `QImage`, with at most one hand-over to the UI thread queued, and `ScreenView`, a `QQuickItem` in C++ in `kannu_views`, draws it with a scene graph image node, where `ScreenZoom` puts it, on black: in a band 16:9 of the width and at most 360 pixels high under the voice room's bar, or since 2026-12-26 over all of a second window, `ScreenWindow.qml` | No new dependency. An image node draws under both the GPU renderer and the software one the pictures of the views use; an image provider would reload by address for every picture |
| Which screen | Since 2026-12-26 the one the person picks with "Watch screen", see [Watching a screen](#watching-a-screen), and none before. From 2026-12-23 until then the first sharing device was shown unasked | Which screen a device shows is its own choice, by the rules above. Akira, 2026-12-25: "also kannu should follow how discord is made per at least the voice features" |
| Zoom | Since 2026-12-23. A shown screen starts whole, fitted and centred. It can be drawn up to 8 times that size, and the band it is drawn in keeps its size. The mouse wheel and a touchpad's pinch zoom around the pointer, a wheel's notch by a quarter. Dragging with the mouse and scrolling with two fingers on a touchpad move it. Over a whole picture, which cannot move, two fingers scroll the room's bars where those scroll. With the keyboard on the picture, which a click or Tab puts there, plus and minus zoom around the middle, the arrow keys move it by an eighth of the band, and 0 shows the whole picture. While it is zoomed, a "Whole picture" button in its corner does the same as 0. An edge of the picture never comes further in than the band's edge, or than the middle leaves it when the picture is narrower than the band. A zoom holds while that screen is shown, also when the picture or the window changes size, and another screen starts whole | A screen of 1920 by 1080 pixels is drawn in a band at most 360 high, where small text cannot be read. 8 times that is a little under 3 of the band's pixels for each of the picture's. The sum is `PictureZoom` in `kannu_core` since 2026-12-26, which Windows shares, and the tests hold it to this row. Claude, 2026-12-23 |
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

### Screen sharing on Windows

Every row: Claude, 2026-12-26. What a link carries, the three qualities, movement or text and how a
still screen is sent are the shared code's, as [Screen sharing on Linux](#screen-sharing-on-linux)
has them.

| Part | Decision | Why |
| --- | --- | --- |
| What is shared | What the person picks in Windows' own picker, `GraphicsCapturePicker`: a screen or a window. The whole screen stays on offer | Kannu never lists windows itself, as on Linux and the Mac |
| Capture | `CapturedScreenSource` in `src/windows/app`: Windows.Graphics.Capture with a `Direct3D11CaptureFramePool` on a thread of its own, behind the same `ScreenSource` as the desktop's portal on Linux. It takes the newest picture, at most as many a second as the chosen quality sends, copies it out of the graphics card and hands it to the engine. Without a graphics card Windows' own software one does it. The pointer is in the pictures | The picker gives its choice to this interface alone. WebRTC's `WgcCapturerWin` takes a window or a screen that the app has listed itself |
| Windows' own border | Stays around what is shared | It tells the person what the others see. An app can only ask to leave it out from Windows 11 on |
| A window that changes size | The next picture has the new size | The pictures of the first size would cut a larger window |
| End of a share | When the shared window closes, or the graphics card goes, the share ends and the room shows it as over | The rules above |
| Picker closed | As on Linux: "Nothing is shared: no screen or window was chosen." | |
| Leaving while the picker is up | It takes the picker down, and nothing is shared. No call of Windows' ends it, so Kannu asks the picker's own window to close | It stood on after the room was left, and Kannu ran on behind it |
| Drawing | The engine's pictures go through `ScreenFeed` in `src/windows/models`, which keeps the newest, into a `WriteableBitmap` that a transform puts where `PictureZoom` says, on black, in a band as on Linux or over all of a second window | No new dependency, and the pictures come at most 60 a second |
| Tests | The rules of watching and the feed run on Linux too. The picker, the capture and the views have none and were tried in a Windows VM, see below | A test never captures the screen and never brings up the picker |

Not built on Windows: the sound of what is shared, and encoding on the graphics card.

Tried on 2026-12-26 in a Windows 11 VM without a graphics card, against a second device in a program
with no window:

- Sharing: a window reached the other device in its colours, also one that never changes, and at its
  new size once it had one. So did the whole screen. The room said that nothing is shared after a
  picker closed with nothing chosen, and showed the share as over once the shared window closed.
  Leaving the room took the picker down. Kannu's window did not close while the picker was up, and
  closed within 1 second while it shared.
- Watching: in the room, zoomed with keys, wheel and drag, in its own window, full screen from both
  and back, two shares one at a time, a share that ended, a narrow and a low window, dark and a
  contrast theme. A screen of 1920 by 1080 held Kannu at 160 MB over 3 minutes, and took about a
  third of one processor.

Not tried: a PC with a graphics card, a game, two screens, Windows 10, and a share between Windows
and an app of another platform.

## The face cam

Akira, 2026-12-31: "does face cam also work already", then "Yes, add face cam", the answer to "Shall
I add a face cam to the plan, right after the web version's voice works?". Nothing of it is built,
and building starts once Akira has tried a call in the web version and is happy with its voice.
Akira was told so with the question. The rules below are Claude's, 2026-12-31. Akira was told the
main ones that day and was asked about one, which names the answer.

What a person gets:

- A camera button beside the microphone's in the voice room, with the choice of camera next to it.
- **The camera is off at every join** and goes on only by that button. The first time shows the
  person their own picture and asks before anyone else sees it. Leaving the room turns it off, and
  so does a camera that is unplugged, with a line that says so.
- Their own picture is mirrored for themselves alone, and a mark in the room says the camera is on
  for as long as it is.
- The others' faces show in the room without a click, each with its name: Akira, 2026-12-31, "Yes,
  show them", the answer to "Should friends' faces show in the voice room by themselves, without a
  click?". The other option was a click for each, which is lighter during a game. Each can be
  hidden, for oneself alone. A shared screen keeps the large place, with the faces small beside it.
- A face and a shared screen can be on at the same time, from the same person too.
- Kannu keeps no picture of a camera and writes none to a log.

On a link:

- **The camera gets a second video section**, after the one for the screen, in every offer from the
  start and open both ways, as the screen's is. So turning it on or off needs no new offer and no
  event, and it counts as on and off by the pictures that arrive, by the rules of [On a
  link](#on-a-link).
- **The first video section stays the screen's.** The engines of today for Linux and Windows, the
  Mac and the iPhone, and Android each take the first video section of an offer for the screen and
  leave any other alone, as read in their code. So a new app's offer should give an app of today its
  voice and its screen as before.
- **A device sends its camera only where the other side's section is open both ways.** An app of
  today is expected to answer the second section as one it only receives on, which is WebRTC's own
  way with a section an app does nothing about, and would decode a face nobody sees. A link whose
  offer has one video section carries no camera, and the app says whose Kannu is too old to show it.
- The formats are those of [Which format goes which way](#which-format-goes-which-way), VP8 first. A
  camera is encoded once for all links where a shared screen is.
- **The voice comes first.** On a poor connection the faces get smaller or stop before the voice
  suffers, and a shared screen comes before the faces. The size, the picture rate and the bitrate
  are measured before they are set: in a room of six each device sends its face five times.

Tests send made-up pictures. No test opens a camera or brings up the question for permission.

The order, after Akira's trial call: first the rules on a link in the engine of Linux and Windows
and in the web version, run against each app of today, since a wrong step there costs the voice of
those who have not updated. Then the button and the faces in those three, then Android, then the Mac
and the iPhone, as [Order of work](#order-of-work) has the platforms.

Left out unless Akira asks: a blurred or changed background, a virtual background, filters and
recording.

Not checked: what an app of today does with an offer of two video sections when run, how much larger
the offer gets, what a phone's system does to the camera when Kannu is not in front, and what the
faces cost a computer while a game runs.

## The Linux app

Started on 2026-12-08 with its library, `kannu_core` under `src/linux/`, which chats through Marmot
C. Since 2026-12-09 it has view models, QML views and an app target, which was first started on
2026-12-12, on the test relay. Since 2026-12-10 it has the voice room, on WebRTC, tested between
engines in one process and between two accounts over a relay, not yet with the Mac. Since 2026-12-13
it has screen sharing, tested the same ways and once with the desktop's real picker, see [Screen
sharing on Linux](#screen-sharing-on-linux), not yet with the Mac. The plan below is Claude's of
2026-12-08, written on the Mac. The column Checked holds what a session on Akira's CachyOS desktop
found the same evening, by the command, file or source it names. The desktop runs KDE Plasma 6.8.4
(`plasmashell --version`).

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
| Library | `kannu_core`, a static library in C++20 that uses no Qt: the models, `ChatService` and `KannuClient`, which is the one class that calls Marmot C. The view models are a Qt layer over it, `kannu_models` below | The QML views need QObject view models, while the client below them could serve a Windows app on another toolkit, see [Code shared with Linux](windows.md#code-shared-with-linux) |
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
| The first key | Claude, 2026-12-25: the rules are those of [The first key](#the-first-key). The storage is opened again after a sign-out, and the new key is made in it: the window shows that it is signing out, then for a moment that it is loading, then the chats. "Use another key" opens the question before signing out, with its own first sentences and a password field for the other key, and "Use this key" in place of "Sign out". From there to the sign-in's own screen the window shows that it is signing out, never the welcome screen | A welcome screen between the two would offer to make a key that the other one is about to replace |
| Signing out | Claude, 2026-12-23: the rules are those of [Signing out](#signing-out). "Your key" holds the secret key, behind the button "Show secret key", and "Sign out", which opens the question. The question has the key's button too. Until every chat's admins are read, "Sign out" there cannot be pressed. The key is no text to select, only one to copy with its button, which marks it for the clipboard's history with KDE's `x-kde-passwordManagerHint`; it is hidden again once its dialog closes. What an app copied may go when it ends, and the mark asks the history not to hold it. On GNOME, and on X11 with a clipboard manager, it stays, read in the source of Mutter and of Qt 6.12.1 and not run. So once this account's key is copied, a line above the button says to paste it somewhere safe before Kannu closes, then to copy something else. While the clipboard still holds a key Kannu copied after signing out, the window does not close by itself: it asks the same, and names the key as that of an account signed out of earlier where it is one. "OK" leads to the welcome screen, with no new key made, and the window is then closed by hand. "Close anyway" says the same. The mark of a sign-out is written first, then the room the device is in is left, then the chats. Where the mark cannot be written nothing is begun: the error is shown and the room goes on. While signing out runs the window shows that alone, then what could not be done, with "OK": a short paragraph for each, of what is left and what the person can do. Closing the window waits until the next storage is open, which erases what the account left: the window stays, says that Kannu closes by itself, and does once the account and its data are gone. After 60 seconds it also offers "Close anyway", says that the key and the messages may still be on the device, and ends the app at once. A start after a sign-out that was cut off asks before it shows the chats, with "Stay signed in" and "Sign out". Joining or making a room that is on its way as the person signs out ends before the account goes: its microphone and speaker close at once, also while the room before it still waits for its relays, what is still to be sent is not sent, and what is being sent is followed by the leave. The mark of a sign-out, `marmot.sign-out`, and the lock that keeps a second Kannu out are files of Kannu's own beside the storage, so erasing the storage takes neither. The microphone and the speaker the person chose are forgotten with the account, and so are the choices for calls. Since 2026-12-28, Claude's and not put to a developer, a start that finds no account forgets them too, as on Windows, and at both a debug build empties its log of calls, `~/.cache/kannu/voice.log` | A selection would be copied without the mark. A headset's name can hold its owner's. An app that ended with its window left the storage until the next start, and for good where the person removed Kannu. What the end of a desktop session does with a window that stays was not tried. A join that ends after the leave would leave the device in the room for the others, with no account to leave it with. A key copied as the only one left was lost with the window that closed by itself. A line that said the next account's key was copied, with the earlier one's on the clipboard, could lose the next one for good. An app that ended between leaving the room and writing the mark would have started again with nothing said. One that ended once the account was gone left the picks, the choices and the log, which name people |
| A leave that is lost | Claude, 2026-12-23: a leave is a request that another member's device carries out. One that crosses another change to the group counts for nothing, and the account stays on the others' list. Marmot still counts the group as left, so nothing can tell that it was lost, and signing out deletes what would have asked again. After a group is left without signing out MDK asks again by itself (`auto_repropose_leave_request` in its source), so this holds for signing out alone. The question before signing out says it: "The others may still see you in a chat afterwards." No notice follows | A notice after every sign-out, since none can be told from another, would hide the real ones |
| App | 2026-12-09: the executable `kannu`, `app/main.cpp`, which hands `SessionModel` a `KannuClient` over `Configuration::standard()`. Built, never started in the session that made it. First started on 2026-12-12, see [What the Linux tests showed](#what-the-linux-tests-showed). Since 2026-12-13 its engine shares through the desktop's portal; not started since | Started for real it opens a window and reaches the keyring |
| Pictures of the views | 2026-12-09: `kannu_view_shots`, which loads each screen over the fake service with sample data under the offscreen platform and Qt's software renderer and saves a PNG of it. It sets `org.kde.desktop` itself unless `QT_QUICK_CONTROLS_STYLE` names another, and the Breeze icons | The offscreen platform loads no platform theme, so nothing else would pick the style the app gets on Plasma |
| WebRTC | Behind one shared library of Kannu's own that exports C functions only. It is built with clang against WebRTC's libc++, with every symbol of `libwebrtc.a` hidden (`-Wl,--exclude-libs,ALL`). Qt, `kannu_core` and the app use the system's libstdc++ | Two standard libraries meet in one program. Linked straight into a Qt program, WebRTC's `operator new` and `operator delete` became the program's, for Qt too (`nm -D` showed `_Znwm` and `_ZdlPv` exported). Sealed, the library exported one symbol. LiveKit's build script calls the libc++ an ABI contract: libstdc++ lays out `std::span` differently [20] |
| The sealed library | 2026-12-10: `libkannu_webrtc.so` from `src/linux/webrtc/`, a CMake project of its own that the main build runs through `ExternalProject` with clang, so `kannu_core` and the app stay on GCC. CMake downloads the archive into `src/linux/build/deps` and checks its SHA-256. The library links with `-nostdlib++`, a version script that exports `kannu_call_*` alone, `-z defs` and `--gc-sections`. Its C API in `kannu_webrtc.h`: an engine with options, start, stop, mute, offer, answer, accept, close and audio counters per link, link states through a callback, and strings the caller frees with `kannu_call_string_free`. Since 2026-12-13 also a share's start, pictures and stop, the watching of a link's screen, callbacks for a screen on or off and for its pictures, and the desktop's portal as `kannu_call_portal_*`, see [Screen sharing on Linux](#screen-sharing-on-linux) | One CMake project has one C++ compiler. Only C types cross the boundary, so no `std::string` of one library reaches the other. `-z defs` makes a symbol the library lacks a link error instead of a fault at run time |
| Call engine | 2026-12-10: `CallEngine` in `kannu_core`, the interface the room uses, and `WebRTCCallEngine` over the C API, as `CallEngine` and `WebRTCCallEngine` are on the Mac. Options: STUN servers, sound from the devices or silent, loopback addresses only, and how long a description waits for candidates. Since 2026-12-13 also the screen source, `PortalScreenSource` by default and none or a generated one in the tests, how often a still share is sent again and when a link's screen counts as off. Since 2026-12-24 `sound` gives a link's count of sound packets, a count of all that arrived on it, from WebRTC's statistics, and the loudness of the newest sound packet, from `RtpReceiver::GetSources`, and `ownLoudness` that of the sound this device sends, which `LoudnessMeter` reads behind WebRTC's processing of the microphone and before the encoder. `VoiceRoom` asks for both while it is in a room with a link that is connected. Since 2026-12-25 `setVolume` for a link, `setTalking` for the push-to-talk key and `play` for the two sounds, which the engine mixes into what is played, before the echo canceller reads it. What the volumes make louder than the sound can hold is limited, not cut | The room's rules are tested against a fake engine, as on the Mac. WebRTC's statistics give the loudest sample in place of the loudness, which took the clicks of a keyboard for speech, see [What the Linux tests showed](#what-the-linux-tests-showed) |
| Silent sound | 2026-12-10: with silent sound the engine uses an audio device of Kannu's own that opens nothing and drops what it is given to play. Every 10 ms it hands WebRTC 10 ms at 48 kHz, a low hum of 200 Hz since 2026-12-23. The tests read the energy of the sound a link has played, which silence leaves at zero whether the link plays or not. WebRTC's audio processing runs only with the real devices | WebRTC's `AudioDeviceModuleDefault`, the base of its dummy device, does nothing in each of its methods (its header), so no audio packet would leave a test's link and the tests could not count them as the Mac's do. Echo cancellation and noise suppression act on a microphone, which a test never opens |
| Microphone | 2026-12-10: starting the engine with the devices fails with `microphoneUnavailable` when WebRTC finds no device to record from, and the room is not joined. The view says so. Since 2026-12-23 the microphone is closed while the person is muted, see [The voice room](#the-voice-room), and a call whose last microphone goes says that nobody hears the person | As on the Mac, nobody sits in a room unheard without knowing. Linux asks no permission, so the one case is a missing device. Not checked on a machine without a microphone |
| Choosing devices | Claude, 2026-12-23: the controls of the voice room and of a guest room list the system's microphones and speakers, each list led by the system's default, which holds until the person picks another. A choice holds for a call that runs and for every later one, the voice room's and the guest room's alike. It is kept by the sound system's own name for the device, such as PulseAudio's `alsa_input.usb-...`, with the words people know it by beside it | A place in the list changes when a device comes or goes, the name does not. One choice, since a person has one headset on, whichever room they talk in |
| A chosen device that is gone | Claude, 2026-12-23: the call goes on with the system's default, the controls name the device that is missing, and the choice stays. Once the device is back the call returns to it by itself. A device that is listed and does not open is treated the same, and tried again only once the list or the choice changes. The same holds when the default does not open either, as when the only microphone is unplugged: the call goes on without one, and once the list or the choice changes it is tried again. A device that was away between two readings is opened again, told by the serial the sound server gave it. With no microphone in the list none is opened, since PulseAudio's default is then a monitor, which records what the computer plays, and the controls say that nobody hears the person. On Windows, whose build shares this code, the speaker plays for as long as the microphone is open, also with nobody to hear, and a microphone waits for a speaker that opens. The Windows app follows the list the same way since 2026-12-24, see [Order of work](#order-of-work) | A headset that runs out of battery in a game must not end the call or need a second choice after charging. Each try stops the sound of the call for a moment. WebRTC asks for its microphone again only as a link opens or the person unmutes. Its echo canceller on Windows records only while a speaker plays, read in its source and not run there |
| Listing devices | Claude, 2026-12-23: the PulseAudio server, or PipeWire in its place, is asked for its sources and sinks through libpulse, loaded when first needed as WebRTC loads it, every 2 seconds while a call runs or the menu is open and never otherwise. No reading opens a device. With no such server nothing is listed and nobody can join a call: WebRTC's audio device opens PulseAudio alone, and ALSA by itself is not supported. A server that is there and does not answer within 2 seconds is an error, for the list and for the start of a call. When the server starts again during a call, the engine connects to the new one and opens the devices anew | WebRTC's PulseAudio list gives a device's description and no stable name. Its order is the server's, and it opens the device that stands at a place, so the place of the chosen name is looked for each time WebRTC opens a device, with the description checked beside it. A reading took 1.3 ms, 0.2 ms of it processor time, on a private PipeWire with made-up devices on 2026-12-23 |
| Where the choice is kept | Claude, 2026-12-23: `~/.config/Kannu/settings.ini`, or under `$XDG_CONFIG_HOME`, Qt's `QSettings` in its INI format, the app's first settings | The place the XDG Base Directory spec gives a person's settings. It is no secret, so it needs no keyring |
| The push-to-talk key | Claude, 2026-12-25: the desktop portal's GlobalShortcuts, which shows the desktop's own dialog for the key and tells when it goes down and up, whichever window is in front. Kannu suggests F8 and asks for three shortcuts at once: the key alone, with Shift and with Ctrl. It asks when push to talk is on and the device comes into a room, on a bus connection of its own that ends when the person leaves the room or turns push to talk off, so no program loses the key outside a call. It takes the key as let go when any of the three goes up, when the screen locks, when the portal or the part of it that belongs to the desktop ends, and after 5 minutes at most. A working key that is lost is asked for once more by itself, a second later. Where the person picked no key, or the desktop has no such portal, push to talk stays on, nobody hears the person and the room's bar says why. A button there opens the desktop's own settings for the key, which version 2 of the portal has. Kannu reads neither `/dev/input` nor X11's keyboard | On Wayland no program sees a key meant for another window. Reading `/dev/input` needs the group `input`, and shows every key to whatever reads it. KDE compares the key with its modifiers: with F8 alone, a Shift or Ctrl held for the game meant that nothing arrived, see [What the Linux tests showed](#what-the-linux-tests-showed). An Alt or a Super held still breaks it. The 5 minutes are for another program that takes all shortcuts while the key is down, which nothing tells |
| The keys for mute and deafen | Claude, 2026-12-26: two shortcuts more on the same connection, under the switch "Keys for mute and deafen" in the menu beside mute. The desktop is asked for those of the five that are wanted, and Kannu suggests no key for these two. Changing the switch in a room asks anew, and a push-to-talk key that is down then counts as let go. KDE's portal repeats a key that is held, so a key counts again only once it came up or was silent for a second. In Kannu's own window they are two shortcuts of the window in QML, which do not repeat | A key that is taken by default would be missing in a game. A held key would flip the microphone on and off |
| Volume, push to talk and sounds in the app | Claude, 2026-12-25: `CallChoicesModel` in `kannu_models`, one for the app, over the library's `CallChoices`, which `SessionModel` gives both kinds of room. Each person's row has a button with their volume, which opens a slider in steps of 5 and a way back to 100. Push to talk and the sounds are two switches in the menu beside mute that has the microphone and the speaker. While push to talk is on, a line in the room's bar says whether the others hear the person, and the mute button's icon has a shape for each of the three states. They are kept in `~/.config/Kannu/call-choices.ini`, readable by the user alone, half a second after the last change, and since 2026-12-26 mute, deafen and the switch for their keys too. Signing out deletes the file. The key itself stays in the desktop's settings | A slider in each row would leave no room for the name in a narrow window, and a turn of the wheel over the list would change a volume. The file names accounts by their public keys, which says who the person talks with |
| Candidates | 2026-12-10: as on the Mac: UDP only, gathered once, and a description goes out when gathering is done or after 2 seconds. Leaving meanwhile closes the microphone and the speaker at once, and the link that was being made opens none any more, since 2026-12-23. The STUN server is `Configuration::defaultStunServers()`, Cloudflare's, as the Mac's. With loopback only, the engine gathers on the loopback interface and keeps only candidates on 127.0.0.1 or ::1 in its descriptions; the tests also pass no STUN server, but for one that leaves while a link is made, whose server on 127.0.0.1 never answers | Two platforms that gather alike link alike. The tests stay off the network. A link lives until its description is made, up to those 2 seconds, and until 2026-12-23 it kept the microphone open for as long |
| Video section | 2026-12-10: every offer has a video section open both ways, since 2026-12-23 with VP8 alone and its rtx, red and ulpfec entries; the answer keeps it. It stays the one section when a card's format joins its list. Since 2026-12-13 a share goes out on it and a shared screen is drawn from it, see [Screen sharing on Linux](#screen-sharing-on-linux) | The rules of [Screen sharing](#screen-sharing) |
| Events and rules | 2026-12-10: `CallSignal` writes and reads the events of [Events](#events) as the Swift `CallSignal` does, with sorted keys, and since 2026-12-26 `here`, as Swift's does. `VoiceRoom` holds the rules of [Rules](#rules), as `VoiceRoomModel` does on the Mac, and since 2026-12-13 those of the screen. A small JSON reader and writer of its own, `core/src/json.cpp`, strict to RFC 8259 and at most 32 levels deep, reads the events | `kannu_core` had no JSON library, and the events are small. A reader that refuses what Swift's `JSONDecoder` refuses keeps the two platforms' rules alike |
| Threads in the room | 2026-12-10: one lock guards the room's state. Calls into the engine and the service, which block, run on threads of the room's own, and so do the 30-second timers; the room's destructor leaves the room and waits for them all. Ending a subscription of the client, the engine or the room waits for a handler of it that runs (`kannu/listeners.h`) | So no handler runs on a room that is gone. `KannuClient`'s event subscription did not wait before |
| The room in the app | 2026-12-10: `VoiceRoomModel` in `kannu_models`, one per account, which `SessionModel` makes when it is given an engine factory; the app gives it `WebRTCCallEngine` with its defaults. The bar of the voice room is above a group's messages and, while the device is in a room, below the chat list with the room's chat, mute and leave, as `VoiceRoomView.swift` and `ChatsView.swift` have it. Since 2026-12-13 both have the share button, and a shared screen shows under the bar. Since 2026-12-24, Claude's, three bars beside a name show who speaks, and the same beside the mute button that this person is heard speaking. They keep their place while nobody speaks, and a screen reader finds "Speaking" or "You are speaking" there and is told of no change. "Muted" stands in place of "Connected" for a person who is muted. Since 2026-12-26, Claude's, deafen is beside mute in the controls of both rooms, both stand beside Join while the device is in no room, the state of the call is after the title of the bar below the chat list, and `RoomPeople` names a room's people under its chat, see [Voice as in Discord](#voice-as-in-discord). A screen reader reads them with the chat's name | A call goes on while another chat is open, as on the Mac. A shape tells it without the colour, no row moves as people talk, and a reader that spoke each change would drown the call it is in |
| Test doubles | 2026-12-10: the fake `ChatService` moved to `core/testing/`, the library `kannu_testing`, with group members, group events and a hub that hands one account's events to every account's fake; beside it a fake `CallEngine`, and since 2026-12-13 `GeneratedScreenSource` | The room's tests in `kannu_core` need them, and the model tests and the pictures keep using them |
| Video codecs | The app builds its own codec factories from WebRTC's template headers, since 2026-12-23 for VP8 alone, so nothing of OpenH264 or FFmpeg is linked: `nm` and `strings` find neither in `libkannu_webrtc.so`, which went from 17.4 to 14.1 MB. Not built yet, Claude, 2026-12-23: both factories also name a card's format, the one for decoding with no decoder behind it where Linux has none | `libwebrtc.a` has neither `EnableMediaWithDefaults` nor built-in video factories: the probe's first link failed on the former. The codec is [Video format and quality](#video-format-and-quality)'s |
| Test relay | 2026-12-12: `Configuration::allowsLoopbackRelays` gives Marmot C the relay policy `MARMOT_RELAY_POLICY_ALLOW_LOOPBACK`, which lets `ws://` through at 127.0.0.1 and localhost, as `KannuConfiguration.allowsLoopbackRelays` does on the Mac. The relay test turns it on when every relay it is given is on this machine; since 2026-12-13 it also shares a generated screen in the voice room. A build without `NDEBUG` started with `--test-relay <address>` uses that relay alone, under the storage root `marmot-test` and the keyring service `app.kannu.test`; a build with `NDEBUG` ignores the argument | As on the Mac: a relay test runs on a relay that no public relay's slow day stops, and the app's normal accounts stay apart |
| Tests | GoogleTest, run by ctest | On the desktop already, and ctest runs each test in a process of its own |
| Install | 2026-12-13: a Release build in `src/linux/build-release`, installed with `cmake --install` into the prefix it was configured with, `~/.local` on Akira's desktop. It puts `kannu` in `bin`, `libmarmot_c.so` and `libkannu_webrtc.so` in `lib/kannu`, which the app finds through its RUNPATH `$ORIGIN/../lib/kannu`, the desktop entry `app.kannu.desktop`, whose `Exec` names the installed app by its full path, in `share/applications`, and the Mac's icon at 16 to 512 pixels as `app.kannu` in `share/icons/hicolor`. The app sets `app.kannu` as its desktop file name and window icon | Akira, 2026-12-13: "Yes, install it", asked whether to build a Linux install step and install the app on the desktop. The rest Claude's, the same day: a prefix in the home folder needs no root; the RUNPATH keeps `libmarmot_c.so`, which has no SONAME, out of every other program's library path; KWin on Wayland finds a window's icon through the desktop file the app names. A package for other people is open, see [Open](#open) |

How the WebRTC probe of 2026-12-08 was built, which the engine started from. What the engine is
built with now is in `src/linux/webrtc/CMakeLists.txt`: it has no `WEBRTC_USE_H264`, and has three
defines for screen capture that the probe had not. The probe's compiler was clang 23 with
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

A lost link, 2026-12-24, with two rooms in one process, each over a real engine, in a network of
their own whose loopback went down 6 seconds into the call, over a group in memory:

- WebRTC said that the link lost its packets after 7.5 seconds, and the engine that it failed 10
  seconds after that.
- Down for 10 seconds, the link went on by itself 0.1 seconds after the network was back, and no
  join was sent.
- Down for 20 seconds, with the app told that it had no relay: no join went out meanwhile. One did
  4.0 seconds after the network was back, and the sound's link was up 0.1 seconds later.
- Down for 40 seconds with the relay still answering: the first join went out 1.0 second after the
  failure, and the link it opened failed after its 30 seconds. The second join brought it back, 9.7
  seconds after the network. Both devices had seen the failure each time, and one join was enough.

Who is speaking, 2026-12-24, on a private PipeWire with made-up devices: made-up sounds played into
the microphone of one engine, and what another engine on loopback found of it five times a second.
Loudness is in dB, 0 the loudest:

| Sound into the microphone | Loudest look | Middle look | Looks at -45 or louder | Time the mark was lit |
| --- | --- | --- | --- | --- |
| Digital silence | -127 | -127 | 0 % | 0 % |
| Noise at -60 | -56 | -57 | 0 % | 0 % |
| Noise at -50 | -46 | -46 | 0 % | 0 % |
| A voice at full level | -8 | -36 | 57 % | 94 % |
| The same 15 dB lower | -17 | -37 | 54 % | 94 % |
| 30 dB lower | -27 | -47 | 47 % | 100 % |
| 40 dB lower | -37 | -62 | 28 % | 85 % |
| 15 dB lower, in noise at -60 | -14 | -45 | 50 % | 94 % |
| 15 dB lower, in noise at -45 | -14 | -35 | 98 % | 100 % |
| Clicks of a keyboard | -22 | -76 | 5 % | 22 % |

- Over the 11 seconds of each voice the mark changed 1 to 5 times. With a hold of 0.4 seconds it
  changed 15 to 23 times in five of the six, and with a limit of -50 the noise at -50 lit it.
- The level in WebRTC's statistics, which is that of the loudest sample, was above -45 in 95 % of
  the looks at the clicks and in 62 % of those at the noise at -60.
- What a device found of its own sound was what the other end found, within the time between two
  looks.
- Four rooms in one process, each linked to the three others: the looks took 0.33 % of one processor
  core for each room, beside 4.8 % for the call. With two rooms, 0.09 % beside 2.9 %.

Who is muted, 2026-12-24:

- On a made-up microphone, no sound packet arrived after the mute, and sound was back within 0.2
  seconds of its end. The other packets went on: 3 to 7 between two looks while the other end sent
  sound, 0 to 2 with gaps of up to 1.3 seconds while both were muted.
- Two rooms on loopback with silent devices, both muted, ten times: "Muted" came 1.2 to 1.8 seconds
  after the mute and went 0.01 to 0.21 seconds after its end.
- With nobody muted, the network was taken away for 0.5, 0.9, 1.3, 1.7, 2.5, 3.5, 4.5 and 12 seconds
  and given back. "Muted" was never shown. The one of 12 seconds showed "Connecting again".
- 127, the number of digital silence, is no sign of a mute: a live microphone that gave zeros had it
  in every packet, and so had pauses in the recording of a voice.

How the sound is sent, 2026-12-24, with a recorded voice from one engine to another through a relay
on loopback that lost sound packets and delayed them by up to 10 ms, 60 seconds each. The figures
are the share of the sound that the other end had to make up:

| Packets lost | Opus alone | With Opus' own repair, as before | With the packet before too, as now |
| --- | --- | --- | --- |
| 1 %, one at a time | 1.2 % | 0.4 % | 0 % |
| 3 % | 2.7 % | 0.8 % | 0 % |
| 5 % | 4.7 % | 1.3 % | 0.06 % |
| 10 % | 9.8 % | 2.6 % | 0.12 % |
| 5 %, three in a row on average | 4.4 % | 3.2 % | 2.2 % |
| 10 %, three in a row on average | 8.8 % | 4.8 % | 3.0 % |

- Sent were 29 kbit/s of sound before and 58 to 60 now, in 50 packets a second either way. Two
  earlier packets in each took 88 and left 1.7 % to make up at 5 % lost in threes, so one it is.
- The sound waited 21 ms in the other end's buffer with no loss, either way. With loss it was 30 to
  37 ms before and 37 to 58 now. Delayed by up to 40 ms and with no loss it was 55 and 65.
- At 48 and 64 kbit/s the voice's spectrum came nearer to that at 256 by 1.1 dB at most in any band.
  Nobody has listened, so Opus stays at WebRTC's 32.
- WebRTC's processing was on with made-up devices and did its work. Noise at -60 went out 17 dB
  lower than without noise suppression. The loudest of a voice went out 10 to 12 dB louder than
  without gain control. A speaker wired straight into the microphone went out 31 dB lower than
  without echo cancellation in the first 5 seconds and 69 dB lower after 15. With three programs in
  between, which held the sound back and let 30 % of it through, it was 12 dB and 3 dB: together
  they held it back by 997 ms, and WebRTC looks for an echo at most 512 ms back. The table below has
  the longer search. A real speaker and microphone in a room were not tried.

How much quieter a speaker's sound went out than without echo cancellation, 2026-12-25, with
made-up devices that hold it back by an exact time. The rows with a room have 300 ms of reverb,
noise at -65 and two clocks 50 millionths apart:

| Held back | WebRTC's 512 ms: 1 to 5 s, 5 to 15 s, after | 1952 ms |
|---|---|---|
| 20 to 450 ms | 20 to 45 dB, 36 to 54, mostly 57 to 77 | alike |
| 500 ms | 5 dB, 12, 8 | not measured |
| 550 to 1000 ms | 1 to 11 dB, the delay never found | 21 to 32 dB, 36 to 46, 57 to 68, at 1088 ms |
| The three programs, 997 ms | 2 to 5 dB, 2, 0 | 5 to 6 dB, 32 to 33, 55 to 60 |
| A room, 30 and 250 ms | 24 to 28 dB, 34 to 39, 32 to 40 | alike, at 1760 ms |
| A room, 1750 ms | 7 dB, 3, 1 at 1550 ms | 6 dB, 21 to 32, 36 to 40 |

- An exact beat in the music can fool either search for a few seconds: 3 of 9 stretches fell by 17
  to 29 dB in place of about 50 with WebRTC's, 2 of 9 with 1760 ms.
- The longer search takes about 0.3 % of a processor core more.
- Bluetooth stays within 512 ms: the figures found for it were 113 to 351 ms, on the web. Thirty
  stalls of the program of up to 100 ms each took a wired speaker from 44 ms to 120 at most.
- The first seconds with a speaker that late still echo, since the search needs 3 to 7 of them.

Push to talk, the volumes and the two sounds, 2026-12-25, on made-up devices of a private PipeWire
and over loopback:

- From the key to the first sound packet: 6 to 21 ms, 15 in the middle, over 40 presses. From an
  unmute of the same microphone: 22 to 25 ms. A made-up microphone opens at once, a real one took 47
  to 119 ms on 2026-12-23. After the key the last packet left within 183 to 203 ms.
- A pause of half a second to two made the listener wait longer for the sound after it, with a mute
  too, and so since 2026-12-23: the packets counted the sound that was sent and not the time that
  went by, which WebRTC takes for a slow network. They count the pause since 2026-12-25. What waited
  in the listener's buffer after rounds of 3 seconds of a voice, 1.5 in the first row:

  | Not heard for | Before | Now |
  | --- | --- | --- |
  | 0.5 seconds, the key | up to 319 ms | 30 to 40 ms |
  | 1 second, the key | 414 to 434 ms | 30 to 40 ms |
  | 1.8 seconds, the key | 817 to 838 ms | 30 to 40 ms |
  | 1 second, a mute | 517 to 536 ms | 30 to 40 ms |

- A tone at -3 dB played at 200 %: 13.5 % of it was distortion with WebRTC's own mixer, 0.01 % with
  Kannu's limit. What stays below -3 dB after the volume is not changed.
- With a speaker that the microphone heard 10 dB quieter, the two sounds came back to the others at
  -90 dB, and the same sound from another program at -14.
- The mixer took 0.03 % of a processor core more than WebRTC's with four people.

The push-to-talk key, 2026-12-25, on a virtual KWin 6.8.4 with xdg-desktop-portal 1.22.2, its KDE
part 6.8.4 and a session bus of its own, all in a sandbox, with made-up key presses. First with a
program written for the test, then with the app's own `PortalTalkKey`:

- F8 alone, with Shift or Ctrl held before it: nothing arrived, and the game got the key. KDE
  compares a key together with its modifiers.
- F8, Shift and F8, Ctrl and F8 asked for at once: one dialog with all three filled in, one OK, and
  each told of its press and its end. A modifier pressed or let go in between ended nothing.
- The program in front did not get the key while Kannu listened, and got it again afterwards. It got
  every other key and button.
- The portal's dialog takes no mouse button. A side button that KDE's own settings turn into a key
  worked.
- The next run got the keys without a dialog. KDE keeps them, after a sign-out from Kannu too.
- A dialog closed with Escape counts as a no for good: later runs got no key and no dialog.
  "Choose a key" then opened KDE's settings, and a key set there worked at once. A dialog that ends
  with Kannu counts as a no as well.
- No end of a press arrived when the screen locked, when another program took all shortcuts, or when
  the portal or its KDE part ended. The app took the key as let go at once in all but the second,
  where its 5 minutes hold, and had the key back 1.1 seconds after the portal's end.
- A program that asked for every shortcut through Wayland's inhibitor, and an X11 program that
  grabbed the keyboard, got the key in Kannu's place. An ordinary X11 window did not.

The keys for mute and deafen, 2026-12-26, with the app's own `PortalTalkKey` in the same sandbox:

- With push to talk on as well, KDE asked for all in one dialog. Once push to talk had its key, it
  asked for the two new ones alone. It shows no key for them, and OK leaves them without one.
- After Escape in the second dialog push to talk kept its key. While that dialog was open, before
  Escape as before OK, the push-to-talk key did nothing.
- A key set in KDE's settings worked at once, after OK and after Escape. Let go of and asked for
  again, the keys came without a dialog.
- Held for 2 seconds, a key switched once, and pressed twice within a quarter of a second, twice. It
  switched while the push-to-talk key was held too. The program in front got none of these.
- With Shift held first it did nothing, and the program in front got it, as KDE compares a key
  together with its modifiers.

Not built: translations, a package for other people, the map's places, the voice room's log in the
app, the test in which an account of the Linux library chats with the Mac app, and the one in which
a Linux device and the Mac link in a voice room. Not checked: the map, see
[The map on Linux](map.md#the-map-on-linux); the app's microphone and speakers, a choice
among real ones, and its main account outside the test relay; how a call sounds to a person, and how
the sound and a dropped connection fare on a real network; that the link to the Mac works with its
DTLS key exchange, see the WebRTC row above; in KDE's picker, a picker closed with nothing chosen,
the pointer in the pictures, a screen or another app's window shared, a share stopped from the
desktop and whether a still screen sends pictures; a share between Linux and the Mac either way; the
window on a real desktop, since the tests that open the dialogs in it and use it with the keyboard
alone draw it offscreen; the dialogs in the pictures, which show their views alone; push to talk
and the keys for mute and deafen with a real keyboard, on GNOME or in a game; what a clipboard's
history on a real desktop does with a copied key, and whether the key stays there once Kannu has
closed; that nothing is marked as read while the window is minimised, on another virtual desktop or
on a screen that is off; screen readers.

Known and not put right yet, 2026-12-23, read in the code beside what the relay tests on the Mac
showed of Marmot that day. Only a text is marked as read, and only where it is the last row of the
chat, so a chat keeps its count of unread messages until the next text is seen when:

- The last row is a line on the group, such as a new name, with a new text above it.
- The last row is a message of one's own that waits or was not sent, which stands below everything
  else, and a new text comes above it.
- The newest row is one that Marmot counts and Kannu does not draw, such as a poll of another
  Marmot app.

## The Windows app

The app for Windows, on WinUI 3 in C++, over the Linux app's core. All of it, and what of it is
built, is in [windows.md](windows.md).

## The Android app

What Android adds to the parts all apps share: its toolkit and build, accounts and storage, and the
voice room. All of it is in [android.md](android.md).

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
receiver's machine that a transfer should not touch [50].

Not checked: the licences of iroh and iroh-blobs against the rule that a dependency allows App
Store distribution, what the crate adds to each app's size, and how a transfer behaves when the
iPhone app goes to the background.

## Guest rooms

A voice room for one match, which strangers join from a web page. All of it, and which apps have it
or hide it for now, is in [guest-rooms.md](guest-rooms.md).

## The live map

Where the members of a group are, for as long as each shares, on a map with shops and other places.
All of it, and what of it is built, is in [map.md](map.md).

## The feed

Posts of text, pictures and video in a group, and public ones after that. All of it, and what of it
is built, is in [feed.md](feed.md).

## The status

What a member is doing, until a time they pick. All of it, and what of it is built, is in
[status.md](status.md).

## Money between friends

Bills shared in a group and paid from each person's own app. All of it, and what of it is built, is
in [money.md](money.md).

## Testing calls

How calls between networks and platforms are tested with almost no real calls. All of it, and what of
it is built, is in [call-tests.md](call-tests.md).

## The web version

Akira, 2026-12-14: "yes and kannu should also have a web version", in the answer that allowed the
guests' page of [Guest rooms](guest-rooms.md). Nothing of it is built.

What it holds: Kannu itself in a browser for the group's members, with chat, the voice room and
watching a shared screen, beside the native apps and in place of none. Akira, 2026-12-14: "sure", the
answer to "Is the web version Kannu for the group's members in a browser, built after the guests'
page?", put with those parts and with two costs: a second Marmot library, and a member's key kept in
the browser. It is built on the CachyOS desktop. The guests' page is its first part and is written so
that it can grow into it.

It comes before any more work on guest rooms: Akira, 2026-12-31, "nah guests page comes later hide it
from the ui for now. members version first", the answer to "Shall I polish the guests' page, publish
it and then plan a real test call?", whose other option was to start this version. What is hidden is
in [guest-rooms.md](guest-rooms.md).

It stands on `marmot-ts`, with the component it lacks added in Kannu's own copy: Akira, 2026-12-31,
"Yes, extend marmot-ts", the answer to "Shall I start the web version on your desktop with option a,
on Opus 5.6 at xhigh?". The other two were MDK built for a browser, and `marmot-ts` as it is, in new
groups alone. Two costs were named: Kannu looks after part of a security library, and a move of the
native apps to MDK 0.25.0 opens a new gap. So the apps take a newer MDK only once the copy has what
that version requires of a member. Claude's reading.

What there was to pick from:

- `marmot-ts`, a TypeScript implementation of Marmot in the Marmot project's own GitHub
  organisation, under the MIT licence [35], with a reference web chat built on it [36]. Its README
  calls it alpha and not audited. Tried on 2026-12-31, see
  [A browser member in a group](#a-browser-member-in-a-group).
- MDK itself, built for a browser. MDK 0.21.0 compiles three of its libraries to WebAssembly in its
  own checks, the group engine among them, and [its README](https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/README.md)
  says that this claims no browser support for storage, the runtime or the bindings. Kannu would
  write those three. Its releases hold nothing built for a browser [15]. Not tried.
- A browser runs on Windows too, where the group plays. That a web version would reach Windows
  before a native app was a reason for it on 2026-12-14 (Claude) and is none since the Windows app.

Where a browser keeps a member's key is in
[A member's key in a browser](#a-members-key-in-a-browser). Not checked: whether a page can share a
game's picture as the native apps share a screen.

### Voice first on the web

The page gets the voice room before the chat, and Akira tries a call by ear before anything is
online: Akira, 2026-12-31, "shouldnt i test how the web version voice feels?", said when Claude's
plan had the voice room a round after the page. The order is Claude's reading of that and of Akira's
words of 2026-12-24, "just polish voice before anything else in kannu".

- First sign-in, the list of groups and an invite to accept, then the voice room, then the chat.
  After them comes [the face cam](#the-face-cam), once Akira has tried a call, then watching a
  shared screen.
- A page may use the microphone over https or on localhost, so the trial call runs from the
  computer of whoever tries it, with nothing published.
- A page gets key presses only while its window is in front, so push to talk cannot work there
  during a game as it does in the apps for Linux, Windows and the Mac. What else a browser lacks is
  written here as it is found.

Not checked: how a call sounds in any browser with a real microphone.

### The web version's address

The web version is to be at `kannu.taitoakaikille.fi`: Akira, 2026-12-31, "Yes, its own address",
the answer to "Shall the web version get its own address, kannu.taitoakaikille.fi?". The other was a
folder under `kaikille.github.io/kannu`, where the guests' page and the specs' pages are. A browser
keeps [what a page saved](https://developer.mozilla.org/en-US/docs/Web/API/IndexedDB_API) for each
address apart, so code in either of those pages could have used a member's saved key. A later move
of the address signs every member out, so it was settled before anyone signs in.

Akira, 2026-12-31, on publishing it: "go online with the kannu.taitoakaikille.fi", said after Claude
had listed what comes next as the trial call, then the face cam, with the address still waiting for
a yes. Claude's reading: this is the yes to setting the address up and to the web version's first
publish there, which still comes after its tests pass and Akira has tried a call.

Until the web version is published, the address shows one line that says it is not here yet: Akira,
2026-12-31, "signed in, create the public repo with the one-line page", the answer to "Signed in at
Zoner, and shall I create the public repository kannu-web with the one-line page?". It opens
over https since that day. How, by Claude, 2026-12-31:

- GitHub Pages serves it from a repository of its own in the organisation,
  [kaikille/kannu-web](https://github.com/kaikille/kannu-web), since a repository's Pages site has
  one address and this one's serves the guests' page. Nothing but the web version is ever published
  there, or a page beside it could use the keys again. It is public, since GitHub's free plan serves
  Pages [from public repositories alone](https://docs.github.com/en/get-started/learning-about-github/githubs-plans).
- GitHub is given the address first and the domain's record at Zoner comes after, since a record
  that points at GitHub with no site behind it lets
  [someone else publish there](https://docs.github.com/en/pages/configuring-a-custom-domain-for-your-github-pages-site/managing-a-custom-domain-for-your-github-pages-site).
  The record is a CNAME from `kannu` to `kaikille.github.io`. Two and a half minutes after it was
  there GitHub had asked for no certificate, and it did within seconds of the address being removed
  and given again,
  [as its docs advise](https://docs.github.com/en/pages/getting-started-with-github-pages/securing-your-github-pages-site-with-https).
  The organisation has verified `taitoakaikille.fi`, as GitHub showed on 2026-12-31, and that
  [covers its immediate subdomains](https://docs.github.com/en/pages/configuring-a-custom-domain-for-your-github-pages-site/verifying-your-custom-domain-for-github-pages).
- The page works at the root of an address and in a folder, so a test can serve it from anywhere.

### A browser member in a group

A test on 2026-12-31 put accounts of `marmot-ts` 0.10.0 and of MDK 0.21.0 into one group, over a
relay on the same Mac. `marmot-ts` ran in Node, not in a browser. What it did depends on who made
the group:

| Who makes the group | A browser member can join |
| --- | --- |
| A native app, alone or with members on native apps only | No. MDK refuses the invite |
| A native app, with the browser member in it from the start | Yes |
| The browser member | Yes |

- In the two groups that work, chat went both ways, the voice room's events 4810 to 4814 arrived
  unchanged, an offer of 6499 bytes included, members were added and removed by each side, a
  `marmot-ts` member that was stopped and started again read the 7 messages it had missed, and 50
  messages sent by each side at once all arrived.
- The cause is one component,
  [`marmot.group.account-devices.v1`](https://github.com/marmot-protocol/marmot/blob/ff51531/app-components/account-devices-v1.md)
  with the id 0x800d, which lets a member add a second device of their own. MDK requires it in a
  group once every member's library has it, no setting turns that off, and it is never taken back. `marmot-ts` lacks it. So
  Kannu's groups so far should all refuse a browser member. None of them was tried.
- A group that works closes later: 92 seconds after its last `marmot-ts` member was removed, MDK
  required the component by itself, and the next one was refused. MDK waits up to 15 minutes.
- With a copy of `marmot-ts` that only claims to have the component, everything above passed in a
  group that MDK made alone. That is no fix, since the component's rules are missing from it: which
  commits a member who is no admin may make, and at most 20 devices per account in a group.
- MDK 0.25.0 widens the gap. A group it makes alone also requires the component 0x8011 and a cipher
  suite made to withstand quantum computers, and `marmot-ts` has neither. So native apps that moved
  to 0.25.0 would make groups no `marmot-ts` member can join, until it has both.
- What a page needs of `marmot-ts` is 270 KB compressed. It runs over https or on localhost, in
  Chrome 137, Firefox 129 or Safari 17 at the oldest.
- `marmot-ts` stores a member's group keys and the chat's text in the browser's IndexedDB with no
  encryption. The account's own key it leaves to the page.

Not checked: a real browser, a real relay, pictures and files, an account with several devices, and
a voice call itself. The test's code and logs are not in the repository.

### A member's key in a browser

The browser saves the account's key encrypted, and a member signs in once: Akira, 2026-12-31, "Yes,
save it encrypted", the answer to "Shall the browser save each member's key encrypted, so they sign
in only once?". The other two were the same behind a passkey at each opening, and a key that is
typed at each visit and never saved. Akira was told that this does not protect against someone at
the member's unlocked computer or a malicious browser extension, and that clearing the browser's
data deletes the key, so each member needs a copy of it elsewhere.

How, by Claude, 2026-12-31, not put to a developer and not built:

- The page makes one AES-GCM key with the browser's own cryptography and marks it as one that cannot
  be read out. The browser keeps that key in IndexedDB, and beside it the account's key encrypted
  with it.
- The same key encrypts everything `marmot-ts` stores: the group's keys, the private halves of the
  KeyPackages and the chat's text, which it would otherwise leave readable.
- The browser's cryptography cannot sign with a Nostr key, so the page holds the account's key in
  its memory while it runs, and any code in the page could read it there. So the page loads no code
  from another address, and its content security policy says so.
- Signing out deletes the account's key, the key that opens it and all that was stored.
- Safari [deletes what a page saved](https://webkit.org/tracking-prevention/) after 7 days of Safari
  use without a visit, and any browser may when the disk is full. The page asks the browser to keep
  its data, with `navigator.storage.persist()`. Firefox asks the person, the others
  [decide by themselves](https://developer.mozilla.org/en-US/docs/Web/API/Storage_API/Storage_quotas_and_eviction_criteria).
  When the answer is no, the page says that the sign-in may not last. At sign-in it tells the member
  to keep a copy of the key, as in a password manager.

Not checked: any of this in a real browser, whether Safari's 7 days hold for data it agreed to keep,
and whether a copy of the browser's whole profile opens on another computer.

## Order of work

Akira, 2026-12-08: "linux and windows are the biggest ones, then android and ios. no need for mac
app but since were building it here too why not for testing purposes".

1. Linux and Windows, the platforms the group uses most. Linux is built first: Akira,
   2026-12-08, "Linux first", when asked which. MDK's releases hold a library built for Linux
   and none for Windows, see
   [Marmot C on Windows](windows.md#marmot-c-on-windows).
2. Android and iPhone. Akira has no working Android phone, so Android is tested in an emulator.

The Mac app is for testing: every part is built and tried there first, beside the iPhone app
that shares its code, and nobody needs it for itself. Chat and the voice room were built for Mac
and iPhone under the order of 2026-12-05, which put them first, then Android, then Linux, and
planned no Windows app.

Which machine builds what: Akira, 2026-12-14, on the Mac, "also we should only probably build
kannu ios and mac here and fable since i have max claude at home either way". Claude's reading,
the same day: the Mac builds the Mac and iPhone apps alone, and the Linux app, the guests' page
of [Guest rooms](guest-rooms.md) and [the web version](#the-web-version) are built on the CachyOS
desktop at home. What every platform shares, such as a room's events and rules, is still
written into this file first, from either machine. So a part is tried on the Mac first only
where the Apple apps have it.

The Windows app is built and tested on the CachyOS desktop too, in Windows 11 inside a Docker
container: Akira, 2026-12-16, "Windows in a container", the answer to "Which machine should
build and test the Windows app?", whose other options were the Windows PC on an ASUS TUF Z690
board and Windows on a drive of its own in the desktop. The container is dockur/windows, which
downloads Windows from Microsoft, installs it unattended and runs it on QEMU with KVM; it gives
no Windows licence [41]. Visual Studio Community builds in it, free for open-source projects
[42]. The container has no graphics card of its own, so sharing a game's picture is tried on a
Windows PC with one.

Voice comes before every other part until it is polished: Akira, 2026-12-24, "just polish voice
before anything else in kannu. android and mac and iphone are not priority first". The web version
gets it before the chat, see [Voice first on the web](#voice-first-on-the-web). [The face
cam](#the-face-cam) is next after the web version's voice.

Within a native app, the parts were planned as chat first, then voice, then screen sharing, then the
map, then the status, then the group's feed, first with text alone, then the common part of [money
between friends](money.md), and the public feed last. The places of the status, the two feeds and
money are Claude's, 2026-12-23. The status comes before the feed because it is smaller and brings
what the feed needs too: sending with a token, and a row's state. Its offer from a Focus or Do Not
Disturb is a step of its own after it. Money follows the feed because its payments need the map's
proof that a relay answered and the feed's rules on what a row says of a send. How far it goes waits
for [three answers](money.md#the-open-questions-on-money).

[A group's members](members.md) go in by steps of their own beside these: the list first,
removing someone and leaving a group last. That too is Claude's, 2026-12-23.

The map is built in these steps, Claude's of 2026-12-23. No test opens a window, asks a public
server or uses a real position:

1. Linux: the panel with the people of [the live map](map.md) on OpenStreetMap's pictures,
   which show shops already, by name from zoom 18. Done on 2026-12-28, see
   [The map on Linux](map.md#the-map-on-linux). It has the transport for the two relays, the store
   of shares, `resume` and `stopAll` in their places, the fetching of pictures with its store and
   rules, an item that draws them, and the credit. It needs no file of places.
2. Linux: a tap to a card. It needs the program that makes the file and its weekly run, the reader,
   the signature and its two keys, zlib in `kannu_core` for gzip, the marks and the card, and to
   publish the file its repository, see [the first question](map.md#the-maps-open-questions).
3. Linux: search and the three buttons. They need the middle of the map to sort from, the districts
   and the kinds in Finnish, all in the file of step 2, and the rule of the square.
4. Android, with the same parts in Kotlin and MapLibre, and
   [an area saved on the device](map.md#the-map-on-the-device).
5. The iPhone, and beside it the Mac after [its first try](map.md#the-first-try-on-the-mac), both
   with saved areas too.
6. Windows, on the core of steps 1 to 3.
7. The meeting place in the chat, once every app has its map and card.

The first is done as of 2026-12-28. Android, the iPhone and the Mac, and Windows each start with the
same part as Linux, the people on the map, and the phones with sharing, before the places of steps 2
and 3: Claude, 2026-12-28, from Akira's "can you merge it to kannu though already" of that day, said
of Mismeet's location sharing. The places in steps 4 and 5 wait only for the file's format, since
other machines build them. The rest of what [Decisions](#decisions) aims at follows in the lettered
steps of [What else the map can show](map.md#what-else-the-map-can-show). Whether steps 2 and 3 come
before or after [the status](status.md) is not decided: the order above names the map as one
part.

Sending big files is built after the guest rooms: Akira, 2026-12-10, in another session, "Yes,
after guest rooms", when asked "Should Kannu build big file sending after the guest rooms?". The
guest rooms are built once the Linux app has its voice room, see [Guest rooms](guest-rooms.md).

The web version for the group's members is built next, on the CachyOS desktop, before any more work on
guest rooms: Akira, 2026-12-31, "members version first", see [The web version](#the-web-version).
That this puts it before big files too is Claude's reading, not put to Akira.

The Windows app's order: Akira, 2026-12-16, on the CachyOS desktop, while the Pi relay was being
made to take guest room events, "also we should probably prioritize making the native client for
windows. cs2 games first then guest access second". So the Windows app is built before the web
version and before big files, and within it what the group uses while it plays Counter-Strike 2 came
first, chat and the voice room, and a member's side of guest rooms second: Claude's reading, which
Akira confirmed on 2026-12-16 with "Yes, that order", the answer to "Should Windows come before the
web version and big files, with guest rooms after voice?". Its toolkit is WinUI 3 in C++, see
[Decisions](#decisions). It is built and tested in a container on the CachyOS desktop, as above.
Sharing a game's picture from Windows was put after chat and the voice room: Akira, 2026-12-16,
"Yes, after voice", the answer to "Should sharing a game's picture from Windows wait until chat and
voice work?". It was put after a member's side of guest rooms too: Akira, 2026-12-17, "no that is
secondary like i said", the answer to "Shall I build screen sharing in the Windows app next?", asked
once chat and the voice room were built and tested, then "does linux and windows voice connection
work already?". Claude's reading was a voice room between Linux and Windows shown to work first,
then guest rooms, the second part of "cs2 games first then guest access second", and screen sharing
after both. It came on 2026-12-26 as round 2 of [Voice as in Discord](#voice-as-in-discord).

Linux, Windows and Android are built side by side: Akira, 2026-12-23, on the CachyOS desktop,
"we should continue working on kannu linux and windows version here. probably also android at the
same time. go on. its ok to ask questinos about design but do keep working on whole the time
though". Claude's reading, not put to Akira: this ends the wait of 2026-12-17, "dont build
anything yet. lets wait for the duns", for building the Windows app, where a member's side of
guest rooms comes first and screen sharing second, as above. The Microsoft Store no longer waits for
the association's D-U-N-S number, which it has since 2026-12-25. What is left there is the account,
the name reserved there and the first submission. Android starts then too, in the order every
platform follows, chat first.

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
stands, so the iPhone comes before the Mac wherever the two ask for different work. The
association has its D-U-N-S number since 2026-12-25. What is left is its own Apple Developer
account and a release under its name.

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

- How loud each sound packet is goes unencrypted, in a header beside the encrypted sound, so whoever
  sees the packets on their way can tell who speaks when. The others' marks for speaking read it.
  Seen on the Mac on 2026-12-26: its WebRTC build encrypts no such header when asked. Whether to
  keep it, or to leave the header out and find the speaker from the decoded sound, is not decided.
  Claude. Not checked on Linux, Windows, Android and the guests' page. Claude recommends leaving it
  out, 2026-12-27, not put to a developer.
- Whether Opus should send at a constant bitrate. No app asks for it, and WebRTC's default varies, as
  Claude knows it, so the size of each encrypted packet follows what is said. With older speech codecs
  such sizes were enough to find phrases in an encrypted call [72]. `cbr=1` in the audio section asks
  the other end for it, and costs some quality at the same rate. It hides little while the loudness
  above stays readable, so the two go together. Claude recommends it, 2026-12-27, not put to a
  developer. Not measured: the sizes of Kannu's packets.
- Whether a device should refuse a description whose fingerprint another account sent before, against
  the attack under [What is authenticated](#what-is-authenticated). Every offer and answer reaches the
  whole group and each link has a certificate of its own, so a device can compare them with no new
  event. Not solved: relays keep no order, so the copy can arrive before the original. Claude,
  2026-12-27, not put to a developer.
- An outside review. Nobody independent has reviewed Kannu or its calls. Least Authority audited MDK
  and closed on 2026-03-20 with 43 issues, of which one stays unresolved by the choice of MDK's makers:
  a KeyPackage can be used more than once [73]. That was revision `a6815c7e`. The 0.21.0 that Kannu
  uses came 2298 commits later, with its engine in a new crate, `cgka-engine`, so the audit says little
  of it. Read on 2026-12-27. Claude recommends a review before a public release, not put to a
  developer.
- Whether WebRTC's security fixes reach Kannu in time. The build is of WebRTC 150, and `stasel/WebRTC`
  had 158 out on 2026-11-18. Not checked: which later fixes LiveKit's builds for Apple, Linux and
  Android carry. A member, or a guest with the code, can send a device any packet on a link.
- When the Pi relay replaces `relay.primal.net` in `defaultRelays`, and whether a public relay
  stays beside it. Akira picked the Pi on 2026-12-12, see [The Pi relay](#the-pi-relay), and the
  relay test passed on it alone the same day. As the default, it would refuse a new account until
  its npub is on the member list, and the relay tests would need the list opened for them. On 2026-12-08 `relay.primal.net` took
  events so slowly that the voice room could not link two devices, see
  [What the tests showed](#what-the-tests-showed).
- The name. `kannu.app` belongs to another program named Kannu, a Mac app that shows AI coding
  agents in the MacBook's notch, published by the GitHub organisation YANC-Kannu (the page and
  its download address, read on 2026-12-14) [37]. This Kannu's identifiers `app.kannu.ios`,
  `app.kannu.mac` and `app.kannu` read as that domain turned around. Not checked: whether either
  name is a registered trademark, and whether an app store takes a second app named Kannu. The
  guests' page cannot be served from that domain.
- Which media server pictures and small files go to, in the chat and in [the feed](feed.md).
  MarmotKit and Marmot C send them as encrypted Blossom attachments, and with no media server named
  a new group is text only [2]. Such a group stays so for good [58], so every group made before
  the choice has to be made again to get pictures. Big files go another way, see
  [Big files](#big-files). Not chosen, and the group's feed starts without it. What each way costs,
  prices and pages read on 2026-12-23:

  | | A server of Kannu's own on the Pi | A server of Kannu's own, rented | The two public ones White Noise uses |
  | --- | --- | --- | --- |
  | Money | No new monthly fee, and the Pi's disk | From 5.49 euros a month before VAT [52], and 6.49 more with 1 TB of storage [53] when its disk is too small | None |
  | How long files stay | As Kannu sets | As Kannu sets | Neither page promises any time [54] [55] |
  | Largest file | As Kannu sets | As Kannu sets | Not stated. Whether they take Kannu's files was not tried |
  | Who can upload | The keys on a list, such as the Pi relay's | The same | Anyone who signs with a Nostr key [54] [55] |
  | Against it | The Pi is meant to become the groups' relay too, and whoever can read its logs could then match each upload with a group by its time and address. It stands on a home connection and Funnel's limits [34], and nothing copies the Pi's data elsewhere yet. A device in the Pi's own Tailscale network may be given the Pi's private address, which Marmot refuses: not tried | A bill, and a machine to keep updated | Others can delete files or close it at any time. blossom.divine.video calls itself a beta, runs on Cloudflare, scans every upload and can ban a file, and its page offers a list of a key's files with no word of a sign-in [54]: not tried |

  For the first two there is blossom-server, under the MIT licence, which can hold uploads to a
  list of keys and delete a file a set time after its upload [56]: read, not run. Space, an
  estimate: ten posts a day with three pictures of 0.6 MB each make 6.6 GB a year, and one video of
  50 MB a day 18 GB a year. blossom.primal.net is no fourth way: its code refuses files of an
  unknown type, as an encrypted one is [57]. A later move is a change by an admin in each group
  and a copy of the files.
- For [the feed](feed.md): whether files stay on the media server for a year, as its spec has it,
  for good or for a shorter time.
- Whether an iPhone can set and end [a status](status.md#the-offer-from-a-focus) by itself when a
  Focus turns on and off. It takes a test on a real iPhone, with a test build whose Focus filter
  runs in an extension that sends one encrypted event to a relay at each call: 20 times on and off
  with Kannu in the background, 20 with Kannu swiped away, and 20 after a restart with Kannu not
  opened since. All 120 changes have to reach the relay within 60 seconds, Judgement, since friends
  would read a Focus that is over when an end is missing. Until it passes, Kannu only offers.
- For [money between friends](money.md): who sees who has paid, whether a phone
  number may be written into Kannu, and where the money itself is, see
  [The open questions on money](money.md#the-open-questions-on-money). Not checked: whether Vipps
  MobilePay would let an association's app start a request between two friends.
- Who reads what is reported to Kannu's makers, at which key or mail address, and how soon they
  answer. The stores ask for it before a release, and the public feed cannot open without it, see
  [What the stores ask of a feed](feed.md#what-the-stores-ask-of-a-feed).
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
  not built, see [A group's members](members.md), which names the order and the tests. Until then
  whoever holds a stolen device, or has fallen out with the group, goes on reading the chat and can
  join its calls. Claude takes it for the largest gap in the safety of calls and recommends it before
  the other points here, 2026-12-27, not put to a developer. What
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
  to.
- A known fault: over a relay that delivers 40 seconds late no link forms, by the rules every app
  shares. The device that offers opens its link as it sends the offer and gives it up after 30
  seconds, before the offer has arrived. It happened over `relay.primal.net` on 2026-12-08, see
  [What the tests showed](#what-the-tests-showed), and the case `late-relay` of the
  [network lab](call-tests.md) expects it. Open: whether the 30 seconds should run from the offer's
  arrival, or be longer, so that a slow relay delays a link without failing it.
- Not checked: whether the Mac asks for the local network as the iPhone does.
- How the Linux app reaches other people, such as a Flatpak, and whether such a package ships
  `libmarmot_c.so` beside the app, as the install in [The Linux build](#the-linux-build) does,
  or links Marmot C's static library of 687 MB instead.
- What `libwebrtc.a` brings into the Linux app's licence. Its `LICENSE.md` lists FFmpeg,
  OpenH264, libvpx, libaom, dav1d, BoringSSL and others, and the FFmpeg part opens with the text
  of the GPL version 2. Since 2026-12-23 the app links nothing of FFmpeg or OpenH264. Not
  checked: the licences of the parts it does link, and what follows for a store release.
- The Windows app in the Microsoft Store: the association's account in Partner Center, the name
  reserved there, and the first submission. The association is in the register since 2026-12-22 and
  has its D-U-N-S number since 2026-12-25. Until the app is in the Store, a Windows player builds it
  or takes the test version from GitHub, see
  [How the app reaches people](windows.md#how-the-app-reaches-people).
- Which relay serves network pairs that cannot connect directly, such as a phone on mobile data
  [4], and how a group names it. Not checked: whether Akira's iPhone on mobile data reaches the
  Mac directly. Such a relay could also hide a person's address from the others, as a choice to
  connect through it alone, which today only a [VPN](#vpns) does. The relay would then see the
  addresses and when a call runs, and could not read it. Claude, 2026-12-27, not put to a developer.
  Akira and Lari are to decide after a test call from a phone's hotspot, setup C of [the call
  tests](call-tests.md#the-four-setups). It changes "no call server". Cloudflare's TURN server needs
  an account and a server of Kannu's own that hands out passwords, and its first 1,000 GB a month are
  free, by its pricing page, read on 2026-12-27. Claude's proposal is a small coturn server whose
  address and password travel inside the encrypted group.
- Four questions on what the map shows, and the yes to the repository for the file of places, see
  [The map's open questions](map.md#the-maps-open-questions).
- How Linux and Windows draw a map that is saved on the device, see
  [The map on the device](map.md#the-map-on-the-device).
- Whether MapLibre holds on the Mac, see [The first try on the
  Mac](map.md#the-first-try-on-the-mac), and where the framework built without the three flags lies.

## Background

- Encrypted Discord-style communities already run on Nostr: Soapbox's Armada on the Concord
  protocol, with LiveKit voice encrypted on each device [8]. Kannu does not compete there.
  Armada also makes peer-to-peer calls over iroh, a library for direct links with public
  fallback relays [8] [7]. For Kannu it is a candidate for the fallback relay, not the call
  engine: it carries data only.
- MLS suits small groups: every join or leave is a change all members process. The Marmot spec
  sets no member limit, and one invite fits about 1,900 members [9].
- Discord's own calls take their keys from an MLS group too and encrypt the audio on each device.
  Theirs pass a server, which forwards what it cannot read [10].

Who else has encrypted voice for a group, or plans it, read by Claude on 2026-12-27 and for Fluxer on
2026-12-28. None was run, and what an app says of itself is not checked:

| App | Device to device | How it differs from Kannu |
| --- | --- | --- |
| Keet | Yes, by its own page, which calls it end-to-end encrypted [74] | The closest product. Not found: whether its code is open, a limit on people, and a voice room that is always there |
| Jami | Yes, over encrypted links | One device mixes the sound for all, so it can hear everyone. A group can have a fixed meeting point to join, much like a voice room [75] |
| nostr-call | Yes, a full mesh with public STUN and no relay, signalled over Nostr | Nearly the same way to call, for about 5 people. A small project in the browser, with a key for each call and no MLS group [76] |
| Discord | No, through its servers | End-to-end encrypted for every call but stage channels since March 2026 [77]. Its text is not |
| Signal | No, group calls pass a server that cannot read them [78] | |
| Element Call | No, through a LiveKit server that one can host [79] | Encrypted on each device |
| Fluxer | Only in an early preview, for at most 4 people [81]. Its other calls pass its servers | Open source, and one can host it. Like Discord it is for whole communities [82]. Nothing in it is end-to-end encrypted yet. It plans that for calls, with Discord's DAVE, in a public beta by the end of 2026 and a stable release in early 2027, and for direct messages in early 2027 [83]. Guests without an account in a voice channel are planned too, with no date [84] |

So an encrypted voice room alone sets Kannu apart no more. Claude found no app with all of what Kannu
has: no call server, MLS groups, native apps, a room to drop into and guests from a browser. Fluxer
comes nearer if its plans hold: it has voice channels to drop into and plans guests and calls
encrypted with MLS, but its standard calls will still pass a server [84].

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
38. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/src/keyring.rs
39. https://github.com/microsoft/WindowsAppSDK/releases/tag/v2.7.2
40. https://github.com/microsoft/cppwinrt/releases/tag/3.1.261204.4
41. https://github.com/dockur/windows/blob/v6.06/readme.md
42. https://visualstudio.microsoft.com/vs/community/
43. https://github.com/nostr-protocol/nips/blob/master/01.md
44. https://developers.cloudflare.com/realtime/turn/faq/
45. https://docs.github.com/en/pages/getting-started-with-github-pages/what-is-github-pages
46. https://www.rfc-editor.org/rfc/rfc8445
47. https://webrtc.googlesource.com/src/+/refs/branch-heads/7871/p2p/base/p2p_constants.h
48. https://webrtc.googlesource.com/src/+/refs/branch-heads/7871/p2p/base/stun_port.h
49. https://github.com/gortc/gortcd
50. https://github.com/schollz/croc/security/advisories
51. https://github.com/nostr-protocol/nips/blob/master/40.md
52. https://www.hetzner.com/cloud/
53. https://www.hetzner.com/storage/object-storage/
54. https://blossom.divine.video
55. https://blossom.ditto.pub
56. https://github.com/hzrd149/blossom-server/blob/15077dd9ef87b22ed88cccfa2497346d73d8e33e/README.md
57. https://github.com/PrimalHQ/primal-server/blob/24373e53dee48a6bcd96f3640951ceb88afe2dde/jobs/lib_media/blossom.ml
58. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-app/src/groups.rs
59. https://github.com/hoytech/strfry/tree/1.1.3
60. https://support.discord.com/hc/en-us/articles/217083547-How-do-I-add-different-Keybinds
61. https://support.discord.com/hc/en-us/articles/225977308--Windows-Discord-Hotkeys
62. https://support.discord.com/hc/en-us/articles/211376518-Voice-Input-Modes-101-Push-to-Talk-Voice-Activated
63. https://support.discord.com/hc/en-us/articles/209813978-How-do-I-enable-disable-Push-to-talk-activation-noise
64. https://support.discord.com/hc/en-us/articles/360040843952-Krisp-FAQ
65. https://support.discord.com/hc/en-us/articles/360020641332-Mic-Testing
66. https://github.com/webrtc-sdk/webrtc/blob/45da21b2e48019b9b7c4ef158e73aad7cfb7793e/modules/audio_processing/audio_processing_impl.cc
67. https://github.com/webrtc-sdk/webrtc/blob/45da21b2e48019b9b7c4ef158e73aad7cfb7793e/audio/audio_transport_impl.cc
68. https://github.com/webrtc-sdk/webrtc/blob/45da21b2e48019b9b7c4ef158e73aad7cfb7793e/modules/audio_device/audio_engine_device.h
69. https://github.com/webrtc-sdk/webrtc/blob/45da21b2e48019b9b7c4ef158e73aad7cfb7793e/pc/rtp_sender.cc
70. https://github.com/webrtc-sdk/webrtc/blob/45da21b2e48019b9b7c4ef158e73aad7cfb7793e/media/engine/webrtc_video_engine.cc
71. https://www.rfc-editor.org/rfc/rfc8844.html
72. https://www.cs.unc.edu/~fabian/papers/oakland08.pdf
73. https://leastauthority.com/wp-content/uploads/2026/03/Least-Authority-White-Noise-MDK-Final-Audit-Report.pdf
74. https://apps.apple.com/us/app/keet-private-encrypted-chat/id6443880549
75. https://docs.jami.net/developer/jami-concepts/calls-in-swarm.html
76. https://github.com/kojira/nostr-call/issues/1
77. https://discord.com/blog/every-voice-and-video-call-on-discord-is-now-end-to-end-encrypted
78. https://signal.org/blog/how-to-build-encrypted-group-calls/
79. https://element.io/blog/element-call-redefining-conferencing-for-privacy-scale-and-sovereignty/
80. https://developer.apple.com/documentation/bundleresources/describing-use-of-required-reason-api
81. https://fluxer.com/help/peer-to-peer-calls
82. https://fluxer.com/compare/fluxer-vs-discord
83. https://fluxer.com/help/encryption
84. https://fluxer.com/roadmap
