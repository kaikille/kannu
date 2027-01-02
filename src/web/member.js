// A member of Kannu's groups in a browser: the account's lists and KeyPackage, its groups, the
// invitations to it, and every event of a group in one way in and one way out, as ChatService has
// them in the apps. It draws nothing and keeps nothing itself: the store it is given does.
import {
  MarmotClient,
  Proposals,
  createApplicationMessageIntent,
  createInboxRelayListEvent,
  createInviteIntent,
  createNip65RelayListEvent,
  deserializeApplicationData,
  filterDeletedKeyPackages,
  getEventHash,
  getKeyPackage,
  getNip65Relays,
  selectCurrentKeyPackages,
} from './build/marmot.js';
import { relayAddress, relaysNamed } from './relays.js';

export const KIND = { profile: 0, deletion: 5, chat: 9, relays: 10002, inbox: 10050, keyPackage: 30443 };
const CLIENT_NAME = 'kannu-web';
// An invitation goes to the devices whose KeyPackage is this recent, in seconds, and to no more of them
// than this, as in MDK.
const RECENT = 30 * 24 * 60 * 60;
const MOST_DEVICES = 20;

// The fields of a profile, none where it is missing or is no profile.
function fieldsOf(profile) {
  try {
    const fields = JSON.parse(profile.content);
    return fields && typeof fields === 'object' && !Array.isArray(fields) ? fields : {};
  } catch {
    return {};
  }
}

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
    this.deleting = new Set();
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
    const own = this.writtenTo(relayList);
    await this.client.keyPackages.ensurePublished({ relays: own, client: CLIENT_NAME });
    const inbox = inboxList ? relaysNamed(inboxList, 'relay', this.relays.allowsLoopback) : this.home;
    this.inbox?.unsubscribe();
    this.inbox = await this.client.invites.listen(inbox.length ? inbox : this.home);
    return true;
  }

  // Gives the account this name, or takes its name away when it is empty, and resolves to its new
  // profile. The new one replaces the old one whole, so all else that the old one says is kept.
  async rename(name) {
    const own = this.writtenTo(await this.listOf(KIND.relays));
    const old = await this.listOf(KIND.profile, own);
    const { name: _, display_name: __, ...kept } = fieldsOf(old);
    const profile = {
      kind: KIND.profile,
      // Relays keep the later of two, and the old one can be from a clock that runs ahead.
      created_at: Math.max(Math.floor(this.now() / 1000), (old?.created_at ?? 0) + 1),
      content: JSON.stringify(name ? { ...kept, name, display_name: name } : kept),
      tags: old?.tags ?? [],
    };
    return this.publishOwn(profile, this.andHome(own));
  }

  // The relays that this relay list, or none, says the account writes to.
  writtenTo(list) {
    const relays = list ? this.inOneSpelling(getNip65Relays(list, 'write')) : [];
    return relays.length ? relays : this.home;
  }

  andHome(relays) {
    return this.inOneSpelling([...relays, ...this.home]);
  }

  // Each relay that the page connects to once: a list can name one with a slash at its end.
  inOneSpelling(relays) {
    const { allowsLoopback } = this.relays;
    return [...new Set(relays.map((one) => relayAddress(one, allowsLoopback)).filter(Boolean))];
  }

  // The account's newest event of a kind. One of `own`, the account's relays for it, has to have
  // answered, or one that only they hold would be written over.
  async listOf(kind, own = this.home) {
    await Promise.any(own.map((relay) => this.relays.requestFrom(relay, [{ ids: [this.id], limit: 1 }])));
    return this.relays.newest(kind, this.id, this.andHome(own));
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
    // One that is being deleted goes in one step, not its others first.
    for (const id of this.deleting) if (this.known.has(id)) now.set(id, this.known.get(id));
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

  // Gives a group another name, which an admin may.
  async renameGroup(groupId, name) {
    await this.changeGroup(groupId, { name });
  }

  async changeGroup(groupId, changes) {
    const step = Proposals.proposeUpdateMetadata(changes);
    await this.client.groups.commit(groupId, { extraProposals: [step] });
  }

  // Invites an account with each of its devices, and makes it an admin beside the others, so that
  // it may name the group and let others in too. It resolves to added, or to why nobody was:
  // alreadyIn, notReachable when the account has published no KeyPackage, needsAppUpdate when none of
  // them fits the group, noInboxRelay when it names no relay for invitations, or notDelivered when
  // none of those took one.
  async invite(groupId, account) {
    if (this.group(groupId)?.members.includes(account)) return 'alreadyIn';
    const list = await this.relays.newest(KIND.relays, account, this.home);
    const theirs = this.writtenTo(list);
    const found = await this.relays.request(theirs, [
      { kinds: [KIND.keyPackage], authors: [account] },
      { kinds: [KIND.deletion], authors: [account] },
    ]);
    const packages = found.filter((event) => event.kind === KIND.keyPackage);
    const deleted = found.filter((event) => event.kind === KIND.deletion);
    const current = selectCurrentKeyPackages(filterDeletedKeyPackages(packages, deleted));
    if (!current.length) return 'notReachable';
    const group = await this.client.groups.get(groupId);
    const intents = this.devicesOf(current.filter((event) => group.evaluateKeyPackage(event).eligible));
    if (!intents.length) return 'needsAppUpdate';
    // The commit alone puts the account on the list of members, so it waits until an invitation has
    // somewhere to go.
    if (!(await this.relays.getUserInboxRelays(account)).length) return 'noInboxRelay';
    const adminPubkeys = [...this.group(groupId).admins, account];
    const [{ welcomeDelivery }] = await this.client.groups.send(groupId, {
      ...intents[0],
      extraProposals: [
        ...intents.flatMap((intent) => intent.extraProposals),
        Proposals.proposeUpdateMetadata({ adminPubkeys }),
      ],
      welcomeRecipients: intents.flatMap((intent) => intent.welcomeRecipients),
    });
    const outcomes = welcomeDelivery.outcomes ?? [];
    for (const { error } of outcomes.filter(({ kind }) => kind === 'failed'))
      this.log(`an invitation did not go out: ${error}`);
    if (outcomes.some(({ kind }) => kind === 'succeeded')) return 'added';
    await this.remove(groupId, account).catch((error) =>
      this.log(`a member without an invitation stays: ${error.message}`),
    );
    return 'notDelivered';
  }

  // The checked invitations to these KeyPackages, the newest first: each recent one, or the newest when
  // none is, and one for each key a device signs with.
  devicesOf(packages) {
    const since = Math.floor(this.now() / 1000) - RECENT;
    const recent = packages.filter((event) => event.created_at >= since);
    const keys = new Set();
    const intents = [];
    for (const event of recent.length ? recent : packages) {
      try {
        const intent = createInviteIntent({ keyPackageEvent: event, actorPubkey: this.id });
        const key = String(getKeyPackage(event).leafNode.signaturePublicKey);
        if (!keys.has(key)) intents.push(intent);
        keys.add(key);
      } catch (error) {
        this.log(`a KeyPackage was passed over: ${error.message}`);
      }
      if (intents.length === (recent.length ? MOST_DEVICES : 1)) break;
    }
    return intents;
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
    if (group.admins.includes(this.id))
      await this.changeGroup(groupId, { adminPubkeys: group.admins.filter((id) => id !== this.id) });
    await this.client.groups.leave(groupId);
  }

  // Takes everyone else out of a group in one step, which an admin may, and then forgets it. It fails
  // when no relay took that, and the group stays as it was.
  async deleteGroup(groupId) {
    const group = this.group(groupId);
    if (!group) return;
    const others = group.isIn ? group.members.filter((id) => id !== this.id) : [];
    this.deleting.add(groupId);
    try {
      if (others.length) {
        const extraProposals = others.map((id) => Proposals.proposeRemoveUser(id));
        await this.client.groups.commit(groupId, { extraProposals });
      }
      await this.client.groups.destroy(groupId);
    } finally {
      this.deleting.delete(groupId);
      this.compare();
    }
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
