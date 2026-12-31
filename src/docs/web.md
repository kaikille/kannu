# The web version

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Akira, 2026-12-14: "yes and kannu should also have a web version", in the answer that allowed the
guests' page of [Guest rooms](guest-rooms.md). Its core is built, in
`src/web/`: Kannu's copy of `marmot-ts`, the relays, groups, invitations, chat, the voice room's rules
and the encrypted store under them. No page shows any of it yet.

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

The page gets the voice room before the chat, and Akira tries a call by ear before anything is
online: Akira, 2026-12-31, "shouldnt i test how the web version voice feels?", said when Claude's
plan had the voice room a round after the page. The order is Claude's reading of that and of Akira's
words of 2026-12-24, "just polish voice before anything else in kannu".

- First sign-in, the list of groups and an invite to accept, then the voice room, then the chat.
  After them comes [the face cam](design.md#the-face-cam), once Akira has tried a call, then watching a
  shared screen.
- A page may use the microphone over https or on localhost, so the trial call runs from the
  computer of whoever tries it, with nothing published.
- A page gets key presses only while its window is in front, so push to talk cannot work there
  during a game as it does in the apps for Linux, Windows and the Mac. What else a browser lacks is
  written here as it is found.

Not checked: how a call sounds in any browser with a real microphone.

## The web version's address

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
| `apps.relay.test.mjs` | 9 | The browser member joins a group the apps made alone. Chat both ways, the voice room's events 4810 to 4814 both ways with an offer of over 30 KB, members added and removed by each side, each side stopped and started again and given what was said meanwhile, 50 messages from each side at once that arrive once each |
| `rules.relay.test.mjs` | 6 | 43 commits, each taken by both or refused by both: by a member who is no admin, by an admin, and in a group without the component |
| `commits.relay.test.mjs` | 10 | 62 commits on [what MLS asks of one](#what-mls-asks-of-a-commit): 41 that both refuse, 20 that both take, and a KeyPackage past its end, which the page alone takes |
| `races.relay.test.mjs` | 9 | Which of two commits made at once stands, in both orders of arrival, and who may invite |
| `devices.relay.test.mjs` | 3 | MDK turns the component on in an older group, and a member who is no admin links a second device with MDK's own linking and takes it out again. The page follows both. An admin in an app invites the browser of a member who has an app already, and the two devices read each other |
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

Not run: a group with the Mac, iPhone or Android app and the copy together, any of this over a
relay on the internet, and MDK 0.21.0's groups of its older profile.

## A member's key in a browser

The browser saves the account's key encrypted, and a member signs in once: Akira, 2026-12-31, "Yes,
save it encrypted", the answer to "Shall the browser save each member's key encrypted, so they sign
in only once?". The other two were the same behind a passkey at each opening, and a key that is
typed at each visit and never saved. Akira was told that this does not protect against someone at
the member's unlocked computer or a malicious browser extension, and that clearing the browser's
data deletes the key, so each member needs a copy of it elsewhere.

How, by Claude, 2026-12-31, not put to a developer. It is built in `src/web/store.js` and tested in
Node with an IndexedDB that lies in memory:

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
  at all. So a start takes longer the longer the chats are: in Node, 10,000 rows of 400 characters
  opened in 144 ms.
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

What its tests show, on 2026-12-31: `store.test.mjs`, 12 tests, and `marmot-ts`'s own 34 tests of what
it asks of a database, all of which pass. Nothing on the disk reads as the account's key, a group's
key, a name or a chat's text, a restart opens all of it, a changed byte, a shortened row and two
swapped rows are refused, signing out leaves no database, a write that the disk refuses is not shown
as kept, and a value written many times at once stands there once.

Not checked: any of this in a real browser, whether Safari's 7 days hold for data it agreed to keep,
and whether a copy of the browser's whole profile opens on another computer.
