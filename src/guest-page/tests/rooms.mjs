// The same guest room the apps' tests use, from Python's values, so that no test waits for
// 600000 rounds but the one that checks them.
import { concat, sha256, sign } from '../schnorr.js';
import * as signals from '../signal.js';

export const roomKey = signals.makeDeviceKey(
  signals.fromHex('b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef', 32),
);
export const roomId = '1114d4970a98625f56cadbbd83d41a5f7c4f9d4286bf41df2b1e243bce758f7d';
const contentKey = 'e32b4149dafa1381860ae67c4e3eccb62f9136e0da0c5bee65e8be7c4e6ee4e3';
const elsewhereKey = '80abe5397fe85298d4ec67fe4b94ffa39c311a0bdb05aa04e6a1b7a0623d94d7';

export const visitedRoom = () =>
  signals.roomFrom('8nkyge6kca', signals.fromHex(roomId, 32), signals.fromHex(contentKey, 32));

// The room's id with another room's content key, as someone without the code has it.
export const elsewhereRoom = () =>
  signals.roomFrom('f42snkvm9d', signals.fromHex(roomId, 32), signals.fromHex(elsewhereKey, 32));

// The key made from a small number: 62 zeros and the number in hex.
export const numberedKey = (number) =>
  signals.makeDeviceKey(signals.fromHex(number.toString(16).padStart(64, '0'), 32));

export const guestNow = 1800000000;

export async function hostMessage(device) {
  return sha256(
    concat(new TextEncoder().encode('kannu guest host v1'), signals.fromHex(roomId, 32), signals.fromHex(device, 32)),
  );
}

export async function hostProof(device, key = roomKey) {
  return { key: key.publicKey, sig: signals.toHex(await sign(key.secret, await hostMessage(device))) };
}

// A host's event as the apps write it: the signal's fields and the host's proof, keys in order.
export async function hostEvent(signal, room, deviceKey, createdAt, proof) {
  const fields = { ...JSON.parse(signals.plaintext(signal)), ...signalFields(signal) };
  if (proof !== null) fields.host = proof ?? (await hostProof(deviceKey.publicKey));
  const sorted = {};
  for (const key of Object.keys(fields).sort()) sorted[key] = fields[key];
  return signals.sealText(JSON.stringify(sorted), room, deviceKey, createdAt);
}

// The fields a guest never sends, which plaintext leaves out.
function signalFields(signal) {
  if (signal.t === 'remove') return { device: signal.device };
  if (signal.t === 'mute') return { device: signal.device, on: signal.on, at: signal.at };
  return {};
}
