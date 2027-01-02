// The voice room's rules against a fake engine, a fake group and a clock, after the cases of
// voice_room_tests.cpp.
import assert from 'node:assert/strict';
import test from 'node:test';
import { Choices } from '../choices.js';
import { connectionOf } from '../room.js';
import { Clock, FakeGroups, accountOf, deviceIn, sessionOf, settle } from './fakes.mjs';

const everyone = ['1', '5', '9'].map(accountOf);
const lower = '1';
const higher = '9';
const s1 = sessionOf('a');
const s2 = sessionOf('b');
const join = { type: 'join' };
const leave = { type: 'leave' };

// A device in the room of group g, with nobody there.
async function joined(options) {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone, h: everyone });
  const device = deviceIn(groups, clock, options);
  await device.room.join('g');
  return { ...parts(device), clock, groups, device };
}
const parts = ({ room, engine, choices, from }) => ({ room, engine, choices, from });

// One that also has a connected link to device s1 of the higher account, which it offered.
async function linked(options) {
  const all = await joined(options);
  await all.from(higher, s1, join);
  const { link } = all.groups.take().at(-1);
  await all.from(higher, s1, { type: 'answer', to: all.device.me, link, sdp: 'theirs' });
  all.engine.last.onState('connected');
  await settle();
  return { ...all, link };
}
const states = (device) => device.rows.map((row) => row.link);

test('a device in the room offers to the one that joins', async () => {
  const { device, engine, groups, from } = await joined();
  assert.deepEqual(groups.take(), [{ type: 'join', session: device.me.session, sender: device.account }]);
  await from(higher, s1, join);
  const [offer, ...others] = groups.take();
  assert.equal(others.length, 0);
  assert.deepEqual([offer.type, offer.to, offer.sdp], ['offer', { account: accountOf(higher), session: s1 }, 'offer 0']);
  assert.deepEqual(states(device), ['connecting']);
  await from(higher, s1, { type: 'answer', to: device.me, link: offer.link, sdp: 'theirs' });
  assert.deepEqual(engine.last.accepted, ['theirs']);
  engine.last.onState('connected');
  assert.deepEqual(states(device), ['connected']);
  // One more of the same join changes nothing.
  await from(higher, s1, join);
  assert.equal(engine.links.length, 1);
});

test('after a join the others have a moment to show before the room counts as empty', async () => {
  const { device, room, clock, groups, from } = await joined();
  const isLooking = () => room.state.isLooking;
  assert.ok(isLooking());
  await clock.advance(1999);
  assert.ok(isLooking());
  await clock.advance(1);
  assert.ok(!isLooking());
  // Whoever shows ends it, so a room they leave is empty at once.
  await room.leave();
  assert.ok(!isLooking());
  await room.join('g');
  assert.ok(isLooking());
  await from(higher, s1, join);
  assert.ok(!isLooking());
  await from(higher, s1, leave);
  assert.deepEqual([device.rows, isLooking()], [[], false]);
  // Where nobody else is a member there is nobody to wait for.
  await room.leave();
  groups.groups.set('h', [device.account]);
  await room.join('h');
  assert.ok(!isLooking());
});

test('the device that joins answers an offer, and no offer to another', async () => {
  const { device, engine, groups, from } = await joined();
  groups.take();
  const offer = { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'theirs' };
  await from(higher, s1, offer);
  assert.equal(engine.last.offered, 'theirs');
  const [answer] = groups.take();
  assert.deepEqual([answer.type, answer.link, answer.sdp], ['answer', offer.link, 'answer 0']);
  await from(higher, s1, offer);
  assert.equal(engine.links.length, 1);
  // One for somebody else shows only that its sender is there.
  await from(lower, s2, { ...offer, to: { account: accountOf(higher), session: s1 } });
  assert.deepEqual(groups.take().map(({ type }) => type), ['offer']);
});

test('of two offers at the same moment the lower device\'s stands', async () => {
  for (const [other, stands] of [[higher, true], [lower, false]]) {
    const { device, engine, groups, from } = await joined();
    await from(other, s1, join);
    groups.take();
    await from(other, s1, { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'theirs' });
    assert.equal(engine.links[0].isClosed, !stands);
    assert.deepEqual(groups.take().map(({ type }) => type), stands ? [] : ['answer']);
    assert.equal(device.rows.length, 1);
  }
});

test('two devices of one account settle it by their sessions', async () => {
  const { device, engine, from } = await joined({ sessions: [sessionOf('5')] });
  await from('5', s1, join);
  await from('5', s1, { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'theirs' });
  assert.equal(engine.links.length, 1);
  assert.equal(device.rows[0].isOwnAccount, true);
  await from('5', sessionOf('1'), join);
  await from('5', sessionOf('1'), { type: 'offer', to: device.me, link: sessionOf('d'), sdp: 'theirs' });
  assert.equal(engine.links[1].isClosed, true);
  assert.equal(engine.links.length, 3);
});

test('an older offer that comes after the answer replaces no link that lives', async () => {
  const { clock, device, engine, from } = await linked();
  const late = { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'late' };
  await from(higher, s1, late, { age: 1 });
  await from(higher, s1, late);
  assert.equal(engine.links.length, 1);
  await clock.advance(1000);
  await from(higher, s1, late);
  assert.deepEqual([engine.links.length, engine.links[0].isClosed], [2, true]);
});

test('a new offer replaces a link that the other device had offered too', async () => {
  const { device, engine, from } = await joined();
  await from(higher, s1, { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'one' });
  await from(higher, s1, { type: 'offer', to: device.me, link: sessionOf('d'), sdp: 'two' });
  assert.deepEqual([engine.links.length, engine.links[0].isClosed], [2, true]);
});

test('an answer counts only from the device that was offered, under the offer\'s link, once', async () => {
  const { device, engine, groups, from } = await joined();
  await from(higher, s1, join);
  const { link } = groups.take().at(-1);
  await from(higher, s1, { type: 'answer', to: device.me, link: sessionOf('d'), sdp: 'x' });
  await from(lower, s2, { type: 'answer', to: device.me, link, sdp: 'x' });
  assert.deepEqual(engine.links[0].accepted, []);
  await from(higher, s1, { type: 'answer', to: device.me, link, sdp: 'one' });
  await from(higher, s1, { type: 'answer', to: device.me, link, sdp: 'two' });
  assert.deepEqual(engine.links[0].accepted, ['one']);
});

test('an answer the browser refuses fails the link', async () => {
  const { device, groups, from } = await joined();
  await from(higher, s1, join);
  const { link } = groups.take().at(-1);
  await from(higher, s1, { type: 'answer', to: device.me, link, sdp: 'nonsense' });
  assert.deepEqual(states(device), ['failed']);
});

test('events that are too old, too new or late after a leave start nothing', async () => {
  const { device, engine, from } = await joined();
  await from(higher, s1, join, { age: 61 });
  await from(higher, s1, join, { age: -61 });
  assert.equal(engine.links.length, 0);
  await from(higher, s1, join, { age: 60 });
  assert.equal(engine.links.length, 1);
  await from(higher, s1, leave, { age: 500 });
  assert.deepEqual([engine.links[0].isClosed, device.rows.length], [true, 0]);
  await from(higher, s1, join);
  assert.equal(engine.links.length, 1);
});

test('events from outside the group and from this device itself are ignored', async () => {
  const { room, device, engine, from } = await joined();
  await from('7', s1, join);
  await from('5', device.me.session, join);
  await from(higher, s1, join, { group: 'elsewhere' });
  room.receiveEvent({ group: 'g', sender: accountOf(higher), kind: 9, content: 'hello', sentAt: 0 });
  assert.equal(engine.links.length, 0);
  assert.deepEqual(room.state.seen, {});
});

test('any fresh event shows that its sender is in the room', async () => {
  const { engine, from } = await joined();
  await from(higher, s1, { type: 'here', isDeafened: false, number: 1 });
  assert.equal(engine.links.length, 1);
});

test('a member who is taken out loses the link, and this account taken out ends the room', async () => {
  const { room, engine, groups, device, from } = await linked();
  await from(lower, s2, join);
  groups.setMembers('g', [accountOf(lower), accountOf('5')]);
  assert.deepEqual([engine.links[0].isClosed, engine.links[1].isClosed], [true, false]);
  assert.equal(device.rows.length, 1);
  groups.take();
  groups.setMembers('g', [accountOf(lower)]);
  assert.equal(room.state.group, null);
  assert.equal(engine.isOn, false);
  await settle();
  assert.deepEqual(groups.take(), []);
  // The next room opens as after any other.
  await room.join('h');
  assert.equal(room.state.group, 'h');
});

test('a group that goes while its room is being joined ends the join', async () => {
  const groups = new FakeGroups({ g: everyone, h: everyone });
  const { room, engine } = deviceIn(groups, new Clock());
  let allow;
  engine.opening = new Promise((resolve) => (allow = resolve));
  const joining = room.join('g');
  groups.setMembers('h', [accountOf(higher)]);
  assert.equal(room.state.isJoining, true);
  groups.setMembers('g', [accountOf(higher)]);
  assert.equal(room.state.isJoining, false);
  allow();
  await joining;
  assert.deepEqual([room.state.group, engine.isOn, groups.sent], [null, false, []]);
});

test('a link that does not connect in 30 seconds fails, is closed and stays failed', async () => {
  const { clock, device, engine, from, groups } = await joined();
  await from(higher, s1, join);
  await clock.advance(29999);
  assert.deepEqual(states(device), ['connecting']);
  await clock.advance(1);
  assert.deepEqual(states(device), ['failed']);
  assert.equal(engine.last.isClosed, true);
  engine.last.onState('connected');
  assert.deepEqual(states(device), ['failed']);
  // One that never connected calls for no join.
  groups.take();
  await clock.advance(200000);
  assert.deepEqual(groups.take(), []);
});

test('a link closed while its description is made sends none', async () => {
  const { engine, from, groups } = await joined();
  let finish;
  engine.gathering = new Promise((resolve) => (finish = resolve));
  await from(higher, s1, join);
  await from(higher, s1, leave);
  groups.take();
  finish();
  await settle();
  assert.deepEqual(groups.take(), []);
});

test('an offer that cannot be answered fails its link alone', async () => {
  const { device, engine, from } = await linked();
  engine.refusesOffers = true;
  await from(lower, s2, { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'theirs' });
  assert.deepEqual(states(device), ['connected', 'failed']);
});

test('one account gets 8 links at most, and a failed one gives way', async () => {
  const { device, engine, from } = await joined();
  const sessionNumber = (i) => `${i}`.padStart(16, 'e');
  for (let i = 0; i < 9; i++) await from(higher, sessionNumber(i), join);
  assert.equal(engine.links.length, 8);
  await from(higher, sessionNumber(9), { type: 'offer', to: device.me, link: s1, sdp: 'x' });
  assert.equal(engine.links.length, 8);
  await from(lower, s1, join);
  assert.equal(engine.links.length, 9);
  engine.links[2].onState('failed');
  await from(higher, sessionNumber(9), join);
  assert.equal(engine.links.length, 10);
  assert.equal(device.rows.filter((row) => row.account === accountOf(higher)).length, 8);
});

test('outside the room the record shows who joined, for 12 minutes, and until a leave', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone, h: everyone });
  const { room, engine, from } = deviceIn(groups, clock);
  const seen = () => (room.state.seen.g ?? []).map((one) => one.account[0]);
  await from(higher, s1, join, { age: 700 });
  await from(lower, s2, join, { age: 721 });
  assert.deepEqual(seen(), ['9']);
  await clock.advance(30000);
  assert.deepEqual(seen(), []);
  await from(lower, s2, join);
  await from('5', s1, { type: 'here', isDeafened: false, number: 1 });
  assert.deepEqual(seen(), ['1', '5']);
  await from(lower, s2, leave);
  assert.deepEqual(seen(), ['5']);
  groups.setMembers('g', [accountOf(lower)]);
  assert.deepEqual(room.state.seen, {});
  assert.equal(engine.links.length, 0);
});

test('who was on record at the join is shown as connecting until their link is open', async () => {
  const clock = new Clock();
  const third = '3';
  const groups = new FakeGroups({ g: [...everyone, accountOf(third)] });
  const device = deviceIn(groups, clock);
  const { room, from } = device;
  const shown = () => device.rows.map((row) => [row.account[0], row.link]);
  await from(higher, s1, join);
  await from(lower, s2, join);
  await from(third, s1, join);
  await clock.advance(2000);
  await room.join('g');
  assert.deepEqual(shown(), [['9', 'connecting'], ['1', 'connecting'], ['3', 'connecting']]);
  const inRoom = device.states.filter((state) => state.group);
  assert.ok(inRoom.every((state) => state.participants.length === 3 && state.connection === 'connecting'));
  // One that leaves and one the group removed go at once.
  await from(third, s1, leave);
  groups.setMembers('g', [device.account, accountOf(higher)]);
  assert.deepEqual(shown(), [['9', 'connecting']]);
  const offer = { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'theirs' };
  await from(higher, s1, offer);
  device.engine.last.onState('connected');
  assert.deepEqual(shown(), [['9', 'connected']]);
  await clock.advance(20000);
  assert.deepEqual(shown(), [['9', 'connected']]);
});

test('one on record whose link never opens is shown for 10 seconds, or stays on record after a leave', async () => {
  const clock = new Clock();
  const device = deviceIn(new FakeGroups({ g: everyone }), clock);
  const { room, from } = device;
  await from(higher, s1, join);
  await room.join('g');
  await clock.advance(9000);
  assert.equal(room.state.connection, 'connecting');
  await room.leave();
  assert.deepEqual(room.state.seen.g.map((one) => one.account), [accountOf(higher)]);
  await room.join('g');
  await clock.advance(9000);
  assert.equal(device.rows.length, 1);
  await clock.advance(1000);
  assert.deepEqual([device.rows.length, room.state.connection], [0, 'alone']);
});

test('outside the room no more than 8 devices of one account are on record', async () => {
  const { room, from } = deviceIn(new FakeGroups({ g: everyone }), new Clock());
  for (let i = 0; i < 12; i++) await from(higher, sessionOf(i), join);
  await from(lower, s1, join);
  await from(higher, sessionOf(0), join);
  const count = (digit) => room.state.seen.g.filter((one) => one.account === accountOf(digit)).length;
  assert.deepEqual([count(higher), count(lower)], [8, 1]);
});

test('a leave says so, lets the engine go and keeps who was connected on record', async () => {
  const { room, device, engine, groups, from } = await linked();
  await from(lower, s2, join);
  groups.take();
  const { session } = device.me;
  await room.leave();
  assert.deepEqual(groups.take(), [{ type: 'leave', session, sender: device.account }]);
  assert.equal(room.state.group, null);
  assert.deepEqual(room.state.seen.g.map((one) => one.account), [accountOf(higher)]);
  assert.equal(engine.isOn, false);
  // It is a new device with the next join.
  await room.join('g');
  assert.notEqual(device.me.session, session);
});

test('without the microphone nobody joins, and nothing is sent', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone });
  const { room, engine } = deviceIn(groups, clock);
  engine.refuses = true;
  await assert.rejects(room.join('g'), { name: 'NotAllowedError' });
  assert.deepEqual([room.state.group, room.state.isJoining, groups.sent.length], [null, false, 0]);
  assert.equal(engine.isOn, false);
  // Muted from the start, the room needs none.
  await room.choices.setMuted(true);
  await room.join('g');
  assert.equal(room.state.group, 'g');
  assert.equal(engine.starts.at(-1).isMicrophoneClosed, true);
});

test('a join that no relay takes leaves the room', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone });
  groups.takes = false;
  const { room, engine } = deviceIn(groups, clock);
  await assert.rejects(room.join('g'));
  assert.deepEqual([room.state.group, room.state.isJoining, engine.isOn], [null, false, false]);
});

test('the room asked for last is the one joined, and a leave ends a join', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone, h: everyone });
  const { room, engine } = deviceIn(groups, clock);
  let allow;
  engine.opening = new Promise((resolve) => (allow = resolve));
  const first = room.join('g');
  const second = room.join('h');
  allow();
  await Promise.all([first, second]);
  assert.equal(room.state.group, 'h');
  assert.equal(groups.sent.length, 1);

  engine.opening = new Promise((resolve) => (allow = resolve));
  const third = room.join('g');
  assert.deepEqual([room.state.group, room.state.isJoining], [null, true]);
  await room.leave();
  allow();
  await third;
  assert.deepEqual([room.state.group, room.state.isJoining], [null, false]);
  assert.deepEqual(groups.take().map((event) => event.type), ['join', 'leave']);
});

test('a second press of Join changes nothing', async () => {
  const { room, device, engine, groups } = await joined();
  const { session } = device.me;
  await room.join('g');
  assert.equal(device.me.session, session);
  assert.equal(groups.sent.length, 1);
  await room.leave();
  await Promise.all([room.join('g'), room.join('g')]);
  assert.equal(room.state.group, 'g');
  assert.equal(engine.starts.length, 2);
});

test('a device that was paused says its join again, unless every link lives', async () => {
  const { clock, device, groups, engine } = await linked();
  await clock.sleep(61000);
  assert.deepEqual(groups.take(), []);
  engine.last.onState('connecting');
  await clock.advance(5000);
  assert.deepEqual(groups.take().map(({ type, session }) => [type, session]), [['join', device.me.session]]);
  await clock.advance(60000);
  assert.deepEqual(groups.take(), []);
});

test('a join after a pause is tried until it is sent', async () => {
  const { clock, groups } = await joined();
  groups.take();
  groups.takes = false;
  await clock.sleep(61000);
  await clock.advance(10000);
  groups.takes = true;
  await clock.advance(5000);
  assert.deepEqual(groups.take().map(({ type }) => type), ['join']);
});

test('no second join goes out while one after a pause is on its way', async () => {
  const { clock, groups } = await joined();
  groups.take();
  let finish;
  groups.sending = new Promise((resolve) => (finish = resolve));
  await clock.sleep(61000);
  await clock.advance(15000);
  groups.sending = null;
  finish();
  await clock.advance(20000);
  assert.deepEqual(groups.take().map(({ type }) => type), ['join']);
});

test('a second join replaces only a dead link', async () => {
  const { engine, from, groups } = await linked();
  await from(higher, s1, join);
  assert.equal(engine.links.length, 1);
  engine.last.onState('connecting');
  groups.take();
  await from(higher, s1, join);
  assert.deepEqual([engine.links.length, engine.links[0].isClosed], [2, true]);
  assert.deepEqual(groups.take().map(({ type }) => type), ['offer']);
});

test('a link that was connected and fails says the join four times, then is given up', async () => {
  const { clock, device, engine, groups } = await linked();
  groups.take();
  engine.last.onState('failed');
  assert.deepEqual([device.rows[0].link, device.rows[0].isConnectingAgain], ['failed', true]);
  assert.equal(device.room.state.connection, 'connectingAgain');
  const at = [];
  for (let s = 1; s <= 300; s++) {
    await clock.advance(1000);
    if (groups.take().some(({ type }) => type === 'join')) at.push(s);
    if (!device.rows[0].isConnectingAgain) {
      at.push(`given up at ${s}`);
      break;
    }
  }
  assert.equal(at.length, 5);
  assert.equal(at[0], 1);
  // Each of the others is up to 5 seconds late, by the looks.
  [10, 30, 90].forEach((wait, i) => {
    const late = at[i + 1] - at[i] - wait;
    assert.ok(late >= 0 && late <= 5, `${at}`);
  });
  assert.equal(device.room.state.connection, 'incomplete');
});

test('links that fail together cost one join, and one that comes back ends them', async () => {
  const { clock, device, engine, groups, from } = await linked();
  await from(lower, s2, join);
  engine.last.onState('connected');
  groups.take();
  for (const link of engine.links) link.onState('failed');
  await clock.advance(1000);
  assert.deepEqual(groups.take().map(({ type }) => type), ['join']);
  for (const [account, session] of [[higher, s1], [lower, s2]]) {
    await from(account, session, { type: 'offer', to: device.me, link: sessionOf(account), sdp: 'new' });
    engine.last.onState('connected');
  }
  groups.take();
  await clock.advance(200000);
  assert.deepEqual(groups.take(), []);
  assert.equal(device.room.state.connection, 'connected');
});

test('only a link that held for a minute has all its joins again', async () => {
  for (const [holds, wait] of [[60000, 1000], [59000, 10000]]) {
    const { clock, device, engine, groups, from } = await linked();
    engine.last.onState('failed');
    await clock.advance(1000);
    await from(higher, s1, { type: 'offer', to: device.me, link: sessionOf('c'), sdp: 'new' });
    engine.last.onState('connected');
    await clock.advance(holds);
    groups.take();
    engine.last.onState('failed');
    await clock.advance(wait - 1);
    assert.deepEqual(groups.take(), []);
    await clock.advance(5001);
    assert.deepEqual(groups.take().map(({ type }) => type), ['join']);
  }
});

test('without a relay no join is used up', async () => {
  const { clock, device, engine, groups } = await linked();
  groups.take();
  groups.isConnected = false;
  engine.last.onState('failed');
  await clock.advance(300000);
  assert.deepEqual(groups.take(), []);
  assert.equal(device.rows[0].isConnectingAgain, true);
  groups.isConnected = true;
  await clock.advance(5000);
  assert.ok(groups.take().some(({ type }) => type === 'join'));
});

test('nobody is called again after a leave of either', async () => {
  for (const ends of ['theirs', 'own']) {
    const { room, clock, engine, groups, from } = await linked();
    engine.last.onState('failed');
    if (ends === 'theirs') await from(higher, s1, leave);
    else await room.leave();
    groups.take();
    await clock.advance(200000);
    assert.deepEqual(groups.take(), []);
  }
});

test('whoever crashed and is back has one row, whichever is noticed first', async () => {
  for (const isBackFirst of [true, false]) {
    const { clock, device, engine, from } = await linked();
    await clock.advance(2000);
    const back = async () => {
      await from(higher, s2, join);
      engine.links.at(-1).onState('connected');
    };
    if (isBackFirst) await back();
    engine.links[0].onState('failed');
    if (!isBackFirst) await back();
    assert.deepEqual(device.rows.map((row) => row.key.split('/')[1]), [s2]);
  }
});

test('a second device that was there before keeps its row', async () => {
  const { device, engine, from } = await linked();
  await from(higher, s2, join);
  engine.links.at(-1).onState('connected');
  engine.links[0].onState('failed');
  assert.equal(device.rows.length, 2);
});

test('two devices whose link is lost come back as one link', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone });
  const one = deviceIn(groups, clock, { digit: 1 });
  const two = deviceIn(groups, clock, { digit: 9 });
  await one.room.join('g');
  await two.room.join('g');
  await settle();
  const live = (device) => device.engine.links.filter((link) => !link.isClosed);
  assert.deepEqual([live(one).length, live(two).length], [1, 1]);
  for (const device of [one, two]) live(device)[0].onState('connected');
  for (const device of [one, two]) live(device)[0].onState('failed');
  await clock.advance(3000);
  assert.deepEqual([live(one).length, live(two).length], [1, 1]);
  const [a, b] = [live(one)[0], live(two)[0]];
  assert.ok(a.accepted.includes(`answer ${b.number}`) || b.accepted.includes(`answer ${a.number}`));
});

test('who speaks and who is muted is shown, and the own speech while it is heard', async () => {
  const { room, clock, device, engine, choices } = await linked();
  const look = async (newest, loudness, signs = 0) => {
    engine.last.look = { newest, loudness, signs };
    await clock.advance(200);
  };
  await look('a', 45);
  assert.equal(device.rows[0].isSpeaking, true);
  for (const name of ['b', 'c', 'd']) await look(name, 46);
  assert.equal(device.rows[0].isSpeaking, true);
  await look('e', 127);
  assert.equal(device.rows[0].isSpeaking, false);
  for (let i = 0; i < 6; i++) await look('e', 20, i);
  assert.deepEqual([device.rows[0].isMuted, device.rows[0].isSpeaking], [true, false]);
  await look('f', 127);
  assert.equal(device.rows[0].isMuted, false);

  engine.level = 30;
  await clock.advance(200);
  assert.equal(room.state.isSpeaking, true);
  choices.setMuted(true);
  await clock.advance(200);
  assert.equal(room.state.isSpeaking, false);
});

test('a link that does not answer hides nothing of the others', async () => {
  const { clock, device, engine, from } = await linked();
  await from(lower, s2, join);
  engine.last.onState('connected');
  engine.links[0].sound = async () => { throw new Error('closed'); };
  for (const newest of ['a', 'b']) {
    engine.last.look = { newest, loudness: 40, signs: 0 };
    await clock.advance(200);
  }
  assert.deepEqual(device.rows.map((one) => one.isSpeaking), [false, true]);
  engine.last.look = { newest: 'c', loudness: 127, signs: 0 };
  await clock.advance(1000);
  assert.deepEqual(device.rows.map((one) => one.isSpeaking), [false, false]);
});

test('a microphone that comes or goes opens none outside a room', async () => {
  const { room, engine, choices } = deviceIn(new FakeGroups({ g: everyone }), new Clock());
  await room.syncMicrophone();
  choices.change({ microphone: 'usb' });
  assert.equal(engine.microphone, null);
  await room.join('g');
  assert.equal(engine.microphone.microphone, 'usb');
});

test('nothing listens outside a room or to nobody', async () => {
  const { room, clock, engine } = await joined();
  engine.level = 10;
  await clock.advance(1000);
  assert.equal(room.state.isSpeaking, false);
  await room.leave();
  await clock.advance(5000);
  assert.equal(clock.timers.length, 0);
});

test('what a link uses is counted only while someone looks at it', async () => {
  const { room, clock, engine } = await linked();
  let looks = 0;
  const half = (bytes) => ({ at: clock.ms, bytes, headers: 0, codec: null, width: 0, height: 0, pictures: 0 });
  engine.last.counts = async () => {
    looks += 1;
    const both = { sent: half(12 * clock.ms), got: half(0) };
    return { sound: both, camera: { sent: half(0), got: half(0) } };
  };
  await clock.advance(3000);
  assert.deepEqual([looks, room.state.figures], [0, []]);
  room.followFigures(true);
  await settle();
  // One look is no rate yet.
  assert.deepEqual(room.state.figures, [{ key: room.state.participants[0].key, account: accountOf(higher) }]);
  await clock.advance(2000);
  const [{ sound, camera }] = room.state.figures;
  assert.deepEqual([looks, sound.sent.payload, sound.got, camera.sent], [3, 96000, null, null]);
  // A link whose counting fails is left out, and the others are not.
  engine.last.counts = async () => {
    looks += 1;
    throw new Error('closed');
  };
  await clock.advance(1000);
  assert.deepEqual(room.state.figures, []);
  room.followFigures(false);
  await clock.advance(5000);
  assert.equal(looks, 4);
});

test('the choices reach the engine, before a join and in the room', async () => {
  const choices = new Choices();
  choices.setVolume(accountOf(higher), 150);
  const { engine } = await linked({ choices });
  assert.equal(engine.last.volume, 150);
  choices.setVolume(accountOf(higher), 20);
  choices.change({ microphone: 'usb', suppressesNoise: false });
  await settle();
  assert.equal(engine.last.volume, 20);
  assert.deepEqual(engine.microphone, { isMicrophoneClosed: false, microphone: 'usb', suppressesNoise: false });
  choices.setDeafened(true);
  await settle();
  assert.deepEqual([engine.last.isPlaying, engine.microphone.isMicrophoneClosed], [false, true]);
  choices.setMuted(false);
  await settle();
  assert.deepEqual([engine.last.isPlaying, engine.microphone.isMicrophoneClosed], [true, false]);
});

test('whoever joins deafened hears nobody and says so to each who comes', async () => {
  const choices = new Choices({ isDeafened: true });
  const { clock, engine, groups } = await linked({ choices });
  assert.deepEqual([engine.last.isPlaying, engine.microphone.isMicrophoneClosed], [false, true]);
  await clock.advance(1000);
  const here = groups.take().filter(({ type }) => type === 'here');
  assert.deepEqual(here.map(({ isDeafened, number }) => [isDeafened, number]), [[true, 1]]);
});

test('an unmute the browser refuses leaves the person muted and says why', async () => {
  const choices = new Choices({ isMuted: true });
  const { room, engine } = await joined({ choices });
  engine.refuses = true;
  let told = null;
  room.onMicrophoneLost = (error) => (told = error.name);
  choices.setMuted(false);
  await settle();
  await settle();
  assert.deepEqual([choices.state.isMuted, told, room.state.group], [true, 'NotAllowedError', 'g']);
});

test('quick switches of the hearing are told once, a second later', async () => {
  const { clock, choices, groups } = await joined();
  groups.take();
  for (const isDeafened of [true, false, true]) choices.setDeafened(isDeafened);
  await clock.advance(999);
  assert.deepEqual(groups.take(), []);
  await clock.advance(1);
  assert.deepEqual(groups.take().map((one) => [one.type, one.isDeafened, one.number]), [['here', true, 1]]);
  await clock.advance(200000);
  assert.deepEqual(groups.take(), []);
});

test('a switch while the last one is still being told is told after it', async () => {
  const { clock, choices, groups } = await joined();
  groups.take();
  let finish;
  groups.sending = new Promise((resolve) => (finish = resolve));
  choices.setDeafened(true);
  await clock.advance(1000);
  choices.setDeafened(false);
  await clock.advance(1000);
  assert.deepEqual(groups.take(), []);
  groups.sending = null;
  finish();
  await clock.advance(0);
  assert.deepEqual(groups.take().map((one) => [one.isDeafened, one.number]), [[true, 1], [false, 2]]);
});

test('what could not be told is tried again every 5 seconds', async () => {
  const { clock, choices, groups } = await joined();
  groups.take();
  groups.isConnected = false;
  choices.setDeafened(true);
  await clock.advance(20000);
  assert.deepEqual(groups.take(), []);
  groups.isConnected = true;
  await clock.advance(5000);
  assert.deepEqual(groups.take().map((one) => [one.type, one.isDeafened]), [['here', true]]);
});

test('a quiet device says every five minutes that it is there', async () => {
  const { clock, groups } = await joined();
  groups.take();
  await clock.advance(299000);
  assert.deepEqual(groups.take(), []);
  await clock.advance(6000);
  assert.deepEqual(groups.take().map((one) => [one.type, one.isDeafened]), [['here', false]]);
  await clock.advance(306000);
  assert.equal(groups.take().length, 1);
});

test('whoever says they are deafened is shown so, by the newest of what they say', async () => {
  const { device, from } = await linked();
  const say = (isDeafened, number) => from(higher, s1, { type: 'here', isDeafened, number });
  await say(true, 2);
  assert.equal(device.rows[0].isDeafened, true);
  await say(false, 1);
  assert.equal(device.rows[0].isDeafened, true);
  await say(false, 3);
  assert.equal(device.rows[0].isDeafened, false);
});

test('a sound says who comes and who goes, this person too', async () => {
  const { clock, engine, from, room } = await joined();
  const played = () => engine.played.splice(0);
  assert.deepEqual(played(), ['came']);
  await from(higher, s1, join);
  engine.last.onState('connected');
  assert.deepEqual(played(), ['came']);
  await clock.advance(2000);
  await from(higher, s1, leave);
  assert.deepEqual(played(), ['went']);
  // A change of rooms is one coming, and only a leave is a going.
  await room.join('h');
  assert.deepEqual(played(), ['came']);
  await room.leave();
  assert.deepEqual(played(), ['went']);
  await room.leave();
  assert.deepEqual(played(), []);
  await room.join('g');
  await room.leave({ isHeard: false });
  assert.deepEqual(played(), ['came']);
});

test('no sound for a join that fails at the microphone', async () => {
  const groups = new FakeGroups({ g: everyone });
  const { room, engine } = deviceIn(groups, new Clock());
  engine.start = async () => {
    throw new DOMException('no', 'NotAllowedError');
  };
  await assert.rejects(room.join('g'));
  assert.deepEqual(engine.played, []);
});

test('no sound for who was there, while deafened or switched off', async () => {
  const clock = new Clock();
  const groups = new FakeGroups({ g: everyone });
  const { room, engine, from, choices } = deviceIn(groups, clock);
  await from(higher, s1, join);
  await room.join('g');
  await from(higher, s1, join);
  engine.last.onState('connected');
  assert.deepEqual(engine.played.splice(0), ['came']);
  await room.leave();
  engine.played = [];
  const silent = [{ isDeafened: true }, { isDeafened: false, hasChimes: false }];
  for (const [i, change] of silent.entries()) {
    choices.change(change);
    await room.join('g');
    await from(lower, sessionOf(i), join);
    engine.last.onState('connected');
    await clock.advance(2000);
    await from(lower, sessionOf(i), leave);
    await room.leave();
  }
  assert.deepEqual(engine.played, []);
});

test('the call says how it is by the first that is true of anyone', () => {
  const row = (link, isConnectingAgain = false) => ({ link, isConnectingAgain });
  assert.equal(connectionOf([]), 'alone');
  assert.equal(connectionOf([row('connected')]), 'connected');
  assert.equal(connectionOf([row('connected'), row('failed')]), 'incomplete');
  assert.equal(connectionOf([row('failed'), row('connecting')]), 'connecting');
  assert.equal(connectionOf([row('connecting'), row('failed', true)]), 'connectingAgain');
});

test('a log names no whole account and nothing of a description', async () => {
  const { device } = await linked();
  const text = device.lines.join('\n');
  assert.match(text, /got 4810 from 99999999\//);
  assert.ok(!text.includes(accountOf(higher)) && !text.includes('theirs'));
});

test('a friend\'s camera shows from its first picture until none came for 3 seconds', async () => {
  const { room, clock, device, engine, link } = await linked();
  assert.deepEqual([device.rows[0].face, device.rows[0].showsCameras], [null, true]);
  engine.last.pictures = 1;
  await clock.advance(500);
  assert.equal(device.rows[0].face, link);
  assert.equal(room.faceOf(device.rows[0].key), 'face 0');
  for (const pictures of [30, 31]) {
    engine.last.pictures = pictures;
    await clock.advance(2500);
    assert.equal(device.rows[0].face, link);
  }
  await clock.advance(1000);
  assert.equal(device.rows[0].face, null);
  engine.last.pictures = 32;
  await clock.advance(500);
  assert.equal(device.rows[0].face, link);
  engine.last.onState('failed');
  assert.deepEqual([device.rows[0].face, device.rows[0].showsCameras], [null, null]);
});

test('the own camera is off at a join, goes on with one press, and ends with the room', async () => {
  const { room, engine } = await joined();
  assert.deepEqual([room.state.camera, engine.camera, room.faceOf()], ['off', 'closed', null]);
  await room.openCamera();
  assert.deepEqual([room.state.camera, engine.camera, room.faceOf()], ['on', 'sent', 'own face 1']);
  await room.leave();
  assert.deepEqual([room.state.camera, engine.camera, room.faceOf()], ['off', 'closed', null]);
  await room.openCamera();
  assert.equal(engine.camera, 'closed');
  await room.join('h');
  assert.deepEqual([room.state.camera, engine.camera], ['off', 'closed']);
});

test('another camera takes the place of one that is on, and stays on', async () => {
  const { room, engine, choices } = await joined();
  choices.change({ camera: 'desk' });
  await settle();
  assert.deepEqual(engine.asked, []);
  await room.openCamera();
  choices.change({ camera: 'phone' });
  await settle();
  assert.deepEqual([engine.asked, room.state.camera, engine.camera], [['desk', 'phone'], 'on', 'sent']);
  assert.equal(room.faceOf(), 'own face 2');
});

test('a camera that is refused, closed meanwhile or unplugged is off', async () => {
  const { room, engine } = await joined();
  const lost = [];
  room.onCameraLost = (error) => lost.push(error);
  engine.refusesCamera = true;
  await assert.rejects(room.openCamera(), { name: 'NotAllowedError' });
  assert.deepEqual([room.state.camera, engine.camera], ['off', 'closed']);
  engine.refusesCamera = false;
  let open;
  engine.cameraOpening = new Promise((resolve) => (open = resolve));
  const opening = room.openCamera();
  assert.equal(room.state.camera, 'opening');
  room.closeCamera();
  open();
  await opening;
  assert.deepEqual([room.state.camera, room.faceOf()], ['off', null]);
  await room.openCamera();
  engine.onCameraEnded();
  assert.deepEqual([room.state.camera, engine.camera, lost], ['off', 'closed', [null]]);
});

test('sound the browser holds back is told while the person hears the others', async () => {
  const { room, engine, clock, choices } = await joined();
  assert.equal(room.state.isSoundHeld, false);
  engine.holds = true;
  await clock.advance(200);
  assert.equal(room.state.isSoundHeld, true);
  choices.switchDeafen();
  assert.equal(room.state.isSoundHeld, false);
  choices.switchDeafen();
  engine.wake();
  await clock.advance(200);
  assert.equal(room.state.isSoundHeld, false);
});
