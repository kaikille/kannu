// The page without a page: sessions over marmot-ts, the encrypted store and a relay in the memory of
// a test, with no network and no microphone.
import assert from 'node:assert/strict';
import { IDBFactory } from '../build/marmot-ts/node_modules/fake-indexeddb/build/esm/index.js';
import { Session } from '../session.js';
import { FakeEngine } from './fakes.mjs';
import { until } from './peers.mjs';
import { MemoryRelay } from './relay.mjs';

// As a browser's own do, these refuse to be called as a method of anything but the window.
for (const name of ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval']) {
  const real = globalThis[name];
  globalThis[name] = function (...given) {
    if (this !== undefined && this !== globalThis) throw new TypeError(`'${name}' called on another object`);
    return real(...given);
  };
}

export const home = 'ws://127.0.0.1:1';
export const quick = { connectionCheck: 20, looksWithoutRelay: 4, publishingShows: 40, publishAgain: 60, leaving: 4000, takingBack: 1500, knock: 200, knockWhenReady: 20, turnAtDoor: 400 };

class Marks extends Map {
  getItem = (name) => this.get(name) ?? null;
  setItem = (name, value) => this.set(name, value);
  removeItem = (name) => this.delete(name);
}

// A browser: what it keeps outlives each of its pages. `settings` are the page's own.
export class Browser {
  constructor(t, relay, settings = {}) {
    Object.assign(this, { t, relay, settings, databases: new IDBFactory(), marks: new Marks(), isAskedToKeep: false });
    this.pages = [];
    t.after(() => this.pages.forEach((page) => page.close()));
  }

  page(options = {}) {
    const address = { base: 'https://kannu.test/', written: '', link: () => address.written, clear: () => (address.written = ''), hand: () => {} };
    const page = new Session({
      address,
      lock: async () => {},
      marks: this.marks,
      keeping: { persisted: async () => this.isAskedToKeep, persist: async () => (this.isAskedToKeep = true) },
      engine: new FakeEngine(),
      databases: this.databases,
      settings: {
        home: [home],
        lookup: [],
        allowsLoopback: true,
        relays: { makeSocket: this.relay.makeSocket, answerTimeout: 300, retryDelays: [20], refusedDelay: 50 },
        ...this.settings,
      },
      timing: quick,
      log: (line) => (page.lines ??= []).push(line),
      ...options,
    });
    page.screens = [];
    page.onChange = ({ screen }) => page.screens.at(-1) === screen || page.screens.push(screen);
    this.pages.push(page);
    return page;
  }

  // Opens the page, at an invite link's address when one is given.
  async open(link = '') {
    const page = this.page();
    page.address.written = link.slice(link.indexOf('#') + 1);
    page.entered = [];
    page.onEnter = (group) => (page.entered.push(group), page.join(group));
    await page.start();
    return page;
  }
}

export const isDone = (page) => until('the account is published', () => page.state.setup === 'done', 5);
export const text = (page, group) => page.messages(group).map((one) => one.text);

// Two members of one group, the first its admin.
export async function pair(t, settings) {
  const relay = new MemoryRelay();
  const [one, other] = [new Browser(t, relay, settings), new Browser(t, relay, settings)];
  const [ann, ben] = [await one.open(), await other.open()];
  await Promise.all([isDone(ann), isDone(ben)]);
  const group = await ann.member.create('Friday');
  assert.equal(await ann.member.invite(group, ben.member.id), 'added');
  await until('the invitation is there', () => ben.state.invitations.length, 5);
  return { relay, one, other, ann, ben, group };
}
