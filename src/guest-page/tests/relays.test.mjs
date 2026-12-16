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

const event = async (signal = signals.leave(), key = numberedKey(3)) =>
  signals.seal(signal, await visitedRoom(), key, guestNow);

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
  await settle();
  assert.deepEqual(heard, [sound]);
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
