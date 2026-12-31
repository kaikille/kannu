// A member of Kannu's groups in a browser: the account's lists and KeyPackage, its groups, the
// invitations to it, and every event of a group in one way in and one way out, as ChatService has
// them in the apps. It draws nothing and keeps nothing itself: the store it is given does.
import {
  MarmotClient,
  Proposals,
  createApplicationMessageIntent,
  createInboxRelayListEvent,
  createNip65RelayListEvent,
  deserializeApplicationData,
  filterDeletedKeyPackages,
  getEventHash,
  getNip65Relays,
  selectCurrentKeyPackages,
} from './build/marmot.js';
import { relaysNamed } from './relays.js';

export const KIND = { profile: 0, deletion: 5, chat: 9, relays: 10002, inbox: 10050, keyPackage: 30443 };
const CLIENT_NAME = 'kannu-web';

export class Member {
  // `home` are the relays a new account names for itself. `slot` is 64 random hex digits of this
  // browser's own, the same at every start: its newest KeyPackage takes the place of the one before.
  constructor({ signer, database, slot, relays, home, log = () => {}, now = Date.now }) {
    Object.assign(this, { signer, relays, home, log, now });
    this.id = signer.id;
    this.client = new MarmotClient({ signer, database, clientId: slot, network: relays });
    this.watched = new Set();
    // Called with each event of a group as { group, id, sender, kind, content, tags, sentAt }.
    this.onEvent = null;
    // Called with a group's id when its members, its name or this account's place in it changed.
    this.onGroup = null;
    this.onInvitations = null;
    const { groups, invites } = this.client;
    for (const name of ['created', 'joined', 'loaded', 'imported'])
      groups.on(name, (group) => this.watch(group));
    groups.on('changed', () => this.compare());
    groups.on('loadFailed', (_, error) => this.log(`a group did not load: ${error?.message}`));
    groups.on('subscriptionEnded', () => this.log('a group is asked for again'));
    groups.on('ingestResult', (_, result) => this.logResult(result));
    invites.on('error', (error) => this.log(`an invitation could not be read: ${error.message}`));
    invites.on('rejected', (_, why) => this.log(`an invitation was refused: ${why}`));
    invites.onUnreadChanged(() => this.onInvitations?.());
    this.known = new Map();
  }

  // Reads the groups from the store, connects them and listens for invitations. It needs no relay:
  // what waits for one is in `publish`.
  async start() {
    this.client.groups.connectAll();
    await this.client.groups.loadAll();
    this.compare();
  }

  // Makes the account one that can be invited: its relay lists, where no relay holds one yet, and
  // this browser's KeyPackage. It fails when no relay of its own answers, and can be called again.
  // With `mayName` false it writes no list for the account and resolves to false when one is
  // missing, so that the person is asked first.
  async publish({ mayName = true, profile = null } = {}) {
    const [relayList, inboxList] = await Promise.all([
      this.listOf(KIND.relays),
      this.listOf(KIND.inbox),
    ]);
    if (!mayName && !(relayList && inboxList)) return false;
    const missing = [];
    if (profile && !(await this.listOf(KIND.profile)))
      missing.push({ kind: KIND.profile, content: JSON.stringify(profile), tags: [] });
    if (!relayList) missing.push(createNip65RelayListEvent({ pubkey: this.id, relays: this.home }));
    if (!inboxList) missing.push(createInboxRelayListEvent({ pubkey: this.id, relays: this.home }));
    for (const template of missing) await this.publishOwn(template, this.home);
    const own = relayList ? this.usable(getNip65Relays(relayList, 'write')) : this.home;
    await this.client.keyPackages.ensurePublished({ relays: own, client: CLIENT_NAME });
    const inbox = inboxList ? relaysNamed(inboxList, 'relay', this.relays.allowsLoopback) : this.home;
    this.inbox?.unsubscribe();
    this.inbox = await this.client.invites.listen(inbox.length ? inbox : this.home);
    return true;
  }

  usable(relays) {
    return relays.length ? relays : this.home;
  }

  // The account's newest event of a kind. A relay of the account's own has to have answered, or a
  // list that only it holds would be written over.
  async listOf(kind) {
    await Promise.any(this.home.map((relay) => this.relays.requestFrom(relay, [{ ids: [this.id], limit: 1 }])));
    return this.relays.newest(kind, this.id, this.home);
  }

  async publishOwn(template, relays) {
    const event = await this.signer.signEvent({
      created_at: Math.floor(this.now() / 1000),
      tags: [],
      content: '',
      ...template,
    });
    const answers = Object.values(await this.relays.publish(relays, event));
    if (!answers.some((answer) => answer.ok))
      throw new Error(`no relay took kind ${event.kind}: ${answers[0]?.message}`);
    return event;
  }

  logResult({ kind, reason, error, errors }) {
    if (kind === 'processed' || kind === 'skipped') return;
    const why = [reason, error?.message, errors?.[0]?.message].filter(Boolean).join(', ');
    this.log(`a group event was ${kind}${why ? `: ${why}` : ''}`);
  }

  watch(group) {
    if (this.watched.has(group)) return;
    this.watched.add(group);
    group.on('applicationMessage', (data) => {
      const { id, pubkey, kind, content, tags, created_at: sentAt } = deserializeApplicationData(data);
      this.onEvent?.({ group: group.idStr, id, sender: pubkey, kind, content, tags, sentAt });
    });
    group.on('disposed', () => this.watched.delete(group));
  }

  // Tells of each group that is not as it was at the last look.
  compare() {
    const now = new Map(this.groups().map((group) => [group.id, JSON.stringify(group)]));
    const changed = [...new Set([...now.keys(), ...this.known.keys()])].filter(
      (id) => now.get(id) !== this.known.get(id),
    );
    this.known = now;
    for (const id of changed) this.onGroup?.(id);
  }

  groups() {
    return this.client.groups.loaded.map((group) => this.describe(group.snapshot));
  }

  group(id) {
    return this.groups().find((group) => group.id === id) ?? null;
  }

  describe(snapshot) {
    const members = [...new Set(snapshot.members)].sort();
    return {
      id: snapshot.id,
      name: snapshot.groupData?.name ?? '',
      members,
      admins: [...(snapshot.groupData?.adminPubkeys ?? [])].sort(),
      epoch: Number(snapshot.epoch),
      // Whether this browser is in the group, and so can send.
      isIn: snapshot.status === 'active' && members.includes(this.id),
    };
  }

  // The invitations that wait for an answer, each with the group's name and who sent it.
  async invitations() {
    const waiting = [];
    for (const invite of await this.client.invites.getUnread()) {
      const { group, groupId } = await this.client.previewWelcome(invite);
      if (group) waiting.push({ id: invite.id, group: groupId, name: group.name, from: invite.pubkey });
    }
    return waiting;
  }

  async invitation(id) {
    const invite = (await this.client.invites.getUnread()).find((one) => one.id === id);
    if (!invite) throw new Error('that invitation is gone');
    return invite;
  }

  async accept(id) {
    const invite = await this.invitation(id);
    const { group } = await this.client.joinGroupFromWelcome({ welcomeRumor: invite });
    await this.client.invites.markAsRead(id);
    return group.idStr;
  }

  // An invitation is declined on this device alone: the group already lists the account, and only a
  // member can say that it leaves.
  async decline(id) {
    await this.client.invites.markAsRead((await this.invitation(id)).id);
  }

  async create(name) {
    const group = await this.client.groups.create(name, { relays: this.home });
    return group.idStr;
  }

  // Invites an account by its KeyPackage. It resolves to added, notReachable when the account has
  // published none, or needsAppUpdate when none of them fits the group.
  async invite(groupId, account) {
    const list = await this.relays.newest(KIND.relays, account, this.home);
    const theirs = list ? this.usable(getNip65Relays(list, 'write')) : this.home;
    const found = await this.relays.request(theirs, [
      { kinds: [KIND.keyPackage], authors: [account] },
      { kinds: [KIND.deletion], authors: [account] },
    ]);
    const packages = found.filter((event) => event.kind === KIND.keyPackage);
    const deleted = found.filter((event) => event.kind === KIND.deletion);
    const current = selectCurrentKeyPackages(filterDeletedKeyPackages(packages, deleted));
    if (!current.length) return 'notReachable';
    const group = await this.client.groups.get(groupId);
    const fitting = current.find((event) => group.evaluateKeyPackage(event).eligible);
    if (!fitting) return 'needsAppUpdate';
    await this.client.groups.invite(groupId, fitting);
    return 'added';
  }

  // Takes an account out of the group with every device it has there, which an admin may.
  async remove(groupId, account) {
    await this.client.groups.commit(groupId, { extraProposals: [Proposals.proposeRemoveUser(account)] });
  }

  // Whether the account is a group's only admin while others are in it. It cannot leave then.
  isOnlyAdmin(groupId) {
    const { isIn, members, admins } = this.group(groupId) ?? {};
    return Boolean(isIn && members.length > 1 && !admins.some((id) => id !== this.id && members.includes(id)));
  }

  // Leaves a group and forgets it. An admin first has the group take them off its admins, and a
  // group with nobody else in it is only forgotten.
  async leave(groupId) {
    if (this.isOnlyAdmin(groupId)) throw new Error('the only admin cannot leave');
    const group = this.group(groupId);
    if (!group?.isIn || group.members.length === 1) return this.client.groups.destroy(groupId);
    if (group.admins.includes(this.id)) {
      const adminPubkeys = group.admins.filter((id) => id !== this.id);
      const step = Proposals.proposeUpdateMetadata({ adminPubkeys });
      await this.client.groups.commit(groupId, { extraProposals: [step] });
    }
    await this.client.groups.leave(groupId);
  }

  // Takes this browser's KeyPackages off the relays, so that nobody invites it any more.
  async takeBack() {
    const own = await this.client.keyPackages.list();
    if (own.length) await this.client.keyPackages.purge(own.map((one) => one.keyPackageRef));
  }

  // An event of this account for a group, not sent yet.
  write(kind, content, tags = [], sentAt = Math.floor(this.now() / 1000)) {
    const event = { kind, pubkey: this.id, content, tags, created_at: sentAt };
    return { ...event, id: getEventHash(event) };
  }

  sendText(groupId, text) {
    return this.sendEvent(groupId, KIND.chat, text);
  }

  sendEvent(groupId, kind, content, tags = []) {
    return this.send(groupId, this.write(kind, content, tags));
  }

  // Sends an event to the group. It resolves to the event's id once a relay took it, and fails
  // when none did.
  async send(groupId, event) {
    const results = await this.client.groups.send(groupId, createApplicationMessageIntent(event));
    const answers = results.flatMap((result) => Object.values(result.response ?? {}));
    if (!answers.some((answer) => answer.ok)) throw new Error('no relay took the message');
    return event.id;
  }

  // What this browser keeps of a group's events, oldest first.
  async kept(groupId, kinds) {
    const { store } = await this.client.groups.get(groupId);
    return (await store.getTimeline({ kinds })).reverse();
  }

  async keep(groupId, event) {
    await (await this.client.groups.get(groupId)).store.add(event);
  }

  async forget(groupId, filter) {
    await (await this.client.groups.get(groupId)).store.removeByFilters(filter);
  }

  stop() {
    this.inbox?.unsubscribe();
    this.client.dispose();
    this.onEvent = this.onGroup = this.onInvitations = null;
  }
}
