// The page's core against the apps' own library, over a relay, in a group the library made alone.
// It runs only with KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { pseudonym } from '../pseudonyms.js';
import { AppMember, WebMember, bringIn, relay, until } from './peers.mjs';

const options = { skip: relay ? false : 'KANNU_TEST_RELAY names no relay' };
let host, web, group;

before(async () => {
  if (!relay) return;
  host = await AppMember.start('host');
  web = await WebMember.start('web');
  group = await host.do('create', { name: 'Friends' });
});

after(async () => {
  web?.stop();
  await host?.stop();
});

const contentsAt = (member, kind = 9) =>
  member instanceof AppMember
    ? member.do('events', { group }).then((all) => all.filter((e) => e.kind === kind).map((e) => e.content))
    : Promise.resolve(member.events.filter((e) => e.group === group && e.kind === kind).map((e) => e.content));

const hears = (member, text, kind = 9) =>
  until(`${member.name} has "${text.slice(0, 40)}"`, async () => (await contentsAt(member, kind)).includes(text));

async function agree(...members) {
  await until('everyone is at the same epoch', async () => {
    const epochs = await Promise.all(members.map(async (one) => (await one.roster(group)).epoch));
    return epochs.every((epoch) => epoch === epochs[0]);
  });
}

test('a browser member joins a group the apps made alone', options, async () => {
  await bringIn(host, web, group);
  assert.equal(web.member.group(group).name, 'Friends');
  assert.deepEqual(web.member.group(group).members, [host.id, web.id].sort());
  await agree(host, web);
});

test('chat goes both ways', options, async () => {
  await host.do('send', { group, text: 'hello from the app' });
  await hears(web, 'hello from the app');
  await web.member.sendText(group, 'hello from the page');
  await hears(host, 'hello from the page');
});

test('the app shows the name that a person gives themselves on the page', options, async () => {
  const shows = (name) =>
    until(`the app shows ${name}`, async () => (await host.do('names', { group }))[web.id] === name);
  await shows('web');
  await web.member.rename('Robin');
  await shows('Robin');
  await web.member.rename('');
  await shows(pseudonym(web.id));
});

test('the events of the voice room pass both ways, an offer of 30 KB too', options, async () => {
  const offer = JSON.stringify({ v: 1, session: '0123456789abcdef', sdp: 'a=candidate\r\n'.repeat(2200) });
  assert.ok(offer.length > 30000);
  for (const kind of [4810, 4811, 4812, 4813, 4814]) {
    const content = kind === 4811 ? offer : JSON.stringify({ v: 1, session: '0123456789abcdef', kind });
    await host.do('event', { group, kind, content, tags: [['expiration', '4102444800']] });
    await hears(web, content, kind);
    await web.member.sendEvent(group, kind, content, [['expiration', '4102444800']]);
  }
  await until('the app has the page\'s five', async () =>
    (await host.do('events', { group })).filter((e) => e.sender === web.id && e.kind >= 4810).length === 5,
  );
  const arrived = (await host.do('events', { group })).filter((e) => e.sender === web.id && e.kind >= 4810);
  assert.deepEqual(arrived.map((e) => e.kind).sort(), [4810, 4811, 4812, 4813, 4814]);
  assert.equal(arrived.find((e) => e.kind === 4811).content, offer);
  assert.deepEqual(arrived[0].tags, [['expiration', '4102444800']]);
});

test('an app adds a member and takes it out', options, async () => {
  const other = await AppMember.start('other');
  try {
    assert.equal(await host.do('invite', { group, member: other.npub }), 'added');
    await until('the invitation is there', async () => (await other.do('invitations')).includes(group));
    await other.do('accept', { group });
    await until('the page sees the new member', () => web.roster(group).members.includes(other.id));
    await agree(host, web, other);
    await other.do('send', { group, text: 'hello from the third' });
    await hears(web, 'hello from the third');
    await web.member.sendText(group, 'welcome');
    await hears(other, 'welcome');
    await host.do('remove', { group, member: other.id });
    await until('the page sees it gone', () => !web.roster(group).members.includes(other.id));
    await agree(host, web);
    await web.member.sendText(group, 'only we two');
    await hears(host, 'only we two');
    assert.ok(!(await contentsAt(other)).includes('only we two'));
  } finally {
    await other.stop();
  }
});

test('the page, made an admin, adds a member and takes it out', options, async () => {
  const other = await AppMember.start('other');
  try {
    await assert.rejects(web.member.invite(group, other.id));
    await host.do('promote', { group, member: web.id });
    await until('the page is an admin', () => web.member.group(group).admins.includes(web.id));
    assert.equal(await web.member.invite(group, other.id), 'added');
    await until('the invitation is there', async () => (await other.do('invitations')).includes(group));
    await other.do('accept', { group });
    await agree(host, web, other);
    assert.deepEqual((await host.roster(group)).devices, { [host.id]: 1, [web.id]: 1, [other.id]: 1 });
    await other.do('send', { group, text: 'brought in by the page' });
    await hears(web, 'brought in by the page');
    await hears(host, 'brought in by the page');
    await web.member.remove(group, other.id);
    await until('the app sees it gone', async () => !(other.id in (await host.roster(group)).devices));
    await until('the one taken out knows', async () => !(await other.roster(group)).isIn);
    await agree(host, web);
  } finally {
    await other.stop();
  }
});

test('the page is closed and opened again, and has what was said meanwhile', options, async () => {
  web.stop();
  await host.do('send', { group, text: 'while you were away' });
  await host.do('rename', { group, name: 'Old friends' });
  await host.do('send', { group, text: 'and after a change of the group' });
  await web.open();
  await hears(web, 'while you were away');
  await hears(web, 'and after a change of the group');
  assert.equal(web.member.group(group).name, 'Old friends');
  await agree(host, web);
  await web.member.sendText(group, 'back again');
  await hears(host, 'back again');
});

test('the app is closed and opened again', options, async () => {
  await host.do('restart');
  await web.member.sendText(group, 'are you back');
  await hears(host, 'are you back');
});

test('50 messages from each side at once all arrive, once each', options, async () => {
  const texts = (from) => Array.from({ length: 50 }, (_, n) => `${from} ${n}`);
  await Promise.all([
    ...texts('page').map((text) => web.member.sendText(group, text)),
    (async () => {
      for (const text of texts('app')) await host.do('send', { group, text });
    })(),
  ]);
  const got = async (member, from) => (await contentsAt(member)).filter((text) => text.startsWith(`${from} `));
  await until('the app has all 50', async () => (await got(host, 'page')).length >= 50, 60);
  await until('the page has all 50', async () => (await got(web, 'app')).length >= 50, 60);
  assert.deepEqual((await got(host, 'page')).sort(), texts('page').sort());
  assert.deepEqual((await got(web, 'app')).sort(), texts('app').sort());
  await agree(host, web);
});

test('a group the page makes takes an app', options, async () => {
  const own = await web.member.create('Made in a browser');
  assert.equal(await web.member.invite(own, host.id), 'added');
  await until('the invitation is there', async () => (await host.do('invitations')).includes(own));
  await host.do('accept', { group: own });
  await host.do('send', { group: own, text: 'nice group' });
  await until('the page has it', () => web.events.some((e) => e.group === own && e.content === 'nice group'));
  await web.member.sendText(own, 'thanks');
  await until('the app has it', async () =>
    (await host.do('events', { group: own })).some((e) => e.content === 'thanks'),
  );
});
