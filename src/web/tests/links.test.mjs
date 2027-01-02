// Invite links without a group: what is written and read, and which knocks count.
import assert from 'node:assert/strict';
import test from 'node:test';
import { generateSecretKey, signerOf } from '../keys.js';
import { Doors, KIND, LASTS, isFor, knock, makeLink, read, signerFor, whoKnocks, write } from '../links.js';
import { settle } from './fakes.mjs';

const group = 'ab'.repeat(32);
const now = 1_800_000_000;

test('a link is read as it was written, in a whole address too, and nothing else is one', () => {
  const link = makeLink(group, now);
  assert.deepEqual(read(write(link)), link);
  assert.deepEqual(read(`https://kannu.test/?a=1#${write(link)}\n`), link);
  assert.deepEqual([link.until, isFor(link, group), isFor(link, 'cd'.repeat(32))], [now + LASTS, true, false]);
  for (const text of ['', '#', 'https://kannu.test/', write(link).slice(1), `${write(link)}A`, `${write(link)}=`, 'a b'])
    assert.equal(read(text), null);
});

test('a knock names who knocks to the holders of the link alone', async () => {
  const link = makeLink(group, now);
  const signer = signerOf(generateSecretKey());
  const event = await knock(link, signer, now);
  assert.equal(await whoKnocks(read(write(link)), event, now + 60), signer.id);
  assert.deepEqual([event.kind, event.tags], [KIND.knock, [['p', signerFor(link).id]]]);
  assert.notEqual(event.pubkey, signer.id);
  assert.ok(!JSON.stringify(event).includes(signer.id));
  assert.equal(await whoKnocks(makeLink(group, now), event, now), null);
  assert.equal(await whoKnocks({ ...link, until: link.until + 1 }, event, now), null);
});

test('a knock that is old, for another link or not signed by the account does not count', async () => {
  const [link, other] = [makeLink(group, now), makeLink(group, now)];
  const signer = signerOf(generateSecretKey());
  const event = await knock(link, signer, now);
  for (const at of [now - 601, now + 601]) assert.equal(await whoKnocks(link, event, at), null);
  const sealed = async (inner, door = link) => {
    const once = signerOf(generateSecretKey());
    return { pubkey: once.id, content: await once.nip44.encrypt(signerFor(door).id, JSON.stringify(inner)) };
  };
  const own = { kind: KIND.knock, created_at: now, tags: [['p', signerFor(link).id]], content: '' };
  const signed = await signer.signEvent(own);
  assert.equal(await whoKnocks(link, await sealed(signed), now), signer.id);
  assert.equal(await whoKnocks(other, await sealed(signed, other), now), null);
  const someone = signerOf(generateSecretKey()).id;
  for (const changed of [{ pubkey: someone }, { kind: 1 }, { created_at: 'soon' }, { sig: '0'.repeat(128) }])
    assert.equal(await whoKnocks(link, await sealed({ ...signed, ...changed }), now), null);
  assert.equal(await whoKnocks(link, await sealed(null), now), null);
});

// The doors of one group, with its members, what was told there and who was let in.
function doorsOf({ admins = ['me', 'ann'], members = ['me', 'ann', 'ben'] } = {}) {
  const all = { told: [], asked: [], letIn: [], clock: now, members };
  const service = {
    me: 'me',
    groups: () => [{ id: group, isIn: true, admins, members }],
    kept: async () => [],
    tell: async (_, content) => (all.told.push(content), { sender: 'me', content }),
    place: () => 0,
    letIn: async (_, account) => (all.letIn.push(account), members.push(account), 'added'),
  };
  const relays = {
    subscription: (_, filters) => ({
      subscribe: ({ next }) => {
        const asked = { filters, next, isOpen: true };
        all.asked.push(asked);
        return { unsubscribe: () => (asked.isOpen = false) };
      },
    }),
  };
  all.doors = new Doors({ service, relays, home: ['wss://a'], now: () => all.clock, turn: 0, after: (_, run) => run() });
  return all;
}

test('a link counts from an admin, for its own group and until it runs out', async () => {
  const all = doorsOf();
  const { doors } = all;
  const link = makeLink(group, now);
  const say = (one, sender = 'ann') => doors.receive({ group, sender, content: write(one) });
  say(link, 'ben');
  say(makeLink('cd'.repeat(32), now));
  say({ ...link, until: now + 2 * LASTS });
  say({ ...link, until: now });
  doors.receive({ group, sender: 'ann', content: 'nonsense' });
  assert.deepEqual([doors.of(group), all.asked], [[], []]);
  say(link);
  say(link);
  assert.deepEqual([doors.of(group), all.asked.length], [[link], 1]);
  assert.deepEqual(all.asked[0].filters, [{ kinds: [KIND.knock], '#p': [signerFor(link).id] }]);
  assert.equal(await doors.linkTo(group), write(link));
  all.clock = now + LASTS * 0.6;
  const next = await doors.linkTo(group);
  assert.notEqual(next, write(link));
  assert.deepEqual([all.told, all.asked.map((one) => one.isOpen)], [[next], [false, true]]);
  all.clock = now + LASTS;
  assert.deepEqual(doors.of(group).map(write), [next]);
});

test('a knock lets its account in once and tells it of the links', async () => {
  const all = doorsOf();
  const link = makeLink(group, now);
  all.doors.receive({ group, sender: 'ann', content: write(link) });
  const signer = signerOf(generateSecretKey());
  for (let i = 0; i < 3; i++) all.asked[0].next(await knock(link, signer, now));
  await settle();
  all.asked[0].next(await knock(link, signer, now));
  all.asked[0].next({ ...(await knock(link, signer, now)), tags: [] });
  await settle();
  assert.deepEqual([all.letIn, all.told], [[signer.id], [write(link)]]);
  all.clock = link.until;
  all.asked[0].next(await knock(link, signerOf(generateSecretKey()), all.clock));
  await settle();
  assert.equal(all.letIn.length, 1);
});

test('someone who is no admin answers no knock', () => {
  const all = doorsOf({ admins: ['ann'] });
  all.doors.receive({ group, sender: 'ann', content: write(makeLink(group, now)) });
  assert.deepEqual(all.asked, []);
});
