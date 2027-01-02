// The page's core against the apps' own library, over a relay, in a group the library made alone.
// It runs only with KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { pseudonym } from '../pseudonyms.js';
import { KIND, randomId, read, write } from '../signal.js';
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

test('whoever the page lets in may let others in and name the group, an app included', options, async () => {
  const [late, app] = [await WebMember.start('late'), await AppMember.start('late app')];
  try {
    const own = await web.member.create('Anna\'s room');
    assert.equal(await web.member.invite(own, late.id), 'added');
    const invitation = await until('the invitation is there', async () =>
      (await late.member.invitations()).find((one) => one.group === own),
    );
    await late.member.accept(invitation.id);
    await until('both are admins', () =>
      [web, late].every((one) => one.member.group(own)?.admins.length === 2),
    );
    await late.member.renameGroup(own, 'Friday');
    await until('the maker sees the new name', () => web.member.group(own).name === 'Friday');
    assert.equal(await late.member.invite(own, app.id), 'added');
    await until('the app has the invitation', async () => (await app.do('invitations')).includes(own));
    await app.do('accept', { group: own });
    // The app adds a member, so its library counts it as an admin.
    assert.equal(await app.do('invite', { group: own, member: host.npub }), 'added');
    await until('the page has all four', () => web.member.group(own).members.length === 4);
    await web.member.renameGroup(own, 'Saturday');
    await until('the newest name is there', () => late.member.group(own).name === 'Saturday');
    await late.member.remove(own, host.id);
    await until('an admin is taken out, and off the admins', () => {
      const { members, admins } = web.member.group(own);
      return members.length === 3 && !admins.includes(host.id);
    });
    await app.do('send', { group: own, text: 'still here' });
    await until('the page hears the app', () => web.events.some((e) => e.group === own && e.content === 'still here'));
    await web.member.leave(own);
    await until('the maker is gone', async () => !late.member.group(own).members.includes(web.id));
  } finally {
    late.stop();
    await app.stop();
  }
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

// What a browser with a camera section offers, made up: an app that was built before there was one has
// to take the voice and the screen of it as before, and says that it only receives on the last.
test('an app without cameras takes an offer that has a section for one', options, async () => {
  const section = (kind, mid, format, codec) => [
    `m=${kind} 9 UDP/TLS/RTP/SAVPF ${format}`, 'c=IN IP4 127.0.0.1', 'a=rtcp:9 IN IP4 127.0.0.1',
    'a=ice-ufrag:abcd', 'a=ice-pwd:abcdefghijklmnopqrstuvwx', `a=fingerprint:sha-256 ${Array(32).fill('AB').join(':')}`,
    'a=setup:actpass', `a=mid:${mid}`, 'a=sendrecv', 'a=rtcp-mux', `a=rtpmap:${format} ${codec}`,
  ];
  const sdp = [
    'v=0', 'o=- 1 2 IN IP4 127.0.0.1', 's=-', 't=0 0', 'a=group:BUNDLE 0 1 2',
    ...section('audio', 0, 111, 'opus/48000/2'), ...section('video', 1, 96, 'VP8/90000'), ...section('video', 2, 96, 'VP8/90000'), '',
  ].join('\r\n');
  const page = await WebMember.start('page');
  const own = await host.do('create', { name: 'Cameras' });
  await bringIn(host, page, own);
  const session = randomId();
  const seen = (kind) => page.events.find((e) => e.group === own && e.kind === kind && e.sender === host.id);
  const send = (signal) =>
    page.member.sendEvent(own, KIND[signal.type], write(signal, session), [['expiration', String(Math.floor(Date.now() / 1000) + 60)]]);
  await send({ type: 'join' });
  // The one who was in the room first makes the offer.
  await until('the app has the page\'s join', async () =>
    (await host.do('events', { group: own })).some((e) => e.kind === KIND.join && e.sender === page.id),
  );
  await host.do('room-join', { group: own });
  try {
    const joined = read(KIND.join, (await until('the app joins', () => seen(KIND.join))).content);
    const link = randomId();
    await send({ type: 'offer', to: { account: host.id, session: joined.session }, link, sdp });
    const { signal } = read(KIND.answer, (await until('the app answers', () => seen(KIND.answer))).content);
    assert.equal(signal.link, link);
    const ways = signal.sdp.split(/^m=/m).slice(1).map((one) => [one.split(' ')[0], /^a=(sendrecv|recvonly|sendonly|inactive)/m.exec(one)?.[1]]);
    assert.deepEqual(ways, [['audio', 'sendrecv'], ['video', 'sendrecv'], ['video', 'recvonly']]);
  } finally {
    await host.do('room-leave');
    page.stop();
  }
});
