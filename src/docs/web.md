# The web version

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Akira, 2026-12-14: "yes and kannu should also have a web version", in the answer that allowed the
guests' page of [Guest rooms](guest-rooms.md). It is built, in
`src/web/`: Kannu's copy of `marmot-ts`, the relays, groups, invitations, chat, the voice room's rules
and the encrypted store under them, and the page that shows them, see
[What the page shows](#what-the-page-shows). It is online at
[https://kannu.taitoakaikille.fi](https://kannu.taitoakaikille.fi) since 2027-01-01. Akira opened it
that day and asked for another look, see [The look, from Discord](#the-look-from-discord). That look is
online since 2027-01-02, on Akira's "yes" to "Shall I publish the new look to kannu.taitoakaikille.fi
now?". A name of one's own and the tiles of the voice room followed the same day, on "Yes, publish it" to
"Shall I publish your own name and the new voice room to kannu.taitoakaikille.fi now?". In the afternoon came
[a join with one click](#joining-a-voice-room-as-in-discord), voice rooms made with one press, [invite
links](#an-invite-link), new names for a room, a bin that deletes one, [the camera](#the-camera-on-the-page) and a
page without messages, on "Yes, publish it" to "Shall I publish voice rooms, invite links and cameras to
kannu.taitoakaikille.fi now?". No call was tried there yet.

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
  [organisation](https://github.com/marmot-protocol/marmot-ts), under the MIT licence, with
  [a reference web chat](https://github.com/marmot-protocol/marmots-web-chat) built on it. Its README
  calls it alpha and not audited. Tried on 2026-12-31, see
  [A browser member in a group](#a-browser-member-in-a-group).
- MDK itself, built for a browser. MDK 0.21.0 compiles three of its libraries to WebAssembly in its
  own checks, the group engine among them, and [its README](https://github.com/marmot-protocol/mdk/blob/marmotkit-v0.21.0/README.md)
  says that this claims no browser support for storage, the runtime or the bindings. Kannu would
  write those three. [Its releases](https://github.com/marmot-protocol/mdk/releases) hold nothing
  built for a browser. Not tried.
- A browser runs on Windows too, where the group plays. That a web version would reach Windows
  before a native app was a reason for it on 2026-12-14 (Claude) and is none since the Windows app.

Where a browser keeps a member's key is in
[A member's key in a browser](#a-members-key-in-a-browser). Not checked: whether a page can share a
game's picture as the native apps share a screen.

## Voice first on the web

The page gets the voice room before the chat, and Akira tries a call by ear: Akira, 2026-12-31,
"shouldnt i test how the web version voice feels?", said when Claude's plan had the voice room a
round after the page. The order is Claude's reading of that and of Akira's words of 2026-12-24, "just
polish voice before anything else in kannu".

- First sign-in, the list of groups and an invite to accept, then the voice room, then the chat.
  After them came [the face cam](design.md#the-face-cam), see [The camera on the
  page](#the-camera-on-the-page). Next is watching a shared screen.
- **The page shows no messages for now**: Akira, 2027-01-02, while trying the page, "left bottom is
  wrapping when no one is in call. make camera work. also could we make it easier so that you can hop on
  with fresh account to a voice room and anyone can rename it? hide the messages for now we focus on
  voice". Claude's reading: they are hidden and not taken out. What the others write still arrives and is
  kept, nothing on the page says so, and all comes back with one switch, `showsMessages` in `session.js`.
  What this file says of a chat's messages, of reading and of sending holds for the page with them.
- The trial call is at the page's own address: Akira, 2027-01-01, "what. why not just the
  kannu.taitoakaikille.fi", said after Claude gave steps for a call from localhost. That the call
  comes before anything is online was Claude's order, not a developer's, and is dropped.
- A page may use the microphone over https, as at that address, or on localhost.
- A page gets key presses only while its window is in front, so push to talk cannot work there
  during a game as it does in the apps for Linux, Windows and the Mac. What else a browser lacks is
  written here as it is found.

Not checked: how a call sounds in any browser with a real microphone.

## The web version's address

The web version is at `kannu.taitoakaikille.fi`: Akira, 2026-12-31, "Yes, its own address",
the answer to "Shall the web version get its own address, kannu.taitoakaikille.fi?". The other was a
folder under `kaikille.github.io/kannu`, where the guests' page and the specs' pages are. A browser
keeps [what a page saved](https://developer.mozilla.org/en-US/docs/Web/API/IndexedDB_API) for each
address apart, so code in either of those pages could have used a member's saved key. A later move
of the address signs every member out, so it was settled before anyone signs in.

Akira, 2026-12-31, on publishing it: "go online with the kannu.taitoakaikille.fi", said after Claude
had listed what comes next as the trial call, then the face cam, with the address still waiting for
a yes. Claude's reading: this is the yes to setting the address up and to the web version's first
publish there. That was made on 2027-01-01, once the tests had passed, after Akira's words under
[Voice first on the web](#voice-first-on-the-web). Each later publish needs a yes of its own, see
[src/CLAUDE.md](../CLAUDE.md#working-here).

Until then the address showed one line that said the web version was not here yet: Akira, 2026-12-31,
"signed in, create the public repo with the one-line page", the answer to "Signed in at Zoner, and
shall I create the public repository kannu-web with the one-line page?". It opens over https since
that day. How, by Claude, 2026-12-31:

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
- `src/web/publish.mjs` publishes the page as a pushed commit has it. The commit it makes in
  `kannu-web` links that one, so whoever gets the page can find its source, as the AGPL asks. By
  Claude, 2027-01-01.
- GitHub lets a browser keep each file for 10 minutes. So for that long after a publish a browser that
  had the page open shortly before can show the older page or mix files of both. Loading the page
  again after that is enough. Claude, from the `max-age=600` the address answers with. Not tried.

## A browser member in a group

A group that Kannu's apps made alone requires one component,
[`marmot.group.account-devices.v1`](https://github.com/marmot-protocol/marmot/blob/ff51531/app-components/account-devices-v1.md)
with the id 0x800d, which lets a member add and remove devices of their own without being an admin.
MDK requires it once every member's library has it, no setting turns that off, and it is never taken
back. `marmot-ts` 0.10.0 lacks it, so MDK refuses to invite its members into such a group.
[Kannu's copy](#the-copy-of-marmot-ts) has the component and its rules, and is invited.

Two tests on 2026-12-31 show both. The first, on the Mac, put accounts of the untouched `marmot-ts`
0.10.0 and of MDK 0.21.0 into one group:

| Who makes the group | An untouched `marmot-ts` member can join |
| --- | --- |
| A native app, alone or with members on native apps only | No. MDK refuses the invite |
| A native app, with the browser member in it from the start | Yes |
| The browser member | Yes |

A group that works closes later: 92 seconds after its last `marmot-ts` member was removed, MDK
required the component by itself, and the next one was refused. MDK waits up to 15 minutes.

The second, on the CachyOS desktop, is that of the copy, see
[What the test against MDK showed](#what-the-test-against-mdk-showed).

What stays so:

- MDK 0.25.0 widens the gap again. A group it makes alone also requires the component 0x8011 and a
  cipher suite made to withstand quantum computers, and neither `marmot-ts` nor the copy has them. So
  native apps that moved to 0.25.0 would make groups no browser member can join, until it has both.
- `marmot-ts` stores a member's group keys and the chat's text in the browser's IndexedDB with no
  encryption, and leaves the account's own key to the page. So Kannu's page gives it a store of its
  own, see [A member's key in a browser](#a-members-key-in-a-browser).
- A key that is in one of Kannu's apps already and signs in to the web version as well is a second
  device of that account. Adding one to a group is not built in any Kannu app, so such a member is
  in none of their groups in the browser until an admin invites them there.

## What the page shows

By Claude, 2026-12-31, not put to a developer. The rules are the apps', from
[The first key](design.md#the-first-key), [Signing out](design.md#signing-out),
[The voice room](design.md#the-voice-room) and [The chat](design.md#the-chat), with the words of the
Linux app but for the account's two keys, see [The look, from Discord](#the-look-from-discord). This
section holds what a browser changes.

The page is one of these at a time:

| What it shows | When |
| --- | --- |
| "Opening" | Until the store is open |
| "Kannu is open in another tab" | Another tab of the browser has it. One tab at a time holds the store, and this one goes on by itself once the other is closed. An invite link that was opened here shows in that tab, and this one says so |
| That the store does not open, with what to do | The browser gives the page no database, or something in it was changed. See below |
| "Kannu stopped", with a button that loads the page again | A fault of the page's own while it opened. The store stays as it is |
| The welcome, with "Create a new account" and "Sign in with a recovery key" | In the cases the apps have it for: a start after a sign-out, and a key that could not be made. At the first visit the page makes a key and opens the chats, as the apps do |
| The voice rooms: the list with the invitations above it and the person's corner under it, and beside them one open room, the settings or, for someone with none yet, a button that makes one. In a narrow window the two sides take turns. With messages it is the same list as chats | An account is there |
| "You are invited to a voice room", with a field for a name and "Join", see [An invite link](#an-invite-link) | The page was opened with such a link, until the person is in or pressed "Not now" |
| "Signing out", and nothing else of the account | From the yes until all of it is done |
| What signing out could not do | After it, until it is read, also when the page was closed before |

**Signing in.** The first visit makes a key and signs in with it, by Akira's words of 2026-12-25 on
the first key. So whoever opens the address publishes an account, a visitor who only looks too.
Who has a key in an app finds "Switch account" on the card behind their picture, and in the settings
beside "Sign out".

- No line over the page asks the person to save the recovery key. One did until 2027-01-02, with the
  button "Save it now". Akira, while trying the page: "dont mention the save it now thingy". The
  settings have the key, and say that it is the only way back once the browser's data is cleared and
  that it belongs somewhere like a password manager.
- The secret key is in the page's elements only while it is shown, and nothing of the account is
  once a sign-out began.
- Where the browser has not promised to keep the page's data, the settings say that it may sign the
  person out by itself, as Safari may after 7 days without a visit, with the button "Keep me signed
  in". That is `navigator.storage.persist()`. Firefox then puts a question to the person, so the page
  asks after a press alone. The sign-in with another key asks too. This had a line over the page too,
  which would have come up in the place of the one on the recovery key. It went with that one: Claude's
  reading of Akira's words, 2027-01-02.
- A key that is in an app too is a second device of the account here. It sees none of the account's
  groups until an admin of each invites it from an app, and the page says so to someone who typed
  their key in and has no chats here.
  That takes an admin other than the person: the apps refuse one's own key in an invitation. So
  someone who is a group's only admin cannot bring their own browser into it yet.
- For a key typed in, the page first looks for the account's own lists of relays, and where one is
  missing it asks before it publishes Kannu's.

**When a relay does not answer.** What this browser has is shown at once, before any relay answers.

- With no relay connected for four looks in a row, 5 seconds apart, one line over the whole page says
  "No connection. Until it is back, nobody can join or leave a voice room here.", and the person's
  corner says "Offline". Both go at the first look that finds one. Before the person let the page publish
  the lists of a key typed in, no relay is asked for anything, and the line stays away. The page
  connects again by itself, after 1, 2, 5, 10 and then every 30 seconds, and at once when the browser
  says the network is back or the page comes to the front.
- While the account's KeyPackage is not on a relay, and that takes longer than 3 seconds, the page says
  "Getting your account ready. Others can invite you once this is done." It tries again every 30
  seconds.
- One such line stands there at a time: that no relay answers comes first, then the question before
  the lists are published, and last that line.
- A group this browser is not in has no voice room in the list, and in a narrow window its Join is
  off. A join that no relay takes ends with the reason and no room.

**When a message does not go out.** It stays in the chat, reads "Not sent", and has Send again, Copy
and Delete. This is less than the apps do, which put a text back into the field when the send fails
before it is stored: here a message is always stored first.

- What goes out is written down before it goes. A message whose fate the page never learned, since
  it was closed meanwhile, reads "Not sent" at the next start.
- A message is marked as on its way before the chat has it, so one that was cut off in between never
  reads as sent.
- Send again sends the same event, with the same id and time. Whoever had it already sees it once,
  see [What the test against MDK showed](#what-the-test-against-mdk-showed).
- An invitation that cannot be accepted stays, with the reason.

**When the store cannot be opened.** The page never signs in without it, and never writes over what
it cannot read.

- With no database, as in some private windows or with storage blocked, it says so: "This browser
  does not let Kannu keep you signed in. A private window, or a setting that blocks site data, can do
  that."
- With something changed or missing in it, it says that what this browser kept does not open, that
  the chats are still on the others' devices, and offers one button, which deletes it all after a
  question and leads to the welcome.
- When the browser deletes the store while the page runs, the page stops and says so. A write that
  fails, as on a full disk, fails what asked for it: a message reads "Not sent".

**Signing out** follows the apps' rules. The mark that a sign-out began lies in `localStorage`, the
one thing outside the store, and names no account.

- Two presses count as one: while a sign-in, a sign-out or a start over goes on, the next one does
  nothing.
- A sign-out whose mark cannot be written does not begin, and the page shows why.

**What counts as read.** The rules are the apps': the end of the chat on the screen, the page in
front and visible. The page's mark is the newest message by time and then by id. A sender whose clock
runs ahead dates a message after now, and a mark there would pass over what others write until then.
So the mark stays at or before the browser's own time, and the page notes by id which messages dated
after it were read.

**Who talks while something else is shown.** The corner under the list holds the person's picture and
name with the buttons for mute, deafen and the settings, and over them, while in a room, its state, its
name, a button for the camera and one that leaves it. In a narrow window the corner is under the list, and
while in a room under whatever else is shown, but for the room itself, which has the same buttons under the
people in it. The state is one line, and "Voice connected" also while the person is alone: it said that nobody
else was there until 2027-01-02, which took two lines. The open room says that.

**Names.** A person's name comes from their public profile, the display name before the name, as in
MDK. For one without, the page makes up the name that MDK does, such as "Quiet Badger", from MDK's own
two lists of words and the same bytes of the account's id, so a person has one name here and in the
apps.

A person gives themselves a name in the settings, which the card on their picture leads to. Nothing asks
for one before that, an invite link included: Akira, 2027-01-02, "name can be changed afterwards". Akira,
2027-01-02: "sure. also i can create a voice channel. lets do that next", the answer to "Shall I build
choosing your own name on the web page next?". Claude took the voice channel in those words for the one
in Discord that Akira had made for a look at it, and learned later that day that the page needs one of its
own, see "Making a voice room and inviting to it" below. No app lets a person pick a name yet. How it works is
Claude's, 2027-01-02, not put to a developer:

- The name goes into the public profile, a Nostr event of kind 0, as both its `name` and its
  `display_name`, as MDK writes the two. The page says beside the field that anyone can look it up.
- Another Nostr app may have put more there, such as a text or a picture, and a new profile replaces
  the old one whole. So the page first reads the newest one, keeps all else in it, its tags too, and
  dates the new one after it. Where none of the relays that the account writes to answers, the page
  changes nothing and says that the name was not saved.
- It goes to those relays and to the page's own, where the others' pages look.
- An empty field takes the name away, and the one that Kannu makes up is back.
- A name is cleaned as others' names are, and one of more than 60 characters is refused.
- Everyone who is in a voice room or group with the person sees a new name at once, in the apps and on a
  page that is open, which follows the profiles of those people on its own relay for as long as it is open.
  A page also asks for them when it is loaded, and again after 6 hours, on the relays for looking up too.
- An older profile never takes the place of a newer one that the page has seen, such as from a relay
  that missed the change.
- Tested in Node, beside the apps' library over a relay, and in Chrome and Firefox, see
  [What the page showed in a browser](#what-the-page-showed-in-a-browser).

**Making a voice room and inviting to it.** Akira, 2027-01-02, about the page online: "cant hop on a new
voice channel and invite a new person". The page showed neither until then, though its core had both. Every
group of Kannu has a voice room, so Claude reads a new voice channel as a new group. Later that day, with
both on the page: "could we make it easier so that you can hop on with fresh account to a voice room and
anyone can rename it?". The rest is Claude's, 2027-01-02, not put to a developer, with the rules of the
apps where they have one:

- "New voice room", a plus beside the heading of the list, asks nothing. It makes the group, named after the
  person, such as "Robin's room", opens it and joins it. Someone with no voice rooms has the same button in
  the middle of the page. Alone in the room they find "Invite friends".
- **Everyone whom the page lets in is an admin**, by the link and by a Kannu ID. In Marmot only an admin
  may name a group or add anyone, so this is Claude's reading of "anyone can rename it". It is done in the
  commit that adds them. It also lets each of them remove the others, which "Delete" below does to all of
  them at once and no Kannu has a button for with one person, see
  [Who may change what](members.md#who-may-change-what).
- It changes no group that exists. Where the person is no admin, as in most groups that an app made, the page
  shows no "Rename", no "Invite" and no "Delete".
- "Rename", a pencil beside the room's name, takes a name that is cleaned as people's names are. One of more
  than 60 characters is refused, and so is none. Everyone sees the new name at once, in an app too.
- "Delete" is a bin on the room's row in the list, and in a wide window beside the pencil too. Akira,
  2027-01-02: "also deleting voice channels should be easier". Until then the page had no way at all. In a
  wide window the row shows its bin under the pointer or the focus, and under a finger always. One question
  follows, with Cancel and Delete, since it cannot be undone.
- In Discord it takes three presses, by [its help page](https://support.discord.com/hc/en-us/articles/206343258-How-do-I-delete-a-channel)
  as of 2026-12-23: the gear beside the channel's name, "Delete Channel" in its settings, then "Confirm". It
  cannot be undone there either. Here it takes two, the bin and "Delete", as it should be easier.
- It deletes the room for everyone, which is Claude's reading, as a channel of Discord goes for all. The page
  takes all the others out of the group in one commit and then forgets the group, with its messages. So it
  ends the call of whoever is in it, and the row goes from the others' pages. When no relay takes the commit,
  the room stays as it was and the page says so. MDK's own way to close a group is not used, see
  [the members' open questions](members.md#the-members-open-questions).
- **Anyone who can rename a room can delete it**, since both take an admin. An invite link to a deleted
  room lets nobody in any more.
- What stays: the same account in another browser keeps the room, with itself alone in it, and deletes it
  there. Where another admin changes the group in the same moment, the removal can lose to that change, and
  the room is then deleted in this browser alone.
- Tested on 2027-01-02 over a relay on the same computer, with the apps' own library: after a deletion at the
  page, a member in an app and one on another page are both out of the group, and the page that deleted it has
  nothing of it after a reload. In both browsers too, see
  [Joining at once and deleting, in a browser](#joining-at-once-and-deleting-in-a-browser). Not seen: what an
  app's window shows of it.
- The room goes from the page in one step, with one sound of a leave at each person who was in it. Nobody is
  shown alone in it first. Whoever did not delete it is told nothing more.
- "Invite", at the top of a room, gives [an invite link](#an-invite-link) first. Under it, "Or invite an
  account" takes a friend's Kannu ID, for someone who has Kannu already. The question stays open after an
  invitation, so that one friend after another can be invited.
- A recovery key that is pasted there is refused with a warning. It is not sent or logged.
- The group lists a friend from the moment they are invited, before they accept. So before the page adds
  them it looks for the relays that take their invitations, and adds nobody it has no such relay for.
  When the invitation then reaches none of them, the page takes the friend out again and says that it did
  not go out. If that fails too, the friend stays listed without an invitation, and inviting them again
  says that they are in the group already.
- An invitation goes to every device of the friend, as MDK does it: each KeyPackage of the last 30 days
  that fits the group, 20 at most and one for each device, in one commit. With none that recent it goes to
  the newest that fits.
- A friend's list of relays for invitations is looked for on the page's own relay too. An account made on
  the page is named there alone, so until 2027-01-02 an invitation from one page to another found no
  relay to go to, and the page's core still called the friend added.

In Chrome and in Firefox two people with nothing but the page talk in the
voice room of a group that one of them made, see
[What the voice room showed in a browser](#what-the-voice-room-showed-in-a-browser), and over a relay a
friend's app and browser both get in, see
[What the test against MDK showed](#what-the-test-against-mdk-showed).

**Text from others** is only ever put in as text, never as HTML: names, chat titles, messages and
what a relay answers. An address in a message is a link by the rules of The chat, opens in a new tab
and tells the site it leads to nothing of where it was. Control characters and marks that turn the
direction of text are taken out of names and titles.

What the page lacks beside the apps:

- Lines about the group in a chat, such as "Sam added Alex".
- Seeing who is in a group outside its voice room, leaving a group, removing one person, and making or
  unmaking an admin.
- Adding a new device of someone who is in the group already. An admin does that from an app.
- Push to talk and picking a speaker, see
  [What a browser cannot do in the voice room](#what-a-browser-cannot-do-in-the-voice-room).
- Watching or sharing a screen, which is next, and nothing on the page says that someone shares one.
- A notice of a message while the page is closed or behind.
- The place of a late message: the page sorts by the time in the message alone, the apps by the
  group's epoch first.

### An invite link

Akira, 2027-01-02: "could we make it easier so that you can hop on with fresh account to a voice room". Until
then a friend had to open the page, copy their Kannu ID, send it, wait for the invitation and accept it. The
link's first version asked for a name and had a "Join" to press. Akira, 2027-01-02, on trying it: "joining
should happen imeddiately not after saying join", then "name can be changed afterwards". So whoever opens a
link is in the room with no press at all, but for the browser's own question on the microphone. The rest is
Claude's, 2027-01-02, not put to a developer.

What a person meets:

- "Invite" shows the link with "Copy link" and the time it runs out. It says that whoever opens the link can
  join, rename the room and invite others, and that someone of the room has to have Kannu open to let them in.
- Whoever opens it asks to be let in at once, under the name they have, which for a new account is one that
  Kannu made up. Until someone's page answers they see "You are invited to a voice room" and "Not now".
- They are let in by the first page that answers, and join the voice room at once, without "Accept".
- The link of a room they are in already opens that room and joins it. Someone who is in another voice room is
  asked about the switch first, as at any join.
- With nobody there to answer, the page says so after the second knock and goes on asking while it is open.
- "Not now" leads to their own voice rooms. The link stays in the address until then or until they are in, so
  a page loaded again goes on from it.
- A person whose microphone is refused or missing is not in the voice room. It is open before them, with Join
  and Mute, and the page says that they can join without one.
- **Sound without a press.** A browser lets a page play sound once the person pressed something on it, or while
  the page has the microphone: Chrome's and Firefox's own code say so, read on 2027-01-02. So the others are
  heard at once by anyone whose microphone is on. Someone who comes in muted by a link may hear nothing until
  they press something. The room then shows "Turn on sound", and any press or key does it.

How it works:

- **The link** is the page's own address with 28 bytes after the `#`, in URL-safe base64: a secret of 16
  random bytes, the first 8 bytes of the group's id, and the time it runs out, in seconds, 4 bytes. A browser
  sends what stands after the `#` to no server, so neither GitHub Pages nor a relay learns it.
- **It works for 7 days.** "Invite" gives the same link again while more than half of that is left, and then a
  new one. It cannot be taken back sooner.
- **The group learns of it** from an event in the group, kind 4870, with what stands after the `#` as its
  content. One counts from an admin alone, for its own group, and for 7 days at most. Whoever is let in cannot
  read what was sent before, so the links that still hold are told again after each time.
- **A knock** is an ephemeral event of kind 24870 on the page's own relay. All who have the link derive one
  key pair from it: SHA-256 over the words `kannu invite link 1` and the 28 bytes. The knock is addressed to
  that key in its one `p` tag and signed by a key made for it alone. Its content is encrypted to the link's
  key, and holds the same kind of event, signed by the account that knocks. So the relay learns that someone
  knocks at some link, and not who, or at which group. One dated more than 10 minutes from now does not count.
  The page knocks as soon as its account is on the relay, and then every 15 seconds.
- **Who answers** is an admin's page that is open: it adds the account as "Invite" does with a Kannu ID. So that
  not all do it at once, each waits 4 seconds for every one before it, and for 5 at most: first the admins who
  are in the voice room, then the others, each by their account's id. One who sees the account in the group by
  then does nothing.
- The invitation that comes goes to the page that knocked, which accepts it by itself, since the person
  opened the link of that group.

A chat app that shows a preview of the link loads the page's address without what stands after the `#`. It gets
Kannu's name, a line about it and the picture `share.png`, the same for every link.

Whoever has the link gets in, also someone it was passed on to, and reads what the group writes from then on.
No app knows of links yet: one passes over both kinds and lets nobody in, so a page of the group has to be open.
[The Pi relay](design.md#the-pi-relay) has no row for kind 24870.

Tested on 2027-01-02, in Node: what stands in a link, a knock that is old, for another link or not signed by
its account, one account that knocks often, and the way from a link to the room between two pages over a relay in
memory. On `relay.primal.net`, the one relay the page uses, three knocks between two throwaway keys arrived
whole, in 171, 38 and 39 ms. In both browsers, over a relay on the same computer: one person makes a room, and
another opens its link and is in the call 1.5 to 1.8 seconds later with nothing pressed, see
[Joining at once and deleting, in a browser](#joining-at-once-and-deleting-in-a-browser). Not run yet: a link
between two devices, over the page's own relay.

### The camera on the page

Akira, 2027-01-02: "make camera work". The rules are those of [The face cam](design.md#the-face-cam). What is the
page's own is Claude's, 2027-01-02, not put to a developer:

- The button is between the microphone's and the one for sounds, in the open room and in the corner. One press
  turns the camera on for everyone in the room, and the browser's own question is the only one. Until
  2027-01-02 the first press ever showed the person their own picture first, with a second "Turn on camera"
  under it: Akira, on trying it that day, "it asks twice for the camera. one when giving perms and one when
  joining".
- The choice of camera is beside the choice of microphone. The button shows a camera as on only while others
  can see it, so not while the browser asks.
- A face fills its tile, whole and with black beside it where the shape is another. The list shows a camera
  beside the name of who has one on.
- "Show their camera", under a person's volume, hides it for oneself alone, and holds until a sign-out.
- A camera counts as on once a picture of it arrives, and as off 3 seconds after the last one. The round
  picture stays until the browser has the first one to draw.
- While the person's own camera is on, the room names those whose Kannu is too old to show it. Today that is
  everyone who is in the room with an app.
- How large the picture goes out follows what the computer has to spare, see [The quality follows the
  computer](#the-quality-follows-the-computer). It has the lowest priority beside the voice.
- A browser asks the person before it opens a camera. A camera that is refused, missing, taken by another
  program or unplugged is named in words, and the voice goes on.

Tested on 2027-01-02, in Node with a made-up browser: nobody gets a picture before the press or where the
other side shows none, half the picture with more than two links, a camera picked, unplugged, and closed while it
opened. Against the apps' engine, see [What the test against MDK showed](#what-the-test-against-mdk-showed). With
the camera that a browser makes up, see [Links and cameras, in a browser](#links-and-cameras-in-a-browser). Not
run yet: a real camera.

### The quality follows the computer

Akira, 2027-01-02: "can the app crank the quality to maximum on both audio and video if no resources are being
used?", then "Yes, build it", the answer to "Shall I build the higher quality (a) and test it in Chrome and
Firefox, with no window or sound?". In (a) the sound goes up to 96 kbit/s for good, the camera to 1920 by 1080
while the computer is free and Kannu is the window in front, and with three or more others the camera stays small.
The figures and rules below are Claude's and not put to a developer, and what they rest on is in [Higher
quality, in a browser](#higher-quality-in-a-browser).

- **The sound is asked for at 96 kbit/s**, in place of WebRTC's 32. The page writes that into the description it
  is given, before the browser reads it, so it holds for what the page sends to anyone, an app too. An app goes
  on sending 32.
- **The camera is opened at 1920 by 1080**, 30 pictures a second, and a phone's at 1280 by 720. It keeps that
  size, since a change would halt the picture, and what is not sent is scaled away.

| What each link gets | Pixels at most | Mbit/s at most |
| --- | --- | --- |
| With power to spare | 1888 by 1062 | 4 |
| Otherwise | 1280 by 720 | 1.2 |
| With more than 2 links | 640 by 360 | 0.5 |

- The largest is just under 1920 by 1080. From that size on, a computer with more than 8 threads gets 8 of them
  for each picture, as WebRTC's own code says in `LibvpxVp8Encoder::NumberOfThreads`, and 3 below it.
- **There is power to spare** while the page is in view and its window is the one in front, the processor is not
  under pressure, and the camera's pictures are encoded in good time. When one of these ends, the smaller picture
  goes out within 3 seconds, and at once when the window is no longer in front. A game in front so always gets
  the smaller one.
- The pressure on the processor is what Chrome's [Compute Pressure
  API](https://developer.mozilla.org/en-US/docs/Web/API/Compute_Pressure_API) tells. Firefox and Safari have none,
  and [Mozilla has taken no position on it](https://github.com/mozilla/standards-positions/issues/521). Chrome and
  Firefox both tell how long the pictures took to encode, and more than 5 ms for each and 6 for each million
  pixels counts as slow. No browser tells how busy the graphics card is.
- The largest picture comes back 5 seconds after the window is in front again. After a busy computer it comes back
  after a minute, and after twice as long each time it happens again, up to 10 minutes.
- On a phone the picture never goes above 1280 by 720.
- No sender learns that the other person's computer is busy. It decodes the larger picture all the same.

### What a call uses, and a test of the microphone

Akira, 2027-01-02: "maybe we should give stats somehwere in settings about what kbps mbps and resolution and
format and codec it uses and maybe give the user a chance to say a few words if it really matters for their mic
to increase the kbps". Both are parts of the settings. How they work is Claude's, 2027-01-02, not put to a
developer.

**Call quality** shows what the browser counted, once a second while the settings are open:

- One table for each person the browser has a link to, with what goes to them beside what comes from them, since
  each gets a copy of their own. With more than one person a line over the tables adds them up.
- Sound: how much of the connection it takes, the codec, the sample rate and mono or stereo. For what goes out
  also how much of that is sound, and whether each packet holds the one before it too, which doubles it.
- Camera: the same first figure, the size of the picture, the pictures a second and the codec.
- The first figure holds the headers of RTP and no lower layer, and is the mean of 2 seconds. Below 1000 it is in
  kbps, above that in Mbps.
- What sends nothing says "Nothing right now", and outside a voice room a line says to join one. Safari does not
  tell the size of a picture, so there the size is left out.
- Nobody else is asked or told anything for it, and none of it is kept or logged.

**Microphone test** lets a person hear their own voice as it would sound at a lower and a higher bitrate. The apps
have a [test of the microphone](design.md#testing-the-microphone) too, which plays back one sentence after the
other. This one plays the same sentence again and again, since a comparison needs the same words.

| Step | Discord's ["Mic Test"](https://support.discord.com/hc/en-us/articles/360020641332-Mic-Testing) | The page |
| --- | --- | --- |
| The start | "Let's Check" | "Test the microphone", as in the apps. Only the browser's own question comes up, and only where no call has the microphone open already |
| Meanwhile in a voice room | Muted and deafened until the test ends | The same. It is no choice of the person's, so it is not kept, and a press on mute or deafen ends the test |
| The voice | Is played back while the person speaks | Is recorded until they pause for a second, for 10 seconds at most, with a bar for how loud it is. Then it is played back |
| What is heard | The voice as it is sent | The same words at 32, 96 and 256 kbps, one button each. A press on another goes on at the same place. 96 is what a call sends, and is played first |
| Nothing arrives | Says that it detects no input | Says so after 3 seconds of digital silence, in the words of the apps and with where another microphone is picked. After 10 seconds of it the test ends by itself |
| The end | "Stop Testing" | "Stop the test", leaving the settings or the voice room, or 5 minutes |

- The microphone is opened with the settings of a call: the one the person picked, their choice on noise
  suppression, the echo canceller and the gain control. It is let go as soon as the recording ends, or goes on
  for the call alone.
- The browser's own recorder packs the sound with Opus, at the three bitrates at once. It tells Opus that the sound
  may be anything and not that it is a voice, and Chrome's has packets of 60 ms in place of the 20 of a call, by the
  source of both browsers on 2027-01-02. What a lost packet does to a call is not in it either. So it is close to
  what a call carries and not the same.
- 32 is what the apps send, and what the page sent until 2027-01-02. 256 is well over what Opus needs for one
  voice. Who hears no difference between 96 and 256 has nothing to gain from more.
- The recording stays in the page's memory. It goes to no relay and no person, and is gone at the end of the test.
- Where a browser's recorder does not pack Opus, the part says that this browser cannot do the test.
- The test changes nothing in a call: everyone goes on sending 96. Whether a person may pick the bitrate after it
  is open.

Not run in a browser yet, and nobody has listened.

### The look, from Discord

Akira, 2027-01-01, with a picture of the page as it first went online: "this shouldnt look like this.
your key is a bad wording for newbies. just use profile picture like discord does in left corner. ill
open discord for you so you can take design notes", then the address of a test server there. Before
that, 2026-12-25: "also kannu should follow how discord is made per at least the voice features".

What was read from Discord in Chrome that day, dark, at 1424 x 691, its layout alone:

| Part | There | On the page |
| --- | --- | --- |
| The corner at the bottom left | A box 58 px high and 8 px from the edges, with a round picture of 32 px, a dot for the state, the name over the state, and buttons of 32 px for mute, deafen and the settings. What is off is red | The same, 58 px high. The name is 14 px and not 16, so that a made-up name fits |
| A click on the picture | A card 300 px wide right above it: a band of colour, a picture of 80 px over its edge, the name, the user name, then rows such as switching accounts and copying the ID. It closes with Escape or a click elsewhere | The same, with "Change name", "Copy Kannu ID" and "Switch account" |
| The list | 303 px wide, rows of 32 px | 272 to 320 px. Rows of a chat are higher, since they hold its picture and its newest message |
| Messages, hidden on the page for now | All from the left, with a round picture of 40 px, the name and the time over the text, and the date in a thin line | The same, with no bubbles |
| The field for a message | A box 8 px from the edges | The same, with a Send button |
| A voice room, in the corner | Its state, its name and a button to leave, over the person in the same box | The same |
| Who is in a voice room, in the list | A row of 32 px for each under the channel, set in, with a round picture of 24 px, the name at 14 px and marks of 16 px for a microphone and a sound that are off. While one is in it, the time since the join | The same rows under the room, with one mark, a camera beside it while theirs is on, and no time |
| The open voice room | A tile of 16 to 9 for each person, up to 512 px wide, 8 px apart with corners of 8 px, a round picture of 80 px in the middle and at the bottom left a label of 32 px with the mark. The name joins it while the pointer is over the room | Tiles of that shape, as large as fit the window: up to 4 in a row and 4 rows, and below 720 px one or two in a row. A picture of 64 px, or the camera over the whole tile, and the name always on the label. With messages the tiles are 240 px wide at most |
| Its buttons | In the middle under the tiles, 50 px high: the microphone and the camera, each with an arrow to its settings, sharing, activities and sounds, and a red one to leave, 66 px wide. They fade out while the pointer rests | In the same place, 44 px high: mute, deafen, the camera, the choice of microphone, camera and sounds, and a red one to leave, 64 px wide. They stay |
| A voice room in the list | A row of 32 px with a speaker and the channel's name, whether anyone is in it or not | The same. With messages it stands under the chat it belongs to, called "Voice room" |
| A voice room before a join | On a phone a button to join and one to mute | The same in the middle of the open room, which a window shows once the person has left it. With messages it is one line over them in a narrow window, and in a wide one the list alone |

What follows is Claude's, 2027-01-01, not put to a developer:

- The public key is called "Kannu ID" and the secret key "Recovery key", with a line under each that
  says what it is for and what the Kannu app calls it. Nothing on the page says "your key". The apps
  still do.
- A picture is the first letter of the name on one of eight colours that the account's or the group's
  id picks. White on each of them has a contrast of at least 4.9 to 1. No profile's own picture is
  loaded, as in the apps: its address would tell a server who looks at whom.
- Someone with no voice rooms sees in their place what to do: make one and send its link, with one button.
- The settings open beside the list and not over the page, and hold the person, the quality of a call, the
  test of the microphone, the Kannu ID, the recovery key, staying signed in and leaving for another account.
- There is no strip of servers, no choice of a state and no badges, since Kannu has none of them. In
  the place of "Edit profile" stands "Change name", since 2027-01-02, as the name is all there is to
  edit: a picture waits for a decision on who learns that it was looked at. The green and the red are
  the guests' page's.

The rows on the open voice room, its buttons and the list were read on 2027-01-02, from a voice channel of
that test server, dark, at 1424 x 728, by Akira's "Yes, join muted", the answer to "May I join [a test
channel] on Discord as you in your Chrome, muted, for about 5 minutes, to see its layout?". Nobody else was
in it, so how Discord marks who speaks, and where it keeps a person's volume, was not seen. What follows is
Claude's, 2027-01-02, not put to a developer:

- A chat of Kannu is a text chat and a voice room in one. With messages the tiles stand over them and take 45
  percent of the window's height at most. Without them the room has all the height. More people than fit are
  scrolled to.
- Who speaks has a green ring, around the tile and around the picture in the list, as in the corner.
- One mark stands for both states, since a deafened person is muted too. Each mark and ring is there in words
  for a screen reader.
- Someone whose connection does not stand has a faded picture, and their tile says how it is.
- How loud a person is opens from a button at the bottom right of their tile, and the button shows a volume
  that is not 100 percent.
- In a wide window the corner alone says how the call is. In a narrow one, where the room's own chat hides the
  corner, the room says it.
- There is no button for a screen, activities or sounds to play, since the page has none of them.

### Joining a voice room, as in Discord

Akira, 2027-01-02, while trying the page: "also the joining of voice should work just like in
discord". Until then a voice room had a Join button over the messages of its chat, so a join took
opening the chat first.

What Discord does was read on that day in three places: its help pages, the visit to a voice channel
named under [The look, from Discord](#the-look-from-discord), and the code that discord.com gives every
browser.

| What the person does | Discord | The page |
| --- | --- | --- |
| A click on a voice channel in the list | Joins at once. What is open beside the list stays open | Joins at once, and the room opens, as a page without messages has nothing else to keep open there. With messages it is as in Discord, on the row "Voice room" under a chat, and the chat opens where nothing else is |
| A click on the channel one is in | Opens it, with its tiles | The same |
| A click on another channel while in one | Asks "You sure?", with the other channel's name, Cancel, Confirm and the tick "Don't ask again" | The same question in Kannu's words, with Cancel, Switch and that tick. "Ask me again" in the settings takes the tick back |
| On a phone, a tap on a channel | Opens it without joining: a button joins, and one beside it mutes first | Opens it and joins at once, as in a wide window. Not as in Discord: Akira, 2027-01-02, "joining should happen imeddiately not after saying join" |
| The sound at one's own join and leave | The sound of one who comes as the connecting begins, and one of its own at the leave | The two sounds of [people who come and go](design.md#voice-as-in-discord), once the browser is in the room and when the person leaves. Their switch and deafening turn these off too |

What follows is Claude's, 2027-01-02, not put to a developer:

- The row is there for every group this browser is in. While a join waits, for the microphone or for
  the browser's question on it, the row says "Joining".
- The focus stays on the row at a join, and comes back to the row from the button that leaves. In a narrow
  window, where the row is out of sight, it goes to the buttons of the room: from Join to Mute and back.
- Who was in the room before a join stays in the list and the tiles through it, as "Connecting" until
  their link stands. One with whom no link has begun in 10 seconds goes from both, and a person who leaves
  before that has them on the record of [who is in the room, from
  outside](design.md#who-is-in-the-room-from-outside) again.
- Who was not known to be in the room shows up only once they answer the join. So where the group has other
  members, the place beside the person stays empty until somebody shows, and says "Nobody else is here yet"
  after 2 seconds without anyone. In a room with no other member it says so at once.
- The tick holds in this browser until a sign-out, like the choices on the sound.
- A switch plays the sound of the join alone. Which sounds Discord plays there was not heard.

Not compared: the phone's sheet, which was read from a help page alone, what Discord does on a second
click while it still connects, and the sounds by ear. What the browsers showed is under
[What the voice room showed in a browser](#what-the-voice-room-showed-in-a-browser).

### What the page showed in a browser

On the CachyOS desktop, 2027-01-01, in Chrome 159.0.8154.112 and Firefox 162.0.2, both without a
window, with throwaway accounts over strfry in Docker and `kannu-member` as the other member. No
connection to anything but the desktop itself was possible, see `src/web/tests/closed-off.sh`. In the
first three runs a program could still ask the desktop's own name service for an address, which is
closed since. The 14 tests of `page.browser.test.mjs` passed in each of four runs in each browser, and
in each run after the page got [its look from Discord](#the-look-from-discord), the last one after the
page's last change.

| What was tried | What it showed |
| --- | --- |
| The first visit, an invitation from the app's side, texts both ways | A key is made, the chats open, and each side reads the other |
| A click on the picture in the corner, and a second one | The card on the account opens right above it and closes |
| A name of one's own, from the card to the settings | The corner, the settings and the app's side show it. One of 60 wide letters stays within the card and the settings, and one of 61 is refused with the reason |
| A group's name and a text with a script and a picture that carries one | Shown as they were written. Nothing ran |
| Code, pictures, a frame, a form and requests to other addresses, and HTML put in as HTML | The policy refused all 11 |
| A reload, and the browser closed and opened again | Still signed in, with the chats and a draft that was not sent |
| What lies in IndexedDB, and every file of the browser's profile, while it is open and after it closed | Neither the key, a name, a text nor the draft can be read, as UTF-8 or UTF-16. The key that opens the store cannot be read out |
| 10,000 rows opened | 162 to 329 ms in Chrome, 146 to 228 ms in Firefox |
| The page in a second tab | It waits and goes on by itself once the first is closed |
| The page in a frame of another page | It does not start |
| No relay | The page says so and shows the chats it has. What is written then reads "Not sent" and goes out with "Send again" once the relay is back |
| Signing out | The app's side sees the browser gone from the group, and the page starts with a new key |
| A key the person already has | It signs them in, and one that is none is refused with the reason |
| A group made on the page, and an invitation to a friend with an app | The group opens with Join and Invite. A Kannu ID with a part missing is refused with the reason, and the friend's app gets the invitation |

On 2027-01-02, with names and after the page's last change, its 15 tests and the 10 of the voice room
passed in each browser, and the 15 again once the open room had its tiles. One run in Firefox before
that failed in its last test, on the browser's own message that a connection was interrupted. Firefox
writes it when an open connection is reset, as the test that shuts the relay can do, and the page from
before names gives it too, so the tests now let it pass.

Later that day, with New group and Invite, its 16 tests passed twice in each browser, the second time
after the page's last change. The pictures of the first time led to that change: the name of a chat with
no messages stood higher than its picture, and a Kannu ID with a part missing was called none, though it
began as one does.

With a join by one click the 16 passed three times in each browser, the last two after the page's last
change.

Since the page hides its messages, and has [invite links](#an-invite-link) and cameras, the 16 passed in each
browser, twice, the second time after the page's last change. Before that one of them failed in both, by the
test's own fault: it looked for the Kannu ID on the first page, and since then only the settings show it.
They passed twice more with links that join at once and a bin for a room. The layout was looked at in Chrome
that day too, with made-up people and drawn pictures in the place of cameras, at 1424 by 728 and at 390 points
across. It showed a room that one had left as empty, with no way back in, and the corner's text in the middle
in a narrow window. Both are mended.

What these runs found and the tests in Node had not: no message went out, since the page called the
browser's timers in a way only Node allows, and a note that came and went within a tenth of a second
at each start moved the chats from under the pointer. Signing out could say that data was left behind,
since the browser was still ending the page's last write. And their pictures showed a list of
microphones that began with an empty line, and an open chat in a narrow window that did not say that no
relay answers. All are mended, and the tests in Node now refuse such a call too.

Where the two browsers differ:

- Asked to keep the page's data, Chrome answered no by itself. Firefox asks the person, and the yes
  was the test's own.
- Chrome calls a frame that the policy refused loaded, with nothing in it, and says nothing of a form
  it did not send. Firefox names both as refused.

### What the voice room showed in a browser

The same computer and browsers, 2027-01-01 and 2027-01-02. At one end was the page with the microphone
that the browser makes up, a beep twice a second in Chrome and a steady tone in Firefox. At the other
was `kannu-member` with the apps' call engine, over a link inside the one computer. No sound was played,
and no game ran. Before a join took one click, the 11 tests of `voice.browser.test.mjs` passed in both
browsers, the last of them, with two people who have nothing but the page, in a run of its own in Firefox.
The times are those of ten runs in Chrome and eight in Firefox then, the last five of each with tiles in
the open room. What the 13 tests showed since is [under the table](#a-join-with-one-click-in-a-browser):

| What was tried | Chrome | Firefox |
| --- | --- | --- |
| From a press of Join until the link stood | 528 to 649 ms | 411 to 620 ms |
| Packets of sound each way | 50 a second, none lost | The same |
| How long the page holds the sound that arrives, so that late packets still count | About 24 to 39 ms, and 76 ms in one run | 21 to 50 ms |
| From a sound in the page to the same at the app, 40 times a run | 21 to 40 ms in the middle, 71 ms at most | Not measured: a steady tone has no start to time |
| From an unmute at the app to the sound in the page, 10 times a run | 30 to 45 ms in the middle, 53 ms at most | 24 to 38 ms in the middle, 97 ms at most |
| From a press of Unmute on the page to the sound at the app | 16 to 469 ms, of which up to half a second is the wait for the next beep | 22 to 77 ms |
| Muted, and deafened | No packet goes out while muted, none is played while deafened, and the app shows each | The same |
| A person's volume at 200 percent | Twice as loud, by the page's own gain | The same |
| Noise suppression off, and another microphone | The page opens the microphone anew and asks for just that. The sound goes on | The same, but the made-up microphone reports neither on nor off |
| The app leaves and comes back, then the page | The sound is back each time | The same |
| 25 seconds without the relay | The sound goes on with nothing lost, and the room is whole after it | The same |
| The page is closed | The app shows it as connecting again after 5 to 7.6 seconds | After 5 to 5.1 seconds |
| Two pages and an app in one room | Each page gets 50 packets a second from each of the others | 50 to 55 |
| Two people with nothing but the page: one makes a group, joins its room and invites the other, who accepts and joins | Each page gets 50 packets a second from the other | 51 |
| 10 minutes behind another tab, in which the app leaves and comes back 10 times | 50 packets a second each way, none lost, and the link back in 519 to 639 ms | The same, in 518 to 559 ms |

The pictures of the first run with tiles showed the others' pictures higher than one's own, and the open
slider for a person's volume over their picture. Both are mended, and the test of the volume now measures
them, in a wide window and at a phone's width. Chrome's pictures were looked at in the dark look too.

In the 10 minutes, which `background.browser.test.mjs` runs, the browsers did not slow the hidden page
down: a timer of a second came at most 6 ms late, but for 613 ms once in Chrome's first minute. The
page held the sound for 22 to 39 ms in 8 of the 10 minutes, and for 84 to 107 ms in the other two, when
the computer was busier. With the look from Discord it ran for 1 minute in each browser, with nothing
lost and Chrome's first timer 797 ms late at most. Not checked: a minimised window, a locked screen,
and an hour.

#### A join with one click, in a browser

On 2027-01-02, with [a click on the room's row](#joining-a-voice-room-as-in-discord), the 13 tests passed
in both browsers, and again after the page's last change. Two of them are new: the question before a
switch, with the chat that is open staying open, and the narrow window with Join and Mute. From the click
until the link stood took 326 and 570 ms in Chrome, and 545 and 647 ms in Firefox.

- A look at every frame of a join, a leave and a switch in both browsers showed that whoever was in the
  room went from the list as the person came in, and was back 263 ms later in Chrome and 322 ms in
  Firefox. Meanwhile the page said that nobody else was there. They now stay, and the same look showed it
  in both.
- The pictures showed the button that mutes before a join 3 points higher than the text beside it, and
  "Voice room" in the list as heavy as the chat's name. Both are mended. The row, the question and the line
  with Join were looked at in the dark look too, in Chrome.
- In one more run in Chrome, beside 4 other test runs, one packet of sound went out more than a second
  after a press of Mute. That test failed and left the page muted, and 9 after it failed too. The cause is not
  known. The page switches the microphone's sound off before it takes it from the link, so by the code the
  packet held silence. What it held was not read. It did not come again in the next run, nor in 64
  more mutes of 3 seconds each, 48 in Chrome, of which 32 beside the same kinds of runs, and 16 in Firefox.
- The 10 minutes behind another tab passed again in both browsers, after the page's last change that day: 50
  packets a second each way with none lost, and the link back in 518 to 659 ms each of the 10 times. A timer of
  a second came 2 ms late at most, but for 601 ms once in Chrome's first minute.

#### Links and cameras, in a browser

On 2027-01-02, with links, cameras and a page without messages, the voice room had 14 tests. All passed in both
browsers, and again after the page's last change. Each browser made up the camera, as it does the microphone.

| What was tried | Chrome | Firefox |
| --- | --- | --- |
| Two people with nothing but the page: one makes a room, the other comes by its link and types a name. From the name to the call | 1217 and 1309 ms | 1022 and 1133 ms |
| Both turn their cameras on. Pictures a second into each page | 20, all that its made-up camera gives | 30 |
| The size of the pictures that arrive | 960 by 540 at first, and 1280 wide some seconds later | The same |
| Sound beside the two cameras | 50 packets a second each way | The same |
| A camera on in a room with an app, whose engine shows none | The sound goes on with none lost, and the page names the app's person as one who cannot see it | The same |
| Somebody let in by the link gives the room a new name | Both see it | The same |
| Alone in the room | The corner stays on one line | The same |

A look at every change of both pages in a run like that, and at its pictures, showed three faults, all mended:

- One who came by a link read "Nobody else is here yet" for a quarter of a second, until the other's answer
  arrived.
- The camera's button looked on while only the person themselves saw the picture.
- With three people on a phone the names covered part of the round pictures. A test measures that now.

After a camera goes off, its last picture stands at the others for the 3 seconds of the rule above. What Discord
does there was not compared. Not run: a real camera, more than two cameras at once, and a camera in a room with
Kannu on a Mac, an iPhone or Android.

#### Joining at once and deleting, in a browser

Later on 2027-01-02, with links that join at once, a camera that one press turns on for everyone, a name that is
given afterwards and a bin for a room, the 14 tests passed in both browsers after the page's last change.

| What was tried | Chrome | Firefox |
| --- | --- | --- |
| One person opens the other's link and presses nothing. From the link to the call, in three runs of each, the last after the page's last change | 1.5 to 1.8 s | 1.5 to 1.8 s |
| One press turns each camera on. Pictures a second into each page | 20, all that its made-up camera gives | 30 |
| Sound beside the two cameras | 50 packets a second each way | The same |
| The one who came by the link changes their name in the settings | The other sees it | The same |
| The link of the room one is in, opened again | Leads back into the room | The same |
| One deletes the room with its bin while both are in it | Both pages are out of it with their microphones closed | The same |
| A link to the deleted room | Lets nobody in | The same |
| 10 minutes behind another tab, by the test above | 50 packets a second each way, none lost. The page held the sound for 30 to 38 ms, and a timer came 527 ms late once, in the first minute | None lost. 23 to 39 ms, and timers 1 ms late at most |

A test that wrote down each change of both pages, in a wide window and at the size of a phone, showed three faults,
all mended:

- A camera's place was black for 0.2 to 0.4 seconds before its first picture. Now the round picture stays there.
- After "New voice room", someone with no room yet saw the words for picking a room for 7 to 33 ms.
- The one who deleted a room saw themselves alone in it for about 15 ms, and the others in it heard no leave.

After the page's last change the recordings show neither of the last two, and a camera with no picture yet,
held like that, shows the round picture in both browsers.

#### Higher quality, in a browser

On 2027-01-02, on the CachyOS desktop, a processor of 6 cores and 12 threads, both browsers headless.

Sound, in kbit/s of Opus, with a made-up voice from one page to another:

| | Chrome | Firefox |
| --- | --- | --- |
| Before | 64, each packet with the one before it | 64, each packet once |
| Now | 195, each packet with the one before it | 97, each packet once |
| With the headers of RTP | 218 | 120 |
| From its made-up microphone to an app on Linux, before and now | 48 and 145, for its beeps | 32 and 96, for its tone |

- A recording that holds nothing above 4 kHz, soft noise and loud noise all took the same. Only digital silence
  took less. So a poorer microphone does not make it cheaper.
- That voice, packed by libopus and compared with the original in ten bands, was off by 1.5 dB on average at 32
  kbit/s, 1.1 at 64, 0.5 at 96, 0.46 at 128 and 0.4 at 256. Nobody has listened.
- Firefox now opens a connection with about 25 packets that hold no sound, 5 kB in the first 75 ms, to learn how
  fast it is. It did not before. Nothing of the sound was lost or late by it.

The picture, 8 seconds of a made-up view of a person, packed with VP8 and compared with the original at 1920 by
1080 by VMAF, where 100 is the same:

| Mbit/s | 1280 by 720 | 1920 by 1080 |
| --- | --- | --- |
| 1.2 | 79 | 90 |
| 2 | 81 | 93 |
| 2.5 | 82 | 94 |
| 4 | | 95 |
| 8 | | 96 |

Cores that the whole browser used while it sent that view to one and to two others and took it apart for them too:

| | Chrome, to one | To two | Firefox, to one | To two |
| --- | --- | --- | --- | --- |
| 1280 by 720, 1.2 Mbit/s | 0.8 | 1.2 | 0.9 | 1.4 |
| 1888 by 1062, 4 Mbit/s | 1.2 | 2.5 | 1.5 | 2.5 |
| 1920 by 1080, 4 Mbit/s | 1.3 | 7.6 | 1.4 | 7.9 |

- A picture took 3 to 13 ms to encode at the sizes the page uses, and 30 to 60 with every core busy.
- The size grows as the browser learns how fast the connection is. The largest came after about 21 seconds in
  Firefox and 27 in Chrome. With the smaller setting, which was the only one until now, the first half minute
  went out at 853 by 480 at most in both.
- In the voice room's test the smaller picture went out within 5 seconds of the window no longer being in front,
  and the largest came back 6 to 8 seconds after it was again. No packet of sound was lost meanwhile. The test
  tells the page so by an event it makes up.
- The camera at 1920 by 1080 in place of 1280 by 720 takes about 0.1 of a core more with a webcam's JPEG pictures, and
  0.2 more where they are scaled down after it.

The 14 tests of the voice room passed in both browsers after the last change, and so did 3 minutes of a call
behind another tab, with no packet lost. A game ran on the computer meanwhile, against the rule in
`src/web/CLAUDE.md`, and since then `closed-off.sh` does not start beside one.

Not run: a real camera, a game in front of a call with cameras, a phone, a slower computer and a connection
between two homes.

Of all these runs:

- These times are of the browsers and the engine alone. A real microphone, a speaker and the way
  between two homes add theirs.
- Firefox puts the page's own addresses into an offer only as made-up names, and Chrome as they are,
  though both had opened a microphone. Not checked: whether Firefox does so with a real microphone too.
  If so, two people in one home may connect in a roundabout way, or not at all.
- Firefox gives the microphone only to a page in front. A page on which the person pressed Join and then
  went to another tab before the microphone opened says "Joining" until they come back to it, and then
  goes on by itself. Once in the room it may be behind another tab.
- Firefox made no link on a computer with no route to any network, and starts no sound on one with no
  speaker at all, so the tests give it both. Chrome needs neither.

## What a browser cannot do in the voice room

By Claude, 2026-12-31, not put to a developer. The rules of [The voice room](design.md#the-voice-room)
hold on the page: joining and leaving, who is in the room and who speaks, mute, deafen, a volume for
each person, the choice of microphone, the switch for noise suppression and the sounds when people
come and go. What the page lacks or does in another way:

| In the apps for Linux, Windows and the Mac | On the page |
| --- | --- |
| Push to talk with a key that works while a game is the window in front | None. A page gets a key only while it is in front, so a key would fail just when it is needed |
| Mute and deafen with a key from anywhere | With Ctrl+Shift+M and Ctrl+Shift+D while the page is in front, whatever is open on it |
| Sound goes out only while the person speaks, 60 ms late, with silence between | Everything the microphone records goes out while it is on. A speech detector of the page's own would have to hold the sound back in the page. Not tried |
| A mute closes the microphone | A mute stops the packets. The microphone stays open with its sound switched off until the person leaves, so the browser's mark for it stays too. Opening it again could ask the person again: Firefox does [once 50 seconds have passed](https://www.mozilla.org/en-US/firefox/88.0/releasenotes/) unless the person had it remember the yes |
| A test of the microphone, and a choice of speaker | The test is there, see [What a call uses, and a test of the microphone](#what-a-call-uses-and-a-test-of-the-microphone). There is no choice of speaker: the sound goes to the one the browser uses |
| A device that quits says so to the room | A closed page has no time to: a `leave` is tried and not sure to arrive. The others see the link lost, as with an app that lost its network |
| Nothing, since no app has a camera yet | How busy the computer is: Chrome tells it of the processor, Firefox and Safari of nothing, and none of the graphics card. See [The quality follows the computer](#the-quality-follows-the-computer) |
| The echo canceller, noise suppression and gain control of WebRTC, with Kannu's own settings | The browser's own, the three asked for by name. Where the browser runs on a system that has them, it may use the system's |

- Joining muted asks for no microphone. The browser then hides the device's local address behind a
  made-up name, as it does for [any page without the microphone](https://datatracker.ietf.org/doc/html/draft-ietf-mmusic-mdns-ice-candidates),
  so two people in one home may connect in a roundabout way or not at all until one unmutes and
  joins again. Not tried between two homes or in one.
- Noise suppression and the microphone change by opening the microphone anew, with a gap in the sound.
- A page says that nobody's screen is shown: every link has the video section the apps expect for one, with
  VP8 alone, and nothing goes out or is shown on it. The section after it is the camera's.
- Louder than 100 percent goes through a gain of the page's own, since a player in a page plays at
  most as loud as the sound is.

## The copy of marmot-ts

How Kannu keeps its copy, by Claude, 2026-12-31, not put to a developer. All of it is in
`src/web/marmot-ts/`:

- The copy is not in the repository, only what Kannu changes in it. `build.mjs` fetches `marmot-ts`
  0.10.0 and the library under it, `ts-mls` in the version that `marmot-ts` pins, each at one commit,
  which Git checks against its hash. A new version is taken by changing the two commits and applying
  Kannu's change again, never by itself.
- Kannu's change stands on its own: `kannu.patch` holds the lines changed in files of `marmot-ts`,
  `ts-mls.patch` those in files of `ts-mls`, and `added/` the files that are new, as they are. The
  change is edited in the build folder `src/web/build/marmot-ts`, where its tests run, and
  `build.mjs --save` writes it back to those three. A build refuses to overwrite an edit that was not
  saved.
- `ts-mls` is changed only where nothing around it can put it right: how often a repeated proposal
  counts, which keys it compares, what it checks of a commit's path, and how it writes two kinds of
  extension, see
  [What MLS asks of a commit](#what-mls-asks-of-a-commit). It was to stay as it is until the review of
  2027-01-01 showed that a group could be split there.
- `build.mjs` builds one file for the page, `src/web/build/marmot.js`, from what `page.js` names and
  what that needs. The page loads that file and no package from elsewhere. It needs Node and `git`
  and nothing installed: it fetches the package manager and the packages into the build folder, each
  checked against a hash, and runs no package's own install script. A build in a new folder gave the
  same bytes, 2027-01-01. Not checked: whether another machine gives them too.
- The licences: `marmot-ts` and `ts-mls` are under the MIT licence, which asks that its text goes
  with every copy. `LICENSE-MARMOT-TS` and `LICENSE-TS-MLS` stand beside the patches, which quote
  lines of the two.
  The build writes `marmot-licences.txt`, the texts of `marmot-ts`, `ts-mls` and every package that
  ended up in the file, and fails at a licence that [the rule on dependencies](../CLAUDE.md#rules)
  does not allow. That file is published beside the page, whose head names it. Kannu's own change is
  under Kannu's licence. Offering it to `marmot-ts` would mean giving it out under MIT too, which is
  for the developers to decide.
- No repository on GitHub holds the copy.

### Its rules for a member's devices

The rules are those of the
[adopted spec](https://github.com/marmot-protocol/marmot/blob/ff51531/app-components/account-devices-v1.md),
in `added/src/core/components/account-devices.ts` and the places the patch calls it from:

- A member who is no admin may commit one shape beside those they could before: adding and removing
  devices of their own account, all in that commit itself, and nothing else with it.
- Such a commit gives way to an admin's when two are made at the same moment, also when an admin
  makes it.
- After any commit, every device in the group supports the component, no account has more than 20,
  and nothing is stored under the component's id.
- Only an admin turns the component on in a group that lacks it, only when every device supports it,
  and nobody turns it off.
- A person who is invited takes the invite from an admin, or from another device of their own
  account.

Receiving such a commit is what the copy adds. It refuses to send one as a member who is no admin,
and as an admin one that would break a rule above, and nothing in Kannu asks it to.

Where MDK 0.21.0 does something the spec does not say, the copy does as MDK does, since a commit that
one side takes and the other refuses splits the group:

- **A second device of an account.** `ts-mls`, as `marmot-ts` sets it up, refuses a leaf whose
  account has one already. MDK takes one that an admin adds in any group, with the component or
  without it, and so does the copy.
- **A proposal sent alone.** The spec refuses a commit that would turn the component off or put data
  under its id. MDK refuses the proposal for that already when it arrives alone, before any commit,
  and so does the copy.
- **Counting an account's devices.** MDK counts leaves by the bytes of their identity, also of one
  that is no valid account. The copy counts the same way.
- **Data that cannot be read.** An extension whose list of entries does not decode counts as one that
  holds data under the component's id, and is refused, on both sides.
- **Creating a group.** The copy requires the component in a group it makes when every founding
  member supports it, as the spec and MDK do. So an untouched `marmot-ts` cannot be invited into a
  group that Kannu's page made alone, just as into one of the apps.

What the copy does not have, and Kannu's groups do not use:

- MDK refuses a few more proposals that arrive alone, those on the components 0x8003, 0x800c, 0x800e
  and 0x800f. `marmot-ts` 0.10.0 refuses them only once a commit has them.
- A group that requires 0x800e, a list of the devices themselves, is refused whole, as one that asks
  for something the copy does not support. The id 0x800f, a mark a device puts on its own leaf, is
  passed over as any unknown entry is.
- MDK skips the component's rules in groups of its older profile. Kannu has never made one.

### What MLS asks of a commit

MDK stands on OpenMLS and `marmot-ts` on `ts-mls`, and the two libraries do not ask the same of a
commit. So a member with a program of their own could make one that the apps take and the page
refuses, or the other way round, and split the group with it. An agent that had seen none of the work
found the first of these on 2027-01-01, when it reviewed the change to the copy, and commits crafted
for the purpose and sent to both sides showed the rest. A second look by the agent found three more,
each only in the copy of a member whom the commit removes. None let anyone into a group or gave
anyone more power in it. In the copy each is now as in MDK:

- **The same proposal twice** in one commit counts once. Only a change of the group's data, or a
  shared key, is refused when it comes twice.
- **Encryption keys.** The key of a new device, each key of the committer's path and a KeyPackage's
  init key are no member's and no other new one's. One that equals a key higher in the tree is taken,
  which RFC 9420 forbids and OpenMLS does not check.
- **Signature keys.** One member's key may not come in with a new device. The committer's own may, when
  the same commit gives the committer a new one.
- **Lifetimes.** A KeyPackage that another member adds may be made for any length of time.
  `marmot-ts` refuses one made for more than 120 days.
- **What a new leaf says of itself.** It lists the group's version and ciphersuite. It has no
  extension twice, none that belongs elsewhere, and none with a byte too many. The same goes for the
  extensions of a KeyPackage, which its leaf lists too, and for those of the group itself.
- **A removal that also turns something on.** A member removed by the commit that first requires a
  component lets itself be removed.
- **The one whom a commit removes** checks the committer's new keys as those who stay do. They are
  public, and only the secrets beside them are not for that member. `ts-mls` left them unread, so
  that one could let itself be removed by a commit that everyone else refused, or stay in a group
  that had gone on without it.
- **The secrets beside the new keys** are encrypted to some members each, and a member needs only its
  own. `ts-mls` refuses a commit with one too many or too few, as RFC 9420 asks. In OpenMLS each
  member looks for its own and does not count them.

Two more were faults of `marmot-ts` 0.10.0 alone, and the first needs no member who breaks the rules:

- **An invitation while another member leaves.** When an admin invites somebody in the moment in which
  a member's leaving waits to be committed, MDK puts both in one commit, and the newcomer gets the seat
  that comes free. `marmot-ts` refuses that commit, and its member stays behind the group.
- **One leaf that stops them all.** A commit that brings a leaf or KeyPackage with two kinds of
  extension, `required_capabilities` or `external_senders`, made `ts-mls` throw as it wrote the leaf
  out again. Every message fetched together with that commit was lost with it. Both sides now refuse
  such a commit and go on.

Where the two still differ, by Claude, 2027-01-01, not put to a developer:

- **A KeyPackage past its end, or before its start.** MDK refuses a commit that adds one, by the clock
  of the device that reads it, and the page takes it. So a member with a program of their own can still
  split a group this way. The page stays as it is, since the same check would refuse a good commit
  that a member reads only after the KeyPackage in it has ended, as after a long time offline, and
  leave that member behind. By the code, that is what happens to an app then. Not run.
- **An Update proposal with another member's signature key.** `ts-mls` refuses it and OpenMLS does not
  compare. It takes an admin whose program breaks the rules. By the code, not run.
- **The page's own leaf** is never renewed. A page whose library lacks 0x800d would keep the group
  from turning it on until it joined anew. No such page has existed.

One thing that both sides do: a commit that reaches a device ahead of the proposal it refers to is
not taken up when the proposal comes, in 6 runs of 6 on each side. MDK also loses one that comes right
after its proposal. With at most 30 ms between a member's leaving and an admin's invitation, the app
stayed on its own commit of the leaving in 8 runs of 26, while the page went with the admin's, as
MDK's own order of rank says. Two of the 8 went on to a next commit, and the app did not follow that
either. With 60 ms or more between the two it happened in none of 8 runs. Not known: why MDK loses the
commit. Not run: the same among apps alone.

### What the test against MDK showed

On the CachyOS desktop, 2026-12-31 and 2027-01-01, with throwaway accounts over strfry in Docker.
The apps' side is `kannu-member`, `src/linux/core/tests/member_peer.cpp`, which uses the apps' own
`kannu_core` over Marmot C and MDK 0.21.0. The browser's side is the page's own core over its own
store in Node, with an IndexedDB that lies in memory. The commits that no app and no page makes are
crafted with the copy itself, for a member who breaks the rules, and sent to both sides: a test
passes when both take the commit or both refuse it, and end at the same epoch with the same members.

| File in `src/web/tests/` | Tests | What they show |
| --- | --- | --- |
| `apps.relay.test.mjs` | 12 | The browser member joins a group the apps made alone. Chat both ways, a name picked on the page and taken away again that the app shows, the voice room's events 4810 to 4814 both ways with an offer of over 30 KB, members added and removed by each side, each side stopped and started again and given what was said meanwhile, 50 messages from each side at once that arrive once each. Whoever the page lets in names the group and adds an app, that app adds another, and the page takes one of these admins out (2027-01-02). An app without cameras answers an offer that has a section for one: voice and screen both ways as before, and on the last that it only receives (2027-01-02) |
| `rules.relay.test.mjs` | 6 | 43 commits, each taken by both or refused by both: by a member who is no admin, by an admin, and in a group without the component |
| `commits.relay.test.mjs` | 10 | 62 commits on [what MLS asks of one](#what-mls-asks-of-a-commit): 41 that both refuse, 20 that both take, and a KeyPackage past its end, which the page alone takes |
| `races.relay.test.mjs` | 9 | Which of two commits made at once stands, in both orders of arrival, and who may invite |
| `devices.relay.test.mjs` | 4 | MDK turns the component on in an older group, and a member who is no admin links a second device with MDK's own linking and takes it out again. The page follows both. An admin in an app invites the browser of a member who has an app already, and the two devices read each other. A page invites a friend who has an app and a browser, with one commit, both get in, and an app that was in the group follows (2027-01-02) |
| `leaving.relay.test.mjs` | 5 | The browser member leaves, as an admin beside another too, and nobody can invite it any more once it took its KeyPackage back. The only admin of a group with others in it is not let go |

- Beside these, `marmot-ts`'s own tests run over the changed copy, with those of Kannu's change:
  2902 tests, all of which passed, and `ts-mls`'s own over the changed `ts-mls`: 3728, all passed.
  Five of `ts-mls`'s own were changed, since they asked for a count of secrets that MDK does not
  make.
- Rules were broken on purpose, one at a time, in the copy: five of those on a member's devices and 40
  of those on what MLS asks. Each time a test failed.
- On the library from before the change, all 10 tests of `commits.relay.test.mjs` fail.
- 5 million commits with bytes changed at random: 4.6 million could still be read, and each of those
  could be written out again.
- A member whose library lacks the component keeps it out of a group that they founded or joined. Once
  the last of them has it, MDK turns it on, and the page follows.

The offer with a camera's section was written by hand, as Node has no WebRTC. No picture was sent on it.

Not run: a group with the Mac, iPhone or Android app and the copy together, any of this over a
relay on the internet, and MDK 0.21.0's groups of its older profile.

## A member's key in a browser

The browser saves the account's key encrypted, and a member signs in once: Akira, 2026-12-31, "Yes,
save it encrypted", the answer to "Shall the browser save each member's key encrypted, so they sign
in only once?". The other two were the same behind a passkey at each opening, and a key that is
typed at each visit and never saved. Akira was told that this does not protect against someone at
the member's unlocked computer or a malicious browser extension, and that clearing the browser's
data deletes the key, so each member needs a copy of it elsewhere.

How, by Claude, 2026-12-31, not put to a developer. It is built in `src/web/store.js`, tested in Node
with an IndexedDB that lies in memory, and in Chrome and Firefox, see
[What the page showed in a browser](#what-the-page-showed-in-a-browser):

- The page makes one AES-GCM key of 256 bits with the browser's own cryptography and marks it as one
  that cannot be read out. The browser keeps that key in IndexedDB.
- That key encrypts all the page keeps beside it: the account's key, everything `marmot-ts` stores,
  which it would otherwise leave readable, such as the group's keys, the private halves of the
  KeyPackages and the chat's text, and the page's own values, such as people's names and drafts.
- Each thing kept is a row of its own, under an id drawn at random and bound into what is encrypted,
  so a row put in another's place does not open. Someone who reads the disk sees how many rows there
  are and how long each is. An older copy of a row put back in its own place opens, and nothing
  notices it.
- The browser's cryptography cannot sign with a Nostr key, so the page holds the account's key in
  its memory while it runs, and any code in the page could read it there. So the page loads no code
  from another address, and its content security policy says so.
- `marmot-ts` asks for transactions that wait for nothing but the database, and the browser answers
  an encryption later, so nothing can be encrypted inside one of them, as the plan had been. The page
  opens every row at its start instead and holds them all in memory. A change is encrypted and on the
  disk before the page counts it as made, and one that touches several rows is written whole or not
  at all. So a start takes longer the longer the chats are: 10,000 rows of 400 characters opened in
  about a quarter of a second in Chrome and Firefox.
- One tab at a time has the store, since two would each work on a copy of their own.
- With a row that was changed, that does not open or that is there twice, or with the key gone while
  rows are there, the page opens nothing and says so. It never writes over what it cannot read.
- Signing out deletes the whole database: the account's key, the key that opens it and all that was
  stored. Leaving a group deletes that group's rows.
- Safari [deletes what a page saved](https://webkit.org/tracking-prevention/) after 7 days of Safari
  use without a visit, and any browser may when the disk is full. The page asks the browser to keep
  its data, with `navigator.storage.persist()`. Firefox asks the person, the others
  [decide by themselves](https://developer.mozilla.org/en-US/docs/Web/API/Storage_API/Storage_quotas_and_eviction_criteria).
  When the answer is no, the page says that the sign-in may not last. At sign-in it tells the member
  to keep a copy of the key, as in a password manager.

What its tests show, on 2027-01-01: `store.test.mjs`, 13 tests, and `marmot-ts`'s own 34 tests of what
it asks of a database, all of which pass. Nothing on the disk reads as the account's key, a group's
key, a name or a chat's text, a restart opens all of it, a changed byte, a shortened row and two
swapped rows are refused, signing out leaves no database, a write that the disk refuses is not shown
as kept, and a value written many times at once stands there once.

Not checked: any of this in Safari, whether its 7 days hold for data it agreed to keep, and whether a
copy of the browser's whole profile opens on another computer.
