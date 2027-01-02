// Invite links of a voice room: what stands in one, how the group's pages learn of it, and the knock
// with which whoever opened it asks to be let in. "An invite link" in src/docs/web.md has the rules.
import { sha256, verifyEvent } from './build/marmot.js';
import { generateSecretKey, signerOf } from './keys.js';

// An event of the group that tells its members of a link, and one that only the link's holders read.
export const KIND = { link: 4870, knock: 24870 };
// In seconds: how long a link lasts, and how far from now a knock may say it was made.
export const LASTS = 7 * 24 * 60 * 60;
const KNOCK_AGE = 600;
const PARTS = { secret: 16, group: 8, until: 4 };
const SIZE = PARTS.secret + PARTS.group + PARTS.until;
const PREFIX = new TextEncoder().encode('kannu invite link 1');

const hexOf = (bytes) => Array.from(bytes, (byte) => byte.toString(16).padStart(2, '0')).join('');
const bytesOf = (hex) => Uint8Array.from(hex.match(/../g) ?? [], (pair) => parseInt(pair, 16));

export function makeLink(group, now) {
  const secret = hexOf(crypto.getRandomValues(new Uint8Array(PARTS.secret)));
  return { secret, group: group.slice(0, 2 * PARTS.group), until: now + LASTS };
}

export const isFor = (link, group) => group.startsWith(link.group);

// A link as the part of an address after its #, which a browser sends to no server.
export function write({ secret, group, until }) {
  const bytes = bytesOf(secret + group + until.toString(16).padStart(2 * PARTS.until, '0'));
  return btoa(String.fromCharCode(...bytes)).replaceAll('+', '-').replaceAll('/', '_').replace(/=+$/, '');
}

// The link in a whole address or in the part after its #, or null where there is none.
export function read(text) {
  const written = text.slice(text.indexOf('#') + 1).trim();
  if (!/^[\w-]+$/.test(written)) return null;
  let bytes;
  try {
    bytes = Uint8Array.from(atob(written.replaceAll('-', '+').replaceAll('_', '/')), (one) => one.charCodeAt(0));
  } catch {
    return null;
  }
  if (bytes.length !== SIZE) return null;
  const hex = hexOf(bytes);
  const [secretEnd, groupEnd] = [2 * PARTS.secret, 2 * (PARTS.secret + PARTS.group)];
  return {
    secret: hex.slice(0, secretEnd),
    group: hex.slice(secretEnd, groupEnd),
    until: parseInt(hex.slice(groupEnd), 16),
  };
}

// The key pair that every holder of the link derives from it. Knocks are addressed to it.
export function signerFor(link) {
  const own = bytesOf(link.secret + link.group + link.until.toString(16).padStart(2 * PARTS.until, '0'));
  return signerOf(sha256(Uint8Array.from([...PREFIX, ...own])));
}

// The knock of an account: an event of a key made for it alone, so that a relay learns neither who
// knocks nor where, with one inside that the account signed for this link.
export async function knock(link, signer, now) {
  const door = signerFor(link).id;
  const own = { kind: KIND.knock, created_at: now, tags: [['p', door]], content: '' };
  const once = signerOf(generateSecretKey());
  const content = await once.nip44.encrypt(door, JSON.stringify(await signer.signEvent(own)));
  return once.signEvent({ ...own, content });
}

// The account that knocks with an event at the link, or null where it does not hold.
export async function whoKnocks(link, event, now) {
  const door = signerFor(link);
  try {
    const { kind, pubkey, tags, created_at: madeAt, id, sig, content } = JSON.parse(
      await door.nip44.decrypt(event.pubkey, event.content),
    );
    const isMeant = kind === KIND.knock && tags.length === 1 && tags[0][0] === 'p' && tags[0][1] === door.id;
    if (!isMeant || !(Math.abs(now - madeAt) <= KNOCK_AGE)) return null;
    return verifyEvent({ kind, pubkey, tags, created_at: madeAt, id, sig, content }) ? pubkey : null;
  } catch {
    return null;
  }
}

// What a page does at the doors of its rooms: it keeps the links of each group, listens for knocks at
// them and lets in who knocks. `service` answers `groups()`, `kept(group)`, the links' events it has,
// `tell(group, text)`, which sends one to the group, `place(group)`, how many others answer a knock
// before this page, and `letIn(group, account)`.
export class Doors {
  constructor({ service, relays, home, now, turn, after, log = () => {} }) {
    Object.assign(this, { service, relays, home, now, turn, after, log });
    // By group, its links as they are written.
    this.links = new Map();
    this.answering = new Set();
    this.subscription = null;
    this.listening = '';
  }

  async start() {
    for (const { id } of this.service.groups())
      for (const event of await this.service.kept(id)) this.take(event);
    this.listen();
  }

  // An event of a group that tells of a link. It counts from an admin alone, as an invitation does.
  receive(event) {
    this.take(event);
    this.listen();
  }

  take({ group, sender, content }) {
    const link = read(content);
    const { admins = [] } = this.service.groups().find(({ id }) => id === group) ?? {};
    if (!link || !isFor(link, group) || !admins.includes(sender)) return;
    if (link.until <= this.now() || link.until > this.now() + LASTS + KNOCK_AGE) return;
    if (!this.links.has(group)) this.links.set(group, new Set());
    this.links.get(group).add(content);
  }

  // The links of a group that hold now, the one that lasts longest first.
  of(group) {
    return [...(this.links.get(group) ?? [])]
      .map(read)
      .filter(({ until }) => until > this.now())
      .sort((one, other) => other.until - one.until);
  }

  // The group's link to give away, written out: one that lasts for most of its time yet, or a new one.
  async linkTo(group) {
    const [longest] = this.of(group);
    if (longest && longest.until - this.now() > LASTS / 2) return write(longest);
    const written = write(makeLink(group, this.now()));
    await this.tell(group, written);
    return written;
  }

  async tell(group, written) {
    const event = await this.service.tell(group, written);
    this.receive({ ...event, group });
  }

  // Whoever came into a group cannot read what was said before, and learns of its links from this.
  async tellAgain(group) {
    for (const link of this.of(group))
      await this.tell(group, write(link)).catch((error) => this.log(`a link was not told: ${error.message}`));
  }

  // Asks the relays for knocks at every link that holds, anew whenever those are others.
  listen() {
    const doors = new Map();
    for (const { id, isIn, admins } of this.service.groups())
      if (isIn && admins.includes(this.service.me))
        for (const link of this.of(id)) doors.set(signerFor(link).id, { link, group: id });
    const listening = [...doors.keys()].sort().join();
    if (listening === this.listening) return;
    this.listening = listening;
    this.subscription?.unsubscribe();
    this.subscription = null;
    if (!doors.size) return;
    const filter = { kinds: [KIND.knock], '#p': [...doors.keys()] };
    this.subscription = this.relays.subscription(this.home, [filter]).subscribe({
      next: (event) => {
        const door = doors.get(event.tags?.find(([name]) => name === 'p')?.[1]);
        if (door) this.answer(door, event).catch((error) => this.log(`a knock failed: ${error.message}`));
      },
    });
  }

  // Lets in who knocks, unless another page did so before this one's turn came.
  async answer({ link, group }, event) {
    if (link.until <= this.now()) return;
    const account = await whoKnocks(link, event, this.now());
    const isMember = () => this.service.groups().find(({ id }) => id === group)?.members.includes(account);
    const key = `${group}/${account}`;
    if (!account || isMember() !== false || this.answering.has(key)) return;
    this.answering.add(key);
    try {
      await new Promise((resolve) => this.after(this.service.place(group) * this.turn, resolve));
      if (isMember() !== false) return;
      const outcome = await this.service.letIn(group, account);
      this.log(`a knock was answered: ${outcome}`);
      if (outcome === 'added') await this.tellAgain(group);
    } finally {
      this.answering.delete(key);
    }
  }

  stop() {
    this.subscription?.unsubscribe();
    this.subscription = null;
  }
}
