// The rules of component 0x800d, marmot.group.account-devices.v1, as MDK 0.21.0 and the page's core
// each apply them to the same commits: whatever one of them takes and the other refuses splits a
// group. A crafter makes the commits. It runs only with KANNU_TEST_RELAY.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';
import {
  add,
  encodeAdminPolicyV1,
  encodeGroupProfileV1,
  encodeMessageRetentionV1,
  keyPackageOf,
  leafOf,
  propose,
  remove,
  removeData,
  requireAccountDevices,
  update,
  withEntry,
  wrap,
  ACCOUNT_DEVICES_COMPONENT_ID as DATA,
  GROUP_ADMIN_POLICY_COMPONENT_ID,
  GROUP_MESSAGE_RETENTION_COMPONENT_ID,
  GROUP_PROFILE_COMPONENT_ID,
} from '../build/marmot-crafting.js';
import { accountOf, inScene, requires } from './crafter.mjs';
import { relay } from './peers.mjs';

const byte = Uint8Array.of(1);
const retention = () => update(GROUP_MESSAGE_RETENTION_COMPONENT_ID, encodeMessageRetentionV1(60));
const rename = (name) => update(GROUP_PROFILE_COMPONENT_ID, encodeGroupProfileV1({ name, description: '' }));
const admins = (...accounts) =>
  update(GROUP_ADMIN_POLICY_COMPONENT_ID, encodeAdminPolicyV1(accounts));
// The crafter founds the group with a KeyPackage that lacks the support, so MDK leaves 0x800d out.
const without = { isFounder: true, flaws: { advertises: false } };
const packages = (count, account, flaws) =>
  Promise.all(Array.from({ length: count }, async () => add(await keyPackageOf(account, flaws))));
const addOf = async (account, flaws) => add(await keyPackageOf(account, flaws));

describe('0x800d by MDK and by the page', { concurrency: true, skip: !relay }, () => {
  test('a member who is no admin adds and removes devices of its own account, and changes nothing else', inScene({}, async (scene, crafter) => {
    const { account, id } = crafter;
    const { host, web } = scene;
    assert.ok(requires(crafter.state));
    const other = crafter.leavesOf(web.id)[0];

    await scene.refused('an add of another account', [await addOf(accountOf())]);
    await scene.refused('an add of another member\'s device', [await addOf({ pubkey: web.id, signer: web.member.signer })]);
    await scene.refused('a removal of another member', [remove(other)]);
    await scene.refused('an own add beside another account\'s', [await addOf(account), await addOf(accountOf())]);
    await scene.refused('an own add beside a removal of another', [await addOf(account), remove(other)]);
    await scene.refused('an own add beside a change of the group\'s data', [await addOf(account), retention()]);
    await scene.refused('a change of the group\'s name', [rename('Taken over')]);
    await scene.refused('a change of the required list', [requireAccountDevices(crafter.state, false)]);

    let now = await scene.taken('an own add', [await addOf(account)]);
    assert.equal(now.devices[id], 2);
    const second = crafter.leavesOf(id).find((leaf) => leaf !== leafOf(crafter.state));
    now = await scene.taken('an own add and an own removal at once', [await addOf(account), remove(second)]);
    assert.equal(now.devices[id], 2);
    const third = crafter.leavesOf(id).find((leaf) => leaf !== leafOf(crafter.state));
    now = await scene.taken('an own removal', [remove(third)]);
    assert.equal(now.devices[id], 1);
    assert.equal(now.devices[host.id], 1);
    await scene.taken('a commit with no proposal', []);
  }));

  test('a member adds no device by reference or with a flaw', inScene({}, async (scene, crafter) => {
    const { account, id } = crafter;
    const before = crafter.state;
    const { message, newState } = await propose(before, await addOf(account));
    await crafter.put(await wrap(message, before));
    crafter.state = newState;
    await scene.refused('an own add by reference', []);
    crafter.state = before;

    await scene.refused('a device without the support', [await addOf(account, { advertises: false })]);
    await scene.refused('a device with data in its leaf', [await addOf(account, { leafData: true })]);
    await scene.refused('a device with data in its KeyPackage', [await addOf(account, { packageData: true })]);
    await scene.refused('data in its own new leaf', [], {
      leafNodePatch: { extensions: withEntry(crafter.leaf.extensions) },
    });

    const now = await scene.taken('an own add', [await addOf(account)]);
    assert.equal(now.devices[id], 2);
  }));

  test('an account has at most 20 devices', inScene({}, async (scene, crafter) => {
    const { account, id } = crafter;
    await scene.refused('21 at once', await packages(20, account));
    let now = await scene.taken('20', await packages(19, account));
    assert.equal(now.devices[id], 20);
    await scene.refused('a 21st', await packages(1, account));
    const second = crafter.leavesOf(id).find((leaf) => leaf !== leafOf(crafter.state));
    now = await scene.taken('one in the place of another', [remove(second), await addOf(account)]);
    assert.equal(now.devices[id], 20);
  }));

  test('an admin keeps to the rules on data, support and the required list', inScene({}, async (scene, crafter) => {
    const { host, group, web } = scene;
    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    await crafter.follow();
    const { state } = crafter;

    await scene.refused('a member without the support', [await addOf(accountOf(), { advertises: false })]);
    await scene.refused('a member with data in its leaf', [await addOf(accountOf(), { leafData: true })]);
    await scene.refused('a member with data in its KeyPackage', [await addOf(accountOf(), { packageData: true })]);
    await scene.refused('data written in the group', [update(DATA, byte)]);
    await scene.refused('the requirement dropped', [requireAccountDevices(state, false)]);
    await scene.refused('a 21st device of another', await packages(20, { pubkey: web.id, signer: web.member.signer }));

    await scene.taken('the same required list again', [requireAccountDevices(state)]);
    const newcomer = accountOf();
    let now = await scene.taken('a member and an own device beside a new name', [
      await addOf(newcomer),
      await addOf(crafter.account),
      rename('Renamed'),
    ]);
    assert.equal(now.devices[newcomer.pubkey], 1);
    assert.equal(now.devices[crafter.id], 2);
    assert.equal(web.member.group(group).name, 'Renamed');
    now = await scene.taken('a second device of another member', [await addOf({ pubkey: web.id, signer: web.member.signer })]);
    assert.equal(now.devices[web.id], 2);
  }));

  test('without the requirement a member has no word on its own devices, and an admin activates it once every leaf has the support', inScene(without, async (scene, crafter) => {
    const { host, group, web } = scene;
    assert.ok(!requires(crafter.state));
    await scene.refused('an own add', [await addOf(crafter.account)]);
    await scene.refused('an activation by a member', [requireAccountDevices(crafter.state)]);
    await scene.refused('an activation with an own add', [
      requireAccountDevices(crafter.state),
      await addOf(crafter.account),
    ]);

    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    await crafter.follow();
    await scene.refused('an activation while a leaf lacks the support', [requireAccountDevices(crafter.state)]);
    await scene.taken('data under the unknown id', [update(DATA, byte)]);
    // As when a member updates its app.
    await scene.taken('a new leaf with the support', [], { leafNodePatch: { extensions: await crafter.supportingLeaf() } });
    await scene.refused('an activation over old data', [requireAccountDevices(crafter.state)]);
    await scene.taken('an activation that removes the old data', [
      requireAccountDevices(crafter.state),
      removeData(DATA),
    ]);
    assert.ok(requires(await web.leaves(group)));
    const now = await scene.taken('an own add after it', [await addOf(crafter.account)]);
    assert.equal(now.devices[crafter.id], 2);
  }));

  test('without the requirement an admin may add devices that the rules would refuse', inScene(without, async (scene, crafter) => {
    const { host, group } = scene;
    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    await crafter.follow();
    await scene.taken('a member with data in its leaf and KeyPackage', [
      await addOf(accountOf(), { leafData: true, packageData: true }),
    ]);
    const now = await scene.taken('21 devices of one account', await packages(21, accountOf()));
    assert.equal(Math.max(...Object.values(now.devices)), 21);
    await scene.refused('an activation with 21 devices of one account', [requireAccountDevices(crafter.state)]);
  }));
});
