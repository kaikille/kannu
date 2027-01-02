// All that the page does, without a page: which of its screens is up, the account in this browser
// with its chats, invitations and voice room, and signing in and out. The page draws its state and
// calls it. "What the page shows" in src/docs/web.md has the rules.
import { Chats } from './chats.js';
import { Choices } from './choices.js';
import { generateSecretKey, nsecOf, readKannuId, readSecretKey, signerOf } from './keys.js';
import { Member } from './member.js';
import { Names, cleanName, isTooLong, shownName } from './names.js';
import { Relays } from './relays.js';
import { VoiceRoom } from './room.js';
import { ROOM_KINDS } from './signal.js';
import { Store, StoreError } from './store.js';

export const SETTINGS = {
  home: ['wss://relay.primal.net'],
  lookup: ['wss://relay.damus.io', 'wss://nos.lol', 'wss://purplepag.es'],
  allowsLoopback: false,
  // What else the relays are made with, for a test.
  relays: {},
};
export const TIMING = {
  // With no relay at this many looks in a row the page says so.
  connectionCheck: 5000,
  looksWithoutRelay: 4,
  // A note that comes and goes at once would move the chats from under a finger.
  publishingShows: 3000,
  publishAgain: 30000,
  // The longest that signing out waits for the groups, and then for the KeyPackage.
  leaving: 60000,
  takingBack: 15000,
};
// Lies in localStorage from before a sign-out deletes anything until its notice was read.
export const MARK = 'kannu-signing-out';

// Chrome's own names for whatever the system's default is at the time.
const SAME_AS_DEFAULT = new Set(['default', 'communications']);

const randomSlot = () => Array.from(crypto.getRandomValues(new Uint8Array(32)), (byte) => byte.toString(16).padStart(2, '0')).join('');

// Whether a sign-out could not do something, by { groups, isInterrupted, isKeyPackageLeft,
// isDataLeft }: a count of groups, and what is true of it.
const hasLeft = (left) => Object.values(left).some(Boolean);

function within(ms, work) {
  let timer;
  const late = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new Error('it took too long')), ms);
  });
  return Promise.race([work, late]).finally(() => clearTimeout(timer));
}

export class Session {
  // `lock` resolves once no other tab has the store, and is called with what to do while one has it.
  // `marks` is the browser's localStorage, `keeping` its navigator.storage, `engine` what makes the
  // calls.
  constructor({ lock, marks, keeping, engine, databases, settings = {}, timing = {}, log = () => {}, onChange = () => {} }) {
    Object.assign(this, { lock, marks, keeping, engine, databases, log, onChange });
    this.settings = { ...SETTINGS, ...settings };
    this.timing = { ...TIMING, ...timing };
    this.state = {
      // opening, elsewhere, broken, welcome, signingOut, unfinished, notice or chats.
      screen: 'opening',
      // Why it is broken: unavailable, damaged, lost or failed.
      why: null,
      account: null,
      // Whether the account can be invited: starting, publishing when that takes a while, asking or
      // done.
      setup: 'starting',
      isConnected: true,
      isKept: true,
      // Whether the browser said no to keeping it since the page was opened.
      isKeepRefused: false,
      chats: [],
      invitations: [],
      room: null,
      choices: null,
      errors: [],
      notice: null,
    };
    this.store = this.member = this.relays = this.chats = this.names = this.room = null;
    this.timers = new Set();
    // What follows a sign-out: a secret key, or null for a new one, or undefined to ask.
    this.next = undefined;
    this.isChanging = false;
    this.publishing = null;
  }

  set(changes) {
    this.state = { ...this.state, ...changes };
    this.onChange(this.state);
  }

  // Shows what went wrong, one after the other, each once until it is closed.
  fail(error, doing = 'other') {
    this.log(`${doing} failed: ${error?.message}`);
    const said = { doing, detail: String(error?.message ?? error), name: error?.name ?? '' };
    if (this.state.errors.some((one) => one.doing === said.doing && one.detail === said.detail)) return;
    this.set({ errors: [...this.state.errors, said] });
  }

  closeError() {
    this.set({ errors: this.state.errors.slice(1) });
  }

  readMark() {
    try {
      return JSON.parse(this.marks.getItem(MARK));
    } catch {
      return {};
    }
  }

  writeMark(mark) {
    if (mark) this.marks.setItem(MARK, JSON.stringify(mark));
    else this.marks.removeItem(MARK);
  }

  async start() {
    try {
      if (!this.marks || !this.databases) throw new Error('the browser blocks what sites keep');
      await this.lock(() => this.set({ screen: 'elsewhere' }));
    } catch (error) {
      this.breaks(new StoreError('unavailable', error.message));
      return;
    }
    await this.open();
  }

  async open() {
    this.set({ screen: 'opening', notice: null });
    try {
      await this.openStore();
      this.isKept = Boolean(await this.keeping?.persisted?.());
      const kept = this.store.value('account');
      const mark = this.readMark();
      if (kept && mark) this.set({ screen: 'unfinished' });
      else if (kept) await this.enter(kept);
      else if (mark?.left && hasLeft(mark.left)) this.set({ screen: 'notice', notice: mark.left });
      else if (mark) this.set({ screen: 'welcome' });
      else await this.makeKey();
    } catch (error) {
      this.breaks(error);
    }
  }

  async openStore() {
    this.store = await Store.open({ databases: this.databases });
    this.store.onLost = () => this.breaks({ why: 'lost' });
  }

  breaks(error) {
    this.log(`the page stopped: ${error?.message ?? error?.why}`);
    this.close();
    this.set({ screen: 'broken', why: error?.why ?? 'failed' });
  }

  // Runs what changes the account, one at a time: a second press meanwhile does nothing.
  async alone(run) {
    if (this.isChanging) return;
    this.isChanging = true;
    try {
      await run();
    } catch (error) {
      this.breaks(error);
    } finally {
      this.isChanging = false;
    }
  }

  // Deletes a store that does not open, with all that was in it.
  startOver() {
    return this.alone(async () => {
      await Store.erase({ databases: this.databases });
      await this.openStore();
      this.set({ screen: 'welcome', why: null });
    });
  }

  // Signing in

  createKey() {
    return this.alone(() => this.makeKey());
  }

  makeKey() {
    return this.signIn(generateSecretKey(), { isMade: true });
  }

  // Signs in with a key that a person typed. False when it is no secret key.
  async useKey(text) {
    const secretKey = readSecretKey(text);
    if (!secretKey) return false;
    await this.alone(() => this.signIn(secretKey, { isMade: false }));
    return true;
  }

  async signIn(secretKey, { isMade }) {
    const account = { secretKey, slot: randomSlot(), isMade, isSaved: !isMade };
    try {
      await this.store.setValue('account', account);
      this.writeMark(null);
      await this.enter(account);
    } catch (error) {
      if (this.member) {
        this.breaks(error);
        return;
      }
      this.fail(error, 'signIn');
      this.set({ screen: 'welcome', notice: null });
    }
  }

  // Opens the account's chats.
  async enter(account) {
    await this.load(account);
    this.set({ choices: this.choices.state, setup: 'starting', isConnected: true });
    this.later(this.timing.publishingShows, () => {
      if (this.state.setup === 'starting') this.set({ setup: 'publishing' });
    });
    this.showAll();
    this.set({ screen: 'chats', notice: null });
    this.showInvitations();
    this.forgetSignals();
    this.watchConnection();
    this.publish();
  }

  async load(account) {
    const { home, lookup, allowsLoopback } = this.settings;
    const { log } = this;
    this.relays = new Relays({ home, lookup, allowsLoopback, log, ...this.settings.relays });
    const signer = signerOf(account.secretKey);
    const { relays, store } = this;
    this.member = new Member({ signer, database: store.marmot, slot: account.slot, relays, home, log });
    this.chats = new Chats({ member: this.member, store, onChange: () => this.showChats(), log });
    this.names = new Names({ relays, home, store, onChange: () => this.showAll(), log });
    this.choices = new Choices(store.value('choices'), (choices) => {
      store.setValue('choices', choices).catch((error) => this.fail(error, 'keep'));
      this.set({ choices });
    });
    this.room = new VoiceRoom({
      account: this.member.id,
      service: {
        members: (id) => {
          const group = this.member?.group(id);
          return group?.isIn ? group.members : null;
        },
        isConnected: () => relays.state().connected > 0,
        send: (id, kind, content) => this.member.sendEvent(id, kind, content),
      },
      engine: this.engine,
      choices: this.choices,
      onChange: () => this.showRoom(),
      log,
    });
    this.room.onMicrophoneLost = (error) => this.fail(error, 'microphone');
    this.engine.onMicrophoneEnded = () => this.microphonesChanged();
    this.member.onEvent = (event) => {
      if (this.chats.receive(event)) return;
      this.room.receiveEvent(event);
    };
    this.member.onGroup = (id) => this.groupChanged(id);
    this.member.onInvitations = () => this.showInvitations();
    await this.member.start();
    await this.chats.start();
  }

  // The voice room's events are of no use once they were acted on.
  forgetSignals() {
    for (const { id } of this.member.groups())
      this.member.forget(id, { kinds: ROOM_KINDS }).catch((error) => this.log(`old events stay: ${error.message}`));
  }

  // Makes the account one that others can invite, and tries again until a relay took it.
  async publish(isApproved = false) {
    if (this.state.screen !== 'chats') return;
    const { member } = this;
    const account = this.store.value('account');
    try {
      if (isApproved) await this.store.setValue('account', { ...account, mayName: true });
      this.publishing = member.publish({ mayName: account.isMade || account.mayName || isApproved });
      const isDone = await this.publishing;
      if (this.member !== member) return;
      this.set({ setup: isDone ? 'done' : 'asking' });
    } catch (error) {
      if (this.member !== member) return;
      this.log(`the account is not published yet: ${error.message}`);
      this.later(this.timing.publishAgain, () => this.publish());
    }
  }

  later(ms, run) {
    const timer = setTimeout(() => {
      this.timers.delete(timer);
      run();
    }, ms);
    this.timers.add(timer);
  }

  watchConnection(looks = 0) {
    const { wanted, connected } = this.relays.state();
    // Before the person let the page publish, an account without groups asks nothing of any relay.
    const isIdle = !wanted && this.state.setup === 'asking';
    const without = connected || isIdle ? 0 : looks + 1;
    if (without === 0 && !this.state.isConnected) this.set({ isConnected: true });
    if (without >= this.timing.looksWithoutRelay && this.state.isConnected) this.set({ isConnected: false });
    this.later(this.timing.connectionCheck, () => this.watchConnection(without));
  }

  // The network is back, or the page came to the front.
  wake() {
    this.relays?.check();
  }

  // The page went behind another: it may be ended there without a word.
  hide() {
    this.chats?.flush().catch((error) => this.log(`a draft was not kept: ${error.message}`));
  }

  async askToKeep() {
    this.isKept = Boolean(await this.keeping?.persist?.().catch(() => false));
    this.set({ isKept: this.isKept, isKeepRefused: !this.isKept });
  }

  // The key as text, only for a press that asked to see it.
  secretKey() {
    return nsecOf(this.store.value('account').secretKey);
  }

  async hasSavedKey() {
    await this.store.setValue('account', { ...this.store.value('account'), isSaved: true });
    this.showAll();
  }

  // Gives the account the name that was typed, or none. Resolves to what is wrong, tooLong or
  // notPublished, or to null.
  async rename(typed) {
    const name = cleanName(typed);
    const { member, names } = this;
    if (name === names.chosen(member.id)) return null;
    if (isTooLong(name)) return 'tooLong';
    let profile;
    try {
      profile = await member.rename(name);
    } catch (error) {
      this.log(`the name was not published: ${error.message}`);
      return 'notPublished';
    }
    if (this.member === member) await names.take([profile]).catch((error) => this.fail(error, 'keep'));
    return null;
  }

  // What is shown

  groupChanged(id) {
    this.room.groupChanged(id);
    const reading = this.member.group(id) ? this.chats.read(id) : this.chats.drop(id);
    reading.catch((error) => this.fail(error, 'read'));
    this.showAll();
  }

  showAll() {
    if (!this.member) return;
    const { id, signer } = this.member;
    const { isSaved, isMade } = this.store.value('account');
    const people = this.member.groups().flatMap((group) => group.members);
    this.names.want([...new Set([id, ...people])]).catch((error) => this.log(`names: ${error.message}`));
    const isNamed = Boolean(this.names.chosen(id));
    const account = { id, npub: signer.npub, name: this.names.of(id), isNamed, isMade, isSaved };
    this.set({ account, isKept: this.isKept });
    this.showChats();
    this.showRoom();
  }

  showChats() {
    if (!this.member) return;
    const chats = this.member.groups().map((group) => {
      const { last, unread, draft } = this.chats.summary(group.id);
      const { id, isIn } = group;
      return {
        id, isIn, unread, draft,
        canInvite: isIn && group.admins.includes(this.member.id),
        name: shownName(group.name),
        memberCount: group.members.length,
        last: last && { ...last, sender: this.names.of(last.sender) },
      };
    });
    const newest = (chat) => chat.last?.sentAt ?? 0;
    chats.sort((one, other) => newest(other) - newest(one) || (one.id < other.id ? -1 : 1));
    this.set({ chats });
  }

  messages(group) {
    return this.chats.of(group).map((message) => ({ ...message, name: this.names.of(message.sender) }));
  }

  showRoom() {
    if (!this.member || !this.room) return;
    const named = (one) => ({ ...one, name: this.names.of(one.account) });
    const { participants, seen, ...room } = this.room.state;
    const others = Object.entries(seen).map(([group, devices]) => [group, devices.map(named)]);
    this.set({ room: { ...room, participants: participants.map(named), seen: Object.fromEntries(others) } });
  }

  async showInvitations() {
    const { member } = this;
    try {
      const waiting = await member.invitations();
      if (this.member !== member) return;
      this.names.want(waiting.map((one) => one.from)).catch(() => {});
      const invitations = waiting.map(({ id, name, from }) => ({ id, name: shownName(name), from: this.names.of(from) }));
      this.set({ invitations });
    } catch (error) {
      this.log(`the invitations were not read: ${error.message}`);
    }
  }

  // What the person does

  // Makes a group with the name that was typed. Resolves to { group } with its id, or to { problem }:
  // noName, tooLong or notMade.
  async createGroup(typed) {
    const name = cleanName(typed);
    if (!name) return { problem: 'noName' };
    if (isTooLong(name)) return { problem: 'tooLong' };
    try {
      return { group: await this.member.create(name) };
    } catch (error) {
      this.log(`a group was not made: ${error.message}`);
      return { problem: 'notMade' };
    }
  }

  // Invites the account whose Kannu ID was typed. Resolves to added, or to why nobody was: noKannuId,
  // isRecoveryKey, isYou, failed, or what Member's invite says.
  async invite(group, typed) {
    if (/nsec1/i.test(typed)) return 'isRecoveryKey';
    const account = readKannuId(typed);
    if (!account) return 'noKannuId';
    if (account === this.member.id) return 'isYou';
    try {
      return await this.member.invite(group, account);
    } catch (error) {
      this.log(`an invitation failed: ${error.message}`);
      return 'failed';
    }
  }

  async accept(id) {
    let group;
    try {
      group = await this.member.accept(id);
    } catch (error) {
      this.fail(error, 'accept');
      return null;
    }
    await this.chats.read(group);
    await this.chats.markRead(group);
    await this.showInvitations();
    return group;
  }

  async decline(id) {
    await this.member.decline(id);
    await this.showInvitations();
  }

  // Whether the text stands in the chat now, sent or not.
  async send(group, text) {
    try {
      await this.chats.send(group, text);
    } catch (error) {
      this.log(`a message did not go out: ${error.message}`);
      if (error.isKept === false) {
        this.fail(error, 'keep');
        return false;
      }
    }
    return true;
  }

  async join(group) {
    try {
      await this.room.join(group);
    } catch (error) {
      this.fail(error, 'join');
    }
  }

  // The microphones to pick from, once the browser names them, the picked one first when it is gone.
  async microphones() {
    const found = (await this.engine.microphones()).filter(({ id, name }) => name && !SAME_AS_DEFAULT.has(id));
    const picked = this.choices?.state.microphone;
    const isMissing = picked && !found.some((one) => one.id === picked);
    return isMissing ? [{ id: picked, name: '', isMissing }, ...found] : found;
  }

  // A microphone came or went, or the one in use ended.
  microphonesChanged() {
    this.room?.syncMicrophone();
  }

  // Signing out

  // The names of the groups that would stay without an admin.
  onlyAdminOf() {
    return this.member.groups().filter(({ id }) => this.member.isOnlyAdmin(id)).map(({ name }) => shownName(name));
  }

  // The key a person typed to go on with, or why it cannot be: notAKey or isOwn.
  otherKey(text) {
    const secretKey = readSecretKey(text);
    if (!secretKey) return { problem: 'notAKey' };
    return signerOf(secretKey).id === this.member.id ? { problem: 'isOwn' } : { secretKey };
  }

  // Leaves the groups, takes the KeyPackage off the relays and deletes all of it, then goes on with
  // `next`, see there. What could not be done is told first.
  signOut(next) {
    return this.alone(() => this.leaveAll(next));
  }

  async leaveAll(next) {
    try {
      this.writeMark({ left: { isInterrupted: true } });
    } catch (error) {
      this.fail(error);
      return;
    }
    this.next = next;
    this.member.onGroup = null;
    this.set({ screen: 'signingOut' });
    const { member, relays } = this;
    const left = {};
    try {
      await within(this.timing.takingBack, this.room.leave()).catch(() => {});
      const groups = member.groups();
      const leaving = groups.map((group) => within(this.timing.leaving, member.leave(group.id)));
      const outcomes = await Promise.allSettled(leaving);
      const stay = outcomes.filter(({ status }) => status === 'rejected');
      for (const { reason } of stay) this.log(`a group was not left: ${reason.message}`);
      if (stay.length) left.groups = stay.length;
      // A KeyPackage that is still on its way would arrive after the others were taken back.
      await within(this.timing.takingBack, this.publishing).catch(() => {});
      await within(this.timing.takingBack, member.takeBack()).catch((error) => {
        this.log(`the KeyPackage stays: ${error.message}`);
        left.isKeyPackageLeft = true;
      });
    } finally {
      member.signer.forget();
      this.close();
      relays.close();
    }
    try {
      await Store.erase({ databases: this.databases });
      await this.openStore();
    } catch (error) {
      this.log(`not everything was deleted: ${error.message}`);
      left.isDataLeft = true;
    }
    this.writeMark({ left });
    this.set({ account: null, chats: [], invitations: [], room: null, choices: null, errors: [], setup: 'starting' });
    if (hasLeft(left)) this.set({ screen: 'notice', notice: left });
    else await this.proceed();
  }

  // After the notice was read.
  goOn() {
    return this.alone(() => this.proceed());
  }

  async proceed() {
    const { next } = this;
    this.next = undefined;
    if (!this.store?.disk) {
      await this.open();
      return;
    }
    if (next === undefined) {
      this.writeMark({ left: {} });
      this.set({ screen: 'welcome', notice: null });
    } else await this.signIn(next ?? generateSecretKey(), { isMade: next === null });
  }

  staySignedIn() {
    return this.alone(async () => {
      this.writeMark(null);
      await this.enter(this.store.value('account'));
    });
  }

  finishSigningOut() {
    return this.alone(async () => {
      this.set({ screen: 'signingOut' });
      await this.load(this.store.value('account'));
      await this.leaveAll(undefined);
    });
  }

  // The page goes: what is written is kept and the room is told, as far as the browser lets it.
  leavePage() {
    this.hide();
    if (this.room?.state.group) this.room.leave();
  }

  close() {
    for (const timer of this.timers) clearTimeout(timer);
    this.timers.clear();
    this.room?.stop();
    this.member?.stop();
    this.relays?.close();
    if (this.store) this.store.onLost = null;
    this.store?.close();
    this.member = this.relays = this.chats = this.names = this.room = this.store = null;
    this.publishing = null;
  }
}
