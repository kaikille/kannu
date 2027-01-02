// The connections to the relays, over sockets of a relay in the memory of the test.
import assert from 'node:assert/strict';
import test from 'node:test';
import { generateSecretKey, signerOf } from '../keys.js';
import { Relays, relayAddress, relaysNamed } from '../relays.js';
import { until, wait } from './peers.mjs';
import { MemoryRelay } from './relay.mjs';

const address = 'ws://127.0.0.1:1';
const signer = signerOf(generateSecretKey());
const signed = (kind, content, sentAt = 1000, tags = []) => signer.signEvent({ kind, content, created_at: sentAt, tags });

function connect(t, relay, options = {}) {
  const relays = new Relays({ allowsLoopback: true, makeSocket: relay.makeSocket, answerTimeout: 60, retryDelays: [10], refusedDelay: 20, ...options });
  t.after(() => relays.close());
  return relays;
}

test('only wss addresses are taken, and ws to this machine where a test allows it', () => {
  assert.equal(relayAddress('wss://Relay.Example/'), 'wss://relay.example');
  for (const text of ['ws://relay.example', 'https://relay.example', 'relay.example', 'wss://me:pw@relay.example', address])
    assert.equal(relayAddress(text), null, text);
  assert.equal(relayAddress(address, true), address);
  assert.equal(relayAddress('ws://relay.example', true), null);
  const tags = Array.from({ length: 30 }, (_, i) => ['relay', `wss://r${i}.example`]);
  assert.equal(relaysNamed({ tags: [['relay', 'wss://r0.example/'], ['r', 'wss://x.example'], ...tags] }, 'relay').length, 10);
});

test('an event goes out, and is found by whoever asks', async (t) => {
  const relay = new MemoryRelay();
  const relays = connect(t, relay);
  const event = await signed(0, '{}');
  assert.deepEqual(Object.values(await relays.publish([address], event)).map((one) => one.ok), [true]);
  assert.deepEqual((await relays.requestFrom(address, [{ kinds: [0] }])).map((one) => one.id), [event.id]);
  assert.equal((await relays.newest(0, signer.id, [address])).id, event.id);
  assert.equal(await relays.newest(3, signer.id, [address]), null);
});

test('a list that nobody signed is not taken for the account\'s', async (t) => {
  const relay = new MemoryRelay();
  const event = await signed(0, 'mine', 1000);
  relay.events.push(event, { ...event, id: 'f'.repeat(64), content: 'forged', created_at: 2000 });
  relay.events.push({ ...(await signed(0, 'x', 3000)), content: 'changed' });
  assert.equal((await connect(t, relay).newest(0, signer.id, [address])).content, 'mine');
});

test('the relays for an invitation are found where the page has its lists, also when others know none', async (t) => {
  const [home, other] = [new MemoryRelay(), new MemoryRelay()];
  const sockets = { 'ws://127.0.0.1:1': home, 'ws://127.0.0.1:2': other };
  const relays = new Relays({
    home: ['ws://127.0.0.1:1'],
    lookup: ['ws://127.0.0.1:2'],
    allowsLoopback: true,
    makeSocket: (address) => Object.entries(sockets).find(([one]) => address.startsWith(one))[1].makeSocket(),
  });
  t.after(() => relays.close());
  const signer = signerOf(generateSecretKey());
  assert.deepEqual(await relays.getUserInboxRelays(signer.id), []);
  const list = { kind: 10050, created_at: 1, content: '', tags: [['relay', 'ws://127.0.0.1:1']] };
  await relays.publish(['ws://127.0.0.1:1'], await signer.signEvent(list));
  assert.equal((await relays.getUserInboxRelays(signer.id)).length, 1);
});

test('a relay that is gone, silent or refuses fails the send, and never hangs', async (t) => {
  const relay = new MemoryRelay();
  const relays = connect(t, relay);
  const event = await signed(1, 'x');
  const answer = async () => Object.values(await relays.publish([address], event))[0];
  relay.refused.add(1);
  assert.deepEqual([(await answer()).ok, (await answer()).message], [false, 'blocked: refused']);
  relay.answers = false;
  assert.equal((await answer()).ok, false);
  await assert.rejects(relays.requestFrom(address, [{ kinds: [1] }]));
  relay.down();
  assert.equal((await answer()).ok, false);
  await assert.rejects(relays.requestFrom(address, [{ kinds: [1] }]));
});

test('a subscription comes back after the connection was lost, with what came meanwhile', async (t) => {
  const relay = new MemoryRelay();
  const relays = connect(t, relay);
  const seen = [];
  const subscription = relays.subscription([address], [{ kinds: [1] }]).subscribe({ next: (event) => seen.push(event.content) });
  await until('it is asked', () => relays.state().connected === 1, 2);
  relay.store(null, await signed(1, 'one'));
  await until('one', () => seen.includes('one'), 2);
  relay.down();
  assert.deepEqual(relays.state(), { wanted: 1, connected: 0 });
  relay.events.push(await signed(1, 'two'));
  relay.up();
  await until('two', () => seen.includes('two'), 2);
  subscription.unsubscribe();
  assert.equal(relays.state().wanted, 0);
});

test('a connection that died without a word is found out and made again', async (t) => {
  const relay = new MemoryRelay();
  let now = 0;
  const relays = connect(t, relay, { now: () => now, quietLimit: 1000 });
  relays.subscription([address], [{ kinds: [1] }]).subscribe({ next() {} });
  await until('it is open', () => relays.state().connected === 1, 2);
  const [dead] = relay.sockets;
  relay.answers = false;
  relays.check();
  await wait(100);
  assert.ok(relay.sockets.has(dead), 'one that was heard lately is not asked');
  now = 5000;
  relays.check();
  await until('it was given up', () => !relay.sockets.has(dead), 2);
  relay.answers = true;
  await until('it is open again', () => relays.state().connected === 1, 2);
});
