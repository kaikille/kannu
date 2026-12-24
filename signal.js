// A guest room's code, keys and events, as "A guest room's events and rules" in
// src/docs/guest-rooms.md has them.
import { concat, makeSecret, publicKey, sha256, sign, verify } from './schnorr.js';

export const KIND = 24810;
export const VERSION = 1;
export const MAX_NAME_LENGTH = 32;
export const MAX_DESCRIPTION_BYTES = 32768;
const MAX_DEPTH = 32;
const ALPHABET = '0123456789abcdefghjkmnpqrstvwxyz';
const encoder = new TextEncoder();
const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });

export function toHex(bytes) {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
}

// Lowercase hex of a given number of bytes, or null.
export function fromHex(text, length) {
  if (typeof text !== 'string' || text.length !== length * 2 || !/^[0-9a-f]*$/.test(text))
    return null;
  const out = new Uint8Array(length);
  for (let i = 0; i < length; i++) out[i] = parseInt(text.slice(i * 2, i * 2 + 2), 16);
  return out;
}

export const isKey = (text) => fromHex(text, 32) !== null;
const isLinkId = (text) => fromHex(text, 8) !== null;

export function toBase64(bytes) {
  let text = '';
  for (const b of bytes) text += String.fromCharCode(b);
  return btoa(text);
}

export function fromBase64(text) {
  if (typeof text !== 'string' || !/^[A-Za-z0-9+/]*={0,2}$/.test(text) || text.length % 4)
    return null;
  try {
    return Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
  } catch {
    return null;
  }
}

async function pbkdf2(secret, salt, rounds, bytes) {
  const key = await crypto.subtle.importKey('raw', secret, 'PBKDF2', false, ['deriveBits']);
  const bits = await crypto.subtle.deriveBits(
    { name: 'PBKDF2', hash: 'SHA-256', salt: encoder.encode(salt), iterations: rounds },
    key,
    bytes * 8,
  );
  return new Uint8Array(bits);
}

// The code as a device reads it, its 10 characters, or null.
export function readCode(text) {
  const code = String(text)
    .toLowerCase()
    .replace(/[\s-]/g, '')
    .replace(/[il]/g, '1')
    .replace(/o/g, '0');
  if (code.length !== 10) return null;
  for (const c of code) if (!ALPHABET.includes(c)) return null;
  return code;
}

export const showCode = (code) => `${code.slice(0, 5)}-${code.slice(5)}`;

// The code of a room's public key: the first 50 bits of 1000 rounds of PBKDF2 over it.
export async function codeOf(roomKey) {
  const bits = await pbkdf2(roomKey, 'kannu guest room code v1', 1000, 32);
  let code = '';
  for (let i = 0; i < 10; i++) {
    let value = 0;
    for (let j = 0; j < 5; j++) {
      const bit = i * 5 + j;
      value = (value << 1) | ((bits[bit >> 3] >> (7 - (bit & 7))) & 1);
    }
    code += ALPHABET[value];
  }
  return code;
}

// The room a code opens: its id in hex and its content key. Takes 600000 rounds.
export async function openRoom(code) {
  const bytes = await pbkdf2(encoder.encode(code), 'kannu guest room v1', 600000, 64);
  return roomFrom(code, bytes.subarray(0, 32), bytes.subarray(32));
}

export async function roomFrom(code, id, contentKey) {
  const key = await crypto.subtle.importKey('raw', contentKey, 'AES-GCM', false, [
    'encrypt',
    'decrypt',
  ]);
  return { code, id: toHex(id), idBytes: Uint8Array.from(id), key, hostKeys: new Map() };
}

// Whether a host's proof holds for the device that sent it: the code of its key is the room's,
// and its signature over the room's id and the device's key holds.
export async function isHost(room, proof, device) {
  const roomKey = fromHex(proof.key, 32);
  const sig = fromHex(proof.sig, 64);
  const deviceKey = fromHex(device, 32);
  if (!roomKey || !sig || !deviceKey) return false;
  if (!room.hostKeys.has(proof.key)) room.hostKeys.set(proof.key, codeOf(roomKey));
  if ((await room.hostKeys.get(proof.key)) !== room.code) return false;
  const message = await sha256(concat(encoder.encode('kannu guest host v1'), room.idBytes, deviceKey));
  return verify(sig, message, roomKey);
}

// A key pair for one stay in a room.
export function makeDeviceKey(secret = makeSecret()) {
  return { secret, publicKey: toHex(publicKey(secret)) };
}

export const join = (name) => ({ t: 'join', name });
export const leave = () => ({ t: 'leave' });
export const offer = (to, link, sdp, name) => ({ t: 'offer', to, link, sdp, name });
export const answer = (to, link, sdp, name) => ({ t: 'answer', to, link, sdp, name });

// A name as a room shows it: one line, each run of white space, control characters and
// characters that turn the writing direction made one space, and none at its ends. Empty when
// nothing that shows is left.
export function shownName(text) {
  const line = String(text).replace(/[\p{Cc}\p{White_Space}\p{Bidi_Control}]+/gu, ' ').replace(/^ | $/g, '');
  return /^[\p{Default_Ignorable_Code_Point} ]*$/u.test(line) ? '' : line;
}

// A name as an event may carry it: the first 32 Unicode code points of what is shown.
export const cutName = (text) => Array.from(shownName(text)).slice(0, MAX_NAME_LENGTH).join('');
const codePoints = (text) => Array.from(text).length;

// JSON.parse for what other devices wrote. Throws also for what the apps' reader refuses: a key
// written twice in one object, half a surrogate pair, and a value inside more than 32 arrays and
// objects.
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

// The JSON object an event encrypts, its keys in alphabetical order as the apps write them. A
// guest sends no proof, so the page writes none.
export function plaintext(signal) {
  const fields = { t: signal.t, v: VERSION };
  if (signal.t === 'join' || signal.t === 'offer' || signal.t === 'answer') fields.name = signal.name;
  if (signal.t === 'offer' || signal.t === 'answer') {
    fields.to = signal.to;
    fields.link = signal.link;
    fields.sdp = signal.sdp;
  }
  const sorted = {};
  for (const key of Object.keys(fields).sort()) sorted[key] = fields[key];
  return JSON.stringify(sorted);
}

// A signal and the host's proof it carries, or null for anything the spec does not let parse.
export function parse(text) {
  let wire;
  try {
    wire = readJson(text);
  } catch {
    return null;
  }
  if (!wire || typeof wire !== 'object' || Array.isArray(wire)) return null;
  // A field that is null counts as absent.
  for (const field of Object.keys(wire)) if (wire[field] === null) delete wire[field];
  const types = {
    v: 'number', t: 'string', name: 'string', to: 'string', device: 'string',
    link: 'string', sdp: 'string', on: 'boolean', at: 'number', host: 'object',
  };
  for (const [field, type] of Object.entries(types))
    if (field in wire && typeof wire[field] !== type) return null;
  for (const field of ['v', 'at'])
    if (field in wire && !Number.isSafeInteger(wire[field])) return null;
  let host = null;
  if ('host' in wire) {
    const { key, sig } = wire.host;
    if (typeof key !== 'string' || typeof sig !== 'string') return null;
    host = { key, sig };
  }
  if (wire.v !== VERSION || !('t' in wire)) return null;
  const opened = (signal) => ({ signal, host });
  const { t, name, to, link, sdp, device, on, at } = wire;
  switch (t) {
    case 'join':
      if (name === undefined || codePoints(name) > MAX_NAME_LENGTH) return null;
      return opened(join(name));
    case 'leave':
      return opened(leave());
    case 'offer':
    case 'answer':
      if (!isKey(to) || !isLinkId(link) || !sdp || encoder.encode(sdp).length > MAX_DESCRIPTION_BYTES)
        return null;
      if (name !== undefined && codePoints(name) > MAX_NAME_LENGTH) return null;
      return opened((t === 'offer' ? offer : answer)(to, link, sdp, name ?? ''));
    case 'remove':
      if (!isKey(device)) return null;
      return opened({ t, device });
    case 'mute':
      if (!isKey(device) || on === undefined || at === undefined || at < 0) return null;
      return opened({ t, device, on, at });
    case 'end':
      return opened({ t });
    default:
      return null;
  }
}

// NIP-01's id: the SHA-256 of the event's serialised array.
async function eventId(event) {
  const array = [0, event.pubkey, event.created_at, event.kind, event.tags, event.content];
  return toHex(await sha256(encoder.encode(JSON.stringify(array))));
}

// A signed event of the room with an encrypted signal in it.
export const seal = (signal, room, deviceKey, createdAt) =>
  sealText(plaintext(signal), room, deviceKey, createdAt);

export async function sealText(text, room, deviceKey, createdAt) {
  const nonce = crypto.getRandomValues(new Uint8Array(12));
  const pubkey = fromHex(deviceKey.publicKey, 32);
  const box = await crypto.subtle.encrypt(
    { name: 'AES-GCM', iv: nonce, additionalData: pubkey },
    room.key,
    encoder.encode(text),
  );
  return signed(toBase64(concat(nonce, new Uint8Array(box))), room, deviceKey, createdAt);
}

export async function signed(content, room, deviceKey, createdAt) {
  const event = {
    pubkey: deviceKey.publicKey,
    created_at: createdAt,
    kind: KIND,
    tags: [['h', room.id]],
    content,
  };
  event.id = await eventId(event);
  event.sig = toHex(await sign(deviceKey.secret, fromHex(event.id, 32)));
  return event;
}

// Whether an event is the room's, whole and signed by the key it names: its kind, its time, its
// one tag, its id and its signature.
export async function isSound(event, roomId) {
  if (!event || typeof event !== 'object' || event.kind !== KIND) return false;
  if (!Number.isSafeInteger(event.created_at) || typeof event.content !== 'string') return false;
  const tags = event.tags;
  if (!Array.isArray(tags) || tags.length !== 1 || !Array.isArray(tags[0]) || tags[0].length !== 2)
    return false;
  if (tags[0][0] !== 'h' || tags[0][1] !== roomId) return false;
  const key = fromHex(event.pubkey, 32);
  const sig = fromHex(event.sig, 64);
  const id = fromHex(event.id, 32);
  if (!key || !sig || !id || (await eventId(event)) !== event.id) return false;
  return verify(sig, id, key);
}

// The signal in a sound event, or null when it does not open under the room's key or parse.
export async function open(event, room) {
  const box = fromBase64(event.content);
  if (!box || box.length < 12 + 16) return null;
  let plain;
  try {
    plain = await crypto.subtle.decrypt(
      { name: 'AES-GCM', iv: box.subarray(0, 12), additionalData: fromHex(event.pubkey, 32) },
      room.key,
      box.subarray(12),
    );
  } catch {
    return null;
  }
  try {
    return parse(decoder.decode(plain));
  } catch {
    return null;
  }
}
