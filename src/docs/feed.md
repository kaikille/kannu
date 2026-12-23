# The feed

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Planned, not built, as of 2026-12-23: no app has any code for it. It comes after
[the live map](map.md), whose work changes the same files of `kannu_core`, and after
[the status](status.md), which brings sending with a token and what a row says of a send, see
[Order of work](design.md#order-of-work). Posts of text need nothing else first. Pictures and videos
need a media server, which is not chosen, and the public feed needs the group's feed and someone who
answers reports, see [The feed's open questions](#the-feeds-open-questions).

Members post for their group, and everyone in it reads, reacts and comments in one list. Akira,
2026-12-23: "also implement mismeet there and social media feed like a mix of text and media stuff
like primal does", then "everyone also", to the question whether only the group should see the
posts. Claude read that as two feeds kept apart: the group's, encrypted for its members, which this
section specifies, and after it a public one, see [The public feed](#the-public-feed).

It is a spec that every platform implements alike, as [The voice room](design.md#the-voice-room) is
for a group's room. Every rule, row and figure is Claude's of that day. "Judgement" marks one with
no source. "Tested" means run that day with Marmot C 0.21.0, throwaway accounts and a relay on the
same computer, see [What the feed's tests showed](#what-the-feeds-tests-showed).

Text posts are built first and need nothing new on any server. What depends on the media server
stands under [Pictures and videos in a post](#pictures-and-videos-in-a-post) alone.

| Question | Decision | Why |
| --- | --- | --- |
| How many lists | One over all the person's groups, each post with its group's name, and a filter for one group | A person with four groups would otherwise look in four places. The cost is a post sent to the wrong group, which [Sending a post](#sending-a-post) guards against |
| What carries a post | A Nostr comment, kind 1111 [6], with a number of Kannu's own that says it belongs to the feed | Marmot lets an author edit such an event and send files with it, which it does for no kind of Kannu's own, and one without a lowercase `e` tag stays out of the chat's unread count, preview and notifications [7]. A chat message with a mark would show in every member's chat, and in other Marmot apps |
| Who can post | Every member of the group | A small private group |
| Which device posts | Any, phone or computer | Nothing in it needs a phone |

## What a person does in the feed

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

## The feed's events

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
  comment. Neither 4830 nor 4831 is in the registry of kinds [3], read on 2026-12-23.
- Kind 1111 is used outside its own rules. NIP-22 wants every comment to name a root with `E`, `A`
  or `I` and its parent with a lowercase `e`, `a` or `i` [6]. A post here has no root, and neither
  a post nor a comment has a lowercase `e`, `a`, `i` or `p`: with an `e` Marmot counts it as an
  answer in the chat [7]. So an app writes the tags as the table has them, never with a library's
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

## Sending a post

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
  and a relay answers, by Marmot's docs [8]. With the app open, one went out 6 seconds after the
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

## The list and its order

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

## Comments and reactions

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
  out: words, `-`, which NIP-25 calls a dislike [9], and a name between colons, another app's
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

## Editing

- One's own post or comment can be edited at any time with `marmot_edit_message`, within the limits
  of a new one. Marmot refuses an empty text. Files and a quote stay as they were.
- Everyone sees the newest text and "Edited". The earlier texts stay in each member's database, and
  Kannu shows them in one place, to an admin, under a post or comment with an open report, see
  [Reports](#reports).
- An edit neither settles a report nor lifts an admin's hide.

## Deleting, hiding and muting

Delete is for one's own, after a question, with `marmot_delete_message`.

- The post leaves every member's feed, with its comments and reactions, as soon as their app hears
  of it. A post that quotes it shows "Deleted post" in the quote's place.
- The words do not leave the devices. Marmot keeps the row in each member's encrypted database, and
  gave the first text back after the delete on every device, tested. The relays keep the encrypted
  event as long as they like, and nobody can take back what a member has copied. The question says
  so in short.

An admin can hide another member's post or comment for everyone, and show it again. Marmot lets an
admin delete only chat messages [10], so this is Kannu's own event, and it hides without deleting.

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

## Reports

- Report sends one of seven reasons with an explanation of up to 1,000 characters, Judgement, which
  may be empty. The reasons are "Nudity", "Harmful link or file", "Rude or hateful", "Illegal",
  "Spam", "Pretends to be someone else" and "Something else", for Marmot's nudity, malware,
  profanity, illegal, spam, impersonation and other.
- Marmot gives a report to every member, not to the admins alone [10]. So the page before sending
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

## Pictures and videos in a post

This part waits for the media server, which is [open](design.md#open). Until an app has it, a post
with files from another app shows its text and "1 file this version of Kannu cannot show", which
counts no picture that stands for a video. Nothing here was run: it is read in Marmot's code and
docs at 0.21.0.

Marmot encrypts a file on the device, puts it on the media server that the group names, and the
event points to it. A group that was made before Kannu named a server is "text-only for life", as
Marmot's code puts it, and nobody can add one later [18]. The app sees that in the group's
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
  at the relay, whose usual limit is 65,536 in strfry [5]. Text alone cannot come near it, so the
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
  while pictures load. `thumbhash` is the ThumbHash [11] of the picture as it is sent, its bytes in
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
event [19]. Without a check of Kannu's own, a change in the group between the upload and the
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

## Descriptions for a screen reader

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

## What the feed keeps

| What | Where | For how long |
| --- | --- | --- |
| Posts, comments, reactions, edits, hides and reports | Marmot's encrypted database, on every member's device | As long as the chat: until signing out. When another Marmot app turned disappearing messages on in the group, until the group's next message after their time is up |
| The same, encrypted | The group's relays | As long as each relay likes. relay.primal.net names no limit |
| The app's own notes: the latest post seen in each group, the people muted, a note of each send under way, with its files, and on a phone the post being written | One folder `feed` beside Marmot's, and in it a folder for each account, named by its public key in hex, with the notes and the prepared files and nothing of theirs anywhere else: `~/.local/share/kannu/feed` on Linux, `%LOCALAPPDATA%\kannu\feed` on Windows, `Application Support/Kannu/feed` on the Mac and iPhone, kept out of backups, and `no_backup/feed` on Android. Only the user can read the folder | Until signing out, also one that was cut short. The note of a send goes once Marmot has answered, and a post being written when it is posted or thrown away |
| Pictures and videos | The media server, encrypted, and copies on each device in Marmot's store, encrypted too | On the server one year from the upload, which the choice in [Open](design.md#open) may change; then the post says "This picture is no longer on the server". On a device six months, which the person can change. Judgement |

- The form of the notes is each app's own, since no other app reads them. They name the account by
  its public key and hold nothing a member wrote but what this person is writing or sending. No log
  holds a post, a name or an id of a post.
- A deleted post's file stays on the server, encrypted, until its time is up. Marmot has no call
  that deletes it.

## Several devices, leaving and coming back

- Each device of an account gets the posts from when that device joined the group. A new one starts
  with an empty feed. One's own posts from another device are one's own there too, to edit and to
  delete.
- What was seen and who was muted stay on each device. Blocks belong to the account.
- Someone who joins a group sees posts from then on, and no earlier post, comment or hide, tested.
  A comment on an earlier post is not shown to them.
- A member who is removed, or leaves, no longer sees that group's posts in the feed, as its chat
  leaves the list of chats. With [A group's members](members.md) the chat stands among the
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
  [Signing out](design.md#signing-out). In that order: the mark is written, the location shares are
  stopped, the account's folder in `feed` is deleted, then Marmot is called. Never another account's
  folder. An app that is ended before the call has lost only its notes, such as who was muted.
- A start deletes from `feed` each folder whose account Marmot neither lists nor has a directory
  for under `accounts`, which has the same name, seen in a test. While that cannot be read it
  deletes nothing. When no account is left, the whole of `feed` goes with the storage's directory.
- What still waits when signing out is lost, a delete too, and then the post stays for good:
  tested, the other member still had it 25 seconds after the relay was back. So the question at
  signing out counts, for each post and comment, the account's latest row of each kind that waits,
  as in [Sending a post](#sending-a-post): first the deletes, but not of a post that waits itself,
  then everything else together, see [The feed's texts](#the-feeds-texts). Leaving a group asks the
  same for that group.

## The feed's texts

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

## Who learns what of a post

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

## The feed's limits that stay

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
  event dated more than 15 minutes ahead [5]. The chat has the same limit.
- A comment sent by a device that has not heard of a new member yet cannot be opened by that
  member.
- No relay promises to keep an event until every device has fetched it, so a device that was off
  for long can miss posts, as it can miss messages.
- A post, a comment and a hide are rows of the group beside its messages. The chat skips them, and
  they still count among the latest 200 rows it reads, so a busy feed shortens the chat until the
  chat can page back.

## What the stores ask of a feed

Kannu's chat already carries other people's words, so most of this holds without a feed. It has to
be there before a store release, not before the first build:

| Store | Asks | Kannu's answer |
| --- | --- | --- |
| Apple, 1.2 [4] | A way to keep objectionable material from being posted, a way to report with timely answers, blocking, published contact information, and that the developer removes what breaks the rules. It does not take apps for random or anonymous chat | Reported posts are covered until pressed, and an admin hides; a list of words on the device that cover a post; report; block; an address in the app and on its page. Kannu's makers cannot take a group's post away from outside, so Apple is asked before a release, about that and about guest rooms |
| Google Play [12] | Terms accepted before the first post, what is not allowed, reporting and blocking of posts and people in the app, and action on what is reported. An app that allows incidental sexual content also needs a filter that takes two presses to turn off, and an age screen | The same, and one page with the rules before the first post or message. The filter and the age screen are needed only if those rules, not written yet, allow such content |
| Google, child safety [13] | Published standards, a way to give feedback in the app and a named contact, from an app declared Social or Dating, or one "whose core functionality" is random or anonymous chat | Kannu is declared under Communication. By the page's words a guest room, which a member's link opens, does not make it an anonymous chat app. Google was not asked |
| Microsoft, 11.12 [14] | The rules in the app and on a page, reporting to the developer for review and removal, or finding such content without a report, respect for the person's safety, parental and content settings, and taking content away when Microsoft asks | The same. Microsoft is asked before a release about removal, as Apple is, and which of Windows' settings are meant |

- Reporting to Kannu's makers: Marmot can send them an encrypted report about a person,
  `marmot_submit_moderation_report`, once Kannu names a key and someone reads what arrives. Until
  then a published mail address does. Neither exists, see [Open](design.md#open).
- The list of words, the page with the rules and the address to write to are not made yet.
- No store was asked whether covering posts on the device is enough in an encrypted app.

## What the feed's tests showed

2026-12-23, on the CachyOS desktop: seven runs of a small program over the Linux library's own
client and Marmot C 0.21.0, with one to three throwaway accounts and nostr-rs-relay [2] in a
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
  fits the 65,536 that strfry comes with [5]. What the Pi relay and relay.primal.net are set to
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

## The feed's open questions

These are Akira's to settle, and none has an answer as of 2026-12-23. The first build, with text
alone, waits for none. The recommendations are Claude's.

1. Where do the encrypted pictures and videos go? What each way costs is under
   [Open](design.md#open). A group made before a server is named has to be made again to get
   pictures, in the chat too.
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

## The public feed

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
  its rules allow [20], and never in its tags, which anyone can read.

| What | Kind | From |
| --- | --- | --- |
| Post, and an answer to one | 1 | [15] |
| Pictures and their descriptions | `imeta` with `alt` in the post | [16] |
| Sending on, like, delete, report | 6, 7, 5, 1984 | [1] |
| Name, people followed, relays, muted people, media servers | 0, 3, 10002, 10000, 10063 | [1] |

What everyone sees, and the page before the first post says it: every word, picture and time, whom
the person likes and follows, and that all of it is one person's. A relay and a picture's server
also see the device's address and what it reads. Deleting is a request that others may ignore
[17].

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
  [Relays](design.md#relays), so the list is tried before it is built. The person can change it.

Its pictures go to a media server that takes them as they are, since nothing hides them. Which one
is part of its full spec.

What it shows at first: posts of the people the person follows, newest first. No trending, no
strangers' answers by default, and pictures load by themselves only from people the person follows.
True counts, search and suggestions need a server that reads all of Nostr, as Primal runs one, and
Kannu has none.

What it brings with it:

- Strangers' words come into Kannu, so the duties in
  [What the stores ask of a feed](#what-the-stores-ask-of-a-feed) fall on Kannu's makers in full:
  someone reads the reports and answers in time. Who that is is [open](design.md#open).
- The age rating in each store is answered anew, and the privacy policy names the public relays.
  What the law asks of whoever publishes such an app is not checked.
- A client for public relays, a list of people followed, handling of spam, and a second key to look
  after.
- Its events are the first thing Kannu sends that anyone can read on purpose. `src/CLAUDE.md` has
  the exception.

## Sources

1. https://github.com/nostr-protocol/nips/blob/master/README.md#event-kinds
2. https://github.com/scsibug/nostr-rs-relay
3. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
4. https://developer.apple.com/app-store/review/guidelines/
5. https://github.com/hoytech/strfry/blob/1.1.3/strfry.conf
6. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/22.md
7. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/docs/marmot-architecture/overview/thread-messages.md
8. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-uniffi/LOCAL-SENDS.md
9. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/25.md
10. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/docs/marmot-architecture/overview/content-moderation.md
11. https://github.com/evanw/thumbhash
12. https://support.google.com/googleplay/android-developer/answer/9876937
13. https://support.google.com/googleplay/android-developer/answer/14747720
14. https://learn.microsoft.com/en-us/windows/apps/publish/store-policies
15. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/10.md
16. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/92.md
17. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/09.md
18. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-app/src/groups.rs
19. https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/crates/marmot-app/src/client/mod.rs
20. https://github.com/nostr-protocol/nips/blob/521ec773f108784b3670911d64302f5e43c7eb76/51.md
