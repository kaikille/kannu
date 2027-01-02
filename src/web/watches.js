// The small counts behind the voice room's rules: who speaks and is muted, how long the page did
// not run, and which sound a coming or going calls for. Each holds state and knows no clock but
// the one it is handed.

// Decibels below the loudest there is. "Rules" under "The voice room" in src/docs/design.md has it.
export const QUIETEST = 45;

// Tells speech from how loud each look finds a sound. A person counts as speaking for some looks
// after the last loud one, so that the gaps between words do not show.
export class SpeechWatch {
  constructor(holds) {
    this.holds = holds;
    this.quiet = holds;
  }

  look(loudness) {
    if (loudness !== null && loudness <= QUIETEST) this.quiet = 0;
    else if (this.quiet < this.holds) this.quiet += 1;
  }

  clear() {
    this.quiet = this.holds;
  }

  get isSpeaking() {
    return this.quiet < this.holds;
  }
}

// What the looks at a connected link's sound say of the person at its other end.
export class SoundWatch {
  constructor(speechHolds, mutedAfter) {
    this.speech = new SpeechWatch(speechHolds);
    this.mutedAfter = mutedAfter;
    this.newest = null;
    this.signs = 0;
    // The looks in a row that found no new sound, and whether a sign came after the first of them.
    this.quiet = 0;
    this.isAlive = false;
    this.isMuted = false;
  }

  // `newest` names the newest sound packet, `signs` counts what else arrived on the link.
  look({ newest, loudness, signs }) {
    // The loudness stands still while no packet arrives.
    const isNew = newest !== this.newest;
    this.newest = newest;
    this.speech.look(isNew ? loudness : null);
    if (isNew) {
      this.quiet = 0;
      this.isAlive = this.isMuted = false;
    } else {
      // Of a network that comes back, a sign can arrive a moment before the sound, so one counts
      // only from the next look on.
      this.isMuted ||= this.quiet >= this.mutedAfter && this.isAlive;
      this.isAlive ||= this.quiet > 0 && signs > this.signs;
      if (this.quiet < this.mutedAfter) this.quiet += 1;
    }
    this.signs = signs;
  }

  get isSpeaking() {
    return this.speech.isSpeaking;
  }
}

// Notices that the page did not run for a while, as when the computer slept, by the time between
// two looks at the clock.
export class PauseWatch {
  constructor(longest, clock) {
    Object.assign(this, { longest, clock, last: clock(), until: null });
  }

  // Whether a pause of more than `longest` ended no longer ago than that, and no join answered it.
  look() {
    const now = this.clock();
    if (now - this.last > this.longest) this.until = now + this.longest;
    if (this.until !== null && now > this.until) this.until = null;
    this.last = now;
    return this.until !== null;
  }

  answer() {
    this.until = null;
  }
}

// Whether the camera of a device shows, by the pictures that arrived from it so far.
export class CameraWatch {
  constructor(holds, clock) {
    Object.assign(this, { holds, clock, pictures: 0, seenAt: 0, isOn: false });
  }

  look(pictures) {
    const now = this.clock();
    if (pictures > this.pictures) Object.assign(this, { pictures, seenAt: now, isOn: true });
    else if (now - this.seenAt >= this.holds) this.isOn = false;
  }
}

// Which of the others came and went while this device is in a room, by their keys.
export class Comings {
  constructor(apart, enteredAt, present) {
    Object.assign(this, { apart, enteredAt, present });
    this.coming = new Set();
    this.heard = new Set();
    this.last = {};
  }

  joined(key, sentAt) {
    if (sentAt >= this.enteredAt && !this.present.has(key)) this.coming.add(key);
  }

  // Each of these two resolves to the sound that is due, or null.
  connected(key, now) {
    const isFirst = !this.heard.has(key);
    this.heard.add(key);
    return this.coming.delete(key) && isFirst ? this.due('came', now) : null;
  }

  left(key, now) {
    this.coming.delete(key);
    return this.heard.delete(key) ? this.due('went', now) : null;
  }

  // Several of a kind close together are one.
  due(chime, now) {
    if (this.last[chime] !== undefined && now - this.last[chime] < this.apart) return null;
    this.last[chime] = now;
    return chime;
  }
}

// Milliseconds that go on while the computer sleeps, whatever its clock is set to. A browser has no
// such clock: `performance.now` stands still in a sleep on some systems, and the time of day jumps
// when someone sets it. So each step is the longer of the two.
export function makeUptime(monotonic = () => performance.now(), wall = () => Date.now()) {
  let total = 0;
  let last = [monotonic(), wall()];
  return () => {
    const now = [monotonic(), wall()];
    total += Math.max(now[0] - last[0], now[1] - last[1], 0);
    last = now;
    return total;
  };
}

export function startTimer(ms, run) {
  const timer = setTimeout(run, ms);
  timer.unref?.();
}
