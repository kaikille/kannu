// A guest's side of a guest room's rules against a fake engine and a relay in memory, as
// guest_room_call_tests.cpp has them on Linux. The guest under test has the key made from 2; the
// other devices are played by the test. Of their keys the one made from 1 ranks lowest, then 2,
// then 3.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import * as signals from '../signal.js';
import { elsewhereRoom, guestNow, hostProof, numberedKey } from './rooms.mjs';
import { MAX_NEW_LINKS } from '../room.js';
import { end, eventually, FakeRelay, keyOf, makeGuest, mute, Other, remove, settle } from './fakes.mjs';

const nowMs = guestNow * 1000;

test('the keys rank as the tests assume', () => {
  assert.ok(keyOf(1) < keyOf(2) && keyOf(2) < keyOf(3));
});

test('the guest offers to a device that joins, with its own name', async () => {
  const guest = await makeGuest();
  assert.equal(guest.room.state.phase, 'in');
  assert.deepEqual(await guest.sent(), [signals.join('Guest')]);
  const host = new Other(3, guest.relay, { host: true });
  await host.say(signals.join('Host'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  assert.deepEqual((await guest.sentOf('offer'))[0], signals.offer(host.id, '00000000000000a0', 'offer 0', 'Guest'));
  assert.deepEqual(guest.room.state.devices, [
    { key: host.id, name: 'Host', isHost: true, state: 'connecting', isSilenced: false },
  ]);
});

test('the guest answers an offer and takes the name it carries', async () => {
  const guest = await makeGuest();
  const host = new Other(3, guest.relay, { host: true });
  await host.say(signals.offer(guest.id, 'ff00000000000001', 'v=host', 'Host'));
  assert.ok(await eventually(async () => (await guest.sentOf('answer')).length === 1));
  assert.deepEqual((await guest.sentOf('answer'))[0], signals.answer(host.id, 'ff00000000000001', 'answer 0', 'Guest'));
  assert.equal(guest.link(0).offered, 'v=host');
  assert.equal(guest.device(host.id).name, 'Host');
  // An offer without a name, from an app built before 2026-12-23, keeps the one taken.
  await host.say(signals.offer(guest.id, 'ff00000000000001', 'v=host', ''));
  await settle();
  assert.equal(guest.device(host.id).name, 'Host');
  assert.equal(guest.engine.links.length, 1);
});

test('the guest takes the name an answer carries', async () => {
  // It heard no join of the host's, so it offers first and gets no offer back.
  const guest = await makeGuest();
  const host = new Other(3, guest.relay, { host: true });
  await host.say(mute(keyOf(5), true, nowMs));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  const { link } = (await guest.sentOf('offer'))[0];
  // An answer without a name, from an app built before 2026-12-23, still links.
  await host.say(signals.answer(guest.id, link, 'v=host'));
  assert.ok(await eventually(() => guest.link(0).accepted.length === 1));
  assert.equal(guest.device(host.id).name, null);

  // The newest name stands, also from an answer to another device.
  await host.say(signals.answer(guest.id, link, 'v=again', 'Host'));
  assert.ok(await eventually(() => guest.device(host.id).name === 'Host'));
  await host.say(signals.answer(keyOf(1), 'ff00000000000001', 'v=elsewhere', 'Renamed'));
  assert.ok(await eventually(() => guest.device(host.id).name === 'Renamed'));
  await host.say(signals.answer(keyOf(1), 'ff00000000000001', 'v=elsewhere', ''));
  await settle();
  assert.equal(guest.device(host.id).name, 'Renamed');
  assert.deepEqual(guest.link(0).accepted, ['v=host']);
  assert.equal(guest.engine.links.length, 1);
});

test('when both offer the offer of the lower key stands', async () => {
  const guest = await makeGuest();
  const higher = new Other(3, guest.relay, { host: true });
  await higher.say(signals.join('Higher'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  await higher.say(signals.offer(guest.id, 'ff00000000000003', 'v=higher', 'Higher'));
  await settle();
  // The guest's key is lower, so its offer stands and it answers nothing.
  assert.deepEqual(await guest.sentOf('answer'), []);
  assert.equal(guest.link(0).isClosed, false);

  const lower = new Other(1, guest.relay, { host: true });
  await lower.say(signals.join('Lower'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 2));
  await lower.say(signals.offer(guest.id, 'ff00000000000001', 'v=lower', 'Lower'));
  assert.ok(await eventually(async () => (await guest.sentOf('answer')).length === 1));
  assert.deepEqual((await guest.sentOf('answer'))[0], signals.answer(lower.id, 'ff00000000000001', 'answer 2', 'Guest'));
  assert.equal(guest.link(1).isClosed, true);
});

test('an older offer that comes after the answer replaces no link that lives', async () => {
  // The other gave its offer up and answered, and a relay hands over the answer first.
  const guest = await makeGuest();
  const higher = new Other(3, guest.relay, { host: true });
  await higher.say(signals.join('Higher'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  const [offer] = await guest.sentOf('offer');
  await higher.say(signals.answer(guest.id, offer.link, 'v=answer'));
  assert.ok(await eventually(() => guest.link(0).accepted.length === 1));
  await higher.say(signals.offer(guest.id, 'ff00000000000003', 'v=given up', 'Higher'));
  await settle();
  assert.deepEqual(await guest.sentOf('answer'), []);
  assert.equal(guest.link(0).isClosed, false);

  // Once the link lost its packets, an offer is for a new one.
  guest.link(0).onState('connected');
  guest.link(0).onState('connecting');
  await higher.say(signals.offer(guest.id, 'ff00000000000004', 'v=again', 'Higher'));
  assert.ok(await eventually(async () => (await guest.sentOf('answer')).length === 1));
  assert.equal(guest.link(0).isClosed, true);
});

test('an offer sent after the answer replaces a link that still reads as connected', async () => {
  // The guest's computer slept, and the other lost its end of the link meanwhile.
  const guest = await makeGuest();
  const higher = new Other(3, guest.relay, { host: true });
  await higher.say(signals.join('Higher'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  const [offer] = await guest.sentOf('offer');
  await higher.say(signals.answer(guest.id, offer.link, 'v=answer'));
  assert.ok(await eventually(() => guest.link(0).accepted.length === 1));
  guest.link(0).onState('connected');
  guest.clock.sleep(70000);
  await higher.say(signals.offer(guest.id, 'ff00000000000003', 'v=anew', 'Higher'), guestNow + 70);
  assert.ok(await eventually(async () => (await guest.sentOf('answer')).length === 1));
  assert.equal(guest.link(1).offered, 'v=anew');
  assert.equal(guest.link(0).isClosed, true);
});

test('an answer is taken only for its own unanswered offer', async () => {
  const guest = await makeGuest();
  const host = new Other(3, guest.relay, { host: true });
  await host.say(signals.join('Host'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  await host.say(signals.answer(guest.id, 'ff00000000000009', 'v=wrong'));
  await host.say(signals.answer(keyOf(1), '00000000000000a0', 'v=elsewhere'));
  await host.say(signals.answer(guest.id, '00000000000000a0', 'v=first'));
  await host.say(signals.answer(guest.id, '00000000000000a0', 'v=second'));
  await settle();
  assert.deepEqual(guest.link(0).accepted, ['v=first']);
});

test('a host is the device that proves it', async () => {
  const guest = await makeGuest();
  const host = new Other(3, guest.relay, { host: true });
  const other = signals.makeDeviceKey();
  const forger = new Other(1, guest.relay, { host: true, proof: await hostProof(keyOf(1), other) });
  const guestDevice = new Other(4, guest.relay);
  await host.say(signals.join('Host'));
  await forger.say(signals.join('Forger'));
  await guestDevice.say(signals.join('Other guest'));
  assert.ok(await eventually(() => guest.room.state.devices.length === 3));
  assert.deepEqual(
    guest.room.state.devices.map((device) => [device.name, device.isHost]),
    [['Forger', false], ['Host', true], ['Other guest', false]],
  );
});

test('a host puts a guest out and nobody else does', async () => {
  const guest = await makeGuest();
  const host = new Other(1, guest.relay, { host: true });
  const secondHost = new Other(5, guest.relay, { host: true });
  const other = new Other(3, guest.relay);
  await host.say(signals.join('Host'));
  await secondHost.say(signals.join('Second host'));
  await other.say(signals.join('Other'));
  assert.ok(await eventually(() => guest.room.state.devices.length === 3));
  await other.say(remove(guest.id));
  await host.say(remove(secondHost.id));
  await settle();
  assert.equal(guest.room.state.phase, 'in');
  assert.equal(guest.room.state.devices.length, 3);

  await host.say(remove(other.id));
  assert.ok(await eventually(() => guest.room.state.devices.length === 2));
  const otherLink = guest.engine.links.find((link) => link.isClosed);
  assert.ok(otherLink);
  // The removed device's events are ignored from then on.
  await other.say(signals.join('Other'));
  await settle();
  assert.equal(guest.device(other.id), undefined);

  await host.say(remove(guest.id));
  assert.ok(await eventually(() => guest.room.state.phase === 'out'));
  assert.equal(guest.room.state.ending, 'removed');
  assert.equal(guest.engine.stops, 1);
  await settle();
  assert.deepEqual(await guest.sentOf('leave'), []);
});

test('a host silences a guest and nobody else does, and the newest decision stands', async () => {
  const guest = await makeGuest();
  const host = new Other(1, guest.relay, { host: true });
  const other = new Other(3, guest.relay);
  await host.say(signals.join('Host'));
  await other.say(signals.join('Other'));
  assert.ok(await eventually(() => guest.room.state.devices.length === 2));
  const otherLink = () => guest.room.links.get(other.id).adapter;
  assert.equal(otherLink().isPlaying, true);

  await other.say(mute(guest.id, true, nowMs));
  await other.say(mute(other.id, true, nowMs));
  await host.say(mute(host.id, true, nowMs));
  await settle();
  assert.equal(guest.room.state.isSilenced, false);
  assert.equal(guest.device(host.id).isSilenced, false);
  assert.equal(otherLink().isPlaying, true);

  await host.say(mute(other.id, true, nowMs + 10));
  assert.ok(await eventually(() => guest.device(other.id).isSilenced));
  assert.equal(otherLink().isPlaying, false);
  // An older lift arrives late and is ignored; a lift at the same moment loses to the silence.
  await host.say(mute(other.id, false, nowMs + 5));
  await host.say(mute(other.id, false, nowMs + 10));
  await settle();
  assert.equal(guest.device(other.id).isSilenced, true);
  await host.say(mute(other.id, false, nowMs + 11));
  assert.ok(await eventually(() => !guest.device(other.id).isSilenced));
  assert.equal(otherLink().isPlaying, true);

  await host.say(mute(guest.id, true, nowMs));
  assert.ok(await eventually(() => guest.room.state.isSilenced));
  await host.say(mute(guest.id, false, nowMs + 1));
  assert.ok(await eventually(() => !guest.room.state.isSilenced));
});

test('a decision ends when its device proves to be a host', async () => {
  const guest = await makeGuest();
  const host = new Other(1, guest.relay, { host: true });
  const second = new Other(3, guest.relay);
  await second.say(signals.join('Second'));
  assert.ok(await eventually(() => guest.engine.links.length === 1));
  await host.say(mute(second.id, true, nowMs));
  assert.ok(await eventually(() => guest.device(second.id).isSilenced));
  assert.equal(guest.link(0).isPlaying, false);
  assert.equal(guest.device(second.id).isHost, false);

  second.proof = await hostProof(second.id);
  await second.say(signals.answer(host.id, 'ff00000000000001', 'v=elsewhere', 'Second'));
  assert.ok(await eventually(() => guest.device(second.id).isHost));
  assert.equal(guest.device(second.id).isSilenced, false);
  assert.equal(guest.link(0).isPlaying, true);
});

test('a host ends the room and nobody else does', async () => {
  const guest = await makeGuest();
  const host = new Other(1, guest.relay, { host: true });
  const other = new Other(3, guest.relay);
  await other.say(end());
  await settle();
  assert.equal(guest.room.state.phase, 'in');
  await host.say(end());
  assert.ok(await eventually(() => guest.room.state.phase === 'out'));
  assert.equal(guest.room.state.ending, 'ended');
  await settle();
  assert.deepEqual(await guest.sentOf('leave'), []);
});

test('a guest leaves when no host is connected for 30 seconds, counted from the loss', async () => {
  const guest = await makeGuest();
  guest.clock.advance(29999);
  assert.equal(guest.room.state.phase, 'in');
  guest.clock.advance(1);
  assert.equal(guest.room.state.phase, 'out');
  assert.equal(guest.room.state.ending, 'over');
  assert.ok(await eventually(async () => (await guest.sentOf('leave')).length === 1));

  const again = await makeGuest();
  const host = new Other(3, again.relay, { host: true });
  await host.say(signals.join('Host'));
  assert.ok(await eventually(() => again.engine.links.length === 1));
  again.clock.advance(20000);
  again.link(0).onState('connected');
  again.clock.advance(60000);
  assert.equal(again.room.state.phase, 'in');
  again.link(0).onState('connecting');
  again.clock.advance(29999);
  assert.equal(again.room.state.phase, 'in');
  again.clock.advance(1);
  assert.equal(again.room.state.ending, 'over');
});

test('the guest keeps links to eight others, a failed one not counted', async () => {
  const guest = await makeGuest();
  for (let number = 3; number < 12; number++) await new Other(number, guest.relay).say(signals.join(`Guest ${number}`));
  await settle();
  assert.equal(guest.room.state.devices.length, 8);
  guest.link(0).onState('failed');
  await new Other(12, guest.relay).say(signals.join('Guest 12'));
  assert.ok(await eventually(() => guest.room.state.devices.length === 9));
  assert.equal(guest.room.state.devices.filter((device) => device.state === 'failed').length, 1);
});

test('a device that comes back to a full room keeps its row', async () => {
  const guest = await makeGuest();
  const { engine, relay } = guest;
  const paused = new Other(3, relay);
  await paused.say(signals.join('Guest'));
  assert.ok(await eventually(() => engine.links.length === 1));
  guest.link(0).onState('failed');
  const others = [];
  for (let number = 10; number < 18; number++) others.push(new Other(number, relay));
  for (const other of others) await other.say(signals.join('Other'));
  assert.ok(await eventually(() => engine.links.length === 9));

  const row = () => [guest.device(paused.id)?.state, guest.device(paused.id)?.name];
  await paused.say(signals.join('Back'));
  await settle();
  assert.deepEqual(row(), ['failed', 'Back']);
  await paused.say(signals.offer(guest.id, '00000000000000f1', 'one too many', 'Back'));
  await settle();
  assert.deepEqual(row(), ['failed', 'Back']);
  assert.equal(engine.links.length, 9);

  // One of the eight gets its new link in its own place.
  guest.link(1).onState('connected');
  guest.link(1).onState('connecting');
  await others[0].say(signals.join('Other'));
  assert.ok(await eventually(() => engine.links.length === 10));
  assert.deepEqual(row(), ['failed', 'Back']);

  await others[0].say(signals.leave());
  for (let i = 0; i < 2; i++) await paused.say(signals.join('Back'));
  assert.ok(await eventually(() => engine.links.length === 11));
  await settle();
  assert.equal(engine.links.length, 11);
  assert.deepEqual(row(), ['connecting', 'Back']);
});

test('one device gets at most eight new links in the time a link has to connect', async () => {
  const guest = await makeGuest();
  await new Other(3, guest.relay, { host: true }).say(signals.join('Host'));
  assert.ok(await eventually(() => guest.engine.links.length === 1));
  guest.link(0).onState('connected');
  const greedy = new Other(1, guest.relay);
  const offer = (number) => signals.offer(guest.id, number.toString(16).padStart(16, '0'), 'v=greedy', 'Greedy');
  for (let number = 1; number <= 40; number++) await greedy.say(offer(number));
  await settle();
  assert.equal(guest.engine.links.length, 1 + MAX_NEW_LINKS);
  // The newest it took stands, and another device is not held back.
  assert.equal(guest.link(MAX_NEW_LINKS).isClosed, false);
  assert.equal(guest.device(greedy.id).state, 'connecting');
  await new Other(4, guest.relay).say(signals.join('Other'));
  assert.ok(await eventually(() => guest.engine.links.length === MAX_NEW_LINKS + 2));

  guest.clock.advance(30000);
  await greedy.say(offer(41), guestNow + 30);
  assert.ok(await eventually(() => guest.engine.links.length === MAX_NEW_LINKS + 3));
});

test('each new link counts for thirty seconds from its own start', async () => {
  const guest = await makeGuest();
  await new Other(3, guest.relay, { host: true }).say(signals.join('Host'));
  assert.ok(await eventually(() => guest.engine.links.length === 1));
  guest.link(0).onState('connected');
  const greedy = new Other(1, guest.relay);
  // The time in seconds, how many offers come then, and how many links there are of all of them.
  let number = 0;
  for (const [at, offers, links] of [
    [0, 5, 5],
    [20, 5, 8],
    [29, 1, 8],
    // The first five count no more, the three of the 20th second do.
    [30, 9, 13],
    [49, 1, 13],
    [50, 9, 16],
  ]) {
    guest.clock.advance((guestNow + at) * 1000 - guest.clock.now);
    for (let i = 0; i < offers; i++)
      await greedy.say(
        signals.offer(guest.id, (++number).toString(16).padStart(16, '0'), 'v=greedy', 'Greedy'),
        guestNow + at,
      );
    await settle();
    assert.equal(guest.engine.links.length - 1, links, `at ${at} s`);
  }
});

test('a name that shows nothing counts as none', async () => {
  const guest = await makeGuest();
  const blank = new Other(3, guest.relay);
  await blank.say(signals.join(' \n\u200b'));
  assert.ok(await eventually(() => guest.room.state.devices.length === 1));
  assert.equal(guest.device(blank.id).name, null);
  await blank.say(signals.join('Tall\n\n\nname'));
  assert.ok(await eventually(() => guest.device(blank.id).name === 'Tall name'));
  // It takes no known name away, from a join either.
  await blank.say(signals.join('\n'));
  await settle();
  assert.equal(guest.device(blank.id).name, 'Tall name');

  // What the guest typed goes out the same way.
  guest.room.leave();
  await guest.room.join(guest.visited, ' My\nname ');
  assert.equal((await guest.sentOf('join')).at(-1).name, 'My name');
});

test('events beyond sixty seconds start nothing, and a leave counts at any age', async () => {
  const guest = await makeGuest();
  const late = new Other(3, guest.relay, { host: true });
  await late.say(signals.join('Late'), guestNow - 61);
  await late.say(signals.offer(guest.id, 'ff00000000000001', 'v=late', 'Late'), guestNow + 61);
  // The furthest times an event can carry.
  await late.say(signals.join('Late'), Number.MAX_SAFE_INTEGER);
  await late.say(signals.join('Late'), Number.MIN_SAFE_INTEGER);
  await settle();
  assert.deepEqual(guest.room.state.devices, []);
  const host = new Other(1, guest.relay, { host: true });
  await host.say(signals.join('Host'), guestNow - 60);
  assert.ok(await eventually(() => guest.room.state.devices.length === 1));
  await host.say(signals.leave(), guestNow - 3600);
  assert.ok(await eventually(() => guest.room.state.devices.length === 0));
  // A device that left is dropped, and its late join ignored.
  await host.say(signals.join('Host'));
  await settle();
  assert.deepEqual(guest.room.state.devices, []);
});

test('any fresh event shows its sender is in the room', async () => {
  const guest = await makeGuest();
  const other = new Other(3, guest.relay);
  await other.say(signals.answer(keyOf(1), 'ff00000000000001', 'v=elsewhere'));
  assert.ok(await eventually(async () => (await guest.sentOf('offer')).length === 1));
  assert.equal(guest.device(other.id).name, null);
});

test('what does not decrypt or parse is ignored', async () => {
  const guest = await makeGuest();
  const key = numberedKey(3);
  guest.relay.carry(await signals.seal(signals.join('Elsewhere'), await elsewhereRoom(), key, guestNow));
  guest.relay.carry(await signals.sealText('{"t":"join","v":1}', guest.visited, key, guestNow));
  await settle();
  assert.deepEqual(guest.room.state.devices, []);
});

test('a link that does not connect in time fails', async () => {
  const guest = await makeGuest();
  await new Other(3, guest.relay, { host: true }).say(signals.join('Slow'));
  await new Other(4, guest.relay, { host: true }).say(signals.join('Quick'));
  assert.ok(await eventually(() => guest.engine.links.length === 2));
  guest.link(1).onState('connected');
  guest.clock.advance(30000);
  assert.deepEqual(
    guest.room.state.devices.map((device) => [device.name, device.state]),
    [['Quick', 'connected'], ['Slow', 'failed']],
  );
  assert.equal(guest.link(0).isClosed, true);
  assert.equal(guest.link(1).isClosed, false);
});

test('nobody joins without a relay or the microphone', async () => {
  const relay = new FakeRelay();
  relay.takes = false;
  const guest = await makeGuest({ relay, join: false });
  await assert.rejects(guest.room.join(guest.visited, 'Guest'));
  assert.equal(guest.room.state.phase, 'out');
  assert.equal(guest.engine.stops, 1);

  const silent = await makeGuest({ join: false });
  silent.engine.refuses = true;
  await assert.rejects(silent.room.join(silent.visited, 'Guest'), { name: 'NotAllowedError' });
  assert.equal(silent.room.state.phase, 'out');
  assert.deepEqual(silent.relay.events, []);
});

test('a page with no link says its join again after a pause', async () => {
  const guest = await makeGuest();
  guest.clock.sleep(61000);
  guest.clock.advance(5000);
  await settle();
  assert.equal((await guest.sentOf('join')).length, 2);
});

test('a page that was paused says its join again', async () => {
  const guest = await makeGuest();
  const { clock, engine, relay } = guest;
  const joins = async () => (await guest.sentOf('join')).length;
  // The host's link keeps the guest in the room, and lives through the first pause.
  const host = new Other(3, relay, { host: true });
  await host.say(signals.join('Host'));
  assert.ok(await eventually(() => engine.links.length === 1));
  guest.link(0).onState('connected');
  // Seconds until the next look, and until it is seen.
  const pass = async (seconds) => {
    clock.advance(seconds * 1000);
    await settle();
  };
  await pass(5);
  await pass(66);
  assert.equal(await joins(), 1);

  // The browser notices after a while that the link died, and then the join goes out once.
  await new Other(4, relay).say(signals.join('Guest'), Math.floor(clock.now / 1000));
  assert.ok(await eventually(() => engine.links.length === 2));
  guest.link(1).onState('connected');
  guest.link(0).onState('connecting');
  relay.takes = false;
  await pass(5);
  assert.equal(await joins(), 1);
  relay.takes = true;
  await pass(5);
  assert.deepEqual(await guest.sentOf('join'), [signals.join('Guest'), signals.join('Guest')]);
  for (let i = 0; i < 3; i++) await pass(5);
  assert.equal(await joins(), 2);
  assert.equal(guest.room.state.phase, 'in');

  // A link that dies long after a pause is no reason, nor is anything once the page has left.
  guest.link(0).onState('connected');
  await pass(66);
  for (let i = 0; i < 13; i++) await pass(5);
  guest.link(1).onState('failed');
  await pass(5);
  assert.equal(await joins(), 2);
  guest.room.leave();
  await pass(66);
  assert.equal(await joins(), 2);
});

test('timers that run once a minute are no pause', async () => {
  const guest = await makeGuest();
  const { clock, engine, relay } = guest;
  await new Other(3, relay, { host: true }).say(signals.join('Host'));
  await new Other(4, relay).say(signals.join('Guest'));
  assert.ok(await eventually(() => engine.links.length === 2));
  guest.link(0).onState('connected');
  guest.link(1).onState('failed');
  for (let i = 0; i < 4; i++) {
    clock.advance(61000);
    await settle();
  }
  assert.equal(guest.room.state.phase, 'in');
  assert.equal((await guest.sentOf('join')).length, 1);
});

test('a second join replaces only a dead link', async () => {
  const guest = await makeGuest();
  const { engine, relay } = guest;
  await new Other(3, relay, { host: true }).say(signals.join('Host'));
  assert.ok(await eventually(() => engine.links.length === 1));
  guest.link(0).onState('connected');
  const other = new Other(4, relay);
  const links = () => engine.links.length - 1;
  await other.say(signals.join('Other'));
  assert.ok(await eventually(() => links() === 1));
  await other.say(signals.join('Other'), guestNow + 1);
  guest.link(1).onState('connected');
  await other.say(signals.join('Other'), guestNow + 2);
  await settle();
  assert.equal(links(), 1);

  guest.link(1).onState('failed');
  await other.say(signals.answer(keyOf(5), '00000000000000f1', 'for another', 'Other'));
  await other.say(signals.join('Other'), guestNow - 61);
  await settle();
  assert.equal(links(), 1);
  await other.say(signals.join('Other'), guestNow + 3);
  assert.ok(await eventually(() => links() === 2));
  assert.deepEqual([guest.device(other.id).state, guest.device(other.id).name], ['connecting', 'Other']);

  // Nor does one that lost its packets count, before the browser gives it up.
  guest.link(2).onState('connected');
  guest.link(2).onState('connecting');
  await other.say(signals.join('Other'), guestNow + 4);
  assert.ok(await eventually(() => links() === 3));
  assert.ok(guest.link(2).isClosed);

  // A device that lets its links die gets no more of them than one that offers.
  for (let i = 3; i < 12; i++) {
    engine.links.at(-1).onState('failed');
    await other.say(signals.join('Other'), guestNow + 2 + i);
    await settle();
    assert.equal(links(), Math.min(i + 1, 8));
  }
  assert.equal(guest.device(other.id).state, 'failed');
});

test('a join left while the microphone opens is undone', async () => {
  const guest = await makeGuest({ join: false });
  const { engine, room, relay } = guest;
  let answer;
  const ask = () => {
    engine.opening = new Promise((resolve) => {
      answer = resolve;
    });
  };
  ask();
  const joining = room.join(guest.visited, 'Guest');
  assert.ok(await eventually(() => engine.waiting === 1));
  assert.equal(room.state.phase, 'joining');
  room.leave();
  assert.equal(room.state.phase, 'out');
  answer();
  await joining;
  await settle();
  assert.equal(room.state.phase, 'out');
  assert.deepEqual([engine.starts, engine.stops], [1, 1]);
  assert.deepEqual(relay.events, []);
  assert.equal(relay.listeners.size, 0);

  // Asked for again meanwhile, the room opens once the first microphone is closed.
  ask();
  const first = room.join(guest.visited, 'First');
  assert.ok(await eventually(() => engine.waiting === 1));
  room.leave();
  const skipped = room.join(guest.visited, 'Skipped');
  room.leave();
  const second = room.join(guest.visited, 'Second');
  await settle();
  assert.equal(engine.waiting, 1);
  answer();
  await Promise.all([first, skipped, second]);
  assert.equal(room.state.phase, 'in');
  assert.deepEqual([engine.starts, engine.stops], [3, 2]);
  assert.deepEqual(await guest.sent(), [signals.join('Second')]);

  // A microphone refused after the leave is nobody's error.
  room.leave();
  ask();
  const refused = room.join(guest.visited, 'Guest');
  assert.ok(await eventually(() => engine.waiting === 1));
  room.leave();
  engine.refuses = true;
  answer();
  await refused;
  assert.equal(room.state.phase, 'out');
});

test('leaving says so and joining again is a new device', async () => {
  const guest = await makeGuest();
  guest.room.setMuted(true);
  assert.equal(guest.engine.isMuted, true);
  assert.equal(guest.room.state.isMuted, true);
  guest.room.leave();
  assert.equal(guest.room.state.phase, 'out');
  assert.equal(guest.room.state.ending, null);
  assert.ok(await eventually(async () => (await guest.sentOf('leave')).length === 1));
  await guest.room.join(guest.visited, 'Guest');
  assert.notEqual(guest.room.state.deviceKey, guest.id);
  assert.equal(guest.room.state.isMuted, false);
  assert.deepEqual(await guest.sentOf('join'), [signals.join('Guest'), signals.join('Guest')]);
  // Its own events come back from the relay and start nothing.
  await settle();
  assert.deepEqual(guest.room.state.devices, []);
  // A name is cut to 32 code points.
  guest.room.leave();
  await guest.room.join(guest.visited, 'x'.repeat(40));
  assert.equal((await guest.sentOf('join')).at(-1).name, 'x'.repeat(32));
});
