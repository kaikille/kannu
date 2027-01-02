// Leaving a group, taking the KeyPackage back and sending a message again, against the apps' own
// library over a relay. It runs only with KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { AppMember, WebMember, bringIn, relay, until, wait } from './peers.mjs';

const options = { skip: relay ? false : 'KANNU_TEST_RELAY names no relay' };
let host;

before(async () => {
  if (relay) host = await AppMember.start('host');
});
after(() => host?.stop());

async function groupWith(t, name, ...webs) {
  t.after(() => webs.forEach((web) => web.stop()));
  const group = await host.do('create', { name });
  for (const web of webs) await bringIn(host, web, group);
  return group;
}

const membersAt = async (member, group) => {
  const roster = await member.roster(group);
  return roster.members ?? Object.keys(roster.devices);
};
const isGoneAt = (member, group, who) =>
  until(`${member.name} sees ${who.name} gone`, async () => !(await membersAt(member, group)).includes(who.id), 40);
const chatsAt = async (member, group) =>
  member instanceof AppMember
    ? (await member.do('events', { group })).filter((one) => one.kind === 9)
    : member.events.filter((one) => one.group === group && one.kind === 9);

test('a member leaves, and both sides go on without them', options, async (t) => {
  const [web, stays] = await Promise.all(['web', 'stays'].map((name) => WebMember.start(name)));
  const group = await groupWith(t, 'Leaving', web, stays);
  await web.member.leave(group);
  assert.equal(web.member.group(group), null);
  await Promise.all([isGoneAt(host, group, web), isGoneAt(stays, group, web)]);
  await host.do('send', { group, text: 'after' });
  await until('the one who stays reads on', async () => (await chatsAt(stays, group)).some((one) => one.content === 'after'));
  assert.equal(web.events.some((one) => one.content === 'after'), false);
});

test('an admin beside another leaves, and is an admin no more', options, async (t) => {
  const web = await WebMember.start('web');
  const group = await groupWith(t, 'Two admins', web);
  await host.do('promote', { group, member: web.id });
  await until('the page is an admin', () => web.member.group(group).admins.includes(web.id));
  assert.equal(web.member.isOnlyAdmin(group), false);
  await web.member.leave(group);
  await isGoneAt(host, group, web);
  // The host is an admin still: it can bring somebody in.
  const next = await WebMember.start('next');
  t.after(() => next.stop());
  await bringIn(host, next, group);
  assert.deepEqual(next.member.group(group).admins, [host.id]);
});

test('the only admin of a group with others cannot leave it', options, async (t) => {
  const web = await WebMember.start('web');
  t.after(() => web.stop());
  const group = await web.member.create('Mine');
  assert.equal(web.member.isOnlyAdmin(group), false);
  assert.equal(await web.member.invite(group, host.id), 'added');
  // Whoever the page brings in is an admin too, so there is one left.
  assert.equal(web.member.isOnlyAdmin(group), false);
  await web.member.changeGroup(group, { adminPubkeys: [web.id] });
  assert.equal(web.member.isOnlyAdmin(group), true);
  await assert.rejects(web.member.leave(group), /only admin/);
  assert.equal(web.member.group(group).isIn, true);
});

test('a group deleted at the page is over for everyone in it, an app included', options, async (t) => {
  const [web, stays] = await Promise.all(['web', 'stays'].map((name) => WebMember.start(name)));
  const group = await groupWith(t, 'Deleted', web, stays);
  await assert.rejects(web.member.deleteGroup(group));
  assert.equal(web.member.group(group).isIn, true);
  await host.do('promote', { group, member: web.id });
  await until('the page is an admin', () => web.member.group(group).admins.includes(web.id));
  await web.member.deleteGroup(group);
  assert.equal(web.member.group(group), null);
  await until('the app knows', async () => !(await host.roster(group)).isIn, 40);
  await until('the other page knows', () => !stays.roster(group).isIn, 40);
  // Nothing of it is left at a page that is opened again.
  web.member.stop();
  web.relays.close();
  web.store.close();
  await web.open();
  assert.equal(web.member.group(group), null);
});

test('a KeyPackage taken back is one nobody can invite by', options, async (t) => {
  const web = await WebMember.start('web');
  const group = await groupWith(t, 'Before', web);
  await web.member.takeBack();
  const other = await host.do('create', { name: 'After' });
  const outcome = await host.do('invite', { group: other, member: web.npub }).catch((error) => error.message);
  assert.notEqual(outcome, 'added');
  const here = await WebMember.start('here');
  t.after(() => here.stop());
  const own = await here.member.create('Page');
  assert.equal(await here.member.invite(own, web.id), 'notReachable');
  // It is in the group it was in.
  await web.member.sendText(group, 'still here');
  await until('the host has it', async () => (await chatsAt(host, group)).some((one) => one.content === 'still here'));
});

test('a message sent twice as the same event shows once on both sides', options, async (t) => {
  const [web, stays] = await Promise.all(['web', 'stays'].map((name) => WebMember.start(name)));
  const group = await groupWith(t, 'Again', web, stays);
  const event = web.member.write(9, 'once');
  await web.member.send(group, event);
  await until('the host has it', async () => (await chatsAt(host, group)).length === 1);
  await web.member.send(group, event);
  await web.member.sendText(group, 'last');
  const isLast = (one) => one.content === 'last';
  await until('both have the last', async () => (await chatsAt(host, group)).some(isLast) && (await chatsAt(stays, group)).some(isLast));
  await wait(500);
  const shown = async (member) => new Set((await chatsAt(member, group)).map((one) => one.id)).size;
  assert.deepEqual([await shown(host), await shown(stays)], [2, 2]);
  assert.equal((await chatsAt(host, group)).length, 2);
  assert.equal((await stays.member.kept(group, [9])).length, 2);
});
