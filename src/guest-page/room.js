// A guest's side of a guest room: the rules of "Rules in the room" in src/docs/guest-rooms.md, as
// GuestRoomCall has them on Linux, over relays and an engine that tests replace.
import * as signals from './signal.js';

export const TIMING = {
  maxEventAge: 60,
  connectTimeout: 30000,
  hostlessTimeout: 30000,
  // How often the page looks whether it was paused.
  pauseCheck: 5000,
};
export const MAX_LINKS = 8;
// How many links a device opens to one other within the time a link has to connect. An honest
// device needs two: its offer and the one that crosses it.
export const MAX_NEW_LINKS = 8;

// Whether a link carries sound or is being opened. One that lost its packets does not count.
const isAlive = ({ state, hasConnected }) => state === 'connected' || (state === 'connecting' && !hasConnected);

const randomLinkId = () => signals.toHex(crypto.getRandomValues(new Uint8Array(8)));

export class GuestRoom {
  constructor({
    makeRelays,
    engine,
    now = Date.now,
    makeKey = () => signals.makeDeviceKey(),
    makeLinkId = randomLinkId,
    after = (ms, fn) => setTimeout(fn, ms),
    timing = TIMING,
    log = () => {},
    onChange = () => {},
  }) {
    Object.assign(this, { makeRelays, engine, now, makeKey, makeLinkId, after, timing, log, onChange });
    this.stay = 0;
    this.stays = 0;
    this.ownKeys = new Set();
    this.queue = Promise.resolve();
    // The join that was asked for last, null once it was left, and the entries that go one by one.
    this.asked = null;
    this.entries = Promise.resolve();
    this.state = { phase: 'out', ending: null, deviceKey: null, devices: [], isSilenced: false, isMuted: false };
    this.reset();
  }

  reset() {
    this.room = null;
    this.key = null;
    this.relays = null;
    this.links = new Map();
    this.opened = new Map();
    this.names = new Map();
    this.hosts = new Set();
    this.gone = new Set();
    this.removed = new Set();
    this.decisions = new Map();
    this.isWatchingHosts = false;
    this.hostWatch = (this.hostWatch ?? 0) + 1;
  }

  // Joins a room that openRoom gave, under a new key. Resolves once a relay took the join, or once
  // a join that was left on its way is undone.
  async join(room, name) {
    if (this.state.phase !== 'out') return;
    const asked = {};
    this.asked = asked;
    this.state = { ...this.state, phase: 'joining', ending: null };
    this.publish();
    const entering = this.entries.then(() => this.enter(room, name, asked));
    this.entries = entering.catch(() => {});
    let stay;
    try {
      stay = await entering;
    } catch (error) {
      if (this.asked !== asked) return;
      this.state = { ...this.state, phase: 'out' };
      this.publish();
      throw error;
    }
    if (!stay) return;
    const took = await this.send(signals.join(this.name), stay);
    if (this.stay !== stay) return;
    if (!took) {
      this.depart(null, null);
      throw new Error('no relay took the join');
    }
    this.state = { ...this.state, phase: 'in' };
    this.publish();
  }

  // Starts the engine and opens the room, and gives the stay's number: none when the join was left
  // before that. The microphone may wait for the person's answer that long.
  async enter(room, name, asked) {
    if (this.asked !== asked) return 0;
    await this.engine.start();
    if (this.asked !== asked) {
      this.engine.stop();
      return 0;
    }
    const key = this.makeKey();
    const stay = ++this.stays;
    this.stay = stay;
    this.ownKeys.add(key.publicKey);
    Object.assign(this, { room, key, name: signals.cutName(name), relays: this.makeRelays() });
    this.state = { ...this.state, deviceKey: key.publicKey, isSilenced: false, isMuted: false };
    this.relays.open(room.id, (event) => {
      this.queue = this.queue.then(() => this.receive(event, stay)).catch((error) => {
        this.log(`an event failed: ${error.message}`);
      });
    });
    this.watchForPauses(stay);
    return stay;
  }

  leave() {
    this.asked = null;
    this.depart(signals.leave(), null);
    if (this.state.phase === 'out') return;
    // Still on its way in: nothing was sent, and the join undoes itself.
    this.state = { ...this.state, phase: 'out' };
    this.publish();
  }

  setMuted(isMuted) {
    if (!this.room) return;
    this.engine.setMuted(isMuted);
    this.state = { ...this.state, isMuted };
    this.publish();
  }

  async send(signal, stay) {
    if (stay !== this.stay || !this.relays) return false;
    const event = await signals.seal(signal, this.room, this.key, Math.floor(this.now() / 1000));
    if (stay !== this.stay) return false;
    this.log(`sending ${signal.t}`);
    return this.relays.send(event);
  }

  async receive(event, stay) {
    const sender = event.pubkey;
    if (stay !== this.stay || this.ownKeys.has(sender) || this.removed.has(sender)) return;
    const room = this.room;
    const opened = await signals.open(event, room);
    if (!opened) {
      this.log(`dropped an event of ${sender.slice(0, 8)} that does not open`);
      return;
    }
    const proves =
      !this.hosts.has(sender) && opened.host && (await signals.isHost(room, opened.host, sender));
    if (stay !== this.stay || this.removed.has(sender)) return;
    if (proves) {
      this.hosts.add(sender);
      // Taken before this device knew that no decision stands against the sender.
      if (this.decisions.delete(sender)) this.silence(sender);
    }
    this.take(opened.signal, sender, event.created_at);
  }

  take(signal, sender, createdAt) {
    const me = this.key.publicKey;
    const isHost = this.hosts.has(sender);
    const age = this.now() / 1000 - createdAt;
    this.log(`got ${signal.t} from ${sender.slice(0, 8)}, ${Math.trunc(age)} s old, host: ${isHost ? 'yes' : 'no'}`);
    if (signal.t === 'leave') {
      this.gone.add(sender);
      this.names.delete(sender);
      this.closeLink(sender);
      this.publish();
      return;
    }
    if (Math.abs(age) > this.timing.maxEventAge) {
      this.log('dropped, too old');
      return;
    }
    switch (signal.t) {
      case 'end':
        if (isHost) this.depart(null, 'ended');
        return;
      case 'remove':
        if (!isHost || this.hosts.has(signal.device)) return;
        if (signal.device === me) {
          this.depart(null, 'removed');
          return;
        }
        this.drop(signal.device);
        break;
      case 'mute':
        if (!isHost || this.hosts.has(signal.device)) return;
        if (!this.takes(signal)) {
          this.log('dropped, an older decision');
          return;
        }
        if (signal.device === me) {
          this.state = { ...this.state, isSilenced: signal.on };
          this.publish();
        } else {
          this.silence(signal.device);
        }
        break;
      case 'join':
        if (this.gone.has(sender)) return;
        this.learn(signal.name, sender);
        // A device says its join again when it was paused and lost a link.
        if (this.links.has(sender) && !isAlive(this.links.get(sender)) && this.hasRoom(sender) && this.mayOpen(sender)) {
          this.closeLink(sender);
          this.publish();
        }
        break;
      case 'offer':
        if (this.gone.has(sender)) return;
        this.learn(signal.name, sender);
        if (signal.to === me) this.receiveOffer(signal.sdp, signal.link, createdAt, sender, me);
        break;
      case 'answer':
        if (this.gone.has(sender)) return;
        this.learn(signal.name, sender);
        if (signal.to === me) this.receiveAnswer(signal.sdp, signal.link, createdAt, sender);
        break;
    }
    // Any fresh event shows its sender is in the room, also when its join never arrived.
    if (!this.links.has(sender) && !this.gone.has(sender)) this.startOffer(sender);
  }

  // Takes the name a join, an offer or an answer carried. One that shows nothing counts as none.
  learn(name, device) {
    const shown = signals.shownName(name);
    if (!shown || (!this.links.has(device) && !this.hasRoom(device))) return;
    this.names.set(device, shown);
    this.publish();
  }

  // Whether a mute is the newest decision for its device: an older one is ignored, and of two
  // with the same time silenced stands.
  takes({ device, on, at }) {
    const held = this.decisions.get(device);
    if (held && (at < held.at || (at === held.at && held.on && !on))) return false;
    this.decisions.set(device, { on, at });
    return true;
  }

  isSilenced(device) {
    return this.decisions.get(device)?.on === true;
  }

  silence(device) {
    this.links.get(device)?.adapter.setPlaying(!this.isSilenced(device));
    this.publish();
  }

  drop(device) {
    this.removed.add(device);
    this.names.delete(device);
    this.decisions.delete(device);
    this.closeLink(device);
    this.publish();
  }

  // Whether a new link to the device, in place of the one it may have, finds a place.
  hasRoom(peer) {
    let open = 0;
    for (const [key, link] of this.links) if (key !== peer && link.state !== 'failed') open++;
    return open < MAX_LINKS;
  }

  // Whether this device may open one more link to a device, whatever became of the latest ones.
  mayOpen(peer) {
    if ((this.opened.get(peer) ?? 0) < MAX_NEW_LINKS) return true;
    this.log(`dropped, too many links to ${peer.slice(0, 8)}`);
    return false;
  }

  startOffer(peer) {
    if (!this.hasRoom(peer) || !this.mayOpen(peer)) return;
    const link = this.openLink(peer, this.makeLinkId(), 'offering');
    const name = this.name;
    this.negotiate(link, peer, async () => signals.offer(peer, link.id, await link.adapter.offer(), name));
  }

  receiveOffer(sdp, linkId, sentAt, peer, me) {
    const existing = this.links.get(peer);
    if (existing) {
      if (existing.id === linkId) return;
      // Both devices offered. The link of the lower key's offer stands while it lives: a relay may
      // hand over the offer that the other gave up after its answer. One sent after the answer is for
      // a new link: the other lost its end, and this one may read as connected for a while.
      if (existing.isOwn && isAlive(existing) && me < peer && sentAt <= existing.answeredAt) return;
    }
    if (!this.mayOpen(peer) || !this.hasRoom(peer)) return;
    this.closeLink(peer);
    const link = this.openLink(peer, linkId, 'answering');
    const name = this.name;
    this.negotiate(link, peer, async () => signals.answer(peer, linkId, await link.adapter.answer(sdp), name));
  }

  receiveAnswer(sdp, linkId, sentAt, peer) {
    const link = this.links.get(peer);
    if (!link || link.id !== linkId || link.phase !== 'offering') return;
    link.phase = 'established';
    link.answeredAt = sentAt;
    link.adapter.accept(sdp).catch((error) => {
      this.log(`the answer was refused: ${error.message}`);
      this.fail(peer, link);
    });
  }

  openLink(peer, id, phase) {
    const adapter = this.engine.makeLink();
    const isOwn = phase === 'offering';
    // When the other device sent the answer that the link took, by that device's clock.
    const answeredAt = Infinity;
    const link = { id, adapter, phase, isOwn, state: 'connecting', hasConnected: false, answeredAt };
    adapter.onState = (state) => this.apply(peer, link, state);
    this.links.set(peer, link);
    const { opened } = this;
    opened.set(peer, (opened.get(peer) ?? 0) + 1);
    this.publish();
    this.after(this.timing.connectTimeout, () => {
      if (opened.get(peer) > 1) opened.set(peer, opened.get(peer) - 1);
      else opened.delete(peer);
      if (this.links.get(peer) === link && !link.hasConnected) this.fail(peer, link);
    });
    return link;
  }

  // Asks the engine for the link's description and sends it, unless the link was closed or
  // replaced while the engine gathered its candidates.
  async negotiate(link, peer, describe) {
    const stay = this.stay;
    try {
      const signal = await describe();
      if (this.links.get(peer) !== link) {
        link.adapter.close();
        return;
      }
      link.adapter.setPlaying(!this.isSilenced(peer));
      await this.send(signal, stay);
      if (this.links.get(peer) === link && link.phase === 'answering') link.phase = 'established';
    } catch (error) {
      this.log(`link to ${peer.slice(0, 8)} failed while negotiating: ${error.message}`);
      this.fail(peer, link);
    }
  }

  apply(peer, link, state) {
    if (this.links.get(peer) !== link || link.state === 'failed') return;
    link.state = state;
    if (state === 'connected') link.hasConnected = true;
    this.log(`link to ${peer.slice(0, 8)} is ${state}`);
    if (state === 'failed') link.adapter.close();
    this.publish();
  }

  fail(peer, link) {
    if (this.links.get(peer) !== link) return;
    link.state = 'failed';
    this.log(`link to ${peer.slice(0, 8)} failed`);
    link.adapter.close();
    this.publish();
  }

  closeLink(peer) {
    const link = this.links.get(peer);
    if (!link) return;
    link.adapter.close();
    this.links.delete(peer);
  }

  // Says the join again once the page runs after a pause, unless every link lives: at the first look
  // that finds a dead one, in the time that an event stays fresh. A look that comes late by more
  // than that time shows a pause. Not one that is as long after the last: a hidden tab's timers may
  // run once a minute. The clock is the wall's, since performance.now() stands still in the
  // computer's sleep except on Windows, so a clock set forward costs the looks too.
  watchForPauses(stay) {
    const { pauseCheck } = this.timing;
    const longest = this.timing.maxEventAge * 1000;
    let last = this.now();
    let until = -Infinity;
    const look = async () => {
      if (stay !== this.stay) return;
      const now = this.now();
      if (now - last - pauseCheck > longest) until = now + longest;
      last = now;
      const links = [...this.links.values()];
      if (now <= until && this.state.phase === 'in' && !(links.length && links.every(isAlive))) {
        const took = await this.send(signals.join(this.name), stay).catch(() => false);
        if (took) until = -Infinity;
      }
      if (stay === this.stay) this.after(pauseCheck, look);
    };
    this.after(pauseCheck, look);
  }

  // Leaves the room: sends a last signal if there is one, and says why the stay ended.
  depart(signal, ending) {
    if (!this.room) return;
    const { room, key, relays } = this;
    for (const link of this.links.values()) link.adapter.close();
    this.stay = 0;
    this.reset();
    this.state = { phase: 'out', ending, deviceKey: null, devices: [], isSilenced: false, isMuted: false };
    this.publish();
    this.engine.stop();
    const last = signal
      ? signals.seal(signal, room, key, Math.floor(this.now() / 1000)).then((event) => relays.send(event))
      : Promise.resolve();
    last.catch(() => {}).finally(() => relays.close());
  }

  publish() {
    const devices = [];
    for (const [key, link] of this.links)
      devices.push({
        key,
        name: this.names.get(key) ?? null,
        isHost: this.hosts.has(key),
        state: link.state,
        isSilenced: this.isSilenced(key),
      });
    const order = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
    devices.sort((a, b) => order(a.name ?? '', b.name ?? '') || order(a.key, b.key));
    this.state = { ...this.state, devices };
    this.onChange(this.state);
    this.watchHosts();
  }

  // A guest counts the time it has no connected link to a host, from its join or from the loss
  // of its last such link, and leaves when that reaches the time the rules give.
  watchHosts() {
    if (!this.room) return;
    const hearsAHost = [...this.links].some(([peer, link]) => this.hosts.has(peer) && link.state === 'connected');
    if (hearsAHost) {
      this.isWatchingHosts = false;
      this.hostWatch++;
      return;
    }
    if (this.isWatchingHosts) return;
    this.isWatchingHosts = true;
    const watch = ++this.hostWatch;
    this.after(this.timing.hostlessTimeout, () => {
      if (watch === this.hostWatch) this.depart(signals.leave(), 'over');
    });
  }
}
