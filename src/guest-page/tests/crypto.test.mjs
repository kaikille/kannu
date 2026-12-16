// A guest room's code and keys, as guest_room_tests.cpp checks them on Linux.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { publicKey, sign, verify } from '../schnorr.js';
import * as signals from '../signal.js';
import { elsewhereRoom, hostMessage, hostProof, numberedKey, roomId, roomKey, visitedRoom } from './rooms.mjs';

const hex = (text) => signals.fromHex(text.toLowerCase(), text.length / 2);

// Rows of bip-0340/test-vectors.csv in bitcoin/bips, as read on 2026-12-14: index, secret key,
// public key, aux_rand, message, signature, verification result.
const vectors = [
  ['0', '0000000000000000000000000000000000000000000000000000000000000003',
    'F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9',
    '0000000000000000000000000000000000000000000000000000000000000000',
    '0000000000000000000000000000000000000000000000000000000000000000',
    'E907831F80848D1069A5371B402410364BDF1C5F8307B0084C55F1CE2DCA8215' +
    '25F66A4A85EA8B71E482A74F382D2CE5EBEEE8FDB2172F477DF4900D310536C0', true],
  ['1', 'B7E151628AED2A6ABF7158809CF4F3C762E7160F38B4DA56A784D9045190CFEF',
    'DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659',
    '0000000000000000000000000000000000000000000000000000000000000001',
    '243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89',
    '6896BD60EEAE296DB48A229FF71DFE071BDE413E6D43F917DC8DCF8C78DE3341' +
    '8906D11AC976ABCCB20B091292BFF4EA897EFCB639EA871CFA95F6DE339E4B0A', true],
  // Fails if the message is reduced modulo p or n.
  ['3', '0B432B2677937381AEF05BB02A66ECD012773062CF3FA2549E44F58ED2401710',
    '25D1DFF95105F5253C4022F628A996AD3A0D95FBF21D468A1B33F8C160D8F517',
    'FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF',
    'FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF',
    '7EB0509757E246F19449885651611CB965ECC1A187DD51B64FDA1EDC9637D5EC' +
    '97582B9CB13DB3933705B32BA982AF5AF25FD78881EBB32771FC5922EFC66EA3', true],
  // The public key is not on the curve.
  ['5', '', 'EEFDEA4CDB677750A420FEE807EACF21EB9898AE79B9768766E4FAA04A2D4A34', '',
    '243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89',
    '6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E177769' +
    '69E89B4C5564D00349106B8497785DD7D1D713A8AE82B32FA79D5F7FC407D39B', false],
  // has_even_y(R) is false.
  ['6', '', 'DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659', '',
    '243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89',
    'FFF97BD5755EEEA420453A14355235D382F6472F8568A18B2F057A1460297556' +
    '3CC27944640AC607CD107AE10923D9EF7A73C643E166BE5EBEAFA34B1AC553E2', false],
  // A negated s value.
  ['8', '', 'DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659', '',
    '243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89',
    '6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E177769' +
    '961764B3AA9B2FFCB6EF947B6887A226E8D7C93E00C5ED0C1834FF0D0C2E6DA6', false],
];

test('signatures are BIP-340s', async (t) => {
  for (const [index, secret, key, aux, message, signature, holds] of vectors) {
    await t.test(`vector ${index}`, async () => {
      assert.equal(await verify(hex(signature), hex(message), hex(key)), holds);
      if (!secret) return;
      assert.equal(signals.toHex(publicKey(hex(secret))), key.toLowerCase());
      assert.equal(signals.toHex(await sign(hex(secret), hex(message), hex(aux))), signature.toLowerCase());
      // With fresh randomness the signature differs and still holds.
      const fresh = await sign(hex(secret), hex(message));
      assert.notEqual(signals.toHex(fresh), signature.toLowerCase());
      assert.equal(await verify(fresh, hex(message), hex(key)), true);
    });
  }
});

test('a key is not made from anything else', async () => {
  assert.equal(publicKey(new Uint8Array(32)), null);
  assert.equal(publicKey(new Uint8Array(32).fill(255)), null);
  assert.equal(publicKey(new Uint8Array([3])), null);
  assert.equal(signals.fromHex('0'.repeat(63) + 'A', 32), null);
  assert.notEqual(signals.makeDeviceKey().publicKey, signals.makeDeviceKey().publicKey);
  assert.equal(signals.makeDeviceKey().publicKey.length, 64);
  await assert.rejects(sign(new Uint8Array(32), new Uint8Array(32)));
});

test('the code and both derivations are what Python makes', async () => {
  assert.equal(await signals.codeOf(hex(roomKey.publicKey)), '8nkyge6kca');
  const other = await signals.codeOf(hex(numberedKey(3).publicKey));
  assert.equal(other, 'f42snkvm9d');
  const started = performance.now();
  const room = await signals.openRoom(other);
  console.log(`[guest page test] the derivation of 600000 rounds took ${Math.round(performance.now() - started)} ms in Node`);
  assert.equal(room.id, '2cd60c6975ad19acd17f5783f17151e957578792859be0f94f3f2c8038adea9e');
  const elsewhere = await elsewhereRoom();
  const box = await signals.seal(signals.leave(), room, numberedKey(3), 0);
  // The content key is the one Python made: what one seals, the other opens.
  assert.ok(await signals.open(box, elsewhere));
  const visited = await signals.openRoom('8nkyge6kca');
  assert.equal(visited.id, roomId);
  const event = await signals.seal(signals.join('Alice'), visited, numberedKey(3), 0);
  assert.deepEqual((await signals.open(event, await visitedRoom())).signal, signals.join('Alice'));
});

test('a code is read as a person types it', () => {
  assert.equal(signals.readCode('8nkyg-e6kca'), '8nkyge6kca');
  assert.equal(signals.readCode(' 8NKYG E6KCA '), '8nkyge6kca');
  assert.equal(signals.readCode('oOiIlL-0123'), '0011110123');
  assert.equal(signals.showCode('8nkyge6kca'), '8nkyg-e6kca');
  assert.equal(signals.readCode('8nkyge6kc'), null);
  assert.equal(signals.readCode('8nkyge6kcaa'), null);
  // u is not in the alphabet.
  assert.equal(signals.readCode('8nkyge6kcu'), null);
  assert.equal(signals.readCode('8nkyge6kc!'), null);
  assert.equal(signals.readCode(''), null);
});

test('a host proves that it holds the room key', async () => {
  const device = numberedKey(3).publicKey;
  // Python: hashlib.sha256(b"kannu guest host v1" + bytes.fromhex(id)
  //   + bytes.fromhex(device)).hexdigest()
  assert.equal(signals.toHex(await hostMessage(device)), '5a5ee095d781f6e7b642f13c3ff5e992ef6ffafc1ac1c7d201000c1641a6e319');
  const room = await visitedRoom();
  const proof = await hostProof(device);
  assert.equal(await signals.isHost(room, proof, device), true);
  // The proof of one device is none for another.
  assert.equal(await signals.isHost(room, proof, roomKey.publicKey), false);
  // A true signature by a key the code was not made from.
  const other = signals.makeDeviceKey();
  const forged = await hostProof(device, other);
  assert.equal(await signals.isHost(room, forged, device), false);
  // The room's key named over another key's signature.
  assert.equal(await signals.isHost(room, { key: proof.key, sig: forged.sig }, device), false);
  assert.equal(await signals.isHost(room, { key: 'zz', sig: proof.sig }, device), false);
  assert.equal(await signals.isHost(room, { key: proof.key.toUpperCase(), sig: proof.sig }, device), false);
});
