// What the people of the groups are called.
import assert from 'node:assert/strict';
import test from 'node:test';
import { generateSecretKey, signerOf } from '../keys.js';
import { LONGEST, Names, cleanName, isTooLong, nameIn, shortKey, shownName } from '../names.js';
import { pseudonym } from '../pseudonyms.js';

const account = signerOf(generateSecretKey()).id;
const profile = (content, at = 1) => ({ pubkey: account, content, created_at: at });
const store = (values = {}) => ({ values, value: (name) => values[name], setValue: async (name, value) => (values[name] = value) });

test('a name is shown without what hides in it or turns the text around it', () => {
  assert.equal(shownName('  Sam\n\tof  the\u202egroup\u2066 '), 'Sam of the group');
  assert.equal(shownName('\u200b\u202e'), '');
  assert.equal(shownName('<img src=x onerror=alert(1)>'), '<img src=x onerror=alert(1)>');
  // Emoji joined with U+200D stay one.
  assert.equal(shownName('👩‍🚀'), '👩‍🚀');
  assert.equal(shownName('🐾'.repeat(61)), `${'🐾'.repeat(60)}...`);
  for (const none of [undefined, null, 5, {}, ['Sam']]) assert.equal(shownName(none), '');
  // A name that is typed is cleaned the same way and refused, not cut, when it is too long.
  assert.equal(cleanName(' \u202eSam\n'), 'Sam');
  assert.deepEqual([LONGEST, LONGEST + 1].map((count) => isTooLong('🐾'.repeat(count))), [false, true]);
});

test('the display name comes before the name, and what is no profile gives none', () => {
  assert.equal(nameIn('{"display_name":"Sam","name":"sam1"}'), 'Sam');
  assert.equal(nameIn('{"display_name":" ","name":"sam1"}'), 'sam1');
  for (const none of ['', 'x', 'null', '[]', '5', '{"name":5}']) assert.equal(nameIn(none), '', none);
});

test('a name is asked for once, kept, and asked for again after hours', async () => {
  let now = 0;
  const asked = [];
  const relays = { newest: async (_, id) => (asked.push(id), profile(`{"name":"Sam ${asked.length}"}`, asked.length)) };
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
  const kept = store({ names: { [account]: { name: 'Sam', at: 1 } } });
  const names = new Names({ relays, home: [], store: kept, log: (line) => lines.push(line) });
  await names.want([account]);
  isDown = false;
  await names.want([account]);
  assert.equal(names.of(account), 'Sam');
  assert.deepEqual(lines, ['a name was not found out: no answer']);
  // Someone who took their name away is shown by the one made from their key.
  relays.newest = async () => profile('{}', 2);
  names.asked.clear();
  await names.want([account]);
  assert.deepEqual([names.of(account), names.chosen(account)], [pseudonym(account), '']);
});

test('an older profile never takes the place of a newer one', async () => {
  let answer;
  const relays = { newest: () => new Promise((resolve) => (answer = resolve)) };
  const names = new Names({ relays, home: [], store: store() });
  // The question is on its way while the person takes another name.
  const asking = names.want([account]);
  await names.take([profile('{"name":"Alex"}', 2)]);
  answer(profile('{"name":"Sam"}', 1));
  await asking;
  assert.equal(names.of(account), 'Alex');
  await names.take([profile('{"name":"Robin"}', 3)]);
  assert.equal(names.of(account), 'Robin');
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

test('a name that someone followed takes is there at once, and only what they signed counts', async () => {
  const [sam, alex] = [1, 2].map(() => signerOf(generateSecretKey()));
  const asked = [];
  const relays = {
    subscription: (_, filter) => ({
      subscribe: ({ next }) => {
        const one = { authors: filter.authors, next, isOpen: true };
        asked.push(one);
        return { unsubscribe: () => (one.isOpen = false) };
      },
    }),
  };
  let changes = 0;
  const names = new Names({ relays, home: [], store: store(), onChange: () => (changes += 1) });
  // As it comes from a relay: the library marks an event it signed or checked as good.
  const signed = async (who, name, at) =>
    JSON.parse(JSON.stringify(await who.signEvent({ kind: 0, tags: [], content: JSON.stringify({ name }), created_at: at })));
  names.follow([]);
  assert.deepEqual(asked, []);
  names.follow([sam.id]);
  names.follow([sam.id, sam.id]);
  assert.equal(asked.length, 1);
  const first = await signed(sam, 'Sam', 5);
  const forged = { ...first, content: '{"name":"Forged"}', created_at: 9 };
  asked[0].next(first);
  asked[0].next(await signed(sam, 'Old', 4));
  asked[0].next(forged);
  asked[0].next(await signed(alex, 'Alex', 5));
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.deepEqual([names.of(sam.id), names.chosen(alex.id), changes], ['Sam', '', 1]);
  names.follow([alex.id, sam.id]);
  names.follow([sam.id, alex.id]);
  assert.deepEqual([asked.length, asked[0].isOpen, asked[1].authors.length], [2, false, 2]);
  asked[1].next(await signed(alex, 'Alex', 5));
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.equal(names.chosen(alex.id), 'Alex');
  names.follow([]);
  assert.equal(asked[1].isOpen, false);
});
