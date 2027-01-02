// The voice rooms of one account in this browser: the room it is in, its links to the other devices
// there, and who was seen in the rooms it is not in. "The voice room" in src/docs/design.md has the
// rules as the spec every platform follows; voice_room.cpp implements them for Linux and Windows.
import { Figures } from './figures.js';
import * as signals from './signal.js';
import {
  CameraWatch, Comings, PauseWatch, SoundWatch, SpeechWatch, makeUptime, startTimer,
} from './watches.js';

// Milliseconds, but for the two that are compared with events, whose times are whole seconds.
export const TIMING = {
  // A join, an offer or an answer older or newer than this many seconds is not acted on.
  maxEventAge: 60,
  // A link that has not connected within this time has failed.
  connectTimeout: 30000,
  // The longest pause of the page that calls for nothing.
  longestPause: 60000,
  // How often a device in a room looks whether it was paused and whether a join is due.
  linkCheck: 5000,
  joinAgainAfter: [1000, 10000, 30000, 90000],
  // A link that was connected for this long has all those joins again when it fails.
  linkHolds: 60000,
  soundCheck: 200,
  speechHolds: 800,
  mutedAfter: 1000,
  chimesApart: 1000,
  cameraCheck: 500,
  // A camera counts as off once no picture of it came for this long.
  cameraHolds: 3000,
  hereEvery: 300000,
  hereGathers: 1000,
  // How long a device on record at the join is shown as connecting before its link is opened.
  expectedFor: 10000,
  // How long after a join the others of the group have to show that they are in the room, before the
  // page says that nobody is.
  looksFor: 2000,
  // Outside the room a device stays on record this many seconds after its newest event.
  recordHolds: 720,
  recordCheck: 30000,
  figuresEvery: 1000,
};
const MAX_DEVICES_OF_AN_ACCOUNT = 8;

const keyOf = ({ account, session }) => `${account}/${session}`;
const short = (account) => account.slice(0, 8);
const isBefore = (one, other) => keyOf(one) < keyOf(other);

// How a call is over all its participants, by the first of the spec's rows that is true of any.
export function connectionOf(participants) {
  if (participants.some((one) => one.isConnectingAgain)) return 'connectingAgain';
  if (participants.some((one) => one.link === 'connecting')) return 'connecting';
  if (participants.some((one) => one.link === 'failed')) return 'incomplete';
  return participants.length ? 'connected' : 'alone';
}

export class VoiceRoom {
  // `service` answers `members(group)`, the accounts of a group this browser is in or null,
  // `isConnected()`, whether a relay is, and `send(group, kind, content)`, which resolves once a
  // relay took the event. `onChange` gets every new state, and `log` lines that name an account by
  // the first 8 digits of its key.
  constructor({
    account,
    service,
    engine,
    choices,
    onChange = () => {},
    log = () => {},
    now = () => Math.floor(Date.now() / 1000),
    uptime = makeUptime(),
    after = startTimer,
    makeId = signals.randomId,
    timing = {},
  }) {
    Object.assign(this, { account, service, engine, choices, onChange, log });
    Object.assign(this, { now, uptime, after, makeId, timing: { ...TIMING, ...timing } });
    this.state = {
      group: null,
      isJoining: false,
      participants: [],
      connection: 'alone',
      seen: {},
      isSpeaking: false,
      isMuted: false,
      isDeafened: false,
      camera: 'off',
      figures: [],
    };
    // By a link's id, what it uses, and a token for the looks at that, or null while nobody looks.
    this.figures = new Map();
    this.figuring = null;
    engine.onCameraEnded = () => {
      this.closeCamera();
      this.onCameraLost?.(null);
    };
    this.ownSessions = new Set();
    // Devices that said they left. A join of theirs that arrives late is not acted on.
    this.gone = new Set();
    // By group, the devices on record in a room this one is not in, each with its newest event.
    this.hints = new Map();
    this.isWatchingRecord = false;
    // The newest join or leave the person asked for: a join that was overtaken ends without a room.
    this.turn = 0;
    this.joining = null;
    this.stay = null;
    this.followed = choices.state;
    this.stopListening = choices.listen(() => this.follow());
    this.publish();
  }

  // Joins a group's room, leaving the one it is in first. It fails when the microphone is refused
  // or no relay takes the join, and is then in no room.
  async join(group) {
    if (this.joining === group) return;
    const turn = ++this.turn;
    if (this.stay?.group === group) {
      this.joining = null;
      this.publish();
      return;
    }
    this.joining = group;
    this.publish();
    try {
      // The leave of the room before goes out beside the join of this one.
      this.depart();
      if (!this.service.members(group)) throw new Error('this browser is not in that group');
      await this.engine.start({
        isMicrophoneClosed: this.choices.isMicrophoneClosed,
        microphone: this.choices.state.microphone,
        suppressesNoise: this.choices.state.suppressesNoise,
      });
      if (turn !== this.turn) return;
      const stay = this.enter(group);
      this.play('came');
      try {
        await this.send(stay, { type: 'join' });
      } catch (error) {
        if (this.stay === stay) await this.depart();
        if (turn === this.turn) throw error;
      }
    } finally {
      if (turn === this.turn) {
        this.joining = null;
        if (!this.stay) this.engine.stop();
        this.publish();
      }
    }
  }

  enter(group) {
    const session = this.makeId();
    this.ownSessions.add(session);
    const holds = Math.floor(this.timing.speechHolds / this.timing.soundCheck);
    const expected = this.hints.get(group) ?? new Map();
    this.hints.delete(group);
    const stay = {
      group,
      session,
      me: { account: this.account, session },
      links: new Map(),
      // The devices on record at the join whose link is not open yet, as `hints` has them.
      expected,
      // The devices whose link was connected in this stay: { connectedAt, joins, due }.
      reached: new Map(),
      // When the first and the last event of each device were sent, by its clock.
      said: new Map(),
      // What each device said of its hearing, with the number of that event.
      heard: new Map(),
      comings: new Comings(this.timing.chimesApart, this.now(), new Set(expected.keys())),
      pauses: new PauseWatch(this.timing.longestPause, this.uptime),
      speech: new SpeechWatch(holds),
      saidAt: this.uptime(),
      hereNumber: 0,
      isGatheringHere: false,
      isSayingHere: false,
      isHereOwed: false,
      isJoiningAgain: false,
      // Whether others of the group may be in the room that this browser has not heard of yet.
      isLooking: (this.service.members(group) ?? []).some((one) => one !== this.account),
      isSoundHeld: false,
      // The person's own camera: off, opening or on.
      camera: 'off',
      ownFace: null,
      // Counts the cameras opened and closed.
      cameraTurn: 0,
      ownFaceTurn: null,
    };
    this.stay = stay;
    // What the person switched while the microphone was asked for.
    this.syncMicrophone();
    if (expected.size)
      this.after(this.timing.expectedFor, () => {
        expected.clear();
        if (this.stay === stay) this.publish();
      });
    if (stay.isLooking)
      this.after(this.timing.looksFor, () => {
        stay.isLooking = false;
        if (this.stay === stay) this.publish();
      });
    this.watchLinks(stay);
    this.watchSounds(stay);
    this.watchCameras(stay);
    this.publish();
    return stay;
  }

  // `isHeard` is false when nobody is there to hear the sound of it, as when the page goes.
  leave({ isHeard = true } = {}) {
    if (this.stay && isHeard) this.play('went');
    this.turn += 1;
    this.joining = null;
    return this.depart();
  }

  // Ends the stay at once and resolves once a relay took the leave, or none did.
  async depart() {
    const { stay } = this;
    if (!stay) {
      this.engine.stop();
      this.publish();
      return;
    }
    const connected = [...stay.links.values()].filter((link) => link.state === 'connected');
    this.endStay();
    for (const { peer } of connected) this.record(peer, stay.group, this.now());
    for (const { peer, sentAt } of stay.expected.values()) this.record(peer, stay.group, sentAt);
    this.publish();
    await this.send(stay, { type: 'leave' }).catch(() => {});
  }

  endStay() {
    this.stay = null;
    this.engine.stop();
  }

  // Every event of a group comes here, from the service.
  receiveEvent({ group, sender, kind, content, sentAt }) {
    const parsed = signals.read(kind, content);
    if (!parsed) return;
    const { signal, session } = parsed;
    if (sender === this.account && this.ownSessions.has(session)) return;
    const peer = { account: sender, session };
    this.log(`got ${kind} from ${short(sender)}/${session}, ${this.now() - sentAt} s old`);
    if (!this.service.members(group)?.includes(sender)) {
      this.log(`dropped: ${short(sender)} is not a member`);
      return;
    }
    this.receive(signal, peer, group, sentAt);
    this.publish();
  }

  receive(signal, peer, group, sentAt) {
    const key = keyOf(peer);
    const stay = this.stay?.group === group ? this.stay : null;
    if (signal.type === 'leave') {
      this.gone.add(key);
      this.hints.get(group)?.delete(key);
      if (stay) this.part(stay, peer);
      return;
    }
    const age = this.now() - sentAt;
    const oldest = stay ? this.timing.maxEventAge : this.timing.recordHolds;
    if (age > oldest || -age > this.timing.maxEventAge || this.gone.has(key)) {
      this.log('dropped: too old, or its sender has left');
      return;
    }
    if (!stay) {
      this.record(peer, group, sentAt);
      return;
    }
    const said = stay.said.get(key);
    stay.said.set(key, {
      first: Math.min(said?.first ?? sentAt, sentAt),
      last: Math.max(said?.last ?? sentAt, sentAt),
    });
    if (signal.to && keyOf(signal.to) === keyOf(stay.me)) {
      if (signal.type === 'offer') this.receiveOffer(stay, signal, sentAt, peer);
      else this.receiveAnswer(stay, signal, sentAt, peer);
    }
    if (signal.type === 'join') {
      stay.comings.joined(key, sentAt);
      // A device says its join again when it lost a link.
      const link = stay.links.get(key);
      if (link && !this.isAlive(link)) this.closeLink(stay, link);
    }
    if (signal.type === 'here' && signal.number > (stay.heard.get(key)?.number ?? 0))
      stay.heard.set(key, signal);
    // Any fresh event shows its sender is in the room, also when its join never arrived.
    if (!stay.links.has(key)) this.startOffer(stay, peer);
  }

  // The group's members changed, or this browser is in the group no more.
  groupChanged(group) {
    const members = this.service.members(group);
    const hinted = this.hints.get(group);
    for (const [key, { peer }] of hinted ?? [])
      if (!members?.includes(peer.account)) hinted.delete(key);
    const stay = this.stay?.group === group ? this.stay : null;
    if ((stay || this.joining === group) && !members?.includes(this.account)) {
      // Nothing this device sends would reach the group any more.
      this.log('the room ended: this device is in the group no more');
      this.turn += 1;
      this.joining = null;
      if (stay) this.play('went');
      this.endStay();
    } else if (stay) {
      for (const { peer } of [...stay.links.values(), ...stay.expected.values()])
        if (!members.includes(peer.account)) this.part(stay, peer);
    }
    this.publish();
  }

  // Links

  // Whether it carries sound or is being opened. One that lost its packets does not count.
  isAlive(link) {
    return link.state === 'connected' || (link.state === 'connecting' && !link.hasConnected);
  }

  // Whether a link to one more device of that account may be opened. A failed one gives way.
  mayOpen(stay, peer) {
    const theirs = [...stay.links.values()].filter((link) => link.peer.account === peer.account);
    if (theirs.length < MAX_DEVICES_OF_AN_ACCOUNT) return true;
    const failed = theirs.find((link) => link.state === 'failed');
    if (failed) this.forget(stay, failed.peer);
    return Boolean(failed);
  }

  startOffer(stay, peer) {
    if (!this.mayOpen(stay, peer)) return;
    const link = this.openLink(stay, peer, this.makeId(), 'offering');
    this.negotiate(stay, link, 'offer', () => link.engine.offer());
  }

  receiveOffer(stay, offer, sentAt, peer) {
    const existing = stay.links.get(keyOf(peer));
    if (existing) {
      const { answeredAt } = existing;
      const stands =
        existing.isOwn &&
        this.isAlive(existing) &&
        isBefore(stay.me, peer) &&
        (answeredAt === null || sentAt <= answeredAt);
      if (existing.id === offer.link || stands) return;
      this.closeLink(stay, existing);
    }
    if (!this.mayOpen(stay, peer)) return;
    const link = this.openLink(stay, peer, offer.link, 'answering');
    this.negotiate(stay, link, 'answer', () => link.engine.answer(offer.sdp));
  }

  async receiveAnswer(stay, answer, sentAt, peer) {
    const link = stay.links.get(keyOf(peer));
    if (link?.id !== answer.link || link.phase !== 'offering') return;
    link.phase = 'established';
    link.answeredAt = sentAt;
    try {
      await link.engine.accept(answer.sdp);
    } catch (error) {
      this.log(`the answer was refused: ${error.message}`);
      this.fail(stay, link);
    }
  }

  openLink(stay, peer, id, phase) {
    const link = {
      peer,
      id,
      phase,
      isOwn: phase === 'offering',
      state: 'connecting',
      hasConnected: false,
      // When the other device sent the answer that the link took, by its clock.
      answeredAt: null,
      sound: null,
      camera: null,
      face: null,
      engine: this.engine.makeLink(),
    };
    link.engine.setVolume(this.choices.volume(peer.account));
    link.engine.setPlaying(!this.choices.state.isDeafened);
    link.engine.onState = (state) => this.linkIs(stay, link, state);
    stay.links.set(keyOf(peer), link);
    stay.expected.delete(keyOf(peer));
    this.after(this.timing.connectTimeout, () => {
      if (!link.hasConnected) this.fail(stay, link);
    });
    return link;
  }

  isHeld(stay, link) {
    return this.stay === stay && stay.links.get(keyOf(link.peer)) === link;
  }

  // Sends the link's description, unless the link was closed or replaced while the browser
  // gathered its addresses.
  async negotiate(stay, link, type, describe) {
    try {
      const sdp = await describe();
      if (!this.isHeld(stay, link)) return;
      const sending = this.send(stay, { type, to: link.peer, link: link.id, sdp });
      // The other device may have joined after this one was deafened.
      if (this.choices.state.isDeafened) this.oweHere(stay);
      await sending;
      if (link.phase === 'answering') link.phase = 'established';
    } catch (error) {
      if (!this.isHeld(stay, link)) return;
      this.log(`link to ${short(link.peer.account)} failed while negotiating: ${error.message}`);
      this.fail(stay, link);
    }
  }

  // What the browser says of a link.
  linkIs(stay, link, state) {
    if (!this.isHeld(stay, link) || link.state === 'failed') return;
    if (state === 'failed') {
      this.fail(stay, link);
      return;
    }
    link.state = state;
    this.log(`link to ${short(link.peer.account)} is ${state}`);
    if (state !== 'connected') {
      link.sound = link.camera = null;
    } else {
      link.camera ??= new CameraWatch(this.timing.cameraHolds, this.uptime);
      const looks = (ms) => Math.floor(ms / this.timing.soundCheck);
      link.sound ??= new SoundWatch(looks(this.timing.speechHolds), looks(this.timing.mutedAfter));
      if (!link.hasConnected) {
        link.hasConnected = true;
        const key = keyOf(link.peer);
        const joins = stay.reached.get(key)?.joins ?? 0;
        stay.reached.set(key, { connectedAt: this.uptime(), joins, due: null });
        this.play(stay.comings.connected(key, this.uptime()));
      }
      this.dropReplaced(stay);
    }
    this.publish();
  }

  // Closes this end of a link. It stays failed, whatever the browser still says of it.
  fail(stay, link) {
    if (!this.isHeld(stay, link) || link.state === 'failed') return;
    link.state = 'failed';
    link.sound = link.camera = null;
    link.engine.close();
    this.log(`link to ${short(link.peer.account)} failed`);
    const device = stay.reached.get(keyOf(link.peer));
    if (device) {
      const now = this.uptime();
      if (link.hasConnected && now - device.connectedAt >= this.timing.linkHolds) device.joins = 0;
      const wait = this.timing.joinAgainAfter[device.joins];
      device.due = wait === undefined ? null : now + wait;
      if (device.joins === 0) this.after(wait, () => this.joinAgain(stay));
    }
    this.dropReplaced(stay);
    this.publish();
  }

  closeLink(stay, link) {
    link.engine.close();
    stay.links.delete(keyOf(link.peer));
  }

  // Closes the link to a device that is in the room no more.
  part(stay, peer) {
    this.play(stay.comings.left(keyOf(peer), this.uptime()));
    this.forget(stay, peer);
  }

  // Closes the link and takes the row away, without a sound. A later event brings both back.
  forget(stay, peer) {
    const key = keyOf(peer);
    const link = stay.links.get(key);
    if (link) this.closeLink(stay, link);
    stay.expected.delete(key);
    stay.reached.delete(key);
    stay.heard.delete(key);
  }

  // Forgets each device whose link failed and whose account has since come back as another one.
  dropReplaced(stay) {
    const links = [...stay.links.values()];
    for (const lost of links.filter((link) => link.state === 'failed')) {
      const { last } = stay.said.get(keyOf(lost.peer));
      const isBack = links.some(
        ({ peer, state }) =>
          state === 'connected' &&
          peer.account === lost.peer.account &&
          stay.said.get(keyOf(peer)).first > last,
      );
      if (isBack) this.forget(stay, lost.peer);
    }
  }

  // The joins for a lost link

  watchLinks(stay) {
    this.after(this.timing.linkCheck, () => {
      if (this.stay !== stay) return;
      this.joinAgain(stay);
      this.sayHereWhenDue(stay);
      this.watchLinks(stay);
    });
  }

  // The devices whose link was connected and failed.
  lost(stay) {
    return [...stay.reached].filter(([key]) => stay.links.get(key)?.state === 'failed').map(([, one]) => one);
  }

  // Says the join again after a pause, unless every link lives, and for a link that failed.
  async joinAgain(stay) {
    if (this.stay !== stay) return;
    const links = [...stay.links.values()];
    const eachLives = links.length > 0 && links.every((link) => this.isAlive(link));
    const isAfterPause = stay.pauses.look() && !eachLives;
    const lost = this.lost(stay);
    if (stay.isJoiningAgain || this.joining || (!isAfterPause && !lost.length)) return;
    if (!isAfterPause && !this.service.isConnected()) {
      for (const device of lost) Object.assign(device, { joins: 0, due: this.uptime() });
      return;
    }
    if (!isAfterPause && !this.isJoinDue(lost)) return;
    this.countJoin(lost);
    stay.isJoiningAgain = true;
    try {
      await this.send(stay, { type: 'join' });
      if (isAfterPause) stay.pauses.answer();
    } catch {
    } finally {
      stay.isJoiningAgain = false;
    }
  }

  isJoinDue(lost) {
    const now = this.uptime();
    let isDue = false;
    for (const device of lost) {
      if (device.due === null || now < device.due) continue;
      if (device.joins < this.timing.joinAgainAfter.length) isDue = true;
      else device.due = null;
    }
    this.publish();
    return isDue;
  }

  // The join that is about to be sent reaches every device, so it counts for each that is lost.
  countJoin(lost) {
    const waits = this.timing.joinAgainAfter;
    for (const device of lost) {
      device.joins = Math.min(device.joins + 1, waits.length);
      device.due = this.uptime() + (waits[device.joins] ?? this.timing.connectTimeout);
    }
    this.publish();
  }

  // What the device says of its hearing

  // Tells the room a moment from now, once for all the switches meanwhile.
  oweHere(stay) {
    if (stay.isGatheringHere) return;
    stay.isGatheringHere = true;
    this.after(this.timing.hereGathers, () => {
      stay.isGatheringHere = false;
      if (this.stay === stay) this.sayHere(stay);
    });
  }

  async sayHere(stay) {
    stay.isHereOwed = stay.isSayingHere;
    if (stay.isSayingHere) return;
    stay.isSayingHere = true;
    const { isDeafened } = this.choices.state;
    let isSent = this.service.isConnected();
    if (isSent) {
      const signal = { type: 'here', isDeafened, number: ++stay.hereNumber };
      isSent = await this.send(stay, signal).then(() => true, () => false);
    }
    stay.isSayingHere = false;
    if (this.stay !== stay) return;
    if (!isSent) stay.isHereOwed = true;
    else if (stay.isHereOwed) this.sayHere(stay);
  }

  sayHereWhenDue(stay) {
    if (stay.isSayingHere) return;
    if (stay.isHereOwed || this.uptime() - stay.saidAt >= this.timing.hereEvery) this.sayHere(stay);
  }

  // The choices

  follow() {
    const before = this.followed;
    const chosen = this.choices.state;
    this.followed = chosen;
    const { stay } = this;
    if (stay) {
      for (const link of stay.links.values())
        link.engine.setVolume(this.choices.volume(link.peer.account));
      if (chosen.isDeafened !== before.isDeafened) {
        for (const link of stay.links.values()) link.engine.setPlaying(!chosen.isDeafened);
        this.oweHere(stay);
      }
      this.syncMicrophone();
      if (chosen.camera !== before.camera && stay.camera !== 'off')
        this.openCamera().catch((error) => this.onCameraLost?.(error));
    }
    this.publish();
  }

  // Has the engine follow the newest choices. Where the microphone cannot be opened the person is
  // muted, which is true, and `onMicrophoneLost` tells why.
  async syncMicrophone() {
    const { stay } = this;
    if (!stay) return;
    const { microphone, suppressesNoise } = this.choices.state;
    const isMicrophoneClosed = this.choices.isMicrophoneClosed;
    try {
      await this.engine.setMicrophone({ isMicrophoneClosed, microphone, suppressesNoise });
    } catch (error) {
      if (this.stay !== stay) return;
      this.log(`the microphone could not be opened: ${error.name}`);
      this.choices.setMuted(true);
      this.onMicrophoneLost?.(error);
    }
  }

  play(chime) {
    const { hasChimes, isDeafened } = this.choices.state;
    if (chime && hasChimes && !isDeafened) this.engine.play(chime);
  }

  // Who speaks and who is muted

  watchSounds(stay) {
    this.after(this.timing.soundCheck, async () => {
      if (this.stay !== stay) return;
      await this.lookAtSounds(stay);
      this.watchSounds(stay);
    });
  }

  async lookAtSounds(stay) {
    const links = [...stay.links.values()].filter((link) => link.sound);
    // One link that does not answer hides nothing of the others, and is asked again next time.
    const looks = await Promise.all(
      links.map((link) => link.engine.sound(link.sound.newest).catch(() => null)),
    );
    if (this.stay !== stay) return;
    links.forEach((link, i) => looks[i] && link.sound?.look(looks[i]));
    stay.isSoundHeld = this.engine.isHeld();
    if (this.choices.isMicrophoneClosed) stay.speech.clear();
    else stay.speech.look(links.length ? this.engine.loudness() : null);
    this.publish();
  }

  // The cameras

  // Opens the person's camera for everyone in the room, or opens it anew after a change of camera.
  // It fails when the camera is refused, which is then off.
  async openCamera() {
    const { stay } = this;
    if (!stay) return;
    const turn = ++stay.cameraTurn;
    if (stay.camera !== 'on') stay.camera = 'opening';
    this.publish();
    try {
      const face = await this.engine.openCamera(this.choices.state.camera);
      if (turn !== stay.cameraTurn || this.stay !== stay || !face) return;
      Object.assign(stay, { ownFace: face, ownFaceTurn: turn, camera: 'on' });
      this.publish();
      await this.engine.sendCamera();
    } catch (error) {
      if (turn !== stay.cameraTurn || this.stay !== stay) return;
      this.log(`the camera could not be opened: ${error.name}`);
      this.closeCamera();
      throw error;
    }
  }

  closeCamera() {
    const { stay } = this;
    if (!stay) return;
    stay.cameraTurn += 1;
    stay.camera = 'off';
    stay.ownFace = null;
    this.engine.closeCamera();
    this.publish();
  }

  // The picture of a participant's camera by their key, or the person's own without one.
  faceOf(key = null) {
    return (key === null ? this.stay?.ownFace : this.stay?.links.get(key)?.face) ?? null;
  }

  watchCameras(stay) {
    this.after(this.timing.cameraCheck, async () => {
      if (this.stay !== stay) return;
      await this.lookAtCameras(stay);
      this.watchCameras(stay);
    });
  }

  async lookAtCameras(stay) {
    const links = [...stay.links.values()].filter((link) => link.camera);
    const faces = await Promise.all(links.map((link) => link.engine.face().catch(() => null)));
    if (this.stay !== stay) return;
    links.forEach((link, i) => {
      if (!faces[i]) return;
      link.face = faces[i].stream;
      link.camera?.look(faces[i].pictures);
    });
    this.publish();
  }

  // The record of who is in a room this device is not in

  record(peer, group, sentAt) {
    if (!this.hints.has(group)) this.hints.set(group, new Map());
    const hinted = this.hints.get(group);
    if (!hinted.has(keyOf(peer))) {
      const others = [...hinted.values()].filter((one) => one.peer.account === peer.account);
      if (others.length >= MAX_DEVICES_OF_AN_ACCOUNT) return;
    }
    const newest = hinted.get(keyOf(peer))?.sentAt ?? sentAt;
    hinted.set(keyOf(peer), { peer, sentAt: Math.max(newest, sentAt) });
    if (this.isWatchingRecord) return;
    this.isWatchingRecord = true;
    this.watchRecord();
  }

  watchRecord() {
    this.after(this.timing.recordCheck, () => {
      this.publish();
      this.isWatchingRecord = this.hints.size > 0;
      if (this.isWatchingRecord) this.watchRecord();
    });
  }

  trimRecord() {
    for (const [group, hinted] of this.hints) {
      for (const [key, { sentAt }] of hinted)
        if (this.now() - sentAt > this.timing.recordHolds) hinted.delete(key);
      if (!hinted.size) this.hints.delete(group);
    }
  }

  // What the calls use

  // Counts while someone looks at it, and not otherwise.
  followFigures(isFollowed) {
    if (isFollowed === (this.figuring !== null)) return;
    this.figuring = isFollowed ? {} : null;
    this.figures = new Map();
    if (isFollowed) this.watchFigures(this.figuring);
    this.publish();
  }

  async watchFigures(figuring) {
    const links = [...(this.stay?.links.values() ?? [])].filter((link) => link.state === 'connected');
    const looks = await Promise.all(links.map((link) => link.engine.counts().catch(() => null)));
    if (this.figuring !== figuring) return;
    const before = this.figures;
    this.figures = new Map();
    links.forEach(({ id, peer }, i) => {
      if (!looks[i]) return;
      const figures = before.get(id)?.figures ?? new Figures();
      figures.look(looks[i]);
      this.figures.set(id, { peer, figures });
    });
    this.publish();
    this.after(this.timing.figuresEvery, () => this.figuring === figuring && this.watchFigures(figuring));
  }

  // Everyone else

  async send(stay, signal) {
    const kind = signals.KIND[signal.type];
    const content = signals.write(signal, stay.session);
    try {
      await this.service.send(stay.group, kind, content);
    } catch (error) {
      this.log(`sending ${kind} failed: ${error.message}`);
      throw error;
    }
    stay.saidAt = this.uptime();
    this.log(`sent ${kind} as ${stay.session}, ${content.length} characters`);
  }

  describe(stay, { id, peer, state, sound, camera, engine }) {
    const key = keyOf(peer);
    const device = stay.reached.get(key);
    return {
      key,
      account: peer.account,
      isOwnAccount: peer.account === this.account,
      link: state,
      // Whether the link was connected before in this stay, is not now and may come back.
      isConnectingAgain: Boolean(
        device && (state === 'connecting' || (state === 'failed' && device.due !== null)),
      ),
      isSpeaking: sound?.isSpeaking ?? false,
      isMuted: sound?.isMuted ?? false,
      isDeafened: stay.heard.get(key)?.isDeafened ?? false,
      volume: this.choices.volume(peer.account),
      // Names the link whose camera shows, or is null while none does.
      face: camera?.isOn ? id : null,
      // Whether their Kannu shows cameras, or null before that is known.
      showsCameras: state === 'connected' ? engine.showsCameras() : null,
    };
  }

  // Tells the reader of the newest state, once for every change of it.
  publish() {
    this.trimRecord();
    const { stay } = this;
    const expected = [...(stay?.expected.values() ?? [])];
    const links = expected.map(({ peer }) => ({ peer, state: 'connecting' }));
    const participants = stay
      ? [...stay.links.values(), ...links].map((link) => this.describe(stay, link))
      : [];
    if (participants.length) stay.isLooking = false;
    const seen = {};
    for (const [group, hinted] of this.hints)
      seen[group] = [...hinted.values()].map(({ peer }) => ({
        key: keyOf(peer),
        account: peer.account,
        isOwnAccount: peer.account === this.account,
      }));
    const state = {
      group: stay?.group ?? null,
      isJoining: Boolean(this.joining),
      participants,
      connection: connectionOf(participants),
      isLooking: stay?.isLooking ?? false,
      isSoundHeld: Boolean(stay?.isSoundHeld && !this.choices.state.isDeafened),
      seen,
      isSpeaking: stay?.speech.isSpeaking ?? false,
      isMuted: this.choices.state.isMuted,
      isDeafened: this.choices.state.isDeafened,
      camera: stay?.camera ?? 'off',
      ownFace: stay?.ownFace ? stay.ownFaceTurn : null,
      // What each link uses, while someone looks at it.
      figures: stay
        ? [...this.figures.values()].map(({ peer, figures }) => ({
            key: keyOf(peer),
            account: peer.account,
            ...figures.read(),
          }))
        : [],
    };
    if (JSON.stringify(state) === JSON.stringify(this.state)) return;
    this.state = state;
    this.onChange(state);
  }

  stop() {
    this.stopListening();
    this.figuring = null;
    this.onChange = () => {};
    return this.leave();
  }
}
