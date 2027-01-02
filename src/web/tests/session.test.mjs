// The page's model over marmot-ts, the encrypted store and a relay in memory, see pages.mjs.
import assert from 'node:assert/strict';
import test from 'node:test';
import { generateSecretKey, nsecOf, signerOf } from '../keys.js';
import { KIND, read, write } from '../links.js';
import { Member } from '../member.js';
import { MARK } from '../session.js';
import { Store } from '../store.js';
import { FakeEngine } from './fakes.mjs';
import { Browser, home, isDone, pair, quick, text } from './pages.mjs';
import { until, wait } from './peers.mjs';
import { MemoryRelay } from './relay.mjs';

test('the first visit makes a key, opens the chats and publishes the account', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await browser.open();
  assert.equal(page.state.screen, 'chats');
  assert.equal(page.state.isKept, false);
  await isDone(page);
  const kinds = relay.events.map((event) => event.kind).sort();
  assert.deepEqual(kinds, [10002, 10050, 30443]);
  assert.ok(relay.events.every((event) => event.pubkey === page.state.account.id));
  await page.askToKeep();
  page.close();
  const again = await browser.open();
  assert.equal(again.state.account.id, relay.events[0].pubkey);
  assert.equal(again.state.isKept, true);
  // The same browser's KeyPackage stands, so nothing new was published.
  await isDone(again);
  assert.equal(relay.events.length, 3);
});

test('an invitation is accepted, and texts go both ways and are counted', async (t) => {
  const { ann, ben, group, other } = await pair(t);
  assert.equal(ben.state.invitations[0].name, 'Friday');
  assert.equal(await ben.accept(ben.state.invitations[0].id), group);
  assert.deepEqual(ben.state.invitations, []);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2 && ben.state.chats[0]?.isIn, 5);
  await ann.chats.send(group, 'hello');
  await ann.chats.send(group, 'hello');
  await until('both texts are there', () => text(ben, group).length === 2, 5);
  assert.deepEqual(ann.messages(group).map((one) => one.delivery), ['sent', 'sent']);
  assert.equal(ben.state.chats[0].unread, 2);
  assert.equal(ben.state.chats[0].last.text, 'hello');
  await ben.chats.markRead(group);
  assert.equal(ben.state.chats[0].unread, 0);
  await ben.chats.send(group, 'hi');
  await until('the answer is there', () => text(ann, group).length === 3, 5);
  assert.equal(ann.state.chats[0].unread, 1);
  // A restart has all of it, the read mark and the draft too.
  ben.chats.setDraft(group, 'and th');
  await ben.chats.flush();
  ben.close();
  const again = await other.open();
  // Those of one second stand in the order of their ids, as in the apps.
  assert.deepEqual(text(again, group).sort(), ['hello', 'hello', 'hi']);
  assert.deepEqual([again.state.chats[0].unread, again.state.chats[0].draft], [0, 'and th']);
});

test('a group is made, and a friend invited by their Kannu ID meets its maker in the voice room', async (t) => {
  const relay = new MemoryRelay();
  const [ann, ben] = [await new Browser(t, relay).open(), await new Browser(t, relay).open()];
  await Promise.all([isDone(ann), isDone(ben)]);
  const { group } = await ann.createGroup('  Friday ');
  const [chat] = ann.state.chats;
  assert.deepEqual([chat.id, chat.name, chat.memberCount, chat.isAdmin], [group, 'Friday', 1, true]);
  assert.equal(await ann.invite(group, ` ${ben.state.account.npub.toUpperCase()}\n`), 'added');
  await until('the invitation is there', () => ben.state.invitations.length, 5);
  assert.equal(await ann.invite(group, ben.state.account.npub), 'alreadyIn');
  assert.equal(await ben.accept(ben.state.invitations[0].id), group);
  // Whoever is invited may name the group and let others in too.
  assert.equal(ben.state.chats[0].isAdmin, true);
  assert.equal(await ben.renameGroup(group, ' Saturday '), null);
  await until('its maker sees the name', () => ann.state.chats[0].name === 'Saturday', 5);
  assert.equal(await ann.renameGroup(group, ''), 'noName');
  assert.equal(await ann.renameGroup(group, 'x'.repeat(61)), 'tooLong');
  relay.refused.add(445);
  assert.equal(await ann.renameGroup(group, 'Sunday'), 'notRenamed');
  relay.refused.clear();
  await Promise.all([ann.join(group), ben.join(group)]);
  await until('they meet', () => [ann, ben].every(({ state }) => state.room.participants.length === 1), 5);
  await Promise.all([ann.room.leave(), ben.room.leave()]);
});

test('whoever opens an invite link is in the room at once, is named later and lets the next one in', async (t) => {
  const relay = new MemoryRelay();
  const ann = await new Browser(t, relay).open();
  await isDone(ann);
  const { group } = await ann.createRoom();
  assert.match(ann.state.chats[0].name, /^\S.*'s room$/);
  const link = await ann.inviteLink(group);
  assert.match(link, /^https:\/\/kannu\.test\/#[\w-]{38}$/);
  assert.equal(await ann.inviteLink(group), link);
  await ann.join(group);

  const ben = await new Browser(t, relay).open(link);
  assert.deepEqual(ben.state.arrival, { step: 'asking', isLong: false });
  await until('they meet', () => [ann, ben].every(({ state }) => state.room?.participants.length === 1), 8);
  assert.deepEqual([ben.entered, ben.state.arrival, ben.address.link()], [[group], null, '']);
  assert.deepEqual([ben.state.invitations, ben.state.chats[0].isAdmin], [[], true]);
  for (const name of ['Ben', 'Benny']) {
    assert.equal(await ben.rename(name), null);
    await until(`${name} is there`, () => ann.state.room.participants[0].name === name, 5);
    await wait(1100);
  }
  await until('the link is told again', () => ben.doors.of(group).length === 1, 5);
  assert.equal(await ben.inviteLink(group), link);

  ann.leavePage();
  ann.close();
  const cat = await new Browser(t, relay).open(link);
  await until('the next one is in', () => cat.state.room.participants.length >= 1, 8);
  assert.equal(ben.state.chats[0].memberCount, 3);
  // The link of a room they are in asks nobody.
  const again = await cat.inviteLink(group);
  const knocks = () => relay.events.filter(({ kind }) => kind === KIND.knock).length;
  const before = knocks();
  cat.openLink(again.split('#')[1]);
  assert.deepEqual([cat.state.arrival, cat.entered, knocks()], [null, [group, group], before]);
  await Promise.all([ben.room.leave(), cat.room.leave()]);
});

test('a room is deleted for everyone in it, and only when a relay took that', async (t) => {
  const { relay, ann, ben, group } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('ann sees ben', () => ann.state.chats[0].memberCount === 2, 5);
  await Promise.all([ann.join(group), ben.join(group)]);
  await until('they meet', () => [ann, ben].every(({ state }) => state.room.participants.length === 1), 5);
  relay.refused.add(445);
  assert.equal(await ben.deleteGroup(group), false);
  relay.refused.clear();
  assert.deepEqual([ben.state.chats.length, ben.state.room.group], [1, group]);
  const { onChange } = ben;
  const between = [];
  ben.onChange = (state) => {
    onChange(state);
    between.push([state.chats[0]?.memberCount ?? 0, state.room.participants.length]);
  };
  for (const { engine } of [ann, ben]) engine.played.length = 0;
  // Whoever was let in may do it too.
  assert.equal(await ben.deleteGroup(group), true);
  for (const page of [ann, ben]) {
    await until('nobody is in the room', () => page.state.room.group === null && !page.engine.isOn, 5);
    assert.deepEqual(page.engine.played, ['went']);
  }
  // The others do not go first, with the room still there.
  assert.ok(between.length && between.every(([members]) => members !== 1), JSON.stringify(between));
  ben.onChange = onChange;
  assert.deepEqual(ben.state.chats, []);
  await until('it is gone for ann', () => !ann.state.chats.some(({ isIn }) => isIn), 5);
  // One with nobody else in it, and one that is gone already.
  const own = (await ben.createRoom()).group;
  assert.deepEqual([await ben.deleteGroup(own), await ben.deleteGroup(own), ben.state.chats], [true, true, []]);
});

test('of several who could let someone in one does, and a closed one holds up nobody', async (t) => {
  const { relay, ann, ben, group } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  const link = await ann.inviteLink(group);
  await until('both know the link', () => ben.doors.of(group).length === 1, 5);
  const places = [ann, ben].map((page) => page.placeAtDoor(group));
  assert.deepEqual([...places].sort(), [0, 1]);
  const second = places[0] === 1 ? ann : ben;
  await second.join(group);
  await until('the other saw the join', () => [ann, ben].some((page) => page.state.room.seen[group]), 5);
  assert.deepEqual([ann, ben].map((page) => page.placeAtDoor(group)).sort(), [0, 1]);
  assert.equal(second.placeAtDoor(group), 0);
  const invited = [];
  for (const page of [ann, ben]) {
    const { member } = page;
    const invite = member.invite.bind(member);
    member.invite = (...given) => (invited.push(member.id), invite(...given));
  }
  const cat = await new Browser(t, relay).open(link);
  await until('the third is in', () => cat.state.chats.length === 1, 8);
  await until('all know', () => [ann, ben].every(({ state }) => state.chats[0].memberCount === 3), 5);
  assert.deepEqual(invited, [second.member.id]);
  await Promise.all([second.room.leave(), cat.room.leave()]);
});

test('a link that is no link, has run out or whose holders are away says so', async (t) => {
  const relay = new MemoryRelay();
  const ann = await new Browser(t, relay).open();
  await isDone(ann);
  const { group } = await ann.createRoom();
  const link = await ann.inviteLink(group);
  ann.close();
  const ben = await new Browser(t, relay).open('https://kannu.test/#nonsense');
  assert.equal(ben.state.arrival.step, 'unreadable');
  ben.closeArrival();
  assert.deepEqual([ben.state.arrival, ben.address.link()], [null, '']);
  ben.openLink(write({ ...read(link), until: 1 }));
  assert.equal(ben.state.arrival.step, 'expired');
  ben.openLink(link);
  await until('the wait is long', () => ben.state.arrival.isLong, 5);
  assert.deepEqual([ben.state.arrival.step, ben.state.chats, ben.state.room.group], ['asking', [], null]);
  ben.closeArrival();
  const { length } = relay.events.filter(({ kind }) => kind === KIND.knock);
  await new Promise((resolve) => setTimeout(resolve, 500));
  assert.equal(relay.events.filter(({ kind }) => kind === KIND.knock).length, length);
});

test('a group without a name is not made, and nobody is invited by what is no Kannu ID', async (t) => {
  const relay = new MemoryRelay();
  const page = await new Browser(t, relay).open();
  await isDone(page);
  assert.deepEqual(await page.createGroup(' \u202e '), { problem: 'noName' });
  assert.deepEqual(await page.createGroup('a'.repeat(61)), { problem: 'tooLong' });
  assert.equal(page.state.chats.length, 0);
  const { group } = await page.createGroup('Friday');
  const { npub, id } = page.state.account;
  const stranger = signerOf(generateSecretKey());
  const secret = page.secretKey();
  const outcomes = [
    ['', 'noKannuId'],
    ['Sam', 'noKannuId'],
    [id, 'noKannuId'],
    [npub.slice(0, -1), 'noKannuId'],
    [`my key: ${secret}`, 'isRecoveryKey'],
    [npub, 'isYou'],
    [`nostr:${npub}`, 'isYou'],
    [stranger.npub, 'notReachable'],
  ];
  for (const [typed, outcome] of outcomes) assert.equal(await page.invite(group, typed), outcome, typed.slice(0, 5));
  relay.down();
  assert.equal(await page.invite(group, stranger.npub), 'failed');
  assert.ok(!page.lines.some((line) => line.includes(secret) || line.includes(stranger.npub)));
});

test('whom an invitation cannot reach is not left among the members', async (t) => {
  const relay = new MemoryRelay();
  const [ann, ben] = [await new Browser(t, relay).open(), await new Browser(t, relay).open()];
  await Promise.all([isDone(ann), isDone(ben)]);
  const { group } = await ann.createGroup('Friday');
  const { npub, id } = ben.state.account;
  const isList = (event) => event.kind === 10050 && event.pubkey === id;
  const list = relay.events.find(isList);
  relay.events = relay.events.filter((event) => !isList(event));
  const { epoch } = ann.member.group(group);
  assert.equal(await ann.invite(group, npub), 'noInboxRelay');
  assert.deepEqual([ann.member.group(group).epoch, ann.state.chats[0].memberCount], [epoch, 1]);
  relay.events.push(list);
  relay.refused.add(1059);
  assert.equal(await ann.invite(group, npub), 'notDelivered');
  assert.equal(ann.state.chats[0].memberCount, 1);
  assert.equal(ben.state.invitations.length, 0);
  relay.refused.clear();
  assert.equal(await ann.invite(group, npub), 'added');
  await until('the invitation is there', () => ben.state.invitations.length, 5);
  await ben.accept(ben.state.invitations[0].id);
  await ann.send(group, 'hello');
  await until('the text is there', () => text(ben, group).includes('hello'), 5);
});

test('an invitation reaches each browser that a friend signed in to', async (t) => {
  const relay = new MemoryRelay();
  const [ann, one, other] = [new Browser(t, relay), new Browser(t, relay), new Browser(t, relay)];
  const [host, first] = [await ann.open(), await one.open()];
  await Promise.all([isDone(host), isDone(first)]);
  other.marks.setItem(MARK, JSON.stringify({ left: {} }));
  const second = await other.open();
  await second.useKey(first.secretKey());
  await isDone(second);
  const { group } = await host.createGroup('Friday');
  assert.equal(await host.invite(group, first.state.account.npub), 'added');
  for (const page of [first, second]) {
    await until('the invitation is there', () => page.state.invitations.length, 5);
    await page.accept(page.state.invitations[0].id);
  }
  assert.equal(host.state.chats[0].memberCount, 2);
  await host.send(group, 'hello');
  await until('both read it', () => [first, second].every((page) => text(page, group).includes('hello')), 5);
});

test('a message dated ahead is read once and hides nothing that comes after it', async (t) => {
  const { ann, ben, group, other } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  const ahead = Math.floor(Date.now() / 1000) + 3600;
  await ann.member.send(group, ann.member.write(9, 'from tomorrow', [], ahead));
  await until('it is there', () => text(ben, group).length === 1, 5);
  assert.equal(ben.state.chats[0].unread, 1);
  await ben.chats.markRead(group);
  assert.equal(ben.state.chats[0].unread, 0);
  await ann.chats.send(group, 'from today');
  await until('the next is there', () => text(ben, group).length === 2, 5);
  assert.equal(ben.state.chats[0].unread, 1);
  await ben.chats.markRead(group);
  ben.close();
  assert.equal((await other.open()).state.chats[0].unread, 0);
});

test('a message is written down as on its way before the chat has it', async (t) => {
  const { ann, group, one } = await pair(t);
  const { keep } = ann.member;
  ann.member.keep = async (id, event) => {
    assert.deepEqual(ann.store.value('unsent'), { [event.id]: { group } });
    await keep.call(ann.member, id, event);
    throw Object.assign(new Error('the page ended'), { event });
  };
  assert.equal(await ann.send(group, 'cut off'), false);
  assert.equal(ann.state.errors[0].doing, 'keep');
  ann.close();
  const again = await one.open();
  assert.deepEqual(again.messages(group).map((each) => each.delivery), ['failed']);
});

test('a text that no relay takes reads as not sent, goes again as one, or is deleted', async (t) => {
  const { relay, ann, ben, group, one } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  relay.refused.add(445);
  await assert.rejects(ann.chats.send(group, 'first'));
  await assert.rejects(ann.chats.send(group, 'second'));
  assert.deepEqual(ann.messages(group).map((each) => each.delivery), ['failed', 'failed']);
  // It does not count as read past, and a restart still knows.
  ann.close();
  const again = await one.open();
  assert.deepEqual(again.messages(group).map((each) => [each.text, each.delivery]).sort(), [['first', 'failed'], ['second', 'failed']]);
  relay.refused.clear();
  const id = (wanted) => again.messages(group).find((each) => each.text === wanted).id;
  await again.chats.discard(group, id('second'));
  assert.deepEqual(text(again, group), ['first']);
  await again.chats.sendAgain(group, id('first'));
  assert.equal(again.messages(group)[0].delivery, 'sent');
  await until('it arrived', () => text(ben, group).length === 1, 5);
  assert.equal(ben.messages(group)[0].id, id('first'));
});

test('a sender takes back their own message, and nobody another\'s', async (t) => {
  const { ann, ben, group } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await ann.chats.send(group, 'mine');
  await until('it is there', () => text(ben, group).length === 1, 5);
  const [{ id }] = ben.messages(group);
  await ben.member.sendEvent(group, 5, '', [['e', id]]);
  await ben.member.sendText(group, 'after');
  await until('the text after is there', () => text(ann, group).length === 2, 5);
  assert.equal(ann.messages(group).find((one) => one.id === id).isDeleted, false);
  await ann.member.sendEvent(group, 5, '', [['e', id]]);
  await until('it is gone', () => ben.messages(group).find((one) => one.id === id).isDeleted, 5);
  assert.equal(ben.messages(group).find((one) => one.id === id).text, '');
});

test('with no relay it opens, says so after four looks and goes on by itself', async (t) => {
  const { relay, ann, group, one } = await pair(t);
  await ann.chats.send(group, 'kept');
  ann.close();
  relay.down();
  const page = await one.open();
  assert.deepEqual([page.state.screen, page.state.isConnected, page.state.setup], ['chats', true, 'starting']);
  assert.deepEqual(text(page, group), ['kept']);
  await until('it says so', () => !page.state.isConnected && page.state.setup === 'publishing', 5);
  relay.up();
  await until('it is back', () => page.state.isConnected && page.state.setup === 'done', 5);
  await page.chats.send(group, 'again');
  assert.equal(page.messages(group).at(-1).delivery, 'sent');
});

test('a key typed in keeps its own lists, and without them the person is asked first', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await browser.open();
  await isDone(page);
  const key = generateSecretKey();
  const { secretKey } = page.otherKey(` ${nsecOf(key)} `);
  assert.deepEqual(page.otherKey('nsec1nothing'), { problem: 'notAKey' });
  assert.deepEqual(page.otherKey(page.secretKey()), { problem: 'isOwn' });
  await page.signOut(secretKey);
  assert.equal(page.state.account.npub, signerOf(key).npub);
  await until('it asks', () => page.state.setup === 'asking', 5);
  assert.deepEqual(relay.events.filter((event) => event.pubkey === signerOf(key).id), []);
  // Nothing is asked of a relay meanwhile, which is no missing connection.
  await wait(10 * quick.connectionCheck);
  assert.equal(page.state.isConnected, true);
  await page.publish(true);
  assert.equal(page.state.setup, 'done');
  // The yes holds for the next start.
  page.close();
  relay.events = [];
  await isDone(await browser.open());
});

test('a name goes into the newest profile with all else in it kept, and the others see it', async (t) => {
  const { relay, ann, ben, other } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  const { id } = ben.member;
  const madeUp = ben.state.account.name;
  const profiles = () => relay.events.filter((event) => event.kind === 0 && event.pubkey === id);
  // From another Nostr app, whose clock runs ahead.
  const ahead = Math.floor(Date.now() / 1000) + 900;
  const content = JSON.stringify({ name: 'ben1', about: 'Hello', picture: 'https://example.com/a.png', x: [1] });
  await ben.member.publishOwn({ kind: 0, created_at: ahead, content, tags: [['i', 'github:ben', 'proof']] }, [home]);
  assert.equal(await ben.rename(' Ben\n the \u202eSecond '), null);
  assert.deepEqual([ben.state.account.name, ben.state.account.isNamed], ['Ben the Second', true]);
  const [profile, ...more] = profiles();
  assert.deepEqual([more.length, profile.created_at, profile.tags], [0, ahead + 1, [['i', 'github:ben', 'proof']]]);
  assert.deepEqual(JSON.parse(profile.content), {
    about: 'Hello', picture: 'https://example.com/a.png', x: [1],
    name: 'Ben the Second', display_name: 'Ben the Second',
  });
  // The same name again is nothing new to tell.
  assert.equal(await ben.rename('Ben the Second'), null);
  assert.equal(profiles()[0].id, profile.id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  ann.names.asked.clear();
  await ann.names.want([id]);
  assert.equal(ann.names.of(id), 'Ben the Second');
  // A start without a relay has it too.
  ben.close();
  relay.down();
  const again = await other.open();
  assert.equal(again.state.account.name, 'Ben the Second');
  relay.up();
  await isDone(again);
  assert.equal(await again.rename(' '), null);
  assert.deepEqual([again.state.account.name, again.state.account.isNamed], [madeUp, false]);
  assert.deepEqual(JSON.parse(profiles()[0].content), { about: 'Hello', picture: 'https://example.com/a.png', x: [1] });
});

test('a name that is too long, or that no relay took, changes nothing', async (t) => {
  const relay = new MemoryRelay();
  const page = await new Browser(t, relay).open();
  await isDone(page);
  const { name } = page.state.account;
  const count = relay.events.length;
  assert.equal(await page.rename('a'.repeat(61)), 'tooLong');
  relay.refused.add(0);
  assert.equal(await page.rename('Sam'), 'notPublished');
  relay.refused.clear();
  // Without an answer there may be a profile that the new one would write over.
  relay.answers = false;
  assert.equal(await page.rename('Sam'), 'notPublished');
  relay.answers = true;
  assert.deepEqual([page.state.account.name, relay.events.length], [name, count]);
  assert.ok(!page.lines.some((line) => line.includes('Sam')));
  // What is no profile is written over.
  await page.member.publishOwn({ kind: 0, content: '[1]' }, [home]);
  assert.equal(await page.rename('Sam'), null);
  assert.deepEqual(JSON.parse(relay.events.at(-1).content), { name: 'Sam', display_name: 'Sam' });
});

test('a profile is looked for and put where the account writes, and at home', async () => {
  const signer = signerOf(generateSecretKey());
  const own = 'wss://own.example';
  const asked = [];
  let sentTo;
  const list = { kind: 10002, pubkey: signer.id, created_at: 1, content: '', tags: [['r', `${own}/`, 'write'], ['r', `${home}/`, 'write']] };
  const relays = {
    allowsLoopback: true,
    requestFrom: async (relay) => asked.push(relay),
    newest: async (kind, _, from) => (asked.push(...from), kind === 10002 ? list : null),
    publish: async (to) => ((sentTo = to), { [own]: { ok: true } }),
  };
  const member = Object.assign(Object.create(Member.prototype), { signer, id: signer.id, relays, home: [home], now: Date.now });
  const { content } = await member.rename('Sam');
  assert.deepEqual([JSON.parse(content).name, sentTo], ['Sam', [own, home]]);
  assert.ok(asked.includes(own));
  // Without a word from the account's own relay, what it holds is not known.
  list.tags.pop();
  relays.requestFrom = async (relay) => {
    if (relay === own) throw new Error('no answer');
  };
  await assert.rejects(member.rename('Alex'));
});

test('signing out leaves the groups, takes the KeyPackage back, deletes all and makes a new key', async (t) => {
  const { relay, ann, ben, group, other } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  await ann.chats.send(group, 'hello');
  const old = ben.state.account;
  assert.deepEqual([ben.onlyAdminOf(), ann.onlyAdminOf()], [[], []]);
  await ben.signOut(null);
  assert.deepEqual(ben.screens.filter((screen) => screen !== 'opening'), ['chats', 'signingOut', 'chats']);
  assert.equal(ben.state.notice, null);
  assert.notEqual(ben.state.account.id, old.id);
  assert.deepEqual(ben.state.chats, []);
  assert.equal(other.marks.size, 0);
  assert.deepEqual(relay.events.filter((event) => event.kind === 30443 && event.pubkey === old.id), []);
  await until('the group knows', () => ann.state.chats[0].memberCount === 1, 15);
});

test('signing out while the account is being published leaves no KeyPackage behind', async (t) => {
  for (const kind of [10002, 10050, 30443]) {
    const relay = new MemoryRelay();
    // The moment the relay gets this one, before the page knows that it did.
    const { store } = relay;
    const arrived = new Promise((resolve) => {
      relay.store = (socket, event) => {
        store.call(relay, socket, event);
        if (event.kind === kind) resolve();
      };
    });
    const page = await new Browser(t, relay).open();
    const { id } = page.state.account;
    await arrived;
    await page.signOut(null);
    await isDone(page);
    const left = relay.events.filter((event) => event.kind === 30443).map((event) => event.pubkey);
    assert.deepEqual(left, [page.state.account.id]);
    assert.notEqual(page.state.account.id, id);
  }
});

test('a sign-out that cannot be written down does not begin', async (t) => {
  const { ann, ben, group, one } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  one.marks.setItem = () => { throw new Error('full'); };
  await ann.signOut(null);
  assert.deepEqual([ann.state.screen, ann.state.errors.length], ['chats', 1]);
  await until('ann still hears of the group', () => ann.state.chats[0].memberCount === 2, 5);
  assert.equal(await ann.send(group, 'still here'), true);
});

test('an admin beside another leaves, and the only one is told of', async (t) => {
  const { ann, ben, group, one } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  const { proposeUpdateMetadata } = (await import('../build/marmot.js')).Proposals;
  const adminPubkeys = [ann.member.id, ben.member.id];
  await ann.member.client.groups.commit(group, { extraProposals: [proposeUpdateMetadata({ adminPubkeys })] });
  await until('ben is an admin', () => ben.member.group(group).admins.length === 2, 5);
  await ann.signOut(null);
  assert.equal(ann.state.screen, 'chats');
  await until('ann is out', () => ben.member.group(group).members.length === 1, 15);
  assert.deepEqual(ben.member.group(group).admins, [ben.member.id]);
  assert.equal(one.marks.size, 0);
});

test('what signing out could not do is told, also after a restart', async (t) => {
  const { relay, ann, ben, one } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  relay.down();
  await ann.signOut(null);
  assert.deepEqual([ann.state.screen, ann.state.notice], ['notice', { groups: 1, isKeyPackageLeft: true }]);
  ann.close();
  const again = await one.open();
  assert.deepEqual([again.state.screen, again.state.notice], ['notice', { groups: 1, isKeyPackageLeft: true }]);
  await again.goOn();
  assert.equal(again.state.screen, 'welcome');
  again.close();
  // The mark stays until there is a key, so nobody gets one without asking.
  const third = await one.open();
  assert.equal(third.state.screen, 'welcome');
  assert.equal(await third.useKey('nonsense'), false);
  await third.createKey();
  assert.deepEqual([third.state.screen, one.marks.size], ['chats', 0]);
});

test('a sign-out that was cut short is asked about', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await browser.open();
  await isDone(page);
  const { id } = page.state.account;
  browser.marks.setItem(MARK, JSON.stringify({ left: { isInterrupted: true } }));
  page.close();
  const asked = await browser.open();
  assert.deepEqual([asked.state.screen, asked.state.account], ['unfinished', null]);
  await asked.staySignedIn();
  assert.deepEqual([asked.state.account.id, browser.marks.size], [id, 0]);
  browser.marks.setItem(MARK, JSON.stringify({ left: { isInterrupted: true } }));
  asked.close();
  const again = await browser.open();
  await again.finishSigningOut();
  assert.equal(again.state.screen, 'welcome');
  assert.deepEqual(await (await Store.open({ databases: browser.databases })).value('account'), undefined);
});

test('a store that does not open is said, and deleted only when asked', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await browser.open();
  page.close();
  const disk = await new Promise((resolve) => {
    const opening = browser.databases.open('kannu-web');
    opening.onsuccess = () => resolve(opening.result);
  });
  await new Promise((resolve) => {
    const rows = disk.transaction('rows', 'readwrite').objectStore('rows');
    rows.getAllKeys().onsuccess = ({ target }) => (rows.put(new Uint8Array(40), target.result[0]).onsuccess = resolve);
  });
  disk.close();
  const broken = await browser.open();
  assert.deepEqual([broken.state.screen, broken.state.why], ['broken', 'damaged']);
  assert.deepEqual([(await browser.open()).state.screen], ['broken']);
  await broken.startOver();
  assert.equal(broken.state.screen, 'welcome');
  const without = browser.page({ databases: { open: () => { throw new Error('no'); } } });
  await without.start();
  assert.deepEqual([without.state.screen, without.state.why], ['broken', 'unavailable']);
});

test('a browser that keeps nothing, and a fault of the page itself, are told apart', async (t) => {
  const browser = new Browser(t, new MemoryRelay());
  const why = async (options) => {
    const page = browser.page(options);
    await page.start();
    return [page.state.screen, page.state.why];
  };
  const lock = async () => { throw new Error('no locks'); };
  for (const options of [{ marks: null }, { databases: null }, { lock }])
    assert.deepEqual(await why(options), ['broken', 'unavailable']);
  const engine = new FakeEngine();
  Object.defineProperty(engine, 'onMicrophoneEnded', { set: () => { throw new Error('a fault'); } });
  assert.deepEqual(await why({ engine }), ['broken', 'failed']);
});

test('a second press on a button does nothing', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await browser.open();
  await isDone(page);
  await Promise.all([page.signOut(null), page.signOut(undefined)]);
  assert.equal(page.state.screen, 'chats');
  page.close();
  for (const press of ['staySignedIn', 'finishSigningOut']) {
    browser.marks.setItem(MARK, JSON.stringify({ left: { isInterrupted: true } }));
    const asked = await browser.open();
    const { load } = asked;
    let loads = 0;
    asked.load = (account) => {
      loads += 1;
      return load.call(asked, account);
    };
    await Promise.all([asked[press](), asked.staySignedIn(), asked.finishSigningOut()]);
    assert.deepEqual([loads, asked.state.screen], [1, press === 'staySignedIn' ? 'chats' : 'welcome']);
    asked.close();
  }
});

test('a mute stays through a restart', async (t) => {
  const browser = new Browser(t, new MemoryRelay());
  const page = await browser.open();
  page.choices.switchMute();
  for (let volume = 0; volume < 30; volume++) page.choices.setVolume(page.state.account.id, volume);
  await page.store.setValue('after', 1);
  page.close();
  const again = await browser.open();
  assert.deepEqual([again.state.screen, again.state.room.isMuted], ['chats', true]);
  assert.equal(again.choices.volume(again.state.account.id), 29);
});

test('one tab at a time has the account', async (t) => {
  const browser = new Browser(t, new MemoryRelay());
  let giveUp;
  const page = browser.page({
    lock: (whenBusy) => {
      whenBusy();
      return new Promise((resolve) => (giveUp = resolve));
    },
  });
  const starting = page.start();
  assert.equal(page.state.screen, 'elsewhere');
  giveUp();
  await starting;
  assert.equal(page.state.screen, 'chats');
});

test('two members talk in the voice room, and who is there shows to who is not', async (t) => {
  const { ann, ben, group } = await pair(t);
  await ben.accept(ben.state.invitations[0].id);
  await until('both are in', () => ann.state.chats[0]?.memberCount === 2, 5);
  await ann.join(group);
  assert.equal(ann.state.room.group, group);
  await until('ben sees who is there', () => ben.state.room.seen[group]?.length === 1, 5);
  await ben.join(group);
  await until('they found each other', () => ann.state.room.participants.length === 1 && ben.state.room.participants.length === 1, 5);
  assert.equal(ann.state.room.participants[0].account, ben.state.account.id);
  await ben.room.leave();
  await until('ann is alone', () => ann.state.room.participants.length === 0, 5);
  // A member who is taken out is in the room no more, and cannot join again.
  await ben.join(group);
  await ann.member.remove(group, ben.state.account.id);
  await until('ben is out', () => !ben.state.chats[0].isIn && ben.state.room.group === null, 5);
  await ben.join(group);
  assert.equal(ben.state.errors[0].doing, 'join');
  assert.equal(ben.state.room.group, null);
});

test('a refused microphone ends the join, and says so once until it is closed', async (t) => {
  const { ann, group } = await pair(t);
  ann.engine.refuses = true;
  await ann.join(group);
  await ann.join(group);
  assert.deepEqual(ann.state.errors, [{ doing: 'join', detail: 'refused', name: 'NotAllowedError' }]);
  ann.closeError();
  assert.deepEqual([ann.state.errors, ann.state.room.group, ann.engine.isOn], [[], null, false]);
});
