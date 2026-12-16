// secp256k1 and BIP-340 signatures in BigInt arithmetic, checked against BIP-340's test vectors
// in tests/crypto.test.mjs. Not constant time: the page signs only with keys it makes for one
// stay in a room and throws away.

const P = 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2fn;
const N = 0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141n;
const G = {
  x: 0x79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798n,
  y: 0x483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8n,
};

const mod = (a, m = P) => {
  const r = a % m;
  return r >= 0n ? r : r + m;
};

function power(base, exponent, m = P) {
  let result = 1n;
  base = mod(base, m);
  while (exponent > 0n) {
    if (exponent & 1n) result = (result * base) % m;
    base = (base * base) % m;
    exponent >>= 1n;
  }
  return result;
}

const inverse = (a, m = P) => power(a, m - 2n, m);

// Points in Jacobian coordinates; z = 0 is the point at infinity.
const INFINITY = { x: 0n, y: 1n, z: 0n };

function double(p) {
  if (p.z === 0n || p.y === 0n) return INFINITY;
  const yy = (p.y * p.y) % P;
  const s = (4n * p.x * yy) % P;
  const m = (3n * p.x * p.x) % P;
  const x = mod(m * m - 2n * s);
  const y = mod(m * (s - x) - 8n * yy * yy);
  const z = (2n * p.y * p.z) % P;
  return { x, y, z };
}

function add(p, q) {
  if (p.z === 0n) return q;
  if (q.z === 0n) return p;
  const pz2 = (p.z * p.z) % P;
  const qz2 = (q.z * q.z) % P;
  const u1 = (p.x * qz2) % P;
  const u2 = (q.x * pz2) % P;
  const s1 = (p.y * qz2 * q.z) % P;
  const s2 = (q.y * pz2 * p.z) % P;
  if (u1 === u2) return s1 === s2 ? double(p) : INFINITY;
  const h = mod(u2 - u1);
  const r = mod(s2 - s1);
  const hh = (h * h) % P;
  const hhh = (hh * h) % P;
  const x = mod(r * r - hhh - 2n * u1 * hh);
  const y = mod(r * (u1 * hh - x) - s1 * hhh);
  const z = (h * p.z * q.z) % P;
  return { x, y, z };
}

function multiply(k, point) {
  let result = INFINITY;
  let addend = { x: point.x, y: point.y, z: 1n };
  while (k > 0n) {
    if (k & 1n) result = add(result, addend);
    addend = double(addend);
    k >>= 1n;
  }
  return result;
}

function affine(p) {
  if (p.z === 0n) return null;
  const zi = inverse(p.z);
  const zi2 = (zi * zi) % P;
  return { x: (p.x * zi2) % P, y: (p.y * zi2 * zi) % P };
}

function liftX(x) {
  if (x >= P) return null;
  const c = mod(x * x * x + 7n);
  const y = power(c, (P + 1n) / 4n);
  if ((y * y) % P !== c) return null;
  return { x, y: y & 1n ? P - y : y };
}

export function bytesToNumber(bytes) {
  let n = 0n;
  for (const b of bytes) n = (n << 8n) | BigInt(b);
  return n;
}

export function numberToBytes(n) {
  const out = new Uint8Array(32);
  for (let i = 31; i >= 0; i--) {
    out[i] = Number(n & 0xffn);
    n >>= 8n;
  }
  return out;
}

const encoder = new TextEncoder();

export function concat(...parts) {
  const out = new Uint8Array(parts.reduce((total, part) => total + part.length, 0));
  let at = 0;
  for (const part of parts) {
    out.set(part, at);
    at += part.length;
  }
  return out;
}

export async function sha256(bytes) {
  return new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
}

async function taggedHash(tag, ...parts) {
  const tagHash = await sha256(encoder.encode(tag));
  return sha256(concat(tagHash, tagHash, ...parts));
}

// A secret key's x-only public key, or null for a number that is no key.
export function publicKey(secret) {
  const d = bytesToNumber(secret);
  if (secret.length !== 32 || d === 0n || d >= N) return null;
  return numberToBytes(affine(multiply(d, G)).x);
}

export function makeSecret() {
  for (;;) {
    const secret = crypto.getRandomValues(new Uint8Array(32));
    const d = bytesToNumber(secret);
    if (d > 0n && d < N) return secret;
  }
}

export async function sign(secret, message, aux = crypto.getRandomValues(new Uint8Array(32))) {
  const d0 = bytesToNumber(secret);
  if (secret.length !== 32 || d0 === 0n || d0 >= N) throw new Error('not a secret key');
  const point = affine(multiply(d0, G));
  const d = point.y & 1n ? N - d0 : d0;
  const px = numberToBytes(point.x);
  const t = numberToBytes(d ^ bytesToNumber(await taggedHash('BIP0340/aux', aux)));
  const k0 = mod(bytesToNumber(await taggedHash('BIP0340/nonce', t, px, message)), N);
  if (k0 === 0n) throw new Error('nonce is zero');
  const r = affine(multiply(k0, G));
  const k = r.y & 1n ? N - k0 : k0;
  const rx = numberToBytes(r.x);
  const e = mod(bytesToNumber(await taggedHash('BIP0340/challenge', rx, px, message)), N);
  return concat(rx, numberToBytes(mod(k + e * d, N)));
}

export async function verify(signature, message, key) {
  if (signature.length !== 64 || key.length !== 32) return false;
  const point = liftX(bytesToNumber(key));
  if (!point) return false;
  const r = bytesToNumber(signature.subarray(0, 32));
  const s = bytesToNumber(signature.subarray(32));
  if (r >= P || s >= N) return false;
  const e = mod(
    bytesToNumber(await taggedHash('BIP0340/challenge', signature.subarray(0, 32), key, message)),
    N,
  );
  const sum = affine(add(multiply(s, G), multiply(N - e, point)));
  return sum !== null && (sum.y & 1n) === 0n && sum.x === r;
}
