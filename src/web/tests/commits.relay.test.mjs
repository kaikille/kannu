// What MLS itself asks of a commit, as MDK 0.21.0 and the page's core each apply it: proposals that
// repeat, and the keys, capabilities, extensions and lifetimes of what a commit brings. Whatever one
// of them takes and the other refuses splits a group. A crafter makes the commits. It runs only with
// KANNU_TEST_RELAY.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';
import {
  add,
  defaultCapabilities,
  encodeGroupProfileV1,
  engineOf,
  extensionOf,
  getPubkeyLeafNodeIndexes,
  ingest,
  keyPackageOf,
  leafDictionaryOf,
  leafOf,
  pathKeys,
  propose,
  remove,
  requiredListExtensions,
  selfRemoveProposalType,
  update,
  withEntry,
  wrap,
  GROUP_PROFILE_COMPONENT_ID,
} from '../build/marmot-crafting.js';
import { Crafter, inScene } from './crafter.mjs';
import { AppMember, relay, until, wait } from './peers.mjs';

const APPLICATION_ID = 1;
const RATCHET_TREE = 2;
const REQUIRED_CAPABILITIES = 3;
const EXTERNAL_PUB = 4;
const LAST_RESORT = 0x0a;
const FILLER = 0x1a1a;
const UNKNOWN = 0xf123;
const LAST_RESORT_MARK = 4;
const DAY = 86400n;

const none = new Uint8Array();
const now = () => BigInt(Math.floor(Date.now() / 1000));
// By default a leaf lists each filler with a chance of 1 in 10.
const listing = (...types) => {
  const extensions = defaultCapabilities().extensions.filter((type) => type !== FILLER);
  return { extensions: [...extensions, ...types] };
};
const withByteAfter = ({ extensionType, extensionData }) =>
  extensionOf(extensionType, Uint8Array.of(...extensionData, 0));
const pairOf = ({ publicPackage, privatePackage }) => ({
  signKey: privatePackage.signaturePrivateKey,
  publicKey: publicPackage.leafNode.signaturePublicKey,
});

// A new signature key for a path's leaf: the pair and what makes the path show it.
async function newSignature({ account }) {
  const pair = pairOf(await keyPackageOf(account));
  const extensions = [await leafDictionaryOf(account, pair.publicKey)];
  return { pair, options: { leafNodePatch: { signatureKeyPair: pair, extensions } } };
}
const signatureOf = ({ leaf, state }) => ({
  signKey: state.signaturePrivateKey,
  publicKey: leaf.signaturePublicKey,
});

const scene = (run) =>
  inScene({}, async (scene, crafter) => {
    const own = async (options) => add(await keyPackageOf(crafter.account, options));
    const freshKey = async () => (await keyPackageOf(crafter.account)).publicPackage.initKey;
    const secondDevice = () => crafter.leavesOf(crafter.id).find((leaf) => leaf !== leafOf(crafter.state));
    await run({ scene, crafter, own, freshKey, secondDevice });
  });
const path = { leafNodePatch: {} };

// ts-mls checks a commit as it makes one. Here it makes one that gives a key of the crafter's leaf to
// another, while the crafter's tree shows a key in its place that nobody has.
async function hiding(crafter, key, run) {
  const { state } = crafter;
  const ratchetTree = state.ratchetTree.slice();
  const at = leafOf(state) * 2;
  const { leaf } = ratchetTree[at];
  ratchetTree[at] = { ...ratchetTree[at], leaf: { ...leaf, [key]: new Uint8Array(32).fill(9) } };
  crafter.state = { ...state, ratchetTree };
  await run();
  if (crafter.state.groupContext.epoch === state.groupContext.epoch) crafter.state = state;
}

// The crafter's tree with a change that its kept hashes do not show, so that the others still have the
// same tree by its hash.
function withNode(state, index, change) {
  const ratchetTree = state.ratchetTree.slice();
  const { parent } = ratchetTree[index];
  ratchetTree[index] = { ...ratchetTree[index], parent: { ...parent, ...change } };
  assert.ok(state.treeHashCache[index]);
  return { ...state, ratchetTree };
}

describe('a commit by MDK and by the page', { concurrency: true, skip: !relay }, () => {
  test('one proposal twice counts once, apart from a change of the group\'s data', scene(async ({ scene, crafter, own, secondDevice }) => {
    const { host, group } = scene;
    const device = await own();
    let after = await scene.taken('an add twice', [device, device]);
    assert.equal(after.devices[crafter.id], 2);
    after = await scene.taken('a removal twice', [remove(secondDevice()), remove(secondDevice())]);
    assert.equal(after.devices[crafter.id], 1);

    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    await crafter.follow();
    const rename = (name) => update(GROUP_PROFILE_COMPONENT_ID, encodeGroupProfileV1({ name, description: '' }));
    await scene.refused('a new name twice', [rename('One'), rename('One')]);
    await scene.refused('two new names', [rename('One'), rename('Two')]);
    const same = requiredListExtensions(crafter.state);
    const odd = structuredClone(same);
    odd.groupContextExtensions.extensions.push(extensionOf(APPLICATION_ID, Uint8Array.of(1, 7)));
    await scene.refused('an extension that is a leaf\'s in the group\'s', [odd]);
    await scene.taken('the group\'s extensions twice', [same, same]);
  }));

  test('the key of an added device is no member\'s and no other new one\'s', scene(async ({ scene, crafter, own, freshKey, secondDevice }) => {
    const { leaf } = crafter;
    const hosts = crafter.state.ratchetTree[0].leaf.hpkePublicKey;
    const key = await freshKey();
    await scene.refused('the init key of two', [await own({ initKey: key }), await own({ initKey: key })]);
    await scene.refused('the init key of one and the key of another', [await own({ initKey: key }), await own({ leafKey: key })]);
    await scene.refused('a member\'s key as init key', [await own({ initKey: hosts })]);
    await scene.refused('the committer\'s key as init key', [await own({ initKey: leaf.hpkePublicKey })], path);
    await hiding(crafter, 'hpkePublicKey', async () =>
      scene.refused('the key the committer gives up', [await own({ leafKey: leaf.hpkePublicKey })], path),
    );
    await scene.taken('a new path', []);
    const root = () => crafter.state.ratchetTree[3].parent.hpkePublicKey;
    await scene.taken('the root\'s key as init key', [await own({ initKey: root() })]);
    await scene.taken('a new path', []);
    await scene.taken('the root\'s key', [await own({ leafKey: root() })], path);
    const second = secondDevice();
    const gone = crafter.state.ratchetTree[second * 2].leaf.hpkePublicKey;
    await scene.taken('the key of a device removed beside it', [remove(second), await own({ leafKey: gone })]);
  }));

  test('the keys of a new path are no member\'s and no other new one\'s', scene(async ({ scene, crafter, own, freshKey }) => {
    await scene.taken('a second device', [await own()]);
    await scene.taken('a path', [], pathKeys());
    const { leaf, state } = crafter;
    const hosts = state.ratchetTree[0].leaf.hpkePublicKey;
    const root = state.ratchetTree[3].parent.hpkePublicKey;
    const key = await freshKey();
    await scene.refused('its leaf with a member\'s key', [], pathKeys(hosts));
    await scene.refused('its leaf with the key of an add', [await own({ leafKey: key })], pathKeys(key));
    await scene.refused('a node with a member\'s key', [], pathKeys(undefined, hosts));
    await scene.refused('a node with the key that the path replaces', [], pathKeys(undefined, leaf.hpkePublicKey));
    await scene.refused('a node with its leaf\'s key', [], pathKeys(key, key));
    await scene.refused('a node with the init key of an add', [await own({ initKey: key })], pathKeys(undefined, key));
    await scene.taken('a node with the old root\'s key', [], pathKeys(undefined, root));
  }));

  test('a signature key goes from the committer\'s old leaf to an added device, and no other way', scene(async ({ scene, crafter, own }) => {
    const one = await newSignature(crafter);
    await scene.refused('the path\'s new key in an add', [await own({ signatureKeyPair: one.pair })], one.options);
    const device = await own({ signatureKeyPair: signatureOf(crafter) });
    await hiding(crafter, 'signaturePublicKey', () => scene.taken('the key the path gives up', [device], one.options));
  }));

  test('a path may hold an encrypted secret for nobody', scene(async ({ scene, crafter }) => {
    const { state } = crafter;
    // The host's and the page's leaves share node 1, whose key both have, so one secret is enough.
    crafter.state = withNode(state, 1, { unmergedLeaves: [1] });
    const { commit } = await crafter.make([], path);
    const { nodes } = commit.publicMessage.content.commit.path;
    assert.deepEqual(nodes.map((node) => node.encryptedPathSecret.length), [2]);
    await scene.taken('a secret too many', [], path);
  }));

  test('the one whom a commit removes judges it as the others do', scene(async ({ scene, crafter, own, freshKey }) => {
    const { host, web, group } = scene;
    const other = await AppMember.start('other');
    try {
      await host.do('promote', { group, member: crafter.id });
      assert.equal(await host.do('invite', { group, member: other.npub }), 'added');
      await until('the invitation is there', async () => (await other.do('invitations')).includes(group));
      await other.do('accept', { group });
      const { epoch } = await scene.agree();
      await until('the other app is there too', async () => (await other.roster(group)).epoch === epoch);
      await crafter.follow();

      const devices = await Promise.all(Array.from({ length: 20 }, () => own()));
      const key = await freshKey();
      for (const [who, { id }] of [['the page', web], ['an app', other]]) {
        const gone = remove(crafter.leavesOf(id)[0]);
        await scene.refused(`a 21st device as ${who} goes`, [gone, ...devices]);
        await scene.refused(`the path's key as init key as ${who} goes`, [gone, await own({ initKey: key })], pathKeys(key));
        // Wrong hashes of the host's leaf and of the node above it make a wrong parent hash.
        const { state } = crafter;
        const wrong = new Uint8Array(32).fill(9);
        const treeHashCache = state.treeHashCache.map((hash, node) => (node < 2 ? wrong : hash));
        crafter.state = { ...state, treeHashCache };
        await scene.refused(`a path of another tree as ${who} goes`, [gone]);
        crafter.state = state;
        const { isIn, epoch: at } = await other.roster(group);
        assert.deepEqual([isIn, at], [true, epoch]);
      }

      const leaving = async (id) => {
        const device = await own({ signatureKeyPair: signatureOf(crafter) });
        const { options } = await newSignature(crafter);
        return [[remove(crafter.leavesOf(id)[0]), device], options];
      };
      const first = await leaving(other.id);
      await hiding(crafter, 'signaturePublicKey', () => scene.taken('the key the path gives up as an app goes', ...first));
      await until('the app is out', async () => !(await other.roster(group)).isIn);

      const second = await leaving(web.id);
      await hiding(crafter, 'signaturePublicKey', async () => crafter.publishMade(await crafter.make(...second)));
      await until('the page is out', () => !web.roster(group).isIn);
      const left = await until('the app goes on', async () => {
        const now = await host.roster(group);
        return now.epoch === epoch + 2 ? now : null;
      });
      assert.deepEqual(left.devices, { [host.id]: 1, [crafter.id]: 3 });
    } finally {
      await other.stop();
    }
  }));

  test('a new leaf lists what the group uses, and its extensions are a leaf\'s', scene(async ({ scene, crafter, own }) => {
    const capabilities = defaultCapabilities();
    await scene.refused('a device without the ciphersuite', [await own({ capabilities: { ciphersuites: [3] } })]);
    await scene.refused('a device without the version', [await own({ capabilities: { versions: [] } })]);
    await scene.refused('an own leaf without the ciphersuite', [], {
      leafNodePatch: { capabilities: { ...capabilities, ciphersuites: [3] } },
    });
    const withLeaf = (change, ...types) => own({ capabilities: listing(...types), leafExtensions: change });
    const beside = (...more) => (extensions) => [...extensions, ...more];
    await scene.refused('the dictionary twice', [await withLeaf((extensions) => [...extensions, ...extensions])]);
    await scene.refused('an unknown type twice', [await withLeaf(beside(extensionOf(UNKNOWN), extensionOf(UNKNOWN)), UNKNOWN)]);
    await scene.refused('a last_resort', [await withLeaf(beside(extensionOf(LAST_RESORT)), LAST_RESORT)]);
    await scene.refused('a ratchet tree', [await withLeaf(beside(extensionOf(RATCHET_TREE, Uint8Array.of(0))))]);
    await scene.refused('an application_id with a byte after it', [await withLeaf(beside(extensionOf(APPLICATION_ID, Uint8Array.of(1, 7, 7))))]);
    await scene.refused('a dictionary with a byte after it', [await withLeaf(([own]) => [withByteAfter(own)])]);
    await scene.refused('a dictionary with a byte after it, in the own leaf', [], {
      leafNodePatch: { extensions: crafter.leaf.extensions.map(withByteAfter) },
    });
    await scene.taken('an application_id and an unknown type it lists', [
      await withLeaf(beside(extensionOf(APPLICATION_ID, Uint8Array.of(1, 7)), extensionOf(UNKNOWN)), UNKNOWN),
    ]);
  }));

  test('the extensions of a KeyPackage are a KeyPackage\'s, and its leaf lists them', scene(async ({ scene, own }) => {
    const withPackage = (extensions, ...types) => own({ capabilities: listing(...types), packageExtensions: extensions });
    const mark = (data) => withEntry([], LAST_RESORT_MARK, data);
    await scene.refused('an unknown type', [await withPackage([extensionOf(UNKNOWN)])]);
    await scene.refused('a filler', [await withPackage([extensionOf(FILLER)])]);
    await scene.refused('an unknown type twice', [await withPackage([extensionOf(UNKNOWN), extensionOf(UNKNOWN)], UNKNOWN)]);
    await scene.refused('an application_id', [await withPackage([extensionOf(APPLICATION_ID, Uint8Array.of(1, 7))])]);
    await scene.refused('a ratchet tree', [await withPackage([extensionOf(RATCHET_TREE, Uint8Array.of(0))])]);
    await scene.refused('an external_pub', [await withPackage([extensionOf(EXTERNAL_PUB, Uint8Array.of(1, 7))])]);
    await scene.refused('required capabilities', [
      await withPackage([
        { extensionType: REQUIRED_CAPABILITIES, extensionData: { extensionTypes: [], proposalTypes: [], credentialTypes: [] } },
      ]),
    ]);
    await scene.refused('a last_resort with data', [await withPackage([extensionOf(LAST_RESORT, Uint8Array.of(0))], LAST_RESORT)]);
    await scene.refused('the newer mark with data', [await withPackage(mark(Uint8Array.of(0)))]);
    await scene.refused('a dictionary with a byte after it', [await withPackage(mark(none).map(withByteAfter))]);
    await scene.taken('an unknown type, a filler, and both marks of a last resort', [
      await withPackage([extensionOf(UNKNOWN), extensionOf(FILLER)], UNKNOWN, FILLER),
      await withPackage([extensionOf(LAST_RESORT)], LAST_RESORT),
      await withPackage(mark(none)),
    ]);
  }));

  test('one invited while another leaves takes the seat that comes free', scene(async ({ scene, crafter }) => {
    const { host, group } = scene;
    await host.do('promote', { group, member: crafter.id });
    await scene.agree();
    const [leaves, comes] = [new Crafter(), new Crafter()];
    try {
      await leaves.publish();
      assert.equal(await host.do('invite', { group, member: leaves.npub }), 'added');
      await leaves.join();
      await crafter.follow();
      const before = await scene.agree();

      // Made before anyone sees the proposal, and published after the app has committed that by
      // itself: neither side takes up a commit that reaches it ahead of its proposal.
      const { message } = await propose(leaves.state, { proposalType: selfRemoveProposalType });
      const leaving = await wrap(message, leaves.state);
      const engine = engineOf(crafter.state);
      await ingest(engine, leaving);
      crafter.state = engine.state;
      const made = await crafter.make([add(await keyPackageOf(comes.account))]);
      const seat = leafOf(leaves.state);
      assert.deepEqual(getPubkeyLeafNodeIndexes(made.newState, comes.id), [seat]);
      const { length } = await crafter.groupEvents();
      await crafter.put(leaving);
      await until('the app commits the leaving', async () => (await crafter.groupEvents()).length > length + 1);
      await crafter.publishMade(made);

      const after = await until('both let the newcomer in', async () => {
        const both = await scene.agree(before.epoch + 1);
        return both.devices[comes.id] ? both : null;
      });
      assert.equal(after.devices[comes.id], 1);
      assert.equal(after.devices[leaves.id], undefined);
      await scene.speak();
    } finally {
      leaves.stop();
      comes.stop();
    }
  }));

  test('a KeyPackage may live for years, and one past its end is the one thing MDK alone refuses', scene(async ({ scene, crafter, own }) => {
    const { host, group } = scene;
    const living = (notAfter, notBefore = now() - DAY) => own({ lifetime: { notBefore, notAfter } });
    await scene.taken('10 years', [await living(now() + 3650n * DAY)]);
    const before = await scene.taken('with no end', [await living(2n ** 64n - 1n, 0n)]);

    const end = now() + 2n;
    const made = await crafter.make([await living(end)]);
    while (now() <= end + 1n) await wait(200);
    await crafter.publishMade(made);
    await wait(2500);
    const { app, page } = await scene.rosters();
    assert.deepEqual([app.epoch, page.epoch], [before.epoch, before.epoch + 1]);
    assert.equal((await host.roster(group)).devices[crafter.id], before.devices[crafter.id]);
  }));
});
