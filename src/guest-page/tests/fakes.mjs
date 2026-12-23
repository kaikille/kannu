// A relay and an engine in memory, and the clock of a room under test, as the fakes of the apps'
// tests have them.
import { GuestRoom } from '../room.js';
import * as signals from '../signal.js';
import { guestNow, hostEvent, numberedKey, visitedRoom } from './rooms.mjs';

export const keyOf = (number) => numberedKey(number).publicKey;

// Waits for a condition the room meets once its crypto has run, or fails after 2 seconds.
export async function eventually(condition) {
  for (let i = 0; i < 400; i++) {
    if (await condition()) return true;
    await new Promise((resolve) => setTimeout(resolve, 5));
  }
  return condition();
}

// Lets everything already delivered be handled, before a test claims nothing happened.
export const settle = () => new Promise((resolve) => setTimeout(resolve, 60));

export class FakeRelay {
  constructor() {
    this.events = [];
    this.listeners = new Set();
    this.takes = true;
  }

  carry(event) {
    this.events.push(event);
    for (const listener of this.listeners) listener(event);
  }
}

class FakeRelays {
  constructor(relay) {
    this.relay = relay;
    this.isClosed = false;
  }

  open(roomId, onEvent) {
    this.onEvent = onEvent;
    this.relay.listeners.add(onEvent);
  }

  async send(event) {
    if (this.isClosed || !this.relay.takes) return false;
    this.relay.carry(event);
    return true;
  }

  close() {
    this.isClosed = true;
    this.relay.listeners.delete(this.onEvent);
  }
}

class FakeLink {
  constructor(number) {
    this.number = number;
    this.isClosed = false;
    this.isPlaying = true;
    this.offered = null;
    this.accepted = [];
    this.onState = () => {};
  }

  async offer() {
    return `offer ${this.number}`;
  }

  async answer(sdp) {
    this.offered = sdp;
    return `answer ${this.number}`;
  }

  async accept(sdp) {
    this.accepted.push(sdp);
  }

  setPlaying(isPlaying) {
    this.isPlaying = isPlaying;
  }

  close() {
    this.isClosed = true;
  }
}

export class FakeEngine {
  constructor() {
    this.links = [];
    this.starts = 0;
    this.stops = 0;
    this.isMuted = false;
    this.refuses = false;
    // What a start waits for, as for a person's answer about the microphone.
    this.opening = null;
    this.waiting = 0;
  }

  async start() {
    this.waiting++;
    await this.opening;
    this.waiting--;
    if (this.refuses) throw Object.assign(new Error('no microphone'), { name: 'NotAllowedError' });
    this.starts++;
  }

  stop() {
    this.stops++;
  }

  setMuted(isMuted) {
    this.isMuted = isMuted;
  }

  makeLink() {
    const link = new FakeLink(this.links.length);
    this.links.push(link);
    return link;
  }
}

// Time in milliseconds that moves only when a test moves it, and the room's timers on it.
export class Clock {
  constructor() {
    this.now = guestNow * 1000;
    this.timers = [];
  }

  after = (ms, fn) => {
    this.timers.push({ at: this.now + ms, fn });
  };

  advance(ms) {
    this.now += ms;
    const due = this.timers.filter((timer) => timer.at <= this.now);
    this.timers = this.timers.filter((timer) => timer.at > this.now);
    for (const timer of due) timer.fn();
  }

  // As in the computer's sleep: the wall's clock goes on, and the timers wait.
  sleep(ms) {
    this.now += ms;
    for (const timer of this.timers) timer.at += ms;
  }
}

// The guest under test, with the key made from a number at its first join and random keys after.
// Its links are named from 00000000000000a0 on, in order.
export async function makeGuest({ number = 2, relay = new FakeRelay(), join = true } = {}) {
  const engine = new FakeEngine();
  const clock = new Clock();
  const keys = [numberedKey(number)];
  let nextLink = 0xa0;
  const room = new GuestRoom({
    makeRelays: () => new FakeRelays(relay),
    engine,
    now: () => clock.now,
    makeKey: () => keys.shift() ?? signals.makeDeviceKey(),
    makeLinkId: () => (nextLink++).toString(16).padStart(16, '0'),
    after: clock.after,
  });
  const visited = await visitedRoom();
  if (join) await room.join(visited, 'Guest');
  const guest = {
    room,
    engine,
    clock,
    relay,
    visited,
    id: keyOf(number),
    // What the guest sent, in order.
    async sent() {
      const out = [];
      for (const event of relay.events)
        if (event.pubkey === room.state.deviceKey || event.pubkey === guest.id)
          out.push((await signals.open(event, visited)).signal);
      return out;
    },
    async sentOf(type) {
      return (await guest.sent()).filter((signal) => signal.t === type);
    },
    link(number) {
      return engine.links[number];
    },
    device(key) {
      return room.state.devices.find((device) => device.key === key);
    },
  };
  return guest;
}

// A device the test plays: it says what the test tells it to.
export class Other {
  constructor(number, relay, { host = false, proof } = {}) {
    this.key = numberedKey(number);
    this.id = this.key.publicKey;
    this.relay = relay;
    this.proof = host ? proof : null;
  }

  // At a moment in seconds since 1970.
  async say(signal, at = guestNow) {
    this.relay.carry(await hostEvent(signal, await visitedRoom(), this.key, at, this.proof));
  }
}

export const mute = (device, on, at) => ({ t: 'mute', device, on, at });
export const remove = (device) => ({ t: 'remove', device });
export const end = () => ({ t: 'end' });
