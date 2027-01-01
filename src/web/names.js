// What the people of the account's groups call themselves, from their public profiles on the
// relays, kept so that a start shows names before a relay answers.
import { nip19 } from './build/marmot.js';
import { KIND } from './member.js';
import { pseudonym } from './pseudonyms.js';

const LONGEST = 60;
const ASK_AGAIN_AFTER = 6 * 3600 * 1000;

// A name as it is shown: without what is not seen or turns the direction of the text around it.
export function shownName(text) {
  if (typeof text !== 'string') return '';
  const seen = text.replace(/[\p{Cc}\p{Zl}\p{Zp}\u061c\u200b\u200e\u200f\u202a-\u202e\u2060-\u206f\ufeff]/gu, ' ');
  const cut = Array.from(seen.replace(/\s+/gu, ' ').trim());
  return cut.length > LONGEST ? `${cut.slice(0, LONGEST).join('')}...` : cut.join('');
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
    this.known = store.value('names') ?? {};
    this.asked = new Map();
  }

  of(account) {
    return this.known[account] || pseudonym(account);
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
          return [id, await this.relays.newest(KIND.profile, id, this.home)];
        } catch (error) {
          this.asked.delete(id);
          this.log(`a name was not found out: ${error.message}`);
          return [id, null];
        }
      }),
    );
    const names = { ...this.known };
    for (const [id, event] of found) if (event) names[id] = nameIn(event.content);
    if (JSON.stringify(names) === JSON.stringify(this.known)) return;
    this.known = names;
    await this.store.setValue('names', names);
    this.onChange();
  }
}
