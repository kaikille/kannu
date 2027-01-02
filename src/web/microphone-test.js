// Lets a person hear a few words of theirs as a lower and a higher bitrate carry them, to find out
// whether more would do anything for their microphone. "What a call uses, and a test of the
// microphone" in src/docs/web.md has the rules.
import { VOICE_BITRATE } from './quality.js';
import { SpeechWatch, makeUptime, startTimer } from './watches.js';

export const BITRATES = [32000, VOICE_BITRATE, 256000];

export const TIMING = {
  look: 100,
  // The pause that ends the recording, and how long it is at most.
  pause: 1000,
  longest: 10000,
  silentAfter: 3000,
  // How much is played of what came before the first word.
  before: 500,
  longestTest: 300000,
};
// Loudness in decibels below the loudest there is: what the bar shows as nothing, and digital
// silence, which no microphone that is on gives.
const BAR = 60;
const SILENCE = 120;

// `step` is off, opening, listening, packing or ready. `level` goes from 0 to 10, `bitrate` is the one
// that plays or null, and `isSilent` says that the microphone gives nothing at all.
const OFF = { step: 'off', level: 0, isSilent: false, bitrate: null };

const levelOf = (loudness) => Math.round((Math.max(0, BAR - loudness) * 10) / BAR);

export class MicrophoneTest {
  // `room` gives the group whose voice room the person is in, or null.
  constructor({
    engine,
    choices,
    room,
    onChange = () => {},
    onFail = () => {},
    uptime = makeUptime(),
    after = startTimer,
    timing = {},
  }) {
    Object.assign(this, { engine, choices, room, onChange, onFail, uptime, after });
    this.timing = { ...TIMING, ...timing };
    this.state = OFF;
    // The test that runs: { room, recording, sounds, from, player }.
    this.test = null;
    choices.listen(() => {
      if (this.test?.isHolding && !choices.isHeld) this.end();
    });
  }

  publish(changes) {
    const next = { ...this.state, ...changes };
    if (JSON.stringify(next) === JSON.stringify(this.state)) return;
    this.state = next;
    this.onChange(next);
  }

  // Starts a test, or records anew in one that runs.
  async start() {
    this.drop();
    const room = this.room();
    const test = { room, isHolding: false, recording: null, sounds: null, from: 0, player: null };
    this.test = test;
    this.choices.hold(room !== null);
    test.isHolding = room !== null;
    this.publish({ ...OFF, step: 'opening' });
    this.after(this.timing.longestTest, () => this.test === test && this.end());
    try {
      const { microphone, suppressesNoise } = this.choices.state;
      const recording = await this.engine.record({ microphone, suppressesNoise }, BITRATES);
      if (this.test !== test) return recording?.close();
      if (!recording) return this.end();
      test.recording = recording;
      this.publish({ step: 'listening' });
      this.listen(test);
    } catch (error) {
      this.fail(test, error);
    }
  }

  listen(test) {
    const { look, pause, longest, silentAfter, before } = this.timing;
    const speech = new SpeechWatch(Math.floor(pause / look));
    const startedAt = this.uptime();
    let spokeAt = null;
    let isSilent = true;
    const next = () => {
      if (this.test !== test) return;
      const at = this.uptime() - startedAt;
      const loudness = this.engine.loudness();
      if (loudness !== null && loudness < SILENCE) isSilent = false;
      speech.look(loudness);
      if (speech.isSpeaking) spokeAt ??= at;
      const isOver = loudness === null || at >= longest || (spokeAt !== null && !speech.isSpeaking);
      if (isOver && isSilent) this.end({ isSilent });
      else if (isOver) this.unpack(test, Math.max(0, (spokeAt ?? 0) - before) / 1000);
      else {
        this.publish({ level: levelOf(loudness), isSilent: isSilent && at >= silentAfter });
        this.after(look, next);
      }
    };
    this.after(look, next);
  }

  async unpack(test, from) {
    this.publish({ step: 'packing', level: 0, isSilent: false });
    try {
      const sounds = await test.recording.sounds();
      if (this.test !== test) return;
      Object.assign(test, { sounds, from });
      this.publish({ step: 'ready' });
      this.play(VOICE_BITRATE);
    } catch (error) {
      this.fail(test, error);
    }
  }

  // Plays the words as this bitrate carries them, from the place that another one was at. The one
  // that plays stops.
  play(bitrate) {
    const { test } = this;
    if (!test?.sounds) return;
    const place = test.player?.place() ?? test.from;
    test.player?.stop();
    test.player = null;
    if (this.state.bitrate === bitrate) return this.publish({ bitrate: null });
    const player = this.engine.playSound(test.sounds[BITRATES.indexOf(bitrate)], place, () => {
      if (test.player !== player) return;
      test.player = null;
      this.publish({ bitrate: null });
    });
    test.player = player;
    this.publish({ bitrate });
  }

  fail(test, error) {
    if (this.test !== test) return;
    this.end();
    this.onFail(error);
  }

  drop() {
    const { test } = this;
    this.test = null;
    test?.recording?.close();
    test?.player?.stop();
  }

  // Ends the test and gives the room back as it was.
  end({ isSilent = false } = {}) {
    if (!this.test) return;
    this.drop();
    this.choices.hold(false);
    this.publish({ ...OFF, isSilent });
  }

  // The person came into a room or left one.
  roomChanged() {
    if (this.test && this.test.room !== this.room()) this.end();
  }
}
