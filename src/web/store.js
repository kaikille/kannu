// What this browser keeps of an account: the account's key, the page's own few values and all that
// marmot-ts stores, encrypted with one key that the browser holds and gives to nobody. "A member's
// key in a browser" in src/docs/web.md says why.
//
// marmot-ts wants transactions that wait for nothing but the database, and the browser's
// cryptography answers later. So everything is read and opened at the start and stays in memory,
// and a change is encrypted and on the disk before the memory shows it.
import { memoryDatabase, memoryGroupDatabase } from './build/marmot.js';

export const DATABASE = 'kannu-web';
// Bound into every sealed row beside its id, so that no row opens under another's id.
const FORMAT = 'kannu-web 1';
const NONCE_BYTES = 12;

// `why` is unavailable, when the browser gives the page no database, or damaged, when what is
// there does not open.
export class StoreError extends Error {
  constructor(why, message, options) {
    super(message, options);
    this.name = 'StoreError';
    this.why = why;
  }
}

const answerOf = (request) =>
  new Promise((resolve, reject) => {
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
const endOf = (transaction) =>
  new Promise((resolve, reject) => {
    transaction.oncomplete = () => resolve();
    transaction.onabort = () => reject(transaction.error ?? new Error('the write was stopped'));
  });
const newId = () => Array.from(crypto.getRandomValues(new Uint8Array(16)), (byte) => byte.toString(16).padStart(2, '0')).join('');

// A value as bytes: its JSON with a null for each stretch of bytes in it, where those stood, and
// the bytes themselves.
export function pack(value) {
  const blobs = [];
  const places = [];
  const plain = (one, place) => {
    if (one instanceof Uint8Array) {
      places.push([place, one.length]);
      blobs.push(one);
      return null;
    }
    if (Array.isArray(one)) return one.map((item, i) => plain(item, [...place, i]));
    if (one === null || typeof one !== 'object') return one;
    return Object.fromEntries(Object.entries(one).map(([name, item]) => [name, plain(item, [...place, name])]));
  };
  const json = plain(value, []);
  const head = new TextEncoder().encode(JSON.stringify([json, places]));
  const packed = new Uint8Array(4 + head.length + blobs.reduce((sum, blob) => sum + blob.length, 0));
  new DataView(packed.buffer).setUint32(0, head.length);
  packed.set(head, 4);
  let at = 4 + head.length;
  for (const blob of blobs) {
    packed.set(blob, at);
    at += blob.length;
  }
  return packed;
}

export function unpack(packed) {
  const headLength = new DataView(packed.buffer, packed.byteOffset).getUint32(0);
  let at = 4 + headLength;
  const [json, places] = JSON.parse(new TextDecoder().decode(packed.subarray(4, at)));
  const root = [json];
  for (const [place, length] of places) {
    const whole = [0, ...place];
    const last = whole.pop();
    const holder = whole.reduce((one, name) => one[name], root);
    holder[last] = packed.slice(at, at + length);
    at += length;
  }
  return root[0];
}

export class Store {
  // Opens what this browser kept, or an empty store. Only one page at a time may have it open.
  static async open({ databases = globalThis.indexedDB, name = DATABASE } = {}) {
    const store = new Store(databases, name);
    try {
      const opening = databases.open(name, 1);
      opening.onupgradeneeded = () => {
        opening.result.createObjectStore('lock');
        opening.result.createObjectStore('rows');
      };
      store.disk = await answerOf(opening);
      // Another page deletes the store, or the browser did.
      store.disk.onversionchange = () => store.lose();
      store.disk.onclose = () => store.lose();
      await store.read();
    } catch (error) {
      store.close();
      if (error instanceof StoreError) throw error;
      throw new StoreError('unavailable', `the browser's database did not open: ${error?.message}`, { cause: error });
    }
    return store;
  }

  constructor(databases, name) {
    Object.assign(this, { databases, name, disk: null, lock: null });
    // The id under which the disk has each row, by its place.
    this.ids = new Map();
    this.values = new Map();
    this.groups = new Map();
    // The write that goes on, and those that wait for it.
    this.line = Promise.resolve();
    this.account = memoryDatabase().account;
    this.keep(this.account.store, 'account');
    // Called when the store is gone while the page runs.
    this.onLost = null;
    // What marmot-ts gets as its database.
    this.marmot = {
      account: this.account,
      groups: {
        list: async () => [...this.groups.keys()].sort(),
        open: async (id) => this.openGroup(id),
        drop: async (id) => this.dropGroup(id),
      },
    };
  }

  lose() {
    this.close();
    this.onLost?.();
  }

  close() {
    this.disk?.close();
    this.disk = this.lock = null;
    this.values.clear();
  }

  async read() {
    const reading = this.disk.transaction(['lock', 'rows'], 'readonly');
    const [lock, ids, sealed] = await Promise.all([
      answerOf(reading.objectStore('lock').get('key')),
      answerOf(reading.objectStore('rows').getAllKeys()),
      answerOf(reading.objectStore('rows').getAll()),
    ]);
    if (!lock && ids.length) throw new StoreError('damaged', 'the key of the store is gone');
    this.lock = lock ?? (await this.makeLock());
    const rows = await Promise.all(ids.map((id, i) => this.unseal(id, sealed[i])));
    rows.forEach(([place, value], i) => {
      const key = JSON.stringify(place);
      if (this.ids.has(key)) throw new StoreError('damaged', 'the store holds a row twice');
      this.ids.set(key, ids[i]);
      const [owner, table, name] = place;
      if (owner === 'page') this.values.set(name, value);
      else this.tablesOf(owner).committed[table].set(name, value);
    });
  }

  async makeLock() {
    const lock = await crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, false, ['encrypt', 'decrypt']);
    const writing = this.disk.transaction('lock', 'readwrite', { durability: 'strict' });
    writing.objectStore('lock').add(lock, 'key');
    await endOf(writing);
    return lock;
  }

  tablesOf(owner) {
    return owner === 'account' ? this.account.store : this.openGroup(owner.slice('group '.length)).store;
  }

  openGroup(id) {
    if (!this.groups.has(id)) {
      const database = memoryGroupDatabase();
      this.keep(database.store, `group ${id}`);
      this.groups.set(id, database);
    }
    return this.groups.get(id);
  }

  async dropGroup(id) {
    const database = this.groups.get(id);
    if (!database) return;
    const { store } = database;
    await store.run(async (_, write) => {
      for (const table of store.names) write(table).clear();
    });
    // Who still holds the group finds it empty and closed.
    store.closed = true;
    this.groups.delete(id);
  }

  // Has one of marmot-ts's databases in memory write each transaction to the disk before it counts.
  keep(memory, owner) {
    const run = memory.run.bind(memory);
    memory.run = (work) =>
      run(async (tables, write) => {
        const touched = new Set();
        const result = await work(tables, (table) => {
          touched.add(table);
          return write(table);
        });
        const changes = [];
        for (const table of touched) {
          const before = memory.committed[table];
          const after = tables[table];
          for (const [name, value] of after)
            if (before.get(name) !== value || !before.has(name)) changes.push([[owner, table, name], value]);
          for (const name of before.keys()) if (!after.has(name)) changes.push([[owner, table, name]]);
        }
        await this.write(changes);
        return result;
      });
  }

  // The page's own values, such as the account's key and what the person chose.
  value(name) {
    return this.values.get(name);
  }

  async setValue(name, value) {
    await this.write([value === undefined ? [['page', '', name]] : [['page', '', name], value]]);
    if (value === undefined) this.values.delete(name);
    else this.values.set(name, value);
  }

  // Writes all of the changes or none, each [place, value] or [place] for one that goes. It
  // resolves once they are on the disk. One write follows the other: two at once would each make a
  // row for a place that has none yet, and the later value could end below the earlier one.
  write(changes) {
    const done = this.line.then(() => this.writeNow(changes));
    this.line = done.catch(() => {});
    return done;
  }

  async writeNow(changes) {
    if (!changes.length) return;
    if (!this.disk) throw new StoreError('unavailable', 'the store is closed');
    const sealed = await Promise.all(
      changes.map(async ([place, ...values]) => {
        const key = JSON.stringify(place);
        const id = this.ids.get(key) ?? newId();
        return { key, id, bytes: values.length ? await this.seal(id, pack([place, values[0]])) : null };
      }),
    );
    if (!this.disk) throw new StoreError('unavailable', 'the store is closed');
    const writing = this.disk.transaction('rows', 'readwrite', { durability: 'strict' });
    const rows = writing.objectStore('rows');
    for (const { id, bytes } of sealed) {
      if (bytes) rows.put(bytes, id);
      else rows.delete(id);
    }
    await endOf(writing);
    for (const { key, id, bytes } of sealed) {
      if (bytes) this.ids.set(key, id);
      else this.ids.delete(key);
    }
  }

  async seal(id, bytes) {
    const nonce = crypto.getRandomValues(new Uint8Array(NONCE_BYTES));
    const hidden = await crypto.subtle.encrypt(this.howFor(id, nonce), this.lock, bytes);
    const sealed = new Uint8Array(NONCE_BYTES + hidden.byteLength);
    sealed.set(nonce);
    sealed.set(new Uint8Array(hidden), NONCE_BYTES);
    return sealed;
  }

  async unseal(id, sealed) {
    try {
      const how = this.howFor(id, sealed.subarray(0, NONCE_BYTES));
      const bytes = await crypto.subtle.decrypt(how, this.lock, sealed.subarray(NONCE_BYTES));
      return unpack(new Uint8Array(bytes));
    } catch (error) {
      throw new StoreError('damaged', 'something the browser kept was changed', { cause: error });
    }
  }

  howFor(id, iv) {
    return { name: 'AES-GCM', iv, additionalData: new TextEncoder().encode(`${FORMAT} ${id}`) };
  }

  // Deletes all of it, the key that opens it included. It fails when another page keeps it open.
  async erase() {
    this.close();
    this.ids.clear();
    this.groups.clear();
    await Store.erase({ databases: this.databases, name: this.name });
  }

  // A closed connection goes only once its last work is done, so one still there gets a while.
  static async erase({ databases = globalThis.indexedDB, name = DATABASE, patience = 5000 } = {}) {
    let timer;
    await new Promise((resolve, reject) => {
      const deleting = databases.deleteDatabase(name);
      deleting.onsuccess = () => resolve();
      deleting.onerror = () => reject(new StoreError('unavailable', 'the store was not deleted'));
      deleting.onblocked = () => {
        const fail = () => reject(new StoreError('unavailable', 'another page has the store open'));
        timer = setTimeout(fail, patience);
      };
    }).finally(() => clearTimeout(timer));
  }
}
