// What the people of the groups are called.
import assert from 'node:assert/strict';
import test from 'node:test';
import { generateSecretKey, signerOf } from '../keys.js';
import { Names, nameIn, shortKey, shownName } from '../names.js';
import { pseudonym } from '../pseudonyms.js';

const account = signerOf(generateSecretKey()).id;
const store = (values = {}) => ({ values, value: (name) => values[name], setValue: async (name, value) => (values[name] = value) });

test('a name is shown without what hides in it or turns the text around it', () => {
  assert.equal(shownName('  Sam\n\tof  the\u202egroup\u2066 '), 'Sam of the group');
  assert.equal(shownName('\u200b\u202e'), '');
  assert.equal(shownName('<img src=x onerror=alert(1)>'), '<img src=x onerror=alert(1)>');
  // Emoji joined with U+200D stay one.
  assert.equal(shownName('👩‍🚀'), '👩‍🚀');
  assert.equal(shownName('🐾'.repeat(61)), `${'🐾'.repeat(60)}...`);
  for (const none of [undefined, null, 5, {}, ['Sam']]) assert.equal(shownName(none), '');
});

test('the display name comes before the name, and what is no profile gives none', () => {
  assert.equal(nameIn('{"display_name":"Sam","name":"sam1"}'), 'Sam');
  assert.equal(nameIn('{"display_name":" ","name":"sam1"}'), 'sam1');
  for (const none of ['', 'x', 'null', '[]', '5', '{"name":5}']) assert.equal(nameIn(none), '', none);
});

test('a name is asked for once, kept, and asked for again after hours', async () => {
  let now = 0;
  const asked = [];
  const relays = { newest: async (_, id) => (asked.push(id), { content: `{"name":"Sam ${asked.length}"}` }) };
  const kept = store();
  let changes = 0;
  const names = new Names({ relays, home: [], store: kept, now: () => now, onChange: () => (changes += 1) });
  assert.equal(names.of(account), pseudonym(account));
  assert.match(shortKey(account), /^npub1.{5}\.\.\..{4}$/);
  await names.want([account]);
  await names.want([account]);
  assert.deepEqual([asked.length, names.of(account), changes], [1, 'Sam 1', 1]);
  assert.equal(new Names({ relays, home: [], store: kept }).of(account), 'Sam 1');
  now += 6 * 3600 * 1000;
  await names.want([account]);
  assert.deepEqual([asked.length, names.of(account)], [2, 'Sam 2']);
});

test('a relay that does not answer changes no name and is asked again', async () => {
  let isDown = true;
  const relays = {
    newest: async () => {
      if (isDown) throw new Error('no answer');
      return null;
    },
  };
  const lines = [];
  const kept = store({ names: { [account]: 'Sam' } });
  const names = new Names({ relays, home: [], store: kept, log: (line) => lines.push(line) });
  await names.want([account]);
  isDown = false;
  await names.want([account]);
  assert.equal(names.of(account), 'Sam');
  assert.deepEqual(lines, ['a name was not found out: no answer']);
  // Someone who took their name away is shown by the one made from their key.
  relays.newest = async () => ({ content: '{}' });
  names.asked.clear();
  await names.want([account]);
  assert.equal(names.of(account), pseudonym(account));
});

test('someone without a name has the one that the apps show', () => {
  // The values that MDK's own tests hold it to.
  for (const [id, name] of [
    ['aa4fc8665f5696e33db7e1a572e3b0f5b3d615837b0f362dcb1c8068b098c7b4', 'Loyal Crane'],
    ['0'.repeat(64), 'Solar Mallard'],
    ['bb'.repeat(32), 'Wise Grouse'],
  ])
    assert.equal(pseudonym(id), name);
  const all = Array.from({ length: 4096 }, (_, i) => pseudonym(i.toString(16).padStart(64, '0')));
  assert.equal(new Set(all).size, 3663);
});
