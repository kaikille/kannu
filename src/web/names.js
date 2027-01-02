// What the people of the account's groups call themselves, from their public profiles on the
// relays, kept so that a start shows names before a relay answers.
import { nip19, verifyEvent } from './build/marmot.js';
import { KIND } from './member.js';
import { pseudonym } from './pseudonyms.js';

export const LONGEST = 60;
const ASK_AGAIN_AFTER = 6 * 3600 * 1000;

// A name without what is not seen or turns the direction of the text around it, in one line.
export function cleanName(text) {
  if (typeof text !== 'string') return '';
  const seen = text.replace(/[\p{Cc}\p{Zl}\p{Zp}\u061c\u200b\u200e\u200f\u202a-\u202e\u2060-\u206f\ufeff]/gu, ' ');
  return seen.replace(/\s+/gu, ' ').trim();
}

export const isTooLong = (name) => Array.from(name).length > LONGEST;

// A name as it is shown.
export function shownName(text) {
  const name = cleanName(text);
  return isTooLong(name) ? `${Array.from(name).slice(0, LONGEST).join('')}...` : name;
}

// The name in a profile, the one MDK takes too: the display name before the name.
export function nameIn(content) {
  try {
    const profile = JSON.parse(content);
    return shownName(profile?.display_name) || shownName(profile?.name);
  } catch {
    return '';
  }
}

// The account's public key, short enough to stand under a name.
export function shortKey(account) {
  const npub = nip19.npubEncode(account);
  return `${npub.slice(0, 10)}...${npub.slice(-4)}`;
}

export class Names {
  constructor({ relays, home, store, onChange = () => {}, log = () => {}, now = Date.now }) {
    Object.assign(this, { relays, home, store, onChange, log, now });
    // By account, { name, at }: the name in its newest profile seen, and when that was made.
    this.known = store.value('names') ?? {};
    this.asked = new Map();
    this.followed = '';
    this.subscription = null;
  }

  // The name an account gave itself, or an empty one.
  chosen(account) {
    return this.known[account]?.name ?? '';
  }

  of(account) {
    return this.chosen(account) || pseudonym(account);
  }

  // Asks for the names of those not asked for lately.
  async want(accounts) {
    const now = this.now();
    const due = accounts.filter((id) => !(now - this.asked.get(id) < ASK_AGAIN_AFTER));
    if (!due.length) return;
    for (const id of due) this.asked.set(id, now);
    const found = await Promise.all(
      due.map(async (id) => {
        try {
          return await this.relays.newest(KIND.profile, id, this.home);
        } catch (error) {
          this.asked.delete(id);
          this.log(`a name was not found out: ${error.message}`);
          return null;
        }
      }),
    );
    await this.take(found.filter(Boolean));
  }

  // Takes each new name of these accounts as it is given, for as long as they are followed.
  follow(accounts) {
    const authors = [...new Set(accounts)].sort();
    if (authors.join() === this.followed) return;
    this.followed = authors.join();
    this.subscription?.unsubscribe();
    this.subscription = null;
    if (!authors.length) return;
    this.subscription = this.relays.subscription(this.home, { kinds: [KIND.profile], authors }).subscribe({
      next: (event) => {
        if (event.kind !== KIND.profile || !authors.includes(event.pubkey) || !verifyEvent(event)) return;
        this.take([event]).catch((error) => this.log(`a name was not kept: ${error.message}`));
      },
    });
  }

  // Takes the names in these profiles. A relay can still have an older one than was seen before.
  async take(profiles) {
    const names = { ...this.known };
    for (const { pubkey, content, created_at: at } of profiles)
      if (!(at < names[pubkey]?.at)) names[pubkey] = { name: nameIn(content), at };
    if (JSON.stringify(names) === JSON.stringify(this.known)) return;
    this.known = names;
    await this.store.setValue('names', names);
    this.onChange();
  }
}
