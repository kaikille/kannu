// Which of two commits from one epoch MDK 0.21.0 and the page's core settle on, and which Welcome
// each accepts. It runs only with KANNU_TEST_RELAY.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';
import {
  add,
  encodeGroupProfileV1,
  join,
  keyPackageOf,
  leafOf,
  remove,
  update,
  GROUP_PROFILE_COMPONENT_ID,
} from '../build/marmot-crafting.js';
import { Crafter, Scene, accountBefore, accountOf, inScene, requires } from './crafter.mjs';
import { AppMember, WebMember, relay, until, wait } from './peers.mjs';

const rename = (name) => update(GROUP_PROFILE_COMPONENT_ID, encodeGroupProfileV1({ name, description: '' }));

// Makes another crafter an admin of the scene's group, beside the first, and has both at one state.
async function withAdmin(scene, account) {
  const admin = new Crafter(account);
  await admin.publish();
  assert.equal(await scene.host.do('invite', { group: scene.group, member: admin.npub }), 'added');
  await admin.join();
  await scene.host.do('promote', { group: scene.group, member: admin.id });
  await scene.agree();
  await Promise.all([admin.follow(), scene.crafter.follow()]);
  return admin;
}

// Publishes two commits from one epoch, and returns which of them both sides end up with.
async function race(scene, first, second) {
  const before = await scene.agree();
  await scene.crafter.put(first.event);
  await scene.crafter.put(second.event);
  // Each may take the first and turn to the second later.
  await wait(3000);
  await scene.agree(before.epoch + 1);
  await scene.speak();
}

describe('two commits from one epoch', { concurrency: true, skip: !relay }, () => {
  for (const isOwnFirst of [true, false])
    test(`a member's own device gives way to an admin's commit that came ${isOwnFirst ? 'after' : 'before'} it`, async (t) => {
      // The member's account sorts first, so only the class of the commits decides against it.
      const adminAccount = accountOf();
      const scene = await Scene.open({ crafter: new Crafter(accountBefore(adminAccount.pubkey)) });
      t.after(() => scene.close());
      const admin = await withAdmin(scene, adminAccount);
      t.after(() => admin.stop());
      const { crafter, host, web, group } = scene;
      const own = await crafter.make([add(await keyPackageOf(crafter.account))]);
      const renaming = await admin.make([rename('The admin wins')]);
      await race(scene, ...(isOwnFirst ? [own, renaming] : [renaming, own]));
      assert.equal((await host.roster(group)).devices[crafter.id], 1);
      assert.equal(web.member.group(group).name, 'The admin wins');
    });

  test('an admin\'s own device gives way to another admin\'s other commit', async (t) => {
    const adminAccount = accountOf();
    const scene = await Scene.open({ crafter: new Crafter(accountBefore(adminAccount.pubkey)) });
    t.after(() => scene.close());
    const { crafter, host, web, group } = scene;
    const admin = await withAdmin(scene, adminAccount);
    t.after(() => admin.stop());
    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    await Promise.all([admin.follow(), crafter.follow()]);
    const own = await crafter.make([add(await keyPackageOf(crafter.account))]);
    await race(scene, own, await admin.make([rename('The admin wins')]));
    assert.equal((await host.roster(group)).devices[crafter.id], 1);
    assert.equal(web.member.group(group).name, 'The admin wins');
  });

  test('two members\' own devices are settled the same by both', inScene({}, async (scene, crafter, t) => {
    const other = new Crafter();
    t.after(() => other.stop());
    await other.publish();
    const { host, group } = scene;
    assert.equal(await host.do('invite', { group, member: other.npub }), 'added');
    await other.join();
    await scene.agree();
    await crafter.follow();
    for (const isTurned of [false, true]) {
      const commits = [
        await crafter.make([add(await keyPackageOf(crafter.account))]),
        await other.make([add(await keyPackageOf(other.account))]),
      ];
      await race(scene, ...(isTurned ? commits.reverse() : commits));
      const { devices } = await host.roster(group);
      const lower = crafter.id < other.id ? crafter : other;
      assert.equal(devices[lower.id], isTurned ? 3 : 2, 'the lower account wins');
      // Both go on from the commit that won.
      const won = commits.find((made) => made.newState.privatePath.leafIndex === lower.state.privatePath.leafIndex);
      for (const one of [crafter, other]) {
        for (const made of commits) if (made !== won) one.seen.add(made.event.id);
        if (one === lower) {
          one.seen.add(won.event.id);
          one.state = won.newState;
        } else await one.follow();
      }
    }
  }));

  test('two devices of one account that take each other out are settled the same by both', inScene({}, async (scene, crafter) => {
    const sibling = await keyPackageOf(crafter.account);
    const added = await crafter.make([add(sibling)]);
    const before = await scene.agree();
    await crafter.publishMade(added);
    await scene.agree(before.epoch + 1);
    crafter.state = added.newState;
    const second = new Crafter(crafter.account);
    second.state = (await join(added.welcome.welcome, sibling)).state;
    const [firstLeaf, secondLeaf] = [leafOf(crafter.state), leafOf(second.state)];
    await race(scene, await crafter.make([remove(secondLeaf)]), await second.make([remove(firstLeaf)]));
    second.stop();
    assert.equal((await scene.host.roster(scene.group)).devices[crafter.id], 1);
  }));
});

describe('a Welcome', { concurrency: true, skip: !relay }, () => {
  test('from the account\'s own device is taken without an admin once 0x800d is required', inScene({}, async (scene, crafter, t) => {
    // Two more devices of the crafter's account, one on each side.
    const page = await WebMember.start('second', { key: crafter.account.key });
    t.after(() => page.stop());
    const app = await AppMember.start('third', { key: Buffer.from(crafter.account.key).toString('hex') });
    t.after(() => app.stop());
    const events = await until('both KeyPackages are there', async () => {
      const found = await crafter.relays.request([relay], { kinds: [30443], authors: [crafter.id] });
      return found.length === 3 ? found : null;
    });
    const mine = await crafter.packagesOf(events);
    assert.equal(mine.length, 2);
    const before = await scene.agree();
    const made = await crafter.make(mine.map(({ keyPackage }) => add({ publicPackage: keyPackage })));
    await crafter.publishMade(made);
    await scene.agree(before.epoch + 1);
    for (const { id } of mine) await crafter.welcome(made, crafter.id, id);
    const invitation = await until('the page is invited', async () => (await page.member.invitations())[0]);
    await page.member.accept(invitation.id);
    await until('the app is invited', async () => (await app.do('invitations')).includes(scene.group));
    await app.do('accept', { group: scene.group });
    const { devices, epoch } = await scene.agree();
    assert.equal(devices[crafter.id], 3);
    assert.equal(page.roster(scene.group).epoch, epoch);
    assert.equal((await app.roster(scene.group)).epoch, epoch);
    await page.member.sendText(scene.group, 'from the second device');
    await until('the third reads the second', async () =>
      (await app.do('events', { group: scene.group })).some((e) => e.content === 'from the second device'),
    );
  }));

  for (const flaws of [undefined, { advertises: false }])
    test(`from a member who is no admin is refused by a stranger${flaws ? ', without the requirement too' : ''}`, inScene({ flaws, isFounder: Boolean(flaws) }, async (scene, crafter, t) => {
      assert.equal(requires(crafter.state), !flaws);
      await refusedBy(scene, crafter, t, await AppMember.start('stranger'), await WebMember.start('strange page'));
    }));

  test('from the account\'s own device is refused without the requirement', inScene({ isFounder: true, flaws: { advertises: false } }, async (scene, crafter, t) => {
    const { key } = crafter.account;
    await refusedBy(
      scene, crafter, t,
      await AppMember.start('own app', { key: Buffer.from(key).toString('hex') }),
      await WebMember.start('own page', { key }),
    );
  }));

  async function refusedBy(scene, crafter, t, app, page) {
    t.after(() => app.stop());
    t.after(() => page.stop());
    for (const member of [app, page]) {
      const events = await until('the KeyPackages are there', async () => {
        const found = await crafter.relays.request([relay], { kinds: [30443], authors: [member.id] });
        return found.length ? found : null;
      });
      for (const { id, keyPackage } of await crafter.packagesOf(events)) {
        const made = await crafter.make([add({ publicPackage: keyPackage })]);
        await crafter.welcome(made, member.id, id);
      }
    }
    await until('the page has the Welcome', async () => (await page.member.client.invites.getUnread()).length);
    await wait(3000);
    // One made for the app's KeyPackage is no use to a page of the same account.
    const errors = [];
    for (const invite of await page.member.client.invites.getUnread())
      errors.push(await page.member.accept(invite.id).then(() => 'taken', (error) => error.message));
    const refusals = errors.filter((error) => !error.includes('No matching secret found'));
    assert.ok(refusals.length > 0);
    for (const error of refusals) assert.match(error, /Welcome signer must be an active admin/);
    assert.deepEqual(await app.do('invitations'), []);
    assert.equal(page.member.group(scene.group), null);
  }
});
