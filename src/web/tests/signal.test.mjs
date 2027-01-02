// The voice room's events, written and read, and the counts behind its rules.
import assert from 'node:assert/strict';
import test from 'node:test';
import * as guests from '../../guest-page/signal.js';
import { Choices } from '../choices.js';
import { KIND, randomId, read, readJson, write } from '../signal.js';
import { Comings, PauseWatch, SoundWatch, SpeechWatch, makeUptime } from '../watches.js';

const session = '0123456789abcdef';
const to = { account: 'a'.repeat(64), session: 'fedcba9876543210' };
const offer = { type: 'offer', to, link: '00112233aabbccdd', sdp: 'v=0\r\n' };

test('each event is read as it was written', () => {
  const here = { type: 'here', isDeafened: true, number: 3 };
  for (const signal of [{ type: 'join' }, { type: 'leave' }, offer, { ...offer, type: 'answer' }, here])
    assert.deepEqual(read(KIND[signal.type], write(signal, session)), { session, signal });
});

test('an event is written as the apps write it', () => {
  assert.equal(write({ type: 'join' }, session), `{"session":"${session}","v":1}`);
  assert.equal(
    write({ type: 'here', isDeafened: false, number: 2 }, session),
    `{"deafened":false,"n":2,"session":"${session}","v":1}`,
  );
  assert.equal(
    write(offer, session),
    `{"link":"${offer.link}","sdp":"v=0\\r\\n","session":"${session}",` +
      `"to":{"account":"${to.account}","session":"${to.session}"},"v":1}`,
  );
});

test('a field that is missing, null or of another type makes no event', () => {
  const whole = { link: offer.link, sdp: 'v=0', session, to, v: 1 };
  assert.ok(read(KIND.offer, JSON.stringify(whole)));
  const changes = [
    { v: 2 }, { v: '1' }, { session: null }, { session: session.toUpperCase() }, { session: 'ab' },
    { link: null }, { link: 'x'.repeat(16) }, { sdp: '' }, { sdp: 7 }, { sdp: 'ä'.repeat(16385) },
    { to: null }, { to: 'x' }, { to: [] }, { to: { account: '', session: to.session } },
    { to: { account: to.account } }, { to: { account: to.account, session: 'x' } },
  ];
  for (const change of changes)
    assert.equal(read(KIND.offer, JSON.stringify({ ...whole, ...change })), null, JSON.stringify(change));
  assert.ok(read(KIND.offer, JSON.stringify({ ...whole, sdp: 'ä'.repeat(16384) })));
  for (const text of ['', '[]', 'null', '1', '{', `{"session":"${session}","session":"${session}","v":1}`])
    assert.equal(read(KIND.join, text), null, text);
  // A field that another kind uses has to have its type here too, and an unknown one is passed over.
  assert.equal(read(KIND.join, JSON.stringify({ session, v: 1, sdp: 7 })), null);
  assert.ok(read(KIND.join, JSON.stringify({ session, v: 1, sdp: null, other: 7 })));
});

test('a here needs its two fields', () => {
  const whole = { deafened: true, n: 1, session, v: 1 };
  assert.ok(read(KIND.here, JSON.stringify(whole)));
  for (const change of [{ n: 0 }, { n: 1.5 }, { n: 2 ** 53 }, { n: '1' }, { deafened: 1 }, { deafened: null }])
    assert.equal(read(KIND.here, JSON.stringify({ ...whole, ...change })), null, JSON.stringify(change));
});

test("a kind beside the room's own is none", () => {
  for (const kind of [9, 4809, 4815, 'join']) assert.equal(read(kind, write({ type: 'join' }, session)), null);
});

test('the guests\' page reads JSON with the same function', () => {
  assert.equal(readJson.toString(), guests.readJson.toString());
});

test('an id is 16 hex digits and new each time', () => {
  assert.match(randomId(), /^[0-9a-f]{16}$/);
  assert.notEqual(randomId(), randomId());
});

test('speech holds between words, and a loud sound that stopped is none', () => {
  const watch = new SpeechWatch(4);
  assert.equal(watch.isSpeaking, false);
  watch.look(45);
  for (let i = 0; i < 3; i++) watch.look(46);
  assert.equal(watch.isSpeaking, true);
  watch.look(null);
  assert.equal(watch.isSpeaking, false);
});

test('a link that lives and brings no sound for a second is a muted person\'s', () => {
  const watch = new SoundWatch(4, 5);
  const look = (newest, signs) => watch.look({ newest, loudness: 20, signs });
  look('a', 1);
  look('b', 1);
  assert.equal(watch.isSpeaking, true);
  // Without a sign the link itself may be dying.
  for (let i = 0; i < 8; i++) look('b', 1);
  assert.deepEqual([watch.isMuted, watch.isSpeaking], [false, false]);
  look('b', 2);
  assert.equal(watch.isMuted, false);
  look('b', 2);
  assert.equal(watch.isMuted, true);
  look('c', 2);
  assert.equal(watch.isMuted, false);
});

test('a pause is answered once, and only for as long as it was allowed to be', () => {
  let now = 0;
  const pauses = new PauseWatch(60, () => now);
  now = 60;
  assert.equal(pauses.look(), false);
  now = 121;
  assert.equal(pauses.look(), true);
  now = 181;
  assert.equal(pauses.look(), true);
  now = 182;
  assert.equal(pauses.look(), false);
  now = 300;
  assert.equal(pauses.look(), true);
  pauses.answer();
  assert.equal(pauses.look(), false);
});

test('the time goes on in a sleep and over a change of the clock', () => {
  let [monotonic, wall] = [100, 5000];
  const uptime = makeUptime(() => monotonic, () => wall);
  assert.equal(uptime(), 0);
  [monotonic, wall] = [200, 5100];
  assert.equal(uptime(), 100);
  [monotonic, wall] = [200, 65100];
  assert.equal(uptime(), 60100);
  [monotonic, wall] = [300, 100];
  assert.equal(uptime(), 60200);
});

test('a sound tells of who comes after this device, once, and of who goes', () => {
  const comings = new Comings(1000, 50, new Set(['there']));
  comings.joined('there', 60);
  comings.joined('early', 49);
  comings.joined('late', 50);
  assert.equal(comings.connected('there', 0), null);
  assert.equal(comings.connected('early', 0), null);
  assert.equal(comings.connected('late', 0), 'came');
  comings.joined('late', 70);
  assert.equal(comings.connected('late', 5000), null);
  assert.equal(comings.left('never', 5000), null);
  assert.equal(comings.left('there', 5000), 'went');
  assert.equal(comings.left('early', 5999), null);
  assert.equal(comings.left('late', 6000), 'went');
});

test('mute and deafen are two buttons over one microphone', () => {
  const kept = [];
  const choices = new Choices(null, (state) => kept.push(state));
  choices.setMuted(true);
  choices.setDeafened(true);
  choices.setDeafened(false);
  assert.deepEqual([choices.state.isMuted, choices.isMicrophoneClosed], [true, true]);
  choices.switchDeafen();
  choices.switchMute();
  assert.deepEqual([choices.state.isMuted, choices.state.isDeafened], [false, false]);
  choices.switchDeafen();
  assert.deepEqual([choices.state.isMuted, choices.isMicrophoneClosed], [false, true]);
  choices.switchMute();
  assert.deepEqual([choices.state.isMuted, choices.isMicrophoneClosed], [false, false]);
  choices.setMuted(false);
  assert.equal(kept.length, 7);
});

test('a test of the microphone closes it without a choice, and mute or deafen ends that', () => {
  const kept = [];
  const choices = new Choices({ isMuted: true }, (state) => kept.push(state));
  const told = [];
  choices.listen((state) => told.push([state.isMuted, state.isDeafened]));
  const stands = () => [choices.state.isMuted, choices.state.isDeafened];
  choices.hold(true);
  choices.hold(true);
  assert.deepEqual([stands(), kept, told.length], [[true, true], [], 1]);
  // What else is chosen meanwhile is kept, without the hold.
  choices.setVolume('a', 50);
  assert.deepEqual([stands(), kept.length, kept[0].isDeafened, kept[0].volumes], [[true, true], 1, false, { a: 50 }]);
  choices.hold(false);
  assert.deepEqual(stands(), [true, false]);
  choices.hold(true);
  choices.switchDeafen();
  assert.deepEqual([stands(), choices.isHeld, kept.length], [[true, false], false, 1]);
  choices.hold(true);
  choices.switchMute();
  assert.deepEqual([stands(), choices.isHeld, kept.at(-1).isMuted], [[false, false], false, false]);
});

test('choices are read back as they were kept, and what does not fit is left out', () => {
  const choices = new Choices();
  choices.setVolume('a', 250);
  choices.setVolume('b', -5);
  choices.setVolume('c', 60);
  choices.setVolume('c', 100);
  choices.change({ microphone: 'usb', suppressesNoise: false, hasChimes: false });
  assert.deepEqual(choices.state.volumes, { a: 200, b: 0 });
  assert.deepEqual(new Choices(JSON.parse(JSON.stringify(choices.state))).state, choices.state);
  const odd = new Choices({ isMuted: 'yes', volumes: { a: 'loud', b: 1e9 }, microphone: 4, other: 1 });
  assert.deepEqual(odd.state, { ...new Choices().state, volumes: { b: 200 } });
});
