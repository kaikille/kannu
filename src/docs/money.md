# Money between friends

Part of [Kannu's design](design.md), which holds the decisions and the order of work.

Planned, not built, as of 2026-12-23: no app has any code for it, no account was made, no money was
moved and nothing was tried on a phone. First come [the live map](map.md), which brings
[the proof that a relay answered](map.md#proof-that-a-relay-answered), then [the status](status.md)
and the group's [feed](feed.md), see [Order of work](design.md#order-of-work). Which steps wait for
an answer from Akira is under [The open questions on money](#the-open-questions-on-money).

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

## What each way can do

| Way | What Kannu can do | What it cannot |
| --- | --- | --- |
| MobilePay | Show whom to pay and how much, open the app on Android, and take the payer's and the receiver's word | Fill in the receiver or the sum, see that a payment went, or hold euros. MobilePay's terms say that third parties' services may start payments between private people [4]. No public way to become one was found, and nobody has asked Vipps MobilePay |
| Lightning | Fetch an invoice for the exact sum from the friend's address [5] [6], hand it to the payer's own wallet app or show it as a QR code, and pass on "paid" from the friend's wallet server where that answers it [7] | Pay by itself, prove a payment, stop it or call it back |
| Cashu | Reach a friend's Cashu app through its Lightning address, if it has one. Minibits has [8] | Pay a Cashu app without one. Hold money without a keeper: whoever runs the mint has the bitcoin [9] |

Kannu cannot turn euros in MobilePay into bitcoin. Someone who has only MobilePay cannot pay a
friend who takes only Lightning.

A button for Cashu alone is left out until a friend needs it. Cashu has a format for asking for
money, which few wallets take [10], and it would cost a value more in each bill and a test with
each of those apps.

MobilePay becomes Vipps on 12 January 2027, and existing codes keep working [11]. So the name
stands in one place in each app and changes by that date.

Its worth, said plainly: MobilePay's own groups already hold shared costs, who owes whom and a mark
for what was paid outside the app [12] [13]. Kannu adds something when someone has no MobilePay,
when the tally should be in this chat, or when Lightning is used. The sheet for asking says so:
"All on MobilePay? Its own request fills in the sum, and its groups keep the tally."

## What a person does with a bill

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
   though a shop with MobilePay's keys can turn it into the number [14]. A Norwegian code has the
   number in the clear [15], so Kannu refuses it and says why. Hidden until it has been tried on a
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
  above [4], and for a number outside Finland the one of 4 percent [16]. When the person comes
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
| Android | Opens the app by its package name, `fi.danskebank.mobilepay` [17]. Below Android 11 a code is offered only when the app that would open it is MobilePay | Opens `lightning:` with Android's own list of apps to choose from [18] |
| iPhone | MobilePay's address `vipps://` is not for others to open by themselves [17], so the steps stand as text, with buttons to copy | Opens `lightning:`. With two wallets the system does not say which one opens [19], so "Copy the payment code" stands beside it, as large |
| Mac, Linux, Windows | The name and the sum to type on the phone, or the code to scan with it | The QR code for the phone, and Copy for a wallet in the browser |

The QR codes are to be drawn with Nayuki's QR-Code-generator 1.8.0, under the MIT licence, which
has C++ and Java [20].

## The bill's events

Custom events without tags, whose content is a JSON object with its keys in alphabetical order. The
registry of kinds [1] has none of these numbers, read on 2026-12-23. Each has `at`, the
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
  invalidated, as in [Sending a post](feed.md#sending-a-post). "Not sent" never means that nobody
  has it.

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

Nothing ends by time. A payment over Lightning can hang for hours or days [21], and the bill then
stays Waiting without Pay. Kannu never offers by itself to pay again.

These rules were run on 2026-12-23 as a small model of the states, 30 cases in every order of
arrival, with none wrong. It is a model and not Kannu's code.

## The order before every payment

Two devices of one person must not both pay, and a payment cannot be called back. So Kannu takes
these steps before each one, MobilePay included:

1. As the Pay sheet opens, and again when the app wakes or the sheet has stood for a minute, Kannu
   gets [the proof that the group's relays answered](map.md#proof-that-a-relay-answered), as before
   a position. Pay is grey until then: "Checking your other devices".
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

## When something is off with a payment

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
invoice, so the secret proves nothing of who paid [7]. The row says "Anna's wallet server says it
is paid", it does not take the place of It arrived, and the payer can press "I did not pay this".
Which wallets' servers answer this was not tested with any of them.

## Who learns what of a payment

| Who | What they learn |
| --- | --- |
| Everyone in the chat, whether they owe or not | The bill, who owes, the ways to pay it holds, and each payment and answer, for good. Whether all may see who paid is [open](#the-open-questions-on-money) |
| The group's relay | The time and size of each event, encrypted |
| The server of the friend's Lightning address | The sum, the time and the payer's network address, and only after a press on Pay. Kannu asks it over https alone, never at a private address, with at most one redirect and 64 kB |
| Kraken and mempool.space, for the price of bitcoin [22] [23] | The device's address and that a money screen is open |
| MobilePay or the payer's wallet | What it learns of any payment made in it. Kannu sends it nothing else than the code |

The app keeps a file of notes of its own beside Marmot's databases: the tries with how far each
came, the answer to "What can you pay with?", and the bills and addresses seen. Its name and form
are not specified yet. It holds no key and goes at a sign-out. No log holds a bill, a sum, an
address or a phone number.

## A wallet inside Kannu

Not part of the common part, and built only if Akira picks it, see
[the open questions](#the-open-questions-on-money). Claude advises against both kinds as a real
wallet:

- **Lightning inside** leaves the money with the person. The first payment received costs at least
  0.49 euros on 5 euros at Phoenix, by its list of 1 percent and 1,000 sat [36] and bitcoin's
  price that day, before mining fees. A phone has to wake up to receive. One wallet on two devices
  can have its channels closed [37].
- **Cashu inside** leaves the money with the keeper of the mint. The project's own FAQ calls such
  wallets custodial [9]. Of the four mints asked on 2026-12-23 two are closing: Coinos [24] and
  Voltz [25]. Coins left alone for about a year can expire, by the terms of Minibits [26]. And
  the coins' rules are being rebuilt [27].

What would be defensible is a small purse on Cashu, as pocket money, with these limits:

- At most 20 euros, Judgement. A coin that would go over it is not taken in.
- One mint, which the person picks. Kannu shows who runs it, its terms and whether its name is in
  the EU's register, calls none safe and has none chosen beforehand.
- Every coin sent is locked to the receiver's key and comes back after 7 days, Judgement.
- One device, and off until it is turned on behind a screen that says: "This is pocket money. The
  mint you pick holds the bitcoin, not you and not Kannu. If it closes, cheats or is hacked,
  everything in here is gone."

It is not built before four things hold: Google Play's rules for wallets in Finland can be met
truthfully [28]; the common part has been used for about a month; a release of the library and at
least one mint use the new kind of coins with both locks; and Finanssivalvonta's free help desk
[29] has been asked whether an app with no mint of its own needs a permit.

## Law and stores for money

Read by Claude on 2026-12-23. No lawyer was asked, and no authority.

- The EU's law on crypto-assets asks a permit of those who hold or move them for clients as a
  business [30]. Its law on payments leaves out technical helpers that never have the money, but
  not those who start a payment for someone [31]. The common part has no key, no money and no
  access to an account, and starts no payment, so on its face it is outside both. That is Claude's
  inference.
- The law on payments is being replaced. Parliament passed the new regulation on 15 December 2026,
  and it is not published yet [32]. It has to be read before anything is built that starts a
  payment.
- Vero counts each payment in bitcoin as a taxable event, with an exception for small sales [33].
  It has no example of splitting a bill.
- Google wants its declaration of financial features from every app, also one with none [34].
  Microsoft can require a company account for an app that starts crypto payments [3]. Apple lets
  a gift of money between people go outside its own payments when all of it reaches the receiver,
  and does not mention paying back a debt [2]. What a reviewer will say is not known.

## The order of building money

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

## The open questions on money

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
     in the EU's register [35], and Google Play may refuse it in Finland.
   - c. The same, and later a real Lightning wallet in Kannu. The first payment received is dear,
     it lives on one device, and it is the most work.
   - d. MobilePay and cash only, with nothing of Lightning built, if none of the friends has
     bitcoin. Building then stops after step 3.

## Tests money needs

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
[the status](status.md#several-devices-joining-leaving-and-signing-out) it hides them, so a bill may
go too.

## Sources

1. https://github.com/nostr-protocol/registry-of-kinds/blob/master/schema.yaml
2. https://developer.apple.com/app-store/review/guidelines/
3. https://learn.microsoft.com/en-us/windows/apps/publish/store-policies
4. https://vippsmobilepay.com/terms-and-conditions/fi/private-user
5. https://github.com/lnurl/luds/blob/luds/16.md
6. https://github.com/lnurl/luds/blob/luds/06.md
7. https://github.com/lnurl/luds/blob/luds/21.md
8. https://github.com/minibits-cash/minibits_wallet
9. https://docs.cashu.space/faq
10. https://github.com/cashubtc/nuts
11. https://developer.vippsmobilepay.com/docs/knowledge-base/brand-change/
12. https://help.vippsmobilepay.com/fi-FI/articles/what-is-a-group
13. https://help.vippsmobilepay.com/fi-FI/articles/can-we-settle-outside-the-app
14. https://developer.vippsmobilepay.com/docs/APIs/qr-api/api-guide/personal-qr/
15. https://developer.vippsmobilepay.com/docs/APIs/epayment-api/api-guide/features/personal-qr/
16. https://help.vippsmobilepay.com/fi-FI/articles/does-it-cost-anything-to-send-money
17. https://developer.vippsmobilepay.com/docs/knowledge-base/app-flow/
18. https://developer.android.com/training/basics/intents/sending
19. https://developer.apple.com/documentation/xcode/defining-a-custom-url-scheme-for-your-app
20. https://github.com/nayuki/QR-Code-generator/blob/v1.8.0/Readme.markdown
21. https://phoenix.acinq.co/content/faq-3-lightning.md
22. https://api.kraken.com/0/public/Ticker?pair=XBTEUR
23. https://mempool.space/api/v1/prices
24. https://mint.coinos.io/v1/info
25. https://mint.lnvoltz.com/v1/info
26. https://minibits.cash/terms
27. https://github.com/cashubtc/nuts/tree/main/legacy
28. https://support.google.com/googleplay/android-developer/answer/16329703?hl=en
29. https://www.finanssivalvonta.fi/en/financial-market-participants/banks/fintech--financial-sector-innovations/innovation-help-desk-advises-on-licence-issues/
30. http://publications.europa.eu/resource/celex/32023R1114
31. http://publications.europa.eu/resource/celex/32015L2366
32. https://oeil.europarl.europa.eu/oeil/en/procedure-file?reference=2023/0210(COD)
33. https://www.vero.fi/syventavat-vero-ohjeet/ohje-hakusivu/48411/kryptovarojen-verotus/
34. https://support.google.com/googleplay/android-developer/answer/13849271?hl=en
35. https://www.esma.europa.eu/sites/default/files/2024-12/CASPS.csv
36. https://phoenix.acinq.co/content/faq-1-general.md
37. https://phoenix.acinq.co/content/faq-6-limitations.md
