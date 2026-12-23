// The page's relays against WebSockets in memory, as RelayGuestRoomTransport's tests have them.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { Relays } from '../relays.js';
import * as signals from '../signal.js';
import { guestNow, numberedKey, roomId, visitedRoom } from './rooms.mjs';
import { eventually, settle } from './fakes.mjs';

class FakeSocket {
  constructor(url) {
    this.url = url;
    this.frames = [];
    this.isClosed = false;
  }

  open() {
    this.onopen?.();
  }

  hear(message) {
    this.onmessage?.({ data: JSON.stringify(message) });
  }

  send(frame) {
    this.frames.push(JSON.parse(frame));
  }

  close() {
    this.isClosed = true;
  }

  events() {
    return this.frames.filter(([type]) => type === 'EVENT').map(([, event]) => event);
  }
}

function makeRelays(urls = ['ws://a', 'ws://b'], options = {}) {
  const sockets = [];
  const relays = new Relays(urls, {
    makeSocket: (url) => {
      const socket = new FakeSocket(url);
      sockets.push(socket);
      return socket;
    },
    now: () => guestNow * 1000,
    retryDelay: 10,
    takeTimeout: 200,
    ...options,
  });
  const heard = [];
  relays.open(roomId, (event) => heard.push(event));
  const socketOf = (url) => sockets.filter((socket) => socket.url === url).at(-1);
  return { relays, sockets, heard, socketOf };
}

const event = async (signal = signals.leave(), key = numberedKey(3), at = guestNow) =>
  signals.seal(signal, await visitedRoom(), key, at);

test('every relay is asked for the room once it opens', () => {
  const { sockets } = makeRelays();
  assert.equal(sockets.length, 2);
  assert.deepEqual(sockets[0].frames, []);
  sockets[0].open();
  assert.deepEqual(sockets[0].frames, [['REQ', 'kannu', { kinds: [24810], '#h': [roomId], since: guestNow - 60 }]]);
});

test('an event goes to every open relay and is taken at the first OK', async () => {
  const { relays, sockets } = makeRelays();
  sockets[0].open();
  const sent = await event();
  const took = relays.send(sent);
  assert.deepEqual(sockets[0].events(), [sent]);
  // A relay that opens later gets what still waits for an OK.
  sockets[1].open();
  assert.deepEqual(sockets[1].events(), [sent]);
  sockets[1].hear(['OK', sent.id, false, 'blocked']);
  sockets[0].hear(['OK', sent.id, true, '']);
  assert.equal(await took, true);
});

test('an event every relay refuses, or none takes in time, is not taken', async () => {
  const { relays, sockets } = makeRelays();
  sockets.forEach((socket) => socket.open());
  const refused = await event();
  const took = relays.send(refused);
  sockets[0].hear(['OK', refused.id, false, 'blocked']);
  sockets[1].hear(['OK', refused.id, false, 'blocked']);
  assert.equal(await took, false);
  assert.equal(await relays.send(await event(signals.join('Late'))), false);
});

test('only sound events of the room are handed on, each once', async () => {
  const { sockets, heard } = makeRelays();
  sockets.forEach((socket) => socket.open());
  const sound = await event();
  sockets[0].hear(['EVENT', 'kannu', sound]);
  sockets[1].hear(['EVENT', 'kannu', sound]);
  sockets[0].hear(['EVENT', 'kannu', { ...sound, content: 'changed' }]);
  sockets[0].hear(['EVENT', 'other', await event(signals.join('Other'))]);
  sockets[0].hear(['EVENT', 'kannu', { ...(await event(signals.join('Elsewhere'))), tags: [['h', '0'.repeat(64)]] }]);
  sockets[0].onmessage({ data: 'not json' });
  // A frame that names the event's time twice, which the apps refuse whole.
  const twice = JSON.stringify(['EVENT', 'kannu', await event(signals.join('Twice'))]);
  sockets[0].onmessage({ data: twice.replace('"pubkey":', '"created_at":1,"pubkey":') });
  await settle();
  assert.deepEqual(heard, [sound]);
});

test('a copy with a false signature does not block the real event', async () => {
  const { sockets, heard } = makeRelays();
  sockets.forEach((socket) => socket.open());
  const real = await event();
  const forged = { ...real, sig: (await event(signals.join('Other'))).sig };
  sockets[0].hear(['EVENT', 'kannu', forged]);
  await settle();
  assert.deepEqual(heard, []);
  sockets[1].hear(['EVENT', 'kannu', real]);
  await settle();
  assert.deepEqual(heard, [real]);
});

test('a value lies in 32 arrays and objects at most, the frame counted', async () => {
  const { sockets, heard } = makeRelays();
  sockets[0].open();
  const deep = [];
  for (const count of [31, 32]) {
    const sound = await event();
    deep.push(sound);
    const frame = JSON.stringify(['EVENT', 'kannu', sound]);
    sockets[0].onmessage({ data: frame.replace('{', `{"x":${'['.repeat(count)}${']'.repeat(count)},`) });
  }
  await settle();
  assert.deepEqual(heard.map(({ id }) => id), [deep[0].id]);
});

test('an event is remembered while the room may take it', async () => {
  let now = guestNow;
  const { relays, sockets, heard } = makeRelays(['ws://a'], { now: () => now * 1000 });
  sockets[0].open();
  const say = async (each) => {
    sockets[0].hear(['EVENT', 'kannu', each]);
    await settle();
  };
  const first = await event(signals.join('First'));
  const ahead = await event(signals.join('Ahead'), numberedKey(3), guestNow + 60);
  await say(first);
  await say(ahead);
  now += 60;
  const third = await event(signals.join('Third'), numberedKey(3), now);
  await say(third);
  await say(first);
  await say(ahead);
  assert.deepEqual(heard, [first, ahead, third]);
  now += 60;
  await say(ahead);
  assert.deepEqual(heard, [first, ahead, third]);
  now += 61;
  // One outside the time a room takes passes each time and is not kept.
  const old = await event(signals.leave(), numberedKey(3), guestNow - 3600);
  await say(old);
  await say(old);
  assert.deepEqual(heard, [first, ahead, third, old, old]);
  await say(await event(signals.join('New'), numberedKey(3), now));
  assert.equal(relays.seen.size, 1);
});

test('a relay that drops is opened again, and a closed room asks nothing more', async () => {
  const { relays, sockets, socketOf } = makeRelays(['ws://a']);
  sockets[0].open();
  sockets[0].onclose();
  assert.equal(sockets[0].isClosed, true);
  assert.ok(await eventually(() => sockets.length === 2));
  socketOf('ws://a').open();
  assert.equal(socketOf('ws://a').frames[0][0], 'REQ');
  // A CLOSED from the relay ends the subscription, so the socket is opened again.
  socketOf('ws://a').hear(['CLOSED', 'kannu', 'error']);
  assert.ok(await eventually(() => sockets.length === 3));
  relays.close();
  assert.equal(socketOf('ws://a').isClosed, true);
  socketOf('ws://a').onclose?.();
  await settle();
  assert.equal(sockets.length, 3);
});
