# The status

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Planned, not built, as of 2026-12-23: no app has any code for it. It comes after
[the live map](map.md), whose work changes the same files of `kannu_core`, and before
[the feed](feed.md), see [Order of work](design.md#order-of-work). It needs nothing new on a server.
It is built with what the feed needs too: sending with a token, and what a row says of a send. The
offer from a Focus or Do Not Disturb is a step of its own after it.

A member says in one line what they are doing, with an emoji if they like. The group sees it, and
it ends by itself. Akira, 2026-12-23: "also way to share status like what youre doing. iphone could
also tell if dnd is on etc". Claude's reading: the first sentence asks for a line that a person
types and sends, the second that a Focus, one of Apple's modes such as Do Not Disturb, can become
one.

It is a spec that every platform implements alike. Where the status and [the feed](feed.md) do
the same, it links to the feed's rule, so that an app has one piece of code for both. Every rule
and figure is Claude's of that day. "Judgement" marks one with no source, and "tested" means run
that day, see [What the tests of the status showed](#what-the-tests-of-the-status-showed).

Claude's choices, 2026-12-23, not put to Akira:

| Question | Choice | Why, and what it costs |
| --- | --- | --- |
| How a status travels | As a group message, a custom event | It needs no server, key or file of its own. The cost: every member's device keeps each status as it keeps a message, and who joins later sees only the next one. The way of [a position](map.md#why-a-position-is-no-group-event) would keep only the newest, and needs a key handed out again at each change of members. Nostr's own status, NIP-38 [3], is no message for a group |
| How long it lasts | Until an end the person picks, 7 days at most | An old status misleads, Judgement. The cost: a longer one is set again each week |
| A Focus on an iPhone or a Mac | Kannu offers the person's own words for it when they open Kannu, and they press Set | An iPhone suspends an app shortly after it leaves the screen [4]. Whether Kannu can still tell both the start and the end of a Focus by itself waits for a test on a real iPhone, see [Open](design.md#open) |
| Do Not Disturb on Android | The same offer, and nothing by itself | Android tells a closed app of a change only when that app has Do Not Disturb access, with which it could also change the setting [5] |
| The game a computer runs | Not told | Kannu would have to read the list of running programs, and a Flatpak cannot see other programs [6] |

## What a person does with a status

1. A row of people stands above a group's chat: one's own entry first, then each current member who
   has a status or [the voice room's mark](#the-voice-rooms-mark), by name and then by public key.
   An entry shows the emoji and as much of the text as fits. A press on another's shows all of it
   with the name and the end, and Report and Block, see [Reports](feed.md#reports).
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

## The status event

One custom event of kind 4850 without tags. Neither the registry of kinds [2] nor another part of
this file has that number, both read on 2026-12-23. Its content is a JSON object with these five
fields, all required, written in this order:

| Field | Value |
| --- | --- |
| `at` | When Set or Clear was pressed, in whole milliseconds since 1970-01-01 UTC, from 0 to 9007199254740991. It can be later than the clock, see [Setting and clearing](#setting-and-clearing) |
| `emoji` | One emoji by the rule of [Comments and reactions](feed.md#comments-and-reactions), or empty |
| `text` | One line of at most 80 characters, counted as in [The feed's events](feed.md#the-feeds-events), or empty |
| `until` | The end, in whole seconds since 1970-01-01 UTC, from 0 to 604800 more than `at` / 1000 rounded down |
| `v` | 1 |

An event with an empty `emoji` and an empty `text` is a clear, and its `until` is 0. A status for
four hours and a clear, without the spaces that follow each:

```json
{"at":1798016000000,"emoji":"","text":"Playing a game","until":1798030400,"v":1}
{"at":1798020000000,"emoji":"","text":"","until":0,"v":1}
```

A sender writes:

- The text cleaned as a name is in [Events in the room](guest-rooms.md#events-in-the-room): each run
  of white space, direction marks and control characters becomes one space, none stays at either
  end, and a text with nothing visible left is empty. The field takes no character past the 80th.
- In a string only the quotation mark and the backslash escaped, each with one backslash.
- After the closing brace spaces, until the content's bytes in UTF-8 plus the number of quotation
  marks and backslashes in it are exactly 512. Marmot puts the content into another JSON text,
  where each of those takes one byte more. So a clear and every status have the same size at the
  relay, tested. The longest possible one takes 470.

A reader:

- Ignores an event with another `v`, a field missing, of another type or out of its range, a key
  twice, or text that is not valid UTF-8, and takes fields in any order and unknown ones, as for a
  hide in [The feed's events](feed.md#the-feeds-events). It checks neither the tags nor the length.
- Cleans the text in the same way, and cuts one of more than 80 characters there, with three dots.
  It does not draw an `emoji` that is not one emoji. When nothing is left of either, the event is a
  clear, whatever its `until`.
- Takes, for each group and account, the event with the highest `at`. At the same `at` a status
  goes before a clear, and then the higher id. So an event that arrives late changes nothing, and
  one that has ended gives its place to no older one.
- Shows a status until the first of three times: its `until`, 7 days after the row's `received_at`,
  and the row's `retention_expires_at` when it has one.
- Counts only the feed's groups, see [The list and its order](feed.md#the-list-and-its-order), and
  in each only the members its roster lists now. A row marked `invalidated` counts only on the
  device that sent it, see [What became of it](#what-became-of-it).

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
  are covered, as a post is in [Reports](feed.md#reports).

## Setting and clearing

Set sends the status to every ticked group, and a clear to every other group that shows one of the
person's. Clear sends a clear to every group that shows one, whatever is ticked. A group shows one
here also while the row waits or was marked not sent.

1. All events of one press have the same `at`: the clock, or the highest `at` of the account's own
   events in any group, those marked not sent included, plus a random number from 1 to 1000,
   whichever is higher. The random step makes it unlikely that two devices pick the same `at` while
   the highest lies ahead of their clocks. `until` is counted from the same reading of the clock,
   rounded down to a whole second, and not from an `at` that is higher than the clock. An end kept
   from the status before stays as it was.
2. The app sends the clears first and then the statuses, each as [Sending a
   post](feed.md#sending-a-post) sends a post: with `marmot_send_custom_event_with_client_token` and
   a token of its own for each event, and with the feed's rules for the same content twice within a
   second and for a full queue. No note is written.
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

## What became of it

One's own row says it, as for a hide in [Sending a post](feed.md#sending-a-post): with `invalidated`
true it is marked not sent, also when it has a `source_epoch`; else it is sent with a
`source_epoch`, which can be 0, and waits without one. `marmot_local_send_status` is never asked:
its state was completed for a status that no relay had, and still engine-owned for one that had been
sent after a restart, both tested.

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

## The status's texts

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

## Several devices, joining, leaving and signing out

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
- Marmot takes a report of a status as of a post, tested, and [Reports](feed.md#reports) holds for
  it, apart from "Hide for everyone": a status ends by itself.

## The voice room's mark

A member without a status has the mark "Joined the voice room at 20:10" while they may be in
[the voice room](design.md#the-voice-room). Nothing is sent for it: it comes from the stored events
of kinds 4810 and 4811.

- A session counts while its latest join is less than 4 hours old, Judgement, and the group has no
  leave of it. Of a member's several sessions the one that joined last counts.
- The time shown is that of the session's first join, since a device can send its join again after
  a pause. The time of a join is the earlier of its `recorded_at` and `received_at`.
- The app reads these rows with a call of their own: the newest 500 without a group, and twice as
  many while as many came as it asked for and the oldest `recorded_at` is less than one day old.
- The mark says when somebody came and never that they are still there. A device that crashed keeps
  it for up to 4 hours, and it goes after 4 hours though the person may still be talking. One's own
  entry has none.

## The offer from a Focus

Kannu looks when it comes to the front and when the sheet opens, and at no other time. While no
group shows a status of the person's, their entry then has the offer, with Not now beside it. A
press on it opens the sheet with the words filled in. Nothing is sent before Set, and what is sent
is a status like any other: it ends when the person said, not when the Focus does.

| Platform | What Kannu reads | What it offers |
| --- | --- | --- |
| iPhone and Mac | Its own Focus filter, with `SetFocusFilterIntent.current` [7]. The person adds Kannu's filter to a Focus in the system's settings [8] and types the words there | Those words, cleaned and cut to 80 characters. Nothing for a Focus without the filter or without words, or when the call fails |
| Android | `getCurrentInterruptionFilter()`, for which the page names no permission [5] | "Notifications silenced" for priority, alarms and none. Nothing for all and unknown |
| Linux and Windows | Nothing | Nothing |

- After Not now or a Clear, the entry offers nothing for 12 hours, Judgement, or until Kannu has
  looked and found nothing to offer, whichever comes first. The sheet still has the words as a
  choice. The app keeps only the time of that press, among its settings.
- On Android the sheet has a switch, "Offer this when notifications are silenced", on at first. On
  an iPhone and a Mac the filter is that switch, and a line in the sheet says how to add it.
- The filter says which words the person chose and not whether notifications are silenced, so there
  Kannu never says so. Apple's other way, the Focus status, says only yes or no, and needs the
  person's permission for it and for notifications [9].

## What others learn, and limits that stay

- An end hides a status and deletes nothing: each one stays in every member's encrypted database,
  and at the relay for as long as it keeps events.
- The relay sees of a status what it sees of any message, the group's id, the time and the size,
  see [Where people's information lives](design.md#where-peoples-information-lives). The even size
  can tell that it is a status, and not whether it was set or cleared. One press sends to several
  groups at the same moment, which can tie them together for someone who watches the relay.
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
  [the feed's](feed.md#the-feeds-limits-that-stay) do. Five friends who each set and clear a status
  once or twice a day write 10 to 20 rows a day, and each start reads all there are, which was not
  measured.

## What the tests of the status showed

2026-12-23, on the CachyOS desktop: two runs of a small program over the Linux library's own client
and Marmot C 0.21.0, with two throwaway accounts, one of them on two devices, and nostr-rs-relay
[1] in a container on loopback. A proxy before the relay refused an event and kept it, kept one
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
after the kinds and the blocks, newest first by the sender's clock [10], and all of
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

## The status's open question

Nothing here waits for Akira. One question is open, and a test answers it: whether an iPhone can
set and end a status by itself when a Focus turns on and off. The two ways:

- a. Kannu offers the words when the person opens it, and they press Set. Recommended, and what
  this section has until the test under [Open](design.md#open) passes.
- b. Kannu sets and ends the status by itself, once that test has passed on a real iPhone.

## Tests the status needs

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

## Sources

1. https://github.com/scsibug/nostr-rs-relay
2. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
3. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/38.md
4. https://developer.apple.com/documentation/uikit/extending-your-app-s-background-execution-time
5. https://developer.android.com/reference/android/app/NotificationManager
6. https://docs.flatpak.org/en/latest/basic-concepts.html
7. https://developer.apple.com/documentation/appintents/setfocusfilterintent/current
8. https://developer.apple.com/documentation/appintents/defining-your-app-s-focus-filter
9. https://developer.apple.com/documentation/usernotifications/handling-communication-notifications-and-focus-status-updates
10. https://github.com/marmot-protocol/mdk/blob/marmotc-v0.21.0/crates/storage-sqlite/src/app/account_projection.rs
