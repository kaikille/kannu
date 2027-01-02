// The voice room's events, as "Events" under "The voice room" in src/docs/design.md has them.
export const VERSION = 1;
export const KIND = { join: 4810, leave: 4811, offer: 4812, answer: 4813, here: 4814 };
const TYPES = Object.fromEntries(Object.entries(KIND).map(([type, kind]) => [kind, type]));
const MAX_DESCRIPTION_BYTES = 32768;
const MAX_DEPTH = 32;
const encoder = new TextEncoder();

export const ROOM_KINDS = Object.values(KIND);
export const isId = (text) => typeof text === 'string' && /^[0-9a-f]{16}$/.test(text);

export const randomId = () =>
  Array.from(crypto.getRandomValues(new Uint8Array(8)), (byte) => byte.toString(16).padStart(2, '0')).join('');

// JSON.parse for what other devices wrote. Throws also for what the apps' reader refuses: a key
// written twice in one object, half a surrogate pair, and a value inside more than 32 arrays and
// objects. The guests' page has the same function, and a test holds the two together.
export function readJson(text) {
  const value = JSON.parse(text);
  // The keys of each object the reader is in, null for an array.
  const inside = [];
  for (const [token, string, colon] of text.matchAll(/("(?:[^"\\]|\\.)*")(\s*:)?|[^\s,]/g)) {
    if (token === '}' || token === ']') {
      inside.pop();
      continue;
    }
    const read = string && JSON.parse(string);
    if (string && /\p{Cs}/u.test(read)) throw new SyntaxError('half a surrogate pair');
    if (colon) {
      if (inside.at(-1).has(read)) throw new SyntaxError('a key written twice');
      inside.at(-1).add(read);
      continue;
    }
    if (inside.length > MAX_DEPTH) throw new SyntaxError('too deep');
    if (token === '{') inside.push(new Set());
    if (token === '[') inside.push(null);
  }
  return value;
}

// The content of an event of a session, its keys in alphabetical order as the apps write them.
export function write(signal, session) {
  const { type, to, link, sdp, isDeafened, number } = signal;
  if (type === 'here')
    return JSON.stringify({ deafened: isDeafened, n: number, session, v: VERSION });
  if (type !== 'offer' && type !== 'answer') return JSON.stringify({ session, v: VERSION });
  const target = { account: to.account, session: to.session };
  return JSON.stringify({ link, sdp, session, to: target, v: VERSION });
}

const isObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

// The signal and the session it names, or null for anything the spec does not let parse. A field
// that is null counts as absent.
export function read(kind, content) {
  const type = TYPES[kind];
  if (!type) return null;
  let wire;
  try {
    wire = readJson(content);
  } catch {
    return null;
  }
  if (!isObject(wire) || wire.v !== VERSION) return null;
  for (const field of ['session', 'link', 'sdp'])
    if ((wire[field] ?? null) !== null && typeof wire[field] !== 'string') return null;
  const target = wire.to ?? null;
  if (target !== null)
    if (!isObject(target) || typeof target.account !== 'string' || typeof target.session !== 'string')
      return null;
  const { session, link, sdp } = wire;
  if (!isId(session)) return null;
  if (type === 'join' || type === 'leave') return { session, signal: { type } };
  if (type === 'here') {
    const { deafened, n } = wire;
    if (typeof deafened !== 'boolean' || !Number.isSafeInteger(n) || n < 1) return null;
    return { session, signal: { type, isDeafened: deafened, number: n } };
  }
  if (!target?.account || !isId(target.session) || !isId(link) || !sdp) return null;
  if (encoder.encode(sdp).length > MAX_DESCRIPTION_BYTES) return null;
  const to = { account: target.account, session: target.session };
  return { session, signal: { type, to, link, sdp } };
}
