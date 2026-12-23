// A guest room's events, as guest_room_tests.cpp checks them on Linux.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import * as signals from '../signal.js';
import { elsewhereRoom, guestNow, hostEvent, hostProof, numberedKey, roomId, roomKey, visitedRoom } from './rooms.mjs';

const device = numberedKey(3);
const other = roomKey.publicKey;
const decrypt = async (event, room) => {
  const box = signals.fromBase64(event.content);
  const plain = await crypto.subtle.decrypt(
    { name: 'AES-GCM', iv: box.subarray(0, 12), additionalData: signals.fromHex(event.pubkey, 32) },
    room.key,
    box.subarray(12),
  );
  return new TextDecoder().decode(plain);
};

test('signals survive their way through an event', async () => {
  const room = await visitedRoom();
  const proof = await hostProof(device.publicKey);
  const sent = [
    signals.join('Alice'),
    signals.leave(),
    signals.offer(other, '00000000000000f1', 'v=0\r\na=x\r\n', ''),
    signals.offer(other, '00000000000000f3', 'v=0\r\n', 'Bob'),
    signals.answer(other, '00000000000000f2', 'v=0\r\n', ''),
    signals.answer(other, '00000000000000f4', 'v=0\r\n', 'Bob'),
    { t: 'remove', device: other },
    { t: 'mute', device: other, on: true, at: 1800000000123 },
    { t: 'mute', device: other, on: false, at: 0 },
    { t: 'mute', device: other, on: true, at: Number.MAX_SAFE_INTEGER },
    { t: 'end' },
  ];
  for (const signal of sent) {
    for (const host of [proof, null]) {
      const event = await hostEvent(signal, room, device, guestNow, host);
      assert.equal(event.kind, 24810);
      assert.deepEqual(event.tags, [['h', roomId]]);
      assert.equal(event.pubkey, device.publicKey);
      assert.equal(event.created_at, guestNow);
      assert.equal(await signals.isSound(event, roomId), true);
      assert.deepEqual(await signals.open(event, room), { signal, host });
    }
  }
});

test('an event is written as the spec has it', async () => {
  const room = await visitedRoom();
  const event = await signals.seal(signals.join('Alice'), room, device, guestNow);
  const plain = await decrypt(event, room);
  assert.equal(plain, '{"name":"Alice","t":"join","v":1}');
  // 12 bytes of nonce, the ciphertext as long as the plaintext, 16 bytes of tag, padded base64.
  assert.equal(signals.fromBase64(event.content).length, 12 + plain.length + 16);
  assert.match(event.content, /^[A-Za-z0-9+/]+={0,2}$/);
  assert.equal(event.content.length % 4, 0);
  assert.match(event.id, /^[0-9a-f]{64}$/);
  assert.match(event.sig, /^[0-9a-f]{128}$/);

  const offer = await signals.seal(signals.offer(other, '00000000000000f1', 'v=0', 'Bob'), room, device, guestNow);
  assert.equal(
    await decrypt(offer, room),
    `{"link":"00000000000000f1","name":"Bob","sdp":"v=0","t":"offer","to":"${other}","v":1}`,
  );
  const answer = await signals.seal(signals.answer(other, '00000000000000f2', 'v=0', 'Bob'), room, device, guestNow);
  assert.equal(
    await decrypt(answer, room),
    `{"link":"00000000000000f2","name":"Bob","sdp":"v=0","t":"answer","to":"${other}","v":1}`,
  );
  assert.equal(await decrypt(await signals.seal(signals.leave(), room, device, guestNow), room), '{"t":"leave","v":1}');

  // Python: hashlib.sha256(json.dumps([0, pubkey, 1800000000, 24810, [["h", id]],
  //   "a2FubnUgZ3Vlc3Q/"], separators=(",", ":")).encode()).hexdigest()
  const plainEvent = await signals.signed('a2FubnUgZ3Vlc3Q/', room, device, guestNow);
  assert.equal(plainEvent.id, 'e460b0ad85847180591c252c7904e8cf2489c53a71d0edd93d714b72624a570e');
  assert.equal(await signals.isSound(plainEvent, roomId), true);
  assert.equal(signals.cutName('x'.repeat(40)).length, 32);
  assert.equal(signals.cutName('\u{1F600}'.repeat(40)), '\u{1F600}'.repeat(32));
});

// The same names as aNameIsShownInOneLine in guest_room_tests.cpp.
test('a name is shown in one line', () => {
  const shown = [
    ['Alice', 'Alice'],
    ['  Alice\n\n\n B.\t', 'Alice B.'],
    ['A\u0000\u001b\u0085\u2028\u3000B', 'A B'],
    // Text turned to run from right to left, and what isolates it.
    ['Alice\u202e\u2066ecilA', 'Alice ecilA'],
    // A family of three people and a heart, which characters that show nothing join.
    ['\u{1F468}\u200d\u{1F469}\u200d\u{1F467} \u2764\ufe0f', '\u{1F468}\u200d\u{1F469}\u200d\u{1F467} \u2764\ufe0f'],
    ['', ''],
    [' \r\n\t ', ''],
    ['\u200b \u2060\ufeff', ''],
    // A byte order mark shows nothing, yet is no space.
    ['\ufeff Alice\ufeff', '\ufeff Alice\ufeff'],
    ['\u3164', ''],
    ['\u{e0041}', ''],
  ];
  for (const [name, line] of shown) assert.equal(signals.shownName(name), line, JSON.stringify(name));
  // What is cut is what would show.
  assert.equal(signals.cutName(`${'\n'.repeat(40)}Alice`), 'Alice');
});

test('a changed event is dropped', async () => {
  const room = await visitedRoom();
  const event = await signals.seal(signals.join('Alice'), room, device, guestNow);
  const leave = await signals.seal(signals.leave(), room, device, guestNow);
  const changed = [
    { ...event, content: leave.content },
    { ...event, sig: leave.sig },
    { ...event, pubkey: other },
    { ...event, created_at: guestNow + 1 },
    { ...event, tags: [['h', roomId], ['p', other]] },
    { ...event, tags: [['h', roomId, 'x']] },
    { ...event, tags: [] },
    { ...event, kind: 1 },
    { ...event, id: event.id.toUpperCase() },
    { ...event, created_at: '1800000000' },
    null,
    // Signed at a time past the largest whole number the page holds safely, either way.
    await signals.signed(event.content, room, device, 2 ** 53),
    await signals.signed(event.content, room, device, -(2 ** 53)),
  ];
  for (const each of changed) assert.equal(await signals.isSound(each, roomId), false);
  assert.equal(await signals.isSound(event, '0'.repeat(64)), false);
  for (const at of [Number.MAX_SAFE_INTEGER, Number.MIN_SAFE_INTEGER])
    assert.equal(await signals.isSound(await signals.signed(event.content, room, device, at), roomId), true);

  // A content changed and signed anew is a sound event that does not decrypt.
  const bytes = signals.fromBase64(event.content);
  bytes[bytes.length - 1] ^= 1;
  const flipped = await signals.signed(signals.toBase64(bytes), room, device, guestNow);
  assert.equal(await signals.isSound(flipped, roomId), true);
  assert.equal(await signals.open(flipped, room), null);
  // One device's content under another device's key: the key is part of what was sealed.
  const stolen = await signals.signed(event.content, room, signals.makeDeviceKey(), guestNow);
  assert.equal(await signals.isSound(stolen, roomId), true);
  assert.equal(await signals.open(stolen, room), null);
  // The same words under another room's key.
  assert.equal(await signals.open(event, await elsewhereRoom()), null);
  assert.equal(await signals.open({ ...event, content: 'not base64' }, room), null);
});

test('only what the spec lets parse is a signal', () => {
  const key = other;
  const parsed = (fields) => signals.parse(JSON.stringify({ v: 1, ...fields }));
  assert.deepEqual(parsed({ t: 'join', name: 'Alice' }).signal, signals.join('Alice'));
  assert.deepEqual(signals.parse('{"t":"join","name":"Alice","v":1}').signal, signals.join('Alice'));
  assert.deepEqual(parsed({ t: 'offer', to: key, link: '00000000000000f1', sdp: 'v=0', name: 'Bob' }).signal,
    signals.offer(key, '00000000000000f1', 'v=0', 'Bob'));
  assert.deepEqual(parsed({ t: 'answer', to: key, link: '00000000000000f1', sdp: 'v=0', name: 'Bob' }).signal,
    signals.answer(key, '00000000000000f1', 'v=0', 'Bob'));
  // An offer and an answer without a name, from an app built before 2026-12-23.
  assert.deepEqual(parsed({ t: 'offer', to: key, link: '00000000000000f1', sdp: 'v=0' }).signal,
    signals.offer(key, '00000000000000f1', 'v=0', ''));
  assert.deepEqual(parsed({ t: 'answer', to: key, link: '00000000000000f1', sdp: 'v=0' }).signal,
    signals.answer(key, '00000000000000f1', 'v=0', ''));
  assert.deepEqual(parsed({ t: 'mute', device: key, on: true, at: 5 }).signal, { t: 'mute', device: key, on: true, at: 5 });
  assert.deepEqual(parsed({ t: 'end', host: { key, sig: 'ab' } }).host, { key, sig: 'ab' });
  // A name is 32 code points at most, not 32 UTF-16 units.
  const long = '\u{1F600}'.repeat(32);
  assert.equal(parsed({ t: 'join', name: long }).signal.name, long);
  assert.equal(parsed({ t: 'answer', to: key, link: '00000000000000f1', sdp: 'v=0', name: long }).signal.name, long);

  const refused = [
    'not json',
    '[]',
    'null',
    '{"t":"join","name":"Alice"}',
    '{"t":"join","name":"Alice","v":2}',
    '{"t":"join","name":"Alice","v":"1"}',
    '{"t":"nope","v":1}',
    '{"v":1}',
  ];
  for (const text of refused) assert.equal(signals.parse(text), null, text);
  const refusedFields = [
    { t: 'join' },
    { t: 'join', name: 'x'.repeat(33) },
    { t: 'join', name: 7 },
    { t: 'offer', to: key, link: '00000000000000f1', sdp: 'v=0', name: 'x'.repeat(33) },
    { t: 'answer', to: key, link: '00000000000000f1', sdp: 'v=0', name: 'x'.repeat(33) },
    { t: 'offer', to: key.toUpperCase(), link: '00000000000000f1', sdp: 'v=0' },
    { t: 'offer', to: key, link: '00000000000000f', sdp: 'v=0' },
    { t: 'offer', to: key, link: '00000000000000f1', sdp: '' },
    { t: 'answer', to: key, link: '00000000000000f1', sdp: 'x'.repeat(32769) },
    { t: 'answer', to: key, link: '00000000000000f1' },
    { t: 'remove' },
    { t: 'remove', device: 'ab' },
    { t: 'mute', device: key, on: true },
    { t: 'mute', device: key, at: 5 },
    { t: 'mute', device: key, on: 'yes', at: 5 },
    { t: 'mute', device: key, on: true, at: -1 },
    { t: 'mute', device: key, on: true, at: 1.5 },
    { t: 'mute', device: key, on: true, at: Number.MAX_SAFE_INTEGER + 1 },
    { t: 'end', host: { key } },
    { t: 'end', host: { key, sig: null } },
    { t: 'join', name: null },
  ];
  for (const fields of refusedFields) assert.equal(parsed(fields), null, JSON.stringify(fields));
  // A field the spec names has its type whatever the signal, also one that does not use it.
  const wrong = {
    name: 7, to: 7, device: [], link: true, sdp: {}, on: 1, at: '5', host: 'ab', v: true,
  };
  const uses = [
    { t: 'join', name: 'Alice' },
    { t: 'leave' },
    { t: 'offer', to: key, link: '00000000000000f1', sdp: 'v=0' },
    { t: 'answer', to: key, link: '00000000000000f1', sdp: 'v=0' },
    { t: 'remove', device: key },
    { t: 'mute', device: key, on: true, at: 5 },
    { t: 'end' },
  ];
  for (const fields of uses) {
    assert.ok(parsed({ ...fields, unknown: 7 }), fields.t);
    for (const [field, value] of Object.entries(wrong))
      assert.equal(parsed({ ...fields, [field]: value }), null, `${fields.t} ${field}`);
    for (const at of [1.5, 2 ** 53, -(2 ** 53)]) assert.equal(parsed({ ...fields, at }), null);
  }
  // Read as a whole number, however it is written.
  assert.deepEqual(signals.parse('{"at":-1.0,"t":"leave","v":1.0}').signal, signals.leave());
  assert.ok(parsed({ t: 'answer', to: key, link: '00000000000000f1', sdp: 'x'.repeat(32768) }));
});

// The same texts as theReaderRefusesWhatOtherReadersReadInTwoWays in guest_room_tests.cpp.
test('the page and the apps read the same JSON', async () => {
  const leave = { signal: signals.leave(), host: null };
  const nested = (count) => `{"t":"leave","v":1,"x":${'['.repeat(count)}${']'.repeat(count)}}`;
  // A null field counts as absent, and one no rule names is passed over.
  for (const text of [
    '{"at":null,"host":null,"name":null,"t":"leave","v":1}',
    '{"t":"leave","v":1,"x":{"t":"end","v":2}}',
    '{"t":"leave","v":1,"x":[{"a":1},{"a":1}],"y":"\\ud83d\\ude00 \\"a\\": 1, \\"a\\": 2"}',
    nested(32),
  ])
    assert.deepEqual(signals.parse(text), leave, text);
  for (const text of [
    '{"t":"leave","t":"leave","v":1}',
    '{"t":"end","\\u0074":"leave","v":1}',
    '{"t":"leave","v":1,"x":{"a":1,"a":2}}',
    '{"t":"leave","v":1,"x":"\\ud83d"}',
    '{"t":"leave","v":1,"x":"\\ude00\\ud83d"}',
    '{"t":"leave","v":1,"\\ud83d":1}',
    '\ufeff{"t":"leave","v":1}',
    nested(33),
  ])
    assert.equal(signals.parse(text), null, text);

  // Bytes that are no UTF-8, and a byte order mark, which a decoder may leave out unasked.
  const room = await visitedRoom();
  const opened = async (bytes) => {
    const nonce = new Uint8Array(12);
    const additionalData = signals.fromHex(device.publicKey, 32);
    const box = await crypto.subtle.encrypt({ name: 'AES-GCM', iv: nonce, additionalData }, room.key, bytes);
    const content = signals.toBase64(Uint8Array.from([...nonce, ...new Uint8Array(box)]));
    return signals.open(await signals.signed(content, room, device, guestNow), room);
  };
  const plain = [...new TextEncoder().encode('{"t":"leave","v":1,"x":"y"}')];
  assert.deepEqual(await opened(Uint8Array.from(plain)), leave);
  assert.equal(await opened(Uint8Array.from([0xef, 0xbb, 0xbf, ...plain])), null);
  for (const bytes of [[0xff], [0xc0, 0x80], [0xe2, 0x82], [0xed, 0xa0, 0x80], [0xf4, 0x90, 0x80, 0x80]])
    assert.equal(await opened(Uint8Array.from([...plain.slice(0, -2), ...bytes, ...plain.slice(-2)])), null);
});
