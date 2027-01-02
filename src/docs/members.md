# A group's members

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Planned, not built, as of 2026-12-23. It needs none of the other planned parts first and goes in by
steps of its own beside them, see [Names, order and tests](#names-order-and-tests): seeing the
members and what a removed device shows come before anyone can be removed. Removing someone needs
the stored events of [guest rooms](guest-rooms.md) read, on Android too, which has no guest rooms
yet. What it says of the live map, the feed and the status holds once those are built.

Seeing who is in a group, removing someone, saying who is an admin, and leaving one group. On
`main` on 2026-12-23 every app can add someone to a group that exists, where Marmot says
the account may, and Android alone lists the members, by name. No app removes anyone, changes an
admin or leaves a single group.

A rule that ends in "Claude." is Claude's, 2026-12-23. The others are MDK's, read at its tag
`marmotc-v0.21.0` and not run: "the guide" is `crates/marmot-uniffi/README.md` there, "the engine"
is `crates/cgka-engine`, "the app layer" is `crates/marmot-app`, and "the header" is Marmot C's
`marmot.h`.

## Who may change what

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
- Whoever makes a group is its only admin until they make another: no app names more at the start. The web
  version does since 2027-01-02: whoever it lets into a group becomes an admin, see question 1 of
  [The members' open questions](#the-members-open-questions).
- Giving the group another name takes an admin as well. The web version has it, and no app.
- So does deleting a voice room for everyone, which the web version has since 2027-01-02, see question 2
  there. No app has it.

## The list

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
[Several devices, leaving and coming back](feed.md#several-devices-leaving-and-coming-back).

## Removing someone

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

- The voice room: every device closes its links to the account, by [the room's
  rules](design.md#rules).
- The live map: whoever shares changes the key, and the removed person's own shares end, by
  [What the device that shares does](map.md#what-the-device-that-shares-does).
- The feed: judges the group's admins, and so which posts are hidden, again.
- The status: shown only of those the group lists now, so the removed person's goes.

## What each side sees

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
  [the voice room's rules](design.md#rules). Claude:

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

## When a change does not go through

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
- Saying nothing at `reinvite_required` may be wrong. In a test on 2026-12-31 two admins on MDK
  0.21.0 each added someone in the same moment. MDK invited the one whose add lost again after 41
  seconds, and every member's list then had that person, but no message to or from them arrived, each
  watched for 25 seconds. The cause was not looked for, and no app was tried.
- A device that never gets its removal shows the group as before, and nobody is told. Claude.

## Leaving

- First the location shares stop and both rooms are left, then comes `marmot_leave_group`. An open
  guest room goes on, though the person keeps its key, unless they are in it as the only host. Then
  leaving ends it, by [Rules in the room](guest-rooms.md#rules-in-the-room), after the look at
  Marmot in step 2 of a removal, and the 4821 goes out before the call, since the device cannot send
  in the group afterwards. Claude.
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
- At [signing out](design.md#signing-out) such a leave is lost. MDK sends a member's request once,
  counts the group in `groups_left`, and deletes the account with the request in it:
  `sign_out_and_wipe` in the app layer's `src/runtime/mod.rs`. So the question before signing out
  says that the others may still see one afterwards, and with step 4 it adds "An admin there can
  remove you." Claude.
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

## What a removal cannot do

- A removed person keeps every message, picture and name they received. By how MLS keeps its keys,
  they can also read what a member sends whose device has not heard of the removal yet. Claude.
- No relay keeps a guest room's `end` for long. Someone who opens the old link later could meet the
  removed person's changed program there, shown as the host. So the notice says to send a new link.
  Claude.
- An admin who joined after a guest room was made cannot read its 4820. That admin's app does not
  know of the room and does not end it, which leaves it open for 12 hours at most. Claude.
- Coming back takes a new invitation from an admin. What was sent in between stays closed.

## The members' open questions

Both are Akira's to settle. Each has an answer for the web version alone, of 2027-01-02, and none for the
apps. The section has the recommended one of each, and the recommendations are Claude's.

1. Who is an admin from the start?
   - a. Whoever makes the group, alone. Recommended: it is what the apps do now, and only a person
     someone chose can remove others.
   - b. Everyone who is added. Then anybody can put anybody out, and a group is never left without
     an admin by one person going. The web version does this for whoever it lets in: Akira, 2027-01-02,
     "anyone can rename it", of a voice room there. That this takes b is Claude's reading, as Marmot lets
     admins alone name a group. What the apps do, and whether anybody may then put anybody out, is open.
2. May an admin close a group for everyone, with `marmot_disband_group`?
   - a. No. Recommended: it cannot be undone.
   - b. Yes, after an admin has turned it on in the group.

   The web version does neither. Akira, 2027-01-02, "also deleting voice channels should be easier", of a
   voice room there: an admin deletes it for everyone by taking all the others out in one commit, after one
   question. That it goes for everyone is Claude's reading, and so is not using `marmot_disband_group`, which
   would have to be turned on in each group first. What the apps do is open.

## Names, order and tests

The names are `kannu_core`'s, and `KannuCore` and Android's `core` take the same. Claude:

| Name | What it is |
| --- | --- |
| `groupMembers(groupId, account)`, giving `GroupMembers` | `members`, `canInvite`, `canLeave`, `isOnlyAdmin`, `membership` and `change`. `members()`, which the voice room asks, stays as it is |
| `MemberDetails` | `id`, `npub`, `displayName`, `isAdmin`, `isSelf`, `deviceCount`, `canRemove`, `canMakeAdmin`, `canRemoveAdmin`, `invitation`, `hasBeenSeen` |
| `OwnMembership` | `member`, `leaving`, `leaveBlocked`, `left`, `removed`, `deviceRemoved`, `closing`, `closed`; also on `Conversation` |
| `MemberChange`, the note | `kind` (`remove`, `makeAdmin`, `removeAdmin`, `leave`), `memberId`, `startedAt`, `step`, `epoch`, `leaveFollows`, `state` (`notConfirmed`, `stuck`, `done`, `notDone` with its reason, `unknown`) |
| `removeMember`, `setAdmin`, `leaveGroup`, `cancelLeave`, `forgetGroup` | The calls. The first two give a `MemberChange` |
| `changesNotDone`, `acknowledgeChange`, `departedChats` | What to show at a start, and the list of groups left |
| `GuestRooms::openRooms(groupId)`, `GuestRooms::endAllWithoutJoining(groupId)` | Steps 1 and 4 of a removal. The second gives the codes of the rooms whose `end` no relay took. The Linux and Windows apps make no `GuestRooms` while [guest rooms are hidden](guest-rooms.md), and need it for this |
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
