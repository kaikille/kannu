// What the browser keeps: that nothing of it reads as text, opens anew, and is refused once it was
// changed. IndexedDB is the stand-in marmot-ts tests with, cryptography is Node's own.
import assert from 'node:assert/strict';
import test from 'node:test';
import { IDBFactory } from '../build/marmot-ts/node_modules/fake-indexeddb/build/esm/index.js';
import { nsecOf, signerOf } from '../keys.js';
import { DATABASE, Store, pack, unpack } from '../store.js';

const secretKey = Uint8Array.from({ length: 32 }, (_, i) => i + 1);
const leafSecret = Uint8Array.from({ length: 48 }, (_, i) => 200 - i);
const chat = 'Nähdään kahdeksalta, tuo kitara 🎸';
const group = 'c0ffee'.padEnd(64, '0');
const author = signerOf(secretKey).id;

const promised = (request) =>
  new Promise((resolve, reject) => {
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });

// Reads the disk as anybody with the browser's files could.
async function onDisk(databases, work = (rows) => rows.getAll(), mode = 'readonly') {
  const disk = await promised(databases.open(DATABASE));
  const result = await promised(work(disk.transaction('rows', mode).objectStore('rows')));
  disk.close();
  return result;
}

async function filled() {
  const databases = new IDBFactory();
  const store = await Store.open({ databases });
  await store.setValue('account', { secretKey });
  await store.setValue('choices', { isMuted: true, volumes: { [author]: 40 } });
  const { account, groups } = store.marmot;
  await account.transaction((tx) => tx.groups.put({ id: group, status: 'active' }));
  const database = await groups.open(group);
  await database.transaction(async (tx) => {
    await tx.updateGroup({ state: leafSecret });
    await tx.messages.put({ id: 'm1', kind: 9, pubkey: author, createdAt: 5, content: chat, tags: [['h', group]] });
  });
  return { databases, store };
}

test('nothing on the disk reads as a key, a name or a text', async () => {
  const { databases, store } = await filled();
  store.close();
  const rows = await onDisk(databases);
  const ids = await onDisk(databases, (all) => all.getAllKeys());
  assert.equal(rows.length, 5);
  const all = Buffer.concat([...rows, ...ids.map((id) => Buffer.from(id))]);
  const secrets = [
    secretKey, leafSecret, Buffer.from(secretKey).toString('hex'), nsecOf(secretKey), chat, 'kitara',
    group, Buffer.from(group, 'hex'), author, 'content', 'secretKey', 'account', 'messages', 'volumes',
  ];
  for (const secret of secrets) assert.equal(all.indexOf(Buffer.from(secret)), -1, `${secret}`);
  // The same look at what goes into a row finds each, so it would have found them on the disk too.
  const open = Buffer.from(pack([['group', 'messages', group], { secretKey, content: chat, author }]));
  for (const seen of [secretKey, 'kitara', group, author, 'content']) assert.notEqual(open.indexOf(Buffer.from(seen)), -1);
});

test('the key that opens it cannot be read out', async () => {
  const { databases, store } = await filled();
  const disk = await promised(databases.open(DATABASE));
  const lock = await promised(disk.transaction('lock').objectStore('lock').get('key'));
  assert.deepEqual([lock.type, lock.extractable, lock.algorithm.length], ['secret', false, 256]);
  for (const format of ['raw', 'jwk']) await assert.rejects(crypto.subtle.exportKey(format, lock));
  store.close();
});

test('a restart opens all of it', async () => {
  const { databases, store } = await filled();
  store.close();
  const again = await Store.open({ databases });
  assert.deepEqual(again.value('account').secretKey, secretKey);
  assert.deepEqual(again.value('choices'), { isMuted: true, volumes: { [author]: 40 } });
  assert.deepEqual(await again.marmot.account.groups.all(), [{ id: group, status: 'active' }]);
  assert.deepEqual(await again.marmot.groups.list(), [group]);
  const database = await again.marmot.groups.open(group);
  assert.deepEqual((await database.group()).state, leafSecret);
  const [message] = await database.messages.query({ kinds: [9] });
  assert.equal(message.content, chat);
  // What changed or went after the restart is so at the next one.
  await again.setValue('choices', undefined);
  await database.transaction(async (tx) => {
    await tx.messages.delete('m1');
    await tx.updateGroup({ removed: true });
  });
  again.close();
  const third = await Store.open({ databases });
  const same = await third.marmot.groups.open(group);
  assert.equal(third.value('choices'), undefined);
  assert.deepEqual([(await same.messages.query({})).length, (await same.group()).removed], [0, true]);
  assert.equal((await onDisk(databases)).length, 3);
});

test('a changed byte anywhere is refused, and so are two rows that changed places', async () => {
  const { databases, store } = await filled();
  store.close();
  const rows = await onDisk(databases);
  const ids = await onDisk(databases, (all) => all.getAllKeys());
  const put = (id, bytes) => onDisk(databases, (all) => all.put(bytes, id), 'readwrite');
  const refused = () => assert.rejects(Store.open({ databases }), { name: 'StoreError', why: 'damaged' });
  for (const [i, id] of ids.entries()) {
    for (const at of [0, 11, 12, rows[i].length - 1]) {
      const changed = rows[i].slice();
      changed[at] ^= 1;
      await put(id, changed);
      await refused();
    }
    for (const short of [0, 5, 20]) {
      await put(id, rows[i].slice(0, short));
      await refused();
    }
    await put(id, rows[i]);
  }
  await put(ids[0], rows[1]);
  await put(ids[1], rows[0]);
  await refused();
  await put(ids[0], rows[0]);
  await put(ids[1], rows[1]);
  (await Store.open({ databases })).close();
  // Without its key the rest is refused too, not written over.
  const disk = await promised(databases.open(DATABASE));
  await promised(disk.transaction('lock', 'readwrite').objectStore('lock').clear());
  disk.close();
  await refused();
  assert.equal((await onDisk(databases)).length, 5);
});

test('signing out leaves nothing', async () => {
  const { databases, store } = await filled();
  const database = await store.marmot.groups.open(group);
  await store.erase();
  assert.deepEqual(await databases.databases(), []);
  assert.equal(store.value('account'), undefined);
  await assert.rejects(database.transaction((tx) => tx.updateGroup({ removed: true })), { why: 'unavailable' });
  const again = await Store.open({ databases });
  assert.deepEqual([again.value('account'), await again.marmot.groups.list()], [undefined, []]);
});

test('a connection that closes late holds a deletion up, and one that stays open fails it', async () => {
  const { databases, store } = await filled();
  store.close();
  const open = () =>
    new Promise((resolve) => (databases.open('kannu-web', 1).onsuccess = ({ target }) => resolve(target.result)));
  const late = await open();
  late.onversionchange = () => setTimeout(() => late.close(), 50);
  await Store.erase({ databases, patience: 2000 });
  assert.deepEqual(await databases.databases(), []);
  const stays = await open();
  await assert.rejects(Store.erase({ databases, patience: 50 }), { name: 'StoreError', why: 'unavailable' });
  stays.close();
});

test('a group that was dropped leaves no row', async () => {
  const { databases, store } = await filled();
  const database = await store.marmot.groups.open(group);
  await store.marmot.groups.drop(group);
  await store.marmot.groups.drop('unknown');
  assert.equal((await onDisk(databases)).length, 3);
  assert.deepEqual(await database.messages.query({}), []);
  await assert.rejects(database.transaction(async () => {}), /closed/);
});

test('what the disk does not take is not shown as kept', async () => {
  const { store } = await filled();
  const database = await store.marmot.groups.open(group);
  const { disk } = store;
  const full = { transaction: () => { throw new DOMException('full', 'QuotaExceededError'); }, close() {} };
  store.disk = full;
  const put = (id) =>
    database.transaction((tx) =>
      tx.messages.put({ id, kind: 9, pubkey: author, createdAt: 6, content: 'x', tags: [] }),
    );
  await assert.rejects(put('m2'), { name: 'QuotaExceededError' });
  await assert.rejects(store.setValue('choices', {}), { name: 'QuotaExceededError' });
  assert.equal((await database.messages.query({})).length, 1);
  assert.equal(store.value('choices').isMuted, true);
  store.disk = disk;
  await put('m2');
  assert.equal((await database.messages.query({})).length, 2);
});

test('a value written many times at once stands on the disk once, as it was last', async () => {
  const { databases, store } = await filled();
  const written = Array.from({ length: 20 }, (_, i) => store.setValue('marks', { [group]: i }));
  await Promise.all([...written, store.setValue('drafts', { [group]: 'one' }), store.setValue('drafts', {})]);
  assert.deepEqual(store.value('marks'), { [group]: 19 });
  store.close();
  assert.equal((await onDisk(databases)).length, 7);
  const again = await Store.open({ databases });
  assert.deepEqual([again.value('marks'), again.value('drafts')], [{ [group]: 19 }, {}]);
});

test('a transaction that fails changes nothing', async () => {
  const { databases, store } = await filled();
  const database = await store.marmot.groups.open(group);
  const failing = database.transaction(async (tx) => {
    await tx.messages.delete('m1');
    throw new Error('stopped');
  });
  await assert.rejects(failing, /stopped/);
  assert.equal((await database.messages.query({})).length, 1);
  assert.equal((await onDisk(databases)).length, 5);
});

test('without a database the browser cannot sign anyone in, and says so', async () => {
  const databases = { open: () => { throw new DOMException('no', 'SecurityError'); } };
  await assert.rejects(Store.open({ databases }), { name: 'StoreError', why: 'unavailable' });
});

test('a store that goes while the page runs is told of', async () => {
  const { databases, store } = await filled();
  let isLost = false;
  store.onLost = () => (isLost = true);
  await Store.erase({ databases });
  assert.equal(isLost, true);
  await assert.rejects(store.setValue('choices', {}), { why: 'unavailable' });
});

test('a value comes back as it was packed', () => {
  const values = [
    null, 0, 'ä🎸\ud800', [], {}, [new Uint8Array()], new Uint8Array([1, 2]),
    { a: [{ b: new Uint8Array([3]) }, null, new Uint8Array(300)], bytes: [[0, 'a'], 1] },
    JSON.parse('{"__proto__":{"x":1},"constructor":2}'),
  ];
  for (const value of values) assert.deepEqual(unpack(pack(value)), value);
  assert.throws(() => pack({ big: 1n }), TypeError);
});
