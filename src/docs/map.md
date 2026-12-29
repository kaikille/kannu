# The live map

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

A member shares where they are with a group, and the whole group sees it on a map. Akira,
2026-12-23: "also implement mismeet there". Mismeet is Akira's own location sharing app, and Kannu's
map follows it. Every rule, row and figure in this section is Claude's of that day, drawn from those
words, and "Judgement" marks one with no source. It is a spec that every platform implements alike,
as [The voice room](design.md#the-voice-room) is for a group's room. Built: since 2026-12-23 the
rules in `kannu_core`, which Linux and Windows share, and since 2026-12-28 the map in the Linux and
Mac apps, which watch, and in the iPhone app, which shares too, see
[The map on Linux](#the-map-on-linux) and
[The map on iPhone and Mac](#the-map-on-iphone-and-mac).

Four choices were open. Doing as Mismeet does [9] settles the first two and part of the others. The
rest are Claude's:

| Question | Decision | From |
| --- | --- | --- |
| How a position travels | Outside the group's messages, encrypted with a key the group hands out. Relays are asked to keep only the newest one and to drop it after a day | Mismeet |
| For how long a share runs | 1 hour, until the end of the day or until the person stops it | Mismeet |
| Where the map comes from | OpenStreetMap everywhere: from OpenFreeMap on Android, iPhone and Mac, and as pictures from OpenStreetMap's own server on Linux and Windows | Akira, 2026-12-23, for the iPhone and the Mac, where Mismeet has Apple's map: "yes, switch iphone and mac to openstreetmap". Mismeet's Android app draws OpenStreetMap's pictures with osmdroid 6.1.20, whose repository is archived [32], so Android takes a library that is kept up. Linux and Windows have no map of their own that is free of an account or a key |
| Which devices share | Phones share, computers watch | Mismeet has phones only. That computers watch is Claude's, for the reasons under [What a person sees and does](#what-a-person-sees-and-does) |

## Why a position is no group event

The plan of 2026-12-05 was one group event for each position. Read in MDK's code at 0.21.0, that
works badly:

- The event that carries a group message may have only the group's tag and an expiration, and the
  expiration comes from the group's own message retention, never from one event [6] [7]. To
  expire positions, Kannu would have to expire the chat.
- A custom event is a row of its own in the chat [1], and Kannu reads the last 200 rows. At one
  position every 10 minutes, Mismeet's pace on Android, one person makes 144 rows a day, so the
  chat would be pushed out of those rows in about a day and a half, and every member's device
  would keep everyone's movements for good.

What this costs: MLS changes its keys as the group goes on, while a share's key stays until the
share gets a new one. The relays, and anyone who asks them for this kind as the events come, can
keep every encrypted position. Whoever has them and later gets a member's device can read the whole
track of each share whose key is among that device's messages. A new key for every share, at every
change of members and at least every 7 days, limits that and does not remove it.

## What a person sees and does

On a phone:

1. A group's chat has a map button in its header. While anyone shares, it shows how many.
2. It opens a full screen map with a sheet of the members at the bottom, as in Mismeet, and two
   buttons within reach of a thumb: fit everyone on the screen, and go to my own position.
3. The sheet's first row is "Share my location" with a switch, off in every group until the person
   turns it on. Turned on, it asks for how long: 1 hour, until the end of the day, which is the
   next midnight on the phone's own clock, or until I stop. Turning it on is off with Join, by the
   rule on `canSend` in [The voice room](design.md#rules), and with no text about it, which would
   flash each time a chat is opened. Stop is never off.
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
- While a start waits for an answer: "Waiting for the group's relay", with a button that gives up. A
  start that gets none tries again by itself, a second after each try, for up to a minute, since a
  member who just joined gets none for up to 38 seconds, see
  [Proof that a relay answered](#proof-that-a-relay-answered). Claude, 2026-12-28, not put to a
  developer.
- When a start got no answer in that minute: "Could not start sharing. No relay of this group
  answers. Try again."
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
Stop works there for a share that the person's phone runs. Where the window has no room for the
panel beside the chat, the map takes the chat's place, with a button that leads back.

Left out of the first build, Judgement: a street address or a place's name beside a member, an
estimate of where a moving person is now, a history, alerts for arriving and the battery level.
Shops and other places are in [Places on the map](#places-on-the-map).

## A share and its end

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

## A share's events in the group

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
  [1]. An event held back is not sent again. The device that sent it finds out at a later wake, from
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

4840 and 4841 stand for nothing in the registry of kinds [3], read on 2026-12-23. Kannu uses 4810
to 4813, 4820 and 4821, the feed's design takes 4830 and 4831, [the status](status.md) 4850, and
[money between friends](money.md) 4860 to 4863.

## A position's event

A Nostr event of kind 34830. Of kinds from 30000 to 39999 a relay must keep the newest event for
each key and `d` tag, and may drop the older ones [5]. 34830 is not in the registry [3] either.
Mismeet's 31122 is not used again, since its content differs.

| Part | Value |
| --- | --- |
| `pubkey` | The 4840's `author`, a key made for this share alone. It names neither the account nor the group |
| `created_at` | The time of sending, at least one second above the last one sent under this key |
| `tags` | Exactly `["d","position"]` and `["expiration","<seconds>"]` [8], in that order. The seconds are `created_at` + 86400, whatever the share's end is: a share until the end of the day would otherwise write the phone's midnight, and with it the phone's time zone, for anyone to read |
| `content` | Base64, in the standard alphabet and padded, of 12 random bytes, then the AES-256-GCM encryption of the text below under the 4840's `key` with those bytes as the nonce and the 32 bytes of `pubkey` as associated data, the tag of 16 bytes last, as in [Events in the room](guest-rooms.md#events-in-the-room) |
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

The fields are Mismeet's [9] without altitude, speed, direction and battery level. A device writes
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

## What the device that shares does

When it sends:

- When the share starts, when Kannu comes to the front and when the person asks. On an iPhone when
  the phone leaves a circle of 150 m around the newest position it measured, sent or not, on a
  significant change of location, and in a background refresh asked for 4 hours after the last send,
  or at the share's end when that comes first. While Kannu is on an iPhone's screen, ordinary
  location updates run too, and it sends 150 m from the last position it sent. On Android every 10
  minutes, as near as the system lets it, moved or not, so that the times say nothing of movement.
  The figures are Mismeet's [9], except that the ordinary updates are Claude's.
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
  job that waits for a network on Android. A computer tries again every minute while Kannu runs and
  when its window comes to the front. Claude, 2026-12-28.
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
  that runs [10] and starts none without it, and Android ends the app. Until then the others see the
  share and its last position. A change from Always to While Using, or to a rough position, ends
  nothing.
- Signing out: write the mark of [Signing out](design.md#signing-out), and right after it end every
  share on the device, so that no position leaves from then on. Telling the groups and the relays
  runs beside leaving the voice rooms, neither waiting for the other, before the library's call and
  for at most 10 seconds in all. Then the keys, the notes and the map's pictures go in any case, and
  the iPhone's circle, significant changes and refresh request end, so that nothing wakes the app.
  What was not taken back is named in the notice: "Your last position can stay readable to the group
  for up to a day". A share on another device of the account goes on.
- Deleting the app sends nothing. Relays are asked to drop the last position after 24 hours. Not
  checked: whether the shares' keys stay in the iPhone's Keychain after that, and what a start does
  with shares it finds there without the group's storage.

## Proof that a relay answered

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

The uniffi names were called on 2026-12-28, by MarmotKit 0.21.0 on the Mac, on strfry 1.1.3 and on a
stand-in for a relay. On the stand-in made silent for new connections no try of 3 gave an answer,
and 3 of 3 did once it spoke again. Not run on an iPhone or on Android.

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
  20 ms each way before the test relay. On the Mac, with strfry and MarmotKit, no share started in
  90 seconds in 3 of 3 runs without them, and one started at the first try in 8 of 8 with them, on
  2026-12-28. A relay a group reaches over the internet is farther. A Pi relay in the house of one
  of the members reaches that member through Tailscale Funnel, whose time was not measured.
- A member who joined less than about 15 seconds ago gets no answer, so a start waits and tries
  again: Marmot does not list a group in that time (`MAINTENANCE_POST_EOSE_GRACE_SECS` in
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

A start that is refused for a minute, as the relay tests of 2026-12-23 had it in 10 of 30 runs after
a new invitation and in 3 of 33 after a first join, came from the relay those runs used, a stand-in
in memory, and not from the steps above. When a new connection is made, Marmot also compares what it
has in the account's inbox with what the relay has (NIP-77). The stand-in said nothing to that. After
three such silences in a row Marmot asks that relay for nothing more for a minute, then for twice as
long each time (`RUNNER_COOLDOWN_AFTER_UNREACHABLE` in `recovery_runner/policy.rs`), and the group
stands on the list meanwhile. Run on 2026-12-28 on the CachyOS desktop, a proof a second after the
last one for 60 to 70 seconds, at a load of 10 to 25; Marmot's audit log named the silences:

| Relay | Member | First answer after joining | Longest time without one |
| --- | --- | --- | --- |
| The stand-in, silent to a comparison | Invited again | 4 to 6 s | 55 to 57 s and still none at the end in 5 of 6, 22 s in one |
| The same, refusing the comparison | Invited again | 4 to 6 s | 10 to 11 s in 9 of 10, 22 s in one |
| strfry 1.1.3 | Invited again | 3 to 4 s | 10 to 11 s in 7 of 8, 21 s in one |
| strfry 1.1.3 | Joined for the first time | 18 to 38 s | the same time |
| strfry 1.1.3 with comparisons off, as relay.primal.net has them by its information document | Invited again | 3 to 4 s | 11 to 23 s |
| The same | Joined for the first time | 18 to 19 s | the same time |

The two relay tests that failed then passed on strfry, 8 of 8 and 4 of 4. What is left is the time
after a join, in which Marmot lists no group, so a start tries again by itself for a minute, and the
proof stays as it is. A group whose relay is silent to a comparison shares nothing for as long as
Marmot leaves that relay alone. relay.primal.net was not asked for one: strfry answers it with a
refusal when they are off, which the run above had. So no test of the map runs on a relay that
leaves a request without an answer, unless that silence is what it tests.

Run too, each on its own, and nothing went out: a relay that takes the new connection and then says
nothing, one that never answers the request for it, one that closes it at once, and one that also
takes 8 seconds for its information document. With the same document and a relay that answers, a
position went out. Nor did anything go out while chat messages, sent right after the removal, waited
for the silent relay. A quiet group had an answer in 15 of 15 proofs right after one another, in
each of four runs, and in 14 of 15 before step 1 waited for the start of a second.

## What the device that watches does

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
  `id` counts at the same `created_at` as in NIP-01 [5]; one past its expiration; one dated at the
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
- Expired is judged by the device: relays "SHOULD" delete an expired event and "MAY" keep it [8].

## Limits that stay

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
  15 minutes in the settings strfry comes with [34], and the text for a position no relay takes
  helps.

## The relays for positions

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
  `wss://relay.nostr.net`, Mismeet's second choice, had answered for its kind on 2026-11-09 [9].
- Mismeet's record says that nos.lol answered no event from 2026-11-05 on [9]. It has taken Kannu's
  own on several days from 2026-12-05 to 2026-12-23. While one of the two is away, positions go on
  through the other, and closing events wait for it. The test is repeated on several days before
  release.
- NIP-40 asks a client not to send expiring events to a relay that does not support it [8].
  relay.primal.net, nos.lol and nostr.mom name it in their descriptions, read on 2026-12-23. A
  relay added later is looked at the same way.
- The Pi relay needs a row in its write policy first: kind 34830 with exactly the two tags, an
  expiration 86400 seconds after `created_at`, 380 characters of content, and a limit for
  each key and each address.
- relay.primal.net is also the group's own relay, so one company sees both, see
  [Who learns what of a share](#who-learns-what-of-a-share).

## Sending while Kannu is closed

On an iPhone:

| Part | How |
| --- | --- |
| Permission | "While Using" first, then "Always". Only Always lets the system start a closed app for a significant change or a region, and an app can ask for it once [10] |
| Waking | Significant changes, after 500 m or more and at most every five minutes [11], and one circle of 150 m around the last position with `CLMonitor`, made again under the same name at every start [12]. A `CLServiceSession` for Always, made again at once when the system starts the app [13] |
| Time at a wake | About 10 seconds, more with `beginBackgroundTask`, by Apple's archived guide [14]. Whether that is enough to open MarmotKit, catch up and send is measured first |
| Background App Refresh | With it off for Kannu or the whole phone, the system wakes no app for a region [14] or a significant change, and hands over neither while the app is open [27]. Low Power Mode turns it off too [28]. So Kannu reads `backgroundRefreshStatus` when a share starts and when it comes to the front. While that is denied or restricted, the share's row says that others see the person move only while Kannu is open, which the ordinary location updates see to. For denied it says where the setting is. For restricted it asks for nothing, as Apple's page has it [28] |
| After a restart | The circle is gone [12], and Apple's page on significant changes says nothing of a start after one [11]. Kannu makes the circle again when it next runs. Tested on the phone before the texts are final |
| Rough position only | With Precise Location off, circles cannot be watched [15]. Significant changes and the refresh are what is left |
| A phone that stays put | `BGAppRefreshTask` [16]. The system picks the time |
| Settings | `UIBackgroundModes` gets `location` and `fetch`; `BGTaskSchedulerPermittedIdentifiers`; the two texts for While Using and Always |
| Keys | In the keychain, readable after the first unlock and on this device only, as MDK keeps the account's [4] |

An iPhone sends when it moves, so a relay can see from the times that this share's phone moves.
Mismeet names the same leak [9]. If a wake proves too short, a share with an end can run on a
`CLBackgroundActivitySession` [17] in place of the wakes, which needs no Always and keeps the
location running all that time.

On Android:

| Part | How |
| --- | --- |
| Service | A foreground service of type `location`, started by the person's tap while Kannu is on the screen, which Android counts as location in the foreground [18]. `START_NOT_STICKY` |
| Permissions | `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`, `FOREGROUND_SERVICE_LOCATION`, `RECEIVE_BOOT_COMPLETED`, `WAKE_LOCK`, and `POST_NOTIFICATIONS`, asked for with the location at the first share from Android 13 on. Not `ACCESS_BACKGROUND_LOCATION`: without it Android refuses to start such a service from the background [19], so a share pauses after a reboot, an update of Kannu and a stop by the system, with a notification to tap |
| Notifications refused | The share runs all the same. Its notice then stands only in the system's Task Manager and a paused share gets none [29], so the page before the question says so, and a paused share is shown at the top of Kannu when it opens |
| Stop in the Task Manager | Android ends the whole app without telling it [30]. The next start reads `ApplicationExitInfo`, and `REASON_USER_REQUESTED` [31] counts as the person's own Stop. Any other reason leaves the share paused |
| Position | The system's `LocationManager`, satellites and network at once, no Google services. A network answer good to 100 m is taken after 10 seconds, else up to 45, then the last known one if it is at most an hour old. Judgement on the 100 m and the 10 seconds |
| Timer | `AlarmManager.setAndAllowWhileIdle` for each send, and a wake lock from the alarm until the relay answers. In Doze such an alarm comes at most once in nine minutes and can come late [20] |
| Network in Doze | Android's page on Doze names no exception for a foreground service [20], and its code has one, read and not run. Tested before release with `dumpsys deviceidle force-idle` |
| Keys | In a file under `no_backup`, encrypted with a key of the system's key store |

Android's own page names a family's lasting share as a feature that needs the background permission
[18]. If Google's review or the tests say so, "until I stop" goes on Android, or that permission
comes.

The battery's cost is not measured on either phone, and no store text gives a figure before it is.

## Drawing the map

| Platform | Drawn with | Pictures from |
| --- | --- | --- |
| Android | MapLibre Native 13.8.1, the OpenGL build, BSD with two clauses [22] | OpenFreeMap's vector tiles, free and without a key [23], in styles of Kannu's own made from its Liberty and Dark |
| iPhone | MapLibre Native 7.1.0 for iOS [35] | The same |
| Mac | MapLibre Native 7.0.0 for macOS [36], mended in each build, see [MapLibre on the Mac](#maplibre-on-the-mac) | The same |
| Linux | Kannu's own code: which pictures to show, their store and the maths in `kannu_core`, drawn by an item in C++ as `ScreenView` is | OpenStreetMap's own server, 256 pixel pictures [24] |
| Windows | The same core, drawn on a WinUI canvas | The same |

None is a web view. Google's Maps SDK needs a key, a project with billing and Google Play services;
WinUI's map control needs an account at Azure Maps; Qt Location would serve Linux alone. MapLibre's
Qt version needs Qt Location for its ready item [37], and for Windows it has only its bare core
[38].

Until 2026-12-23 the iPhone and the Mac were to have Apple's map [21], see
[Decisions](design.md#decisions). What is lost with it: its satellite pictures, Look Around and its
3D view [39]. The two archives for Apple have the same file name, and hold a framework of the same
name, so each is a binary target of its own in `src/apple/KannuCore/Package.swift`, by address and
checksum, as MarmotKit's two are. The app alone links them, through the product `KannuMapLibre`, so
no test loads MapLibre. Both apps were built with them on 2026-12-28, and nothing was drawn yet.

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
  without an error [40]. The dynamic framework takes SQLite from the system inside itself. The
  static archive leaves 31 of its functions to the app's linker. Both read from the archives on
  2026-12-23. In both built apps of 2026-12-28 Kannu's own program names no `libsqlite3`, and
  MapLibre's framework names the system's. That an account's database stays encrypted beside it was
  not run.
- The styles are carried in the app. Out of Liberty come its layers of places, and names show in the
  local language, where it prefers English. Dark needs more: OpenFreeMap calls it not yet complete
  and abandoned by its makers [41], and it prefers English names too. Its streets, water and names
  could hardly be read, so they are made lighter: Claude, 2026-12-28, not put to a developer.
  `src/apple/scripts/make-map-styles.sh` makes both from OpenFreeMap's, and Android can take the
  same two files. Their makers' notices, and MapLibre's, are in the app as a file, which no screen
  shows yet.
- MapLibre asks OpenFreeMap for the letters of each text it draws. So the names of people and places
  are drawn by the app's own views and never handed to MapLibre, and Kannu's icons are in the app.
- The credit is always visible on the map, with the real copyright sign in place of (c). On Android,
  iPhone and Mac it reads "OpenFreeMap (c) OpenMapTiles Data from OpenStreetMap", whose last two
  parts the licences ask for [23]. MapLibre's own shows it only behind an icon, so Kannu draws a
  line of its own. OpenStreetMap's guideline would allow it to fold away after five seconds [42];
  that it stays is Kannu's choice. On Linux and Windows it reads "(c) OpenStreetMap contributors",
  with a "Report a map issue" link, and may not be hidden [24].
- What OpenStreetMap's server asks for [24]: a `User-Agent` that names Kannu and its page, no
  `Referer`, each picture kept as long as the server's headers say or 7 days, only pictures that are
  on the screen, and an address that can be changed without a new version, so it is a setting. An
  old picture is asked for with its `ETag` in `If-None-Match` or its `Last-Modified` in
  `If-Modified-Since`, so both are stored with it, and an answer of 304 keeps the one there is.
- The rest of how those pictures are asked for is Claude's, 2026-12-28, Judgement, not put to a
  developer. A picture counts as new for as long as `max-age` in its `Cache-Control` says, but for 7
  days at least and 365 at most. At most four are asked for at once, and none before the map has
  stood still for a tenth of a second. After a failure one is asked for at a time, first after 2
  seconds and then after twice as long each time, up to a minute, or after what `Retry-After` says,
  up to an hour. One that the server says it does not have is not asked for again until the map is
  opened anew. A redirect to another server is not followed, since that one would see the area too.
- When no picture comes, the map still shows the people on a plain ground with a scale, and says
  that the map did not load.
- No picture is fetched before the person opens the map, and none because a message arrived. The
  first view is framed on the people and never closer than a few streets. It goes on showing
  everyone as they move and as others start, until the person moves the map or picks someone, and
  again after the button for that. Opened on a place, it follows
  [the rule of the square](#who-learns-what-of-the-map).
- The pictures on Linux and Windows are kept in a folder of Kannu's own that only the user can read,
  `~/.cache/kannu/map` and `%LOCALAPPDATA%\kannu\map`, at most 50 MB. MapLibre's own store gets the
  same limit. A sign-out empties it, on Android with `OfflineManager`, on iPhone and Mac with
  `MLNOfflineStorage`, whose `resetDatabaseWithCompletionHandler:` does it. There it is
  `Library/Application Support/<bundle identifier>/.mapbox`, and MapLibre's requests leave nothing
  in the system's cache of web requests, by its code at both releases.

### The map on Linux

Built on 2026-12-28, by Claude:

| Part | What it does |
| --- | --- |
| The button | "Map" in the chat's header, with how many share while anyone does. It is counted from the group's stored events, so no relay for positions is asked before the map is open |
| The panel | A third column of 360 pixels beside the chat, 240 at least. In a window under 900 pixels it takes the chat's place, and Back or Escape leads back to the chat |
| The map | Drawn by `MapView`, an item in C++, from the pictures that `MapPictures` fetches, by the maths of `MapPlace` in `kannu_core`. It is dragged, zoomed with the wheel, two fingers, a double click, the buttons or the keys + and -, and moved with the arrow keys. 0 and a button show everyone |
| The people | A mark and a name for each position, and a list below: those who share first, with the age of the position and until when, then the rest. Picking someone on the map or in the list shows how accurate the position is, as a circle |
| Stop | For the account's own share, which the phone runs. What is left to tell is kept in the keyring, as an entry of its own beside the account's key, and goes on after a restart |
| The colours | The map's texts are dark on a light ground in a dark theme too, since OpenStreetMap's pictures are light |

A computer has no position of its own, so the list gives no distances.

- Signing out first tells what is left of a Stop, empties the folder of pictures and forgets that
  the first opening's line was read. When a group could not be told, the page after the sign-out
  says so.
- The address of the pictures is `map/pictures` in `~/.config/Kannu/map.ini`, with `{z}`, `{x}` and
  `{y}` in it. Without one it is OpenStreetMap's.

Tested on 2026-12-28 with made-up positions, in windows of the offscreen platform and against
servers on 127.0.0.1: the map, the panel, the store and the fetching of pictures with every rule
above, the keyring entry in libsecret's own store in a file, and the transport for positions.
Through strfry 1.1.3 on the same machine a position went from one device to another, a newer one
took its place, and a stop took it away. The screens were drawn as pictures and looked at, the map
also with OpenGL on a virtual screen.

Not checked: the app itself with the map, which nobody has started; OpenStreetMap's own server and
the two relays for positions, which no test asks; the entry in KWallet; a graphics card.

### The map on iPhone and Mac

Built on 2026-12-28, by Claude. The iPhone shares and watches, the Mac watches. Both were tried on
2026-12-29, with a share from the iPhone that the Mac watched. A share while Kannu is closed was not,
see "Not checked" below:

| Part | What it does |
| --- | --- |
| The button | A map in the chat's header, with how many share while anyone does. It is counted from the group's stored events, as on Linux |
| On the iPhone | The map fills the screen. The members' list is a panel of Kannu's own at its foot, over 40 or 70 percent of the height, and at its side where the screen is low. A system sheet would hide the map there. Its first row is the switch |
| On the Mac | A panel beside the chat: 40 percent of the width, 360 points at least, and down to 240 where the chat would get less than 280. In less room than those two need it takes the chat's place, and Back or Escape leads back. The chat is then taken away, so that no message behind the map counts as read. In a chat under about 350 points the buttons of a voice room and of a guest room stand under the room's name |
| The map | MapLibre draws the ground and nothing else. The people, their names, the circle, the scale and the credit are views of Kannu's own on top. North stays up. On the Mac the buttons and the keys + and - go closer and farther, the arrow keys move it, and 0 and a button show everyone |
| The people | A list: those who share first, with the age of the position and until when, then the rest. Picking someone on the map or in the list shows how accurate the position is, as a circle, and on the iPhone a button for directions. Only the iPhone gives distances. A screen reader gets the people from the list, and the marks are hidden from it |
| The bar | On the iPhone, at the foot of every screen, sheet and cover: one row for each share that runs, with Stop, and what a Stop left undone |
| Stop on the Mac | For a share that the person's phone runs. What is left to tell is kept in the keychain, beside the account's key, tried again every minute and when the window comes to the front, and goes on after a restart |

Neither app has [signing out](design.md#signing-out) yet, so nothing calls `LocationShares.stopAll`
or empties MapLibre's store.

What the iPhone does where this file says nothing. Claude, 2026-12-28, Judgement, not put to a
developer:

- A measurement takes 45 seconds at most, and 15 when the system woke Kannu. One good to 20 m is
  used at once, one good to 100 m after 10 seconds, else the best there is at the limit. A share
  starts with a position up to 60 seconds old.
- The open map never asks for the permission. It shows this phone's own dot when Kannu has it.
- "Allow Once" that ran out counts as a permission taken away, and so ends the shares.
- Coming back from Control Center or from a call's banner sends nothing. Coming back from another
  app does.
- A share's end is worked out when the person presses, so the time spent on the system's question is
  part of it.
- When only the word of a share's end is left, the background refresh is asked for 15 minutes ahead.
- A mark in the app's settings says that a share runs, with no group and no place, so that an app
  that the system starts asks for its wakes before it could read the keychain.

And both apps:

- The map opens at least 400 m across, wider around a rough position. A group on both sides of the
  180th meridian is not framed well.
- The people are framed in the part of the map that nothing lies on: beside the buttons, above the
  scale and the credit, and under the note on OpenFreeMap's server while that stands there. Claude,
  2026-12-29, after the first try on an iPhone, where the note hid one person and the credit
  another's name.
- "The map did not load" comes after a picture that failed, or after 8 seconds without one.
- Before there is a place to show, a line of text stands where the map goes, and no picture is
  fetched.
- MapLibre writes messages that can hold a picture's address to the system's log until it is told
  not to, so Kannu tells it before anything else.
- The connections to the relays for positions are opened 50 ms apart. On macOS 27.3 one of several
  opened in the same moment now and then waited for 60 seconds without a word, in 16 of 500 tries
  with three, and in none of 1,000 so spaced. Claude, 2026-12-28, in a test on the Mac.

Tested on 2026-12-28, with places nobody is at, no window and no public server: the rules of a
share, the proof that a relay answered, the transport, when the iPhone sends and what the map
frames, by unit tests on the Mac. On strfry 1.1.3 on the same Mac, 20 ms away, a share of one
account reached another one's map and ended there. Both apps were built, unsigned.

Tried on 2026-12-29 on Akira's iPhone 16e with iOS 27.3.1, on Akira's yes, by Claude over the cable,
with a throwaway account in a group of three made-up people whom the Linux desktop moved around
Helsinki:

- The invitation came within a minute, and the chat's header said that three share.
- The map drew OpenFreeMap's ground in the dark style, with the three where they were, through the
  real relays. They moved while it was open.
- Picking someone in the list, the circle, "Accurate to 40 m", the button for everyone, a drag with
  one finger and pulling the list up and down all worked.
- The list ended above the screen's foot, in the middle of a row. That was mended with the framing
  above, and both were seen mended on the same phone.

Tried the same day on the same iPhone and on Akira's Mac with macOS 27.3, on Akira's yes, by Claude:
one throwaway account on each, in a group of the two, through relay.primal.net and nos.lol. The
iPhone shared where it was for 6 minutes, lying still on the cable:

- Turning the switch on asked for how long, then showed Kannu's own page on what sharing means, then
  the system's question. 8 seconds after "Allow While Using App" the Mac showed the person. The
  system's second question, on using the location always, came at once after the first.
- With "Keep Only While Using" the iPhone said that others see the person move only while Kannu is
  open, with a button to Settings. With Kannu in the background for a minute the Mac showed the last
  position and its age, and a new one within 25 seconds of coming back.
- The Mac's map drew OpenFreeMap's ground, with the person, the scale and the credit, and did not
  crash. The buttons for closer, farther and everyone worked, and so did picking the person in the
  list, which showed "Accurate to 4 m". A Kannu opened anew on the Mac found the running share.
- Stop on the iPhone's bar took the person off the Mac's open map within a second.
- Two flaws of the Mac's were mended and seen mended: "Voice room" broke into four lines beside the
  map, and a grey bar lay on the map, see [MapLibre on the Mac](#maplibre-on-the-mac).

Not checked: a share with the location allowed always, with every wake of a closed app and whether
its time is enough, a share while the phone moves, and the battery; the other two lengths of a share
and its end by itself; on the iPhone the light style, VoiceOver, zooming with two fingers, directions
and a screen on its side; on the Mac the keys, the map in the chat's place, and Stop for a share that
the phone runs; and the two lines of a room's name and buttons while the person is in the room.

### MapLibre on the Mac

MapLibre's release for the Mac is the first since 2021, and its guide calls the platform "not
actively maintained" [43]. As released it does not start inside Kannu, seen on 2026-12-28 on Akira's
Mac with macOS 27.3:

- For Apple's processors it asks for `libpng16.16.dylib`, `libjpeg.8.dylib` and `libwebp.7.dylib`
  under `/opt/homebrew/opt`. A Mac without Homebrew has none of them, and one that has them refuses
  them in an app with the hardened runtime: "different Team IDs". It uses no function of the three.
  They come from three flags in its build file [44].
- Its folder is laid out as an iPhone's framework, which Xcode refuses in a Mac app.

So a step of every Mac build, `src/apple/scripts/mend-maplibre.sh`, mends the copy in the app. It
lays the framework out as the Mac has them, with `Versions/A`, leads the three names to
`/usr/lib/libz.1.dylib`, a library of macOS's own, and signs it as the app is signed. The build
fails when a library from outside macOS is left. The step runs outside Xcode's sandbox for scripts,
on the Mac alone. A framework built from the source without the three flags, about 10 GB of disk and
1 to 2 hours by one user's account [45], is not needed. A release without them makes the step
needless.

Shown on 2026-12-28 without a window: the mended library, signed by Akira's team, loads in a program
with the hardened runtime, and the released one is refused there. The Mac app builds with it.

Shown on 2026-12-29 in Kannu itself, see [The map on iPhone and Mac](#the-map-on-iphone-and-mac):
the map draws in the dark style with people on it. Kannu's whole footprint, by `footprint`, was 116
MB with the map at rest, and `top` gave 130 MB after its buttons were used. One flaw showed there:
the view of MapLibre's own credit, which Kannu hides, still brightened the ground behind it, as a
grey bar at the map's foot. The bar went when the view's `backgroundFilters` were emptied, so Kannu
empties them.

Not run yet, and Akira is asked before a window opens:

1. The map in the light style.
2. The footprint of Kannu without the map, and after a minute of moving it.
3. That the database of an account made in a Kannu with MapLibre does not begin with `SQLite format
   3`. `shared.sqlite3` is never encrypted and proves nothing.

It has held when 1 and 3 work and the map takes under 300 MB more than none, Judgement. The whole
app with the map took less than that.
If it does not hold, the Mac draws OpenStreetMap's pictures as Linux and Windows do, by the same
rules, through `MKTileOverlay` [46]. Not checked: whether Apple's map view then still asks Apple
for the area. If so, a view of Kannu's own draws them. The iPhone stays on MapLibre either way.

## The map on the device

Planned, not built, as of 2026-12-23. Akira, 2026-12-23, to the question where the weekly copy of
OpenStreetMap's places should lie: "lol what then just do it like comaps does so download to
device". Claude's reading: a person downloads the map and the places once, and then they work
without a connection.

CoMaps does it with files it makes from OpenStreetMap's data, one for each area. The app asks a
server of CoMaps' which map servers have them, and fetches them from there [64]. All of Finland is
8 files, 853 MB in the version 261105 [65]. So the device needs no server after the download, and
the download needs one. Kannu does the same in two parts. The rules are Claude's:

| | The places | The map under them |
| --- | --- | --- |
| What | All of Finland in one file, 4.1 MB packed: names, hours, phones, the search | The streets, buildings and water of an area the person picks |
| From | Kannu's own release on GitHub, see [Places on the map](#places-on-the-map) | OpenFreeMap, which lets an app do it [23] |
| On | Every platform | Android, iPhone and Mac. Not yet Linux and Windows |

- The map's first opening offers "Download Finland's shops and places, 4 MB". Without it the map
  works and has no cards and no search. After the first press newer files come by the rule under
  [Places on the map](#places-on-the-map).
- "Download this area" saves what is on the screen, by MapLibre's own offline download. OpenFreeMap
  allows at most 3,000 tiles and 50 MB for one download, each started by the person, with
  MapLibre's default settings and a `User-Agent` that names the app [23]. The app counts the tiles
  before it starts and asks the person to zoom in when there are more.
- That is a square of about 55 km a side in the south of Finland. From samples of OpenFreeMap's
  tiles on 2026-12-23, zoom 12 to 14 of 57 km around Helsinki is about 42 MB in 2,929 tiles, and
  around Tampere about 17 MB. The saving itself was not tried in an app.
- MapLibre stops at 6,000 saved tiles unless the app raises that [66], so Kannu raises it: two
  towns would fill it.
- A list shows each saved area with its size and date, to fetch again or remove. Nothing is fetched
  again by itself. The limit of 50 MB under [Drawing the map](#drawing-the-map) is for areas that
  were only looked at.
- A sign-out removes the areas and the file, as it does the map's other data.
- It also tells less: OpenFreeMap sees which area was saved, once, and not what is looked at there
  afterwards.

**Linux and Windows**

They have the places on the device, with the search and the hours, and the pictures under them only
online. OpenStreetMap's own server forbids any "download for offline" button [24]. A saved map there
means drawing OpenFreeMap's data in place of ready pictures, which MapLibre does on Linux through Qt
[37]. On Windows nothing was tried. It is a step of its own after the first version of the map.

**Turned down**

- CoMaps' own files: its guide has a fork set up servers of its own [64], and its format is read
  by its own map engine.
- One file with the whole map of Finland, made by Kannu. It is what CoMaps has, and could lie on the
  same release, where a file may be up to 2 GiB [63]. The desktop would make hundreds of
  megabytes each week and every phone fetch them, for towns a person may never open. It can come
  later if areas prove too small.

## Places on the map

Planned, not built, as of 2026-12-23. No app shows a place, no program in the repository makes the
file, and its weekly job is neither built nor scheduled. The map's panel with the people of
[the live map](#the-live-map) comes first, see [Order of work](design.md#order-of-work). Publishing
the file also waits for its repository, see the first of
[the map's open questions](#the-maps-open-questions).

The first part of the map that [Decisions](design.md#decisions) names: shops, places to eat and
other places, with what OpenStreetMap knows of each. Reviews, photos, routes, timetables, traffic
and addresses come after it, see [What else the map can show](#what-else-the-map-can-show). Every
rule here is Claude's of 2026-12-23, and "Judgement" marks one with no source. The figures come from
a trial file of Finland made that day.

**Why there is a file at all**

Akira, 2026-12-23: "lol what shouldnt that be data in openstreetmap", to the question whether to
create a public repository for this file. It is: the file is OpenStreetMap's data, a weekly copy of
Finland's part, cut down to what a card needs. Kannu adds no place of its own, and who finds a
mistake mends it in OpenStreetMap. The apps do not read it live, for these reasons:

- OpenStreetMap's own editing API is not for projects that only read [67].
- Overpass servers answer questions on the data. The main public one, overpass-api.de, strongly
  discourages apps that only use the data, and names as a problem an app for others than
  OpenStreetMap's own mappers that has it as its server [68] [69]. That is its own rule: VK Maps'
  and Private.coffee's public servers invite any project [68]. Asking none of them is Kannu's own
  choice (Claude, 2026-12-28, not put to a developer): each search would tell such a server what
  the person looks for and where.
- The map tiles of OpenFreeMap, which Android, iPhone and Mac load anyway, hold a place's name and
  kind but no opening hours and no phone [56].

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
  most shops and cafes only a dot until 18 [47]. So Kannu draws its marks there up to zoom 17,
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
program in Rust, not written yet, reads Geofabrik's file of Finland [48] with `osmpbf` [49],
works the hours out with `opening-hours` [50], both under MIT or Apache-2.0, and takes the kinds'
names from iD's list, ISC [51]. The holidays are Kannu's own list, since that crate counts two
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
  a signature by BIP-340 [52] over the SHA-256 of every byte before its line, which every app can
  check since guest rooms or positions need the same. The app carries two public keys: one in use,
  and a spare whose secret half lies elsewhere, for the day the first is lost.
- An app refuses a file that neither key signed, one made earlier than the one it has or more than a
  day ahead of its clock, one over 64 MB packed or 256 MB unpacked, and one whose SHA-256 differs.
  The old one stays until the new one has been read whole.
- It goes at a sign-out, see [Signing out](design.md#signing-out).

**Licences**

The file is a derivative of OpenStreetMap's database and stays under the Open Database License 1.0
[53], which its lines `credit` and `licence` say. Its section 2.3(a) keeps programs out of it. The
Free Software Foundation calls that licence incompatible with the GNU GPL for software and sees "no
reason to avoid using data released this way" [54]. So the data stays a file of its own that the
app fetches, never compiled in. That is a reading: no lawyer was asked.

**Turned down**

Asking a server at each tap or letter: it would learn the place, and the free one, Nominatim,
forbids completing words as they are typed and collecting the places of an area [55]. The places in
the map's tiles alone: they have a name, a kind and a floor, and no hours or phone [56]. They
are what the map has until the person downloads the file.

**A meeting place in the chat, a later step**

Built once every app has its map and card. Until then a member could only open it as a web address,
and that server would learn where the group meets.

- It is an ordinary chat message, kind 9, with one line that holds only a `geo:` address [57], such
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

## What else the map can show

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
| Reviews, stars and photos | Partly, question 3. Mangrove's open reviews are 117 for all of Finland [79], so they are not shown | The group itself, or Google | By the answer |
| Stops and planned departures | Yes, for all of Finland. 83% of the places lie within 500 m of a stop with a departure on an ordinary Wednesday | The national timetable, made new every night, CC BY 4.0 [87] [88] | Nobody, with a weekly file of 1.4 to 1.8 MB |
| Delays | The Helsinki region [72] and all trains [89] | One live answer for the whole region or country | HSL and Fintraffic: that somebody looked |
| Directions by bus, tram and train | Yes in kind, not tried | Transitous, no key, run by volunteers who may stop at any time [73] | Transitous: start, destination, time and address, kept up to 2 days [74] |
| Directions on foot, by bicycle and by car | The phone's own maps app, or worked out on the device later | Valhalla, MIT [81] | That app, or nobody |
| Chargers for electric cars, with free ones and prices | Yes: 5,633 sites | Fintraffic, no key [71]. Most prices come without value added tax, so the app adds the rate the list gives, and shows none where it cannot | Fintraffic: that somebody looked |
| Traffic, road works | Road works and accidents on main roads, and 520 measuring points. No colours for city streets | Fintraffic [75] | The same |
| Search for a street address | For the 1,121,009 objects with a house number in OpenStreetMap [78] | A file of its own, about 10 MB, an estimate | Nobody |
| Satellite pictures, hills | On phones, about 10 m to a dot | Mapterhorn, no key [76] | Mapterhorn: address and area, kept up to 30 days [77] |
| Street View | No. Google forbids its pictures beside any map for a customer in the European Economic Area [82] | - | - |
| Weather and air quality | By town | The Finnish Meteorological Institute, CC BY 4.0 [80] | The Institute: that somebody looked |
| A paragraph and a photo of a sight | For 2,876 places with an article | Wikipedia, and Wikimedia Commons after a tap | Wikimedia: which photo |
| Saved places | Yes | The group's own messages | The group |

Every live server also learns the device's address and the time. A live layer is off until the
person turns it on, and asks only while it or its card is open.

"Open in Google Maps" is the last line of every card. Google allows such a link without a key or a
permission [70]. Before the tap Google learns nothing; at the tap it learns the place, the time,
the address and, for someone signed in, who they are. Google finds the place by its name, so it can
open another branch. No link was tried.

The steps, after the seven of [Order of work](design.md#order-of-work). Each is built on Linux
first, Judgement:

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

## The map's open questions

The first is answered but for one yes. The other four are Akira's to settle, and none has an answer
as of 2026-12-23. The recommendations are Claude's, and the recommended answers fit together.

1. Where does the weekly copy of OpenStreetMap's places lie? Asked on 2026-12-23 as "Shall I create
   the public repository kaikille/kannu-places for the weekly OpenStreetMap copy?", and answered
   with "lol what then just do it like comaps does so download to device". So each device downloads
   it, and as with CoMaps it lies ready on a server of the app's. Which server is Claude's pick, a.
   What is left is Akira's yes to making that public repository, asked for once the weekly job is
   built and not before. The ways that were weighed:
   - a. A repository of its own under `kaikille`, as a release. Free, without a limit
     on traffic [63], and the data stays apart from the code under its own licence. It is one more
     public repository under the association's name, and GitHub sees who fetches the file.
   - b. The app's own repository, as a release. Nothing to set up, but the app's releases and a
     weekly data file stand in one list, and "latest release" would often be the data. GitHub sees
     the same.
   - c. The Raspberry Pi of [the Pi relay](design.md#the-pi-relay). GitHub sees nothing, and
     members' devices are to connect to it for the chat anyway. Tailscale limits the traffic through
     Funnel without saying how much [2], and no new file comes while the Pi or its line is down.
   - d. No copy at all. iPhone, Mac and Android then show the names and kinds that their map tiles
     hold, Linux and Windows what the map's pictures show, and nothing shows hours, a phone or a
     search.
2. May the map ask other servers for live data, and for a route when Directions is pressed? Steps E
   and H wait for it.
   - a. Yes, both. Recommended. A live answer covers the whole country or region, so its server
     learns that somebody looked. Two exceptions come only on a press: a road camera's picture, and
     Directions, where Transitous learns start, destination and time. More than 720 route requests
     a day for the whole app take the volunteers' consent first, in Akira's own words, since their
     rules ask people not to write to them with an AI [90].
   - b. Live data yes, routes worked out on the device from planned times. The most work, in five
     apps.
   - c. Live data yes, directions by the phone's maps app. None on Linux, Windows and Mac.
   - d. No, only what lies in the weekly files.
3. Where do the reviews and photos of a shop come from? Step F waits for it.
   - a. The group: stars, a line and a photo that only members see. Recommended. On every platform,
     and empty until members write. Google's own are one tap away.
   - b. Google's Places UI Kit inside Kannu, on Android and iPhone alone [85]. It takes an account
     with billing, a closed library that breaks the project's rule on licences, a key that may not
     lie in an open source repository [86], and terms of service for Kannu. 10,000 loads a month
     are free, then 1 US dollar for each 1,000 [84].
   - c. Both.
   - d. Only the line to Google Maps.
4. Where do departure times outside the Helsinki region come from? Step B waits for it.
   - a. A weekly timetable of all Finland, made on the desktop. Recommended. Works without a
     connection, and nobody learns which stop was opened. Planned times only, apart from trains.
   - b. Transitous, asked for each stop that is opened. It learns which stop.
   - c. Both, with a button "Live times".
   - d. None.
5. May Overture, an open list of places [83], fill in missing phones and websites? Step D waits
   for it.
   - a. Yes, marked as from Overture, and only for places already on the map. Recommended. Some
     numbers will be old, so a hundred are compared with the shops' own pages first.
   - b. Yes, and add the shops that OpenStreetMap lacks, marked "not confirmed". Closed and doubled
     shops come with them.
   - c. No: whoever notices adds it to OpenStreetMap.

### Who learns what of the map

What is typed, what is tapped, the distances and "open now" stay on the device. The ground under a
place does not, since the server hands it out in squares. At Helsinki's latitude:

| | Android, iPhone, Mac | Linux, Windows |
| --- | --- | --- |
| Server | OpenFreeMap, through Cloudflare [58] | OpenStreetMap |
| Smallest square it is asked for | 1,217 m, at any zoom: its tiles stop at 14 [56] | 152 m at zoom 17, 76 m at 18, 38 m at 19 |
| Its logs | Access logs without address or square. Error logs may hold both, for 7 days. In an attack or a fault addresses may be kept for up to 30 days [58] | Address, square, time and app name [59] [60]. For how long was not found |
| What it publishes | Nothing found | Each square asked for at least 10 times from at least 3 addresses in a day, without them [60] |

- Every request names Kannu: OpenStreetMap's rules ask for it [24], and MapLibre sends the app's
  name by itself [61].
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
  it. If it is GitHub, which logs those [62], anyone also sees how often it was fetched.
- A shop's website or phone, openstreetmap.org and the maps app for directions get what any visit,
  call or route tells them, once the person presses. Several members who ask for directions to one
  place show the maps app that same circle, with the exact place.
- Never logged: a place tapped, searched for or proposed, and the address of a picture.

## Who learns what of a share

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
positions in memory only, others' and its own, but for the middle of the circle that an iPhone
watches, which the system has to know while Kannu is closed; the map's pictures; and the file of
places. Never
logged: a position, a share's keys, the address of a picture, and a place someone tapped, searched
for or proposed.

## What the stores ask of a share

- Apple: background services only for their purpose, and location only where it is directly
  relevant, with notice and consent [25]. The page before the question, a privacy policy and the
  review notes made from Mismeet's, which Apple approved with the same use.
- Google: a foreground service of type location is declared with a video, and "User-initiated
  location sharing" is one of the listed uses [26]. The page before the question says what is used,
  why and that it goes on when the app is not in use.
- Google again, from 2027-01-27 for an app that targets API level 37, as Kannu does: a second
  declaration, of why `ACCESS_FINE_LOCATION` is needed in place of a rough position or the system's
  location button [33]. The reason: friends look for each other on foot, where a rough position is
  too far off, and a share goes on for hours without a press.
- Kannu has no privacy policy yet. Mismeet's is the base.

## Sources

1. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-uniffi/README.md
2. https://tailscale.com/kb/1223/funnel
3. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
4. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/marmot-account/src/keyring.rs
5. https://github.com/nostr-protocol/nips/blob/master/01.md
6. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/transport-nostr-peeler/src/event.rs
7. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/traits/src/peeler.rs
8. https://github.com/nostr-protocol/nips/blob/master/40.md
9. https://github.com/zululima/mismeet
10. https://developer.apple.com/documentation/corelocation/requesting-authorization-to-use-location-services
11. https://developer.apple.com/documentation/corelocation/cllocationmanager/startmonitoringsignificantlocationchanges()
12. https://developer.apple.com/documentation/corelocation/monitoring-the-user-s-proximity-to-geographic-regions
13. https://developer.apple.com/documentation/corelocation/handling-location-updates-in-the-background
14. https://developer.apple.com/library/archive/documentation/UserExperience/Conceptual/LocationAwarenessPG/RegionMonitoring/RegionMonitoring.html
15. https://developer.apple.com/documentation/corelocation/cllocationmanager/accuracyauthorization
16. https://developer.apple.com/documentation/backgroundtasks/bgapprefreshtask
17. https://developer.apple.com/documentation/corelocation/clbackgroundactivitysession-3mzv3
18. https://developer.android.com/develop/sensors-and-location/location/permissions
19. https://developer.android.com/develop/background-work/services/fgs/restrictions-bg-start
20. https://developer.android.com/training/monitoring-device-state/doze-standby
21. https://developer.apple.com/documentation/mapkit/map
22. https://github.com/maplibre/maplibre-native/releases/tag/android-v13.8.1
23. https://openfreemap.org/
24. https://operations.osmfoundation.org/policies/tiles/
25. https://developer.apple.com/app-store/review/guidelines/
26. https://support.google.com/googleplay/android-developer/answer/13392821
27. https://developer.apple.com/library/archive/documentation/UserExperience/Conceptual/LocationAwarenessPG/CoreLocation/CoreLocation.html
28. https://developer.apple.com/documentation/uikit/uiapplication/backgroundrefreshstatus
29. https://developer.android.com/develop/ui/views/notifications/notification-permission
30. https://developer.android.com/develop/background-work/services/fgs/handle-user-stopping
31. https://developer.android.com/reference/android/app/ApplicationExitInfo
32. https://github.com/osmdroid/osmdroid
33. https://support.google.com/googleplay/android-developer/answer/16909972
34. https://github.com/hoytech/strfry/blob/1.1.3/strfry.conf
35. https://github.com/maplibre/maplibre-native/releases/tag/ios-v7.1.0
36. https://github.com/maplibre/maplibre-native/releases/tag/macos-v7.0.0
37. https://github.com/maplibre/maplibre-native-qt
38. https://github.com/maplibre/maplibre-native/blob/main/docs/mdbook/src/platforms/README.md
39. https://www.apple.com/ios/feature-availability/
40. https://discuss.zetetic.net/t/important-advisory-sqlcipher-with-xcode-8-and-new-sdks/1688
41. https://github.com/hyperknot/openfreemap-styles
42. https://osmfoundation.org/wiki/Licence/Attribution_Guidelines
43. https://github.com/maplibre/maplibre-native/blob/macos-v7.0.0/docs/mdbook/src/platforms/macos/README.md
44. https://github.com/maplibre/maplibre-native/blob/macos-v7.0.0/platform/default/BUILD.bazel
45. https://github.com/maplibre/maplibre-native/issues/4088
46. https://developer.apple.com/documentation/mapkit/mktileoverlay
47. https://github.com/openstreetmap-carto/openstreetmap-carto
48. https://download.geofabrik.de/europe/finland.html
49. https://crates.io/crates/osmpbf
50. https://crates.io/crates/opening-hours
51. https://github.com/openstreetmap/id-tagging-schema
52. https://github.com/bitcoin/bips/blob/master/bip-0340.mediawiki
53. https://opendatacommons.org/licenses/odbl/1-0/
54. https://www.gnu.org/licenses/license-list.html#ODbl
55. https://operations.osmfoundation.org/policies/nominatim/
56. https://tiles.openfreemap.org/planet
57. https://www.rfc-editor.org/rfc/rfc5870
58. https://openfreemap.org/privacy/
59. https://osmfoundation.org/wiki/Privacy_Policy
60. https://github.com/openstreetmap/tilelog
61. https://github.com/maplibre/maplibre-native/blob/ios-v7.1.0/platform/darwin/core/http_file_source.mm
62. https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement
63. https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases
64. https://codeberg.org/comaps/comaps/src/branch/main/docs/DEPLOY_OWN_MAP_SERVER.md
65. https://codeberg.org/comaps/comaps/src/branch/main/data/countries.txt
66. https://github.com/maplibre/maplibre-native/blob/android-v13.8.1/platform/android/MapLibreAndroid/src/main/java/org/maplibre/android/offline/OfflineManager.kt
67. https://operations.osmfoundation.org/policies/api/
68. https://wiki.openstreetmap.org/wiki/Overpass_API
69. https://dev.overpass-api.de/overpass-doc/en/preface/commons.html
70. https://developers.google.com/maps/documentation/urls/get-started#terms-and-policies
71. https://www.digitraffic.fi/en/road-traffic/afir/
72. https://www.hsl.fi/en/hsl/open-data
73. https://transitous.org/api/
74. https://transitous.org/privacy/
75. https://tie.digitraffic.fi/api/traffic-message/v1/messages
76. https://mapterhorn.com/faq/
77. https://mapterhorn.com/privacy-policy/
78. https://taginfo.geofabrik.de/europe:finland
79. https://api.mangrove.reviews/geo?xmin=19&ymin=59.5&xmax=31.6&ymax=70.1
80. https://en.ilmatieteenlaitos.fi/open-data-licence
81. https://github.com/valhalla/valhalla/blob/3.9.3/COPYING
82. https://cloud.google.com/terms/maps-platform/eea/maps-service-terms
83. https://docs.overturemaps.org/attribution/
84. https://developers.google.com/maps/billing-and-pricing/pricing
85. https://developers.google.com/maps/documentation/places/android-sdk/places-ui-kit-overview
86. https://developers.google.com/terms
87. https://www.fintraffic.fi/fi/digitaalisetpalvelut/fintrafficin-datapalvelut/kayttoehdot
88. https://mobility.mobility-database.fintraffic.fi/fi
89. https://rata.digitraffic.fi/api/v1/live-trains
90. https://github.com/public-transport/transitous/blob/main/AI_POLICY.md
