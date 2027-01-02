// An account's key, behind the one interface the rest of the page has to it: who it is, a signature
// and the two ways of NIP-44. Nothing else sees the key's bytes but the store that keeps them.
import {
  finalizeEvent,
  generateSecretKey,
  getPublicKey,
  nip19,
  nip44,
} from './build/marmot.js';

export { generateSecretKey };

// The interface marmot-ts signs with. `forget` wipes the key: whatever signs after it fails.
export function signerOf(secretKey) {
  let key = Uint8Array.from(secretKey);
  const id = getPublicKey(key);
  const held = () => {
    if (!key) throw new Error('the key was forgotten');
    return key;
  };
  const shared = (other) => nip44.v2.utils.getConversationKey(held(), other);
  return {
    id,
    npub: nip19.npubEncode(id),
    getPublicKey: async () => id,
    signEvent: async (template) => finalizeEvent({ ...template }, held()),
    nip44: {
      encrypt: async (to, text) => nip44.v2.encrypt(text, shared(to)),
      decrypt: async (from, text) => nip44.v2.decrypt(text, shared(from)),
    },
    forget() {
      key?.fill(0);
      key = null;
    },
  };
}

// The secret key a person typed, as nsec or as 64 hex digits. Null for anything else, a public key
// included.
export function readSecretKey(text) {
  const typed = text.trim();
  try {
    if (/^nsec1/i.test(typed)) {
      const { type, data } = nip19.decode(typed.toLowerCase());
      if (type !== 'nsec') return null;
      getPublicKey(data);
      return data;
    }
    if (!/^[0-9a-f]{64}$/i.test(typed)) return null;
    const bytes = Uint8Array.from(typed.match(/../g), (pair) => parseInt(pair, 16));
    getPublicKey(bytes);
    return bytes;
  } catch {
    return null;
  }
}

// The account that a Kannu ID names, as 64 hex digits. Null for anything else, a secret key included.
export function readKannuId(text) {
  try {
    const { type, data } = nip19.decode(text.trim().replace(/^nostr:/i, '').toLowerCase());
    return type === 'npub' ? data : null;
  } catch {
    return null;
  }
}

export const nsecOf = (secretKey) => nip19.nsecEncode(secretKey);
