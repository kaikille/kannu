// A member that commits whatever a test asks for, with none of Marmot's checks, and a group of three
// that watches it: MDK behind an app, the page's core, and the crafter itself.
import assert from 'node:assert/strict';
import { randomBytes } from 'node:crypto';
import {
  createGiftWrap,
  createKeyPackageEvent,
  createWelcomeRumor,
  craft,
  engineOf,
  getAppComponents,
  getAppDataDictionary,
  getKeyPackage,
  getNostrGroupIdHex,
  getPubkeyLeafNodeIndexes,
  getWelcome,
  ingest,
  join,
  keyPackageOf,
  leafOf,
  makeAppDataDictionaryExtension,
  wrap,
  ACCOUNT_DEVICES_COMPONENT_ID,
  APP_COMPONENTS_COMPONENT_ID,
} from '../build/marmot-crafting.js';
import {
  createInboxRelayListEvent,
  createNip65RelayListEvent,
  generateSecretKey,
  getPublicKey,
} from '../build/marmot.js';
import { signerOf } from '../keys.js';
import { Relays } from '../relays.js';
import { AppMember, WebMember, bringIn, relay, until, wait } from './peers.mjs';

export const requires = (state) =>
  (getAppComponents(state.groupContext.extensions) ?? []).includes(ACCOUNT_DEVICES_COMPONENT_ID);

export const accountOf = (key = generateSecretKey()) => {
  const signer = signerOf(key);
  return { key, signer, pubkey: signer.id };
};

// A new account whose id sorts before or after another, for the rules that compare them.
export function accountBefore(other) {
  for (;;) {
    const key = generateSecretKey();
    if (getPublicKey(key) < other) return accountOf(key);
  }
}

export class Crafter {
  constructor(account = accountOf()) {
    this.account = account;
    this.id = account.pubkey;
    this.npub = account.signer.npub;
    this.relays = new Relays({ lookup: [relay], allowsLoopback: true });
    this.seen = new Set();
  }

  async publishOwn(template) {
    const event = await this.account.signer.signEvent({
      created_at: Math.floor(Date.now() / 1000),
      tags: [],
      content: '',
      ...template,
    });
    await this.put(event);
    return event;
  }

  async put(event) {
    const answer = (await this.relays.publish([relay], event))[relay];
    if (!answer.ok) throw new Error(`the relay refused kind ${event.kind}: ${answer.message}`);
  }

  // Publishes what an account needs to be invited, with the flaws a test asks for.
  async publish(flaws) {
    this.package = await keyPackageOf(this.account, flaws);
    await this.publishOwn(createNip65RelayListEvent({ pubkey: this.id, relays: [relay] }));
    await this.publishOwn(createInboxRelayListEvent({ pubkey: this.id, relays: [relay] }));
    await this.publishOwn(
      await createKeyPackageEvent({
        keyPackage: this.package.publicPackage,
        identifier: randomBytes(32).toString('hex'),
      }),
    );
  }

  async welcomes() {
    const { nip44 } = this.account.signer;
    const wraps = await this.relays.request([relay], { kinds: [1059], '#p': [this.id] });
    return Promise.all(
      wraps.map(async (event) => {
        const seal = JSON.parse(await nip44.decrypt(event.pubkey, event.content));
        return JSON.parse(await nip44.decrypt(seal.pubkey, seal.content));
      }),
    );
  }

  async join() {
    const [rumor] = await until('the crafter has a Welcome', async () => {
      const found = await this.welcomes();
      return found.length ? found : null;
    });
    this.state = (await join(getWelcome(rumor), this.package)).state;
    // What the group published before is behind this state.
    for (const event of await this.groupEvents()) this.seen.add(event.id);
  }

  groupEvents() {
    return this.relays.request([relay], { kinds: [445], '#h': [getNostrGroupIdHex(this.state)] });
  }

  // Takes what the others committed since, by the copy's own rules.
  async follow() {
    const events = (await this.groupEvents()).filter((event) => !this.seen.has(event.id));
    events.sort((a, b) => a.created_at - b.created_at);
    const engine = engineOf(this.state);
    await ingest(engine, ...events);
    for (const event of events) this.seen.add(event.id);
    this.state = engine.state;
  }

  // The KeyPackages of events, less the crafter's own.
  async packagesOf(events) {
    const own = Buffer.from(this.package.publicPackage.initKey).toString('hex');
    return events
      .map((event) => ({ id: event.id, keyPackage: getKeyPackage(event) }))
      .filter(({ keyPackage }) => Buffer.from(keyPackage.initKey).toString('hex') !== own);
  }

  get leaf() {
    return this.state.ratchetTree[leafOf(this.state) * 2].leaf;
  }

  // The extensions of the crafter's own leaf, with the support of 0x800d that a new KeyPackage has.
  async supportingLeaf() {
    const { publicPackage } = await keyPackageOf(this.account);
    const { extensions } = this.leaf;
    const list = getAppDataDictionary(publicPackage.leafNode.extensions).find(
      (entry) => entry.componentId === APP_COMPONENTS_COMPONENT_ID,
    );
    const dictionary = makeAppDataDictionaryExtension(
      getAppDataDictionary(extensions).map((entry) =>
        entry.componentId === list.componentId ? list : entry,
      ),
    );
    return extensions.map((one) =>
      one.extensionType === dictionary.extensionType ? dictionary : one,
    );
  }

  leavesOf(account) {
    return getPubkeyLeafNodeIndexes(this.state, account);
  }

  // Makes a commit at the crafter's state without publishing it.
  async make(proposals, options) {
    const made = await craft(this.state, proposals, options);
    return { ...made, event: await wrap(made.commit, this.state) };
  }

  async publishMade(made) {
    this.seen.add(made.event.id);
    await this.put(made.event);
  }

  // Sends a Welcome of a commit as this account.
  async welcome(made, account, keyPackageEventId = '0'.repeat(64)) {
    const rumor = createWelcomeRumor({
      welcome: made.welcome.welcome,
      author: this.id,
      groupRelays: [relay],
      keyPackageEventId,
    });
    await this.put(await createGiftWrap({ rumor, recipient: account, signer: this.account.signer }));
  }

  stop() {
    this.relays.close();
  }
}

// How many devices each account has in the group, as the page's core has it.
async function pageRoster(web, group) {
  const state = await web.leaves(group);
  const { members, epoch, isIn } = web.roster(group);
  const devices = Object.fromEntries(
    members.map((account) => [account, getPubkeyLeafNodeIndexes(state, account).length]),
  );
  return { isIn, epoch, devices };
}

export class Scene {
  // A group MDK made alone, with the page's member and a crafter invited to it. `flaws` are those of
  // the crafter's KeyPackage; `isFounder` has it in the group from its making, the one way to a
  // group that does not require 0x800d.
  static async open({ flaws, isFounder = false, crafter = new Crafter() } = {}) {
    const scene = new Scene();
    scene.crafter = crafter;
    [scene.host, scene.web] = await Promise.all([
      AppMember.start('host'),
      WebMember.start('web'),
      crafter.publish(flaws),
    ]);
    const { host, web } = scene;
    scene.group = await host.do('create', { name: 'Rules', ...(isFounder && { member: crafter.npub }) });
    if (isFounder) await crafter.join();
    await bringIn(host, web, scene.group);
    if (isFounder) await crafter.follow();
    else {
      assert.equal(await host.do('invite', { group: scene.group, member: crafter.npub }), 'added');
      await crafter.join();
    }
    await scene.agree();
    return scene;
  }

  async rosters() {
    const [app, page] = await Promise.all([
      this.host.roster(this.group),
      pageRoster(this.web, this.group),
    ]);
    return { app, page };
  }

  // Waits until both have the same roster, at the epoch if one is given, and returns it.
  agree(epoch) {
    return until(`both are at epoch ${epoch ?? 'of the other'}`, async () => {
      const { app, page } = await this.rosters();
      const isSame =
        app.epoch === page.epoch &&
        JSON.stringify(sorted(app.devices)) === JSON.stringify(sorted(page.devices));
      return isSame && (epoch === undefined || app.epoch === epoch) ? app : null;
    }, 25).catch(async (error) => {
      throw new Error(`${error.message}: ${JSON.stringify(await this.rosters())}`);
    });
  }

  // Each says something after the commit, which the other can read only at the same epoch.
  async speak() {
    const { host, web, group } = this;
    const mark = randomBytes(6).toString('hex');
    await host.do('send', { group, text: `app ${mark}` });
    await web.member.sendText(group, `page ${mark}`);
    await until('the page reads the app', () => web.events.some((e) => e.content === `app ${mark}`));
    await until('the app reads the page', async () =>
      (await host.do('events', { group })).some((e) => e.content === `page ${mark}`),
    );
  }

  // Publishes a commit that both must take, and goes on from it. Returns what both then have.
  async taken(what, proposals, options) {
    const before = await this.agree();
    const made = await this.crafter.make(proposals, options);
    await this.crafter.publishMade(made);
    const after = await this.agree(before.epoch + 1).catch((error) => {
      throw new Error(`${what} was to be taken: ${error.message}`);
    });
    await this.speak();
    this.crafter.state = made.newState;
    return after;
  }

  // Publishes a commit that neither may take. A commit taken after it shows that both really stayed.
  async refused(what, proposals, options) {
    const before = await this.agree();
    await this.crafter.publishMade(await this.crafter.make(proposals, options));
    await this.speak();
    await wait(700);
    const { app, page } = await this.rosters();
    assert.deepEqual(
      { app: app.epoch, page: page.epoch, devices: sorted(app.devices), pages: sorted(page.devices) },
      { app: before.epoch, page: before.epoch, devices: sorted(before.devices), pages: sorted(before.devices) },
      `${what} was to be refused`,
    );
  }

  async close() {
    this.crafter?.stop();
    this.web?.stop();
    await this.host?.stop();
  }
}

export const sorted = (devices) => Object.entries(devices).sort(([a], [b]) => (a < b ? -1 : 1));

// Runs a test in a scene of its own.
export const inScene = (options, run) => async (t) => {
  const scene = await Scene.open(options);
  t.after(() => scene.close());
  await run(scene, scene.crafter, t);
};
