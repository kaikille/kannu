// A group, an engine and a clock in memory, for the rules of the voice room, as the fakes of the
// apps' tests have them.
import { Choices } from '../choices.js';
import { VoiceRoom } from '../room.js';
import { KIND, read, write } from '../signal.js';

export const settle = () => new Promise((resolve) => setImmediate(resolve));

export const accountOf = (digit) => String(digit).repeat(64);
export const sessionOf = (digit) => String(digit).repeat(16);

// Time that moves only when a test moves it, and the timers on it.
export class Clock {
  constructor() {
    this.ms = 0;
    this.timers = [];
  }

  after = (ms, run) => {
    this.timers.push({ at: this.ms + ms, run });
  };
  uptime = () => this.ms;
  now = () => 1_800_000_000 + Math.floor(this.ms / 1000);

  // Runs what is due on the way, in its order.
  async advance(ms) {
    const end = this.ms + ms;
    for (;;) {
      await settle();
      const [next] = this.timers.sort((a, b) => a.at - b.at);
      if (!next || next.at > end) break;
      this.timers.shift();
      this.ms = Math.max(this.ms, next.at);
      next.run();
    }
    this.ms = Math.max(this.ms, end);
    await settle();
  }

  // Lets time pass in which nothing runs, as while a computer sleeps.
  async sleep(ms) {
    this.ms += ms;
    await this.advance(0);
  }
}

class FakeLink {
  constructor(engine, number) {
    Object.assign(this, { engine, number, isClosed: false, isPlaying: true, volume: 100 });
    this.offered = null;
    this.accepted = [];
    this.look = null;
    // The pictures that came from the other side's camera, and whether it shows one.
    this.pictures = 0;
    this.shows = true;
    this.onState = () => {};
    // What the browser counted so far, which a test sets.
    this.counted = null;
  }

  async offer() {
    await this.engine.gathering;
    return `offer ${this.number}`;
  }

  async answer(sdp) {
    if (this.engine.refusesOffers) throw new Error('no description');
    this.offered = sdp;
    return `answer ${this.number}`;
  }

  async accept(sdp) {
    if (sdp === 'nonsense') throw new Error('no description');
    this.accepted.push(sdp);
  }

  setPlaying(isPlaying) {
    this.isPlaying = isPlaying;
  }

  setVolume(volume) {
    this.volume = volume;
  }

  async sound() {
    return this.look;
  }

  async face() {
    return { stream: `face ${this.number}`, pictures: this.pictures };
  }

  showsCameras() {
    return this.shows;
  }

  async counts() {
    if (!this.counted) throw new Error('closed');
    return structuredClone(this.counted);
  }

  close() {
    this.isClosed = true;
  }
}

export class FakeEngine {
  constructor() {
    this.links = [];
    this.starts = [];
    this.isOn = false;
    this.microphone = null;
    this.played = [];
    this.level = null;
    // What a microphone waits for, as for a person's answer, and whether it is refused.
    this.opening = null;
    this.refuses = false;
    this.gathering = null;
    // The cameras that were asked for, and how the camera is: closed, open or sent.
    this.asked = [];
    this.camera = 'closed';
    this.cameraOpening = null;
    this.closings = 0;
    this.refusesCamera = false;
    // Whether the browser plays nothing before a press.
    this.holds = false;
    // The recordings of the microphone for its owner alone, and the sounds played of them.
    this.records = true;
    this.recordings = [];
    this.players = [];
  }

  async start(wanted) {
    this.starts.push(wanted);
    this.isOn = true;
    await this.setMicrophone(wanted);
  }

  async setMicrophone(wanted) {
    if (!wanted.isMicrophoneClosed) {
      await this.opening;
      if (this.refuses) throw Object.assign(new Error('refused'), { name: 'NotAllowedError' });
    }
    this.microphone = wanted;
  }

  stop() {
    this.isOn = false;
    this.closeCamera();
  }

  async openCamera(camera) {
    this.camera = 'closed';
    const number = this.asked.push(camera);
    const { closings } = this;
    await this.cameraOpening;
    if (number !== this.asked.length || closings !== this.closings) return null;
    if (this.refusesCamera) throw Object.assign(new Error('refused'), { name: 'NotAllowedError' });
    this.camera = 'open';
    return `own face ${number}`;
  }

  async sendCamera() {
    this.camera = 'sent';
  }

  closeCamera() {
    this.camera = 'closed';
    this.closings += 1;
  }

  async cameras() {
    return [];
  }

  wake() {
    this.holds = false;
  }

  isHeld() {
    return this.holds;
  }

  loudness() {
    return this.level;
  }

  play(chime) {
    this.played.push(chime);
  }

  async microphones() {
    return [];
  }

  canRecord() {
    return this.records;
  }

  async record(wanted, bitrates) {
    await this.opening;
    if (this.refuses) throw Object.assign(new Error('refused'), { name: 'NotAllowedError' });
    const recording = { wanted, bitrates, isClosed: false, close: () => (recording.isClosed = true) };
    recording.sounds = async () => {
      recording.close();
      return bitrates.map((bitrate) => `at ${bitrate}`);
    };
    this.recordings.push(recording);
    return recording;
  }

  playSound(sound, from, onEnd) {
    const player = { sound, from, onEnd, isOn: true, at: from };
    this.players.push(player);
    return { place: () => player.at, stop: () => (player.isOn = false) };
  }

  makeLink() {
    const link = new FakeLink(this, this.links.length);
    this.links.push(link);
    return link;
  }

  get last() {
    return this.links.at(-1);
  }
}

// The groups by their ids, and every event sent to them. Each room hears every event but its own.
export class FakeGroups {
  constructor(groups) {
    this.groups = new Map(Object.entries(groups));
    this.sent = [];
    this.rooms = new Set();
    this.takes = true;
    this.isConnected = true;
    // What a send waits for.
    this.sending = null;
    // Whether what a room sends reaches the others by itself.
    this.carries = true;
  }

  serviceFor(account) {
    return {
      members: (group) => {
        const members = this.groups.get(group);
        return members?.includes(account) ? members : null;
      },
      isConnected: () => this.isConnected,
      send: async (group, kind, content) => {
        await this.sending;
        if (!this.takes) throw new Error('no relay took it');
        const event = { group, sender: account, kind, content, sentAt: this.now() };
        this.sent.push(event);
        if (this.carries)
          for (const room of this.rooms) if (room.account !== account) room.receiveEvent(event);
      },
    };
  }

  // What was sent since the last call, as { type, session, ... }.
  take() {
    return this.sent.splice(0).map(({ kind, content, sender }) => {
      const { session, signal } = read(kind, content);
      return { ...signal, session, sender };
    });
  }

  setMembers(group, members) {
    if (members) this.groups.set(group, members);
    else this.groups.delete(group);
    for (const room of this.rooms) room.groupChanged(group);
  }
}

// One device under test, account 5 by default, so that accounts on both sides of it exist.
export function deviceIn(groups, clock, { digit = 5, choices = new Choices(), sessions = [] } = {}) {
  groups.now = clock.now;
  const engine = new FakeEngine();
  const account = accountOf(digit);
  const states = [];
  const lines = [];
  let made = 0;
  const room = new VoiceRoom({
    account,
    service: groups.serviceFor(account),
    engine,
    choices,
    onChange: (state) => states.push(state),
    log: (line) => lines.push(line),
    now: clock.now,
    uptime: clock.uptime,
    after: clock.after,
    makeId: () => sessions[made++] ?? `${digit}${String(made).padStart(15, '0')}`,
  });
  groups.rooms.add(room);
  const from = (sender, session, signal, { group = 'g', age = 0 } = {}) => {
    const event = {
      group,
      sender: accountOf(sender),
      kind: KIND[signal.type],
      content: write(signal, session),
      sentAt: clock.now() - age,
    };
    room.receiveEvent(event);
    return settle();
  };
  return {
    room,
    engine,
    choices,
    account,
    states,
    lines,
    from,
    get me() {
      return { account, session: room.stay?.session };
    },
    get rows() {
      return room.state.participants;
    },
  };
}
