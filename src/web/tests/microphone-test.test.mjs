// The test of the microphone against a fake engine and a clock: when it records, what it plays, and
// that a room hears nothing of it.
import assert from 'node:assert/strict';
import test from 'node:test';
import { Choices } from '../choices.js';
import { BITRATES, MicrophoneTest } from '../microphone-test.js';
import { Clock, FakeEngine, settle } from './fakes.mjs';

const [LOW, CALL, HIGH] = BITRATES;
const SPEECH = 20;
const QUIET = 70;
const DIGITAL_SILENCE = 127;

function made({ group = null, kept = null } = {}) {
  const clock = new Clock();
  const engine = new FakeEngine();
  engine.level = QUIET;
  const choices = new Choices(kept);
  const place = { group };
  const errors = [];
  const one = new MicrophoneTest({
    engine, choices, room: () => place.group, onFail: (error) => errors.push(error.name),
    uptime: clock.uptime, after: clock.after,
  });
  return { clock, engine, choices, place, errors, one };
}

// One that recorded 2 seconds of speech after 1 of quiet.
async function ready(options) {
  const all = made(options);
  await all.one.start();
  await all.clock.advance(1000);
  all.engine.level = SPEECH;
  await all.clock.advance(2000);
  all.engine.level = QUIET;
  await all.clock.advance(1100);
  return all;
}

test('the recording ends a second after the words and plays as a call carries them', async () => {
  const { engine, one, clock } = await ready();
  const [recording] = engine.recordings;
  assert.deepEqual([recording.bitrates, recording.isClosed], [BITRATES, true]);
  assert.deepEqual(recording.wanted, { microphone: null, suppressesNoise: true });
  assert.deepEqual([one.state.step, one.state.bitrate], ['ready', CALL]);
  const [player] = engine.players;
  assert.equal(player.sound, `at ${CALL}`);
  // From half a second before the first word.
  assert.ok(Math.abs(player.from - 0.6) < 0.11, `${player.from}`);
  player.onEnd();
  assert.deepEqual([one.state.step, one.state.bitrate], ['ready', null]);
  assert.ok(clock.ms < 5000);
});

test('the bar follows the loudness, and a pause between two words ends nothing', async () => {
  const { engine, one, clock } = made();
  await one.start();
  assert.equal(one.state.step, 'listening');
  engine.level = SPEECH;
  await clock.advance(500);
  assert.equal(one.state.level, 7);
  engine.level = QUIET;
  await clock.advance(700);
  assert.deepEqual([one.state.step, one.state.level], ['listening', 0]);
  engine.level = SPEECH;
  await clock.advance(200);
  assert.equal(one.state.step, 'listening');
});

test('another bitrate goes on at the same place, and the one that plays stops', async () => {
  const { engine, one } = await ready();
  engine.players[0].at = 1.5;
  one.play(HIGH);
  assert.deepEqual(engine.players.map(({ sound, from, isOn }) => [sound, from, isOn]).slice(1), [[`at ${HIGH}`, 1.5, true]]);
  assert.equal(engine.players[0].isOn, false);
  // An end that the browser tells of late is not the new one's.
  engine.players[0].onEnd();
  assert.equal(one.state.bitrate, HIGH);
  one.play(HIGH);
  assert.deepEqual([engine.players[1].isOn, one.state.bitrate], [false, null]);
  one.play(LOW);
  assert.equal(engine.players[2].from, engine.players[0].from);
});

test('who speaks on is cut at 10 seconds, and a quiet room is played too', async () => {
  for (const level of [SPEECH, QUIET]) {
    const { engine, one, clock } = made();
    engine.level = level;
    await one.start();
    await clock.advance(9900);
    assert.equal(one.state.step, 'listening');
    await clock.advance(200);
    assert.deepEqual([one.state.step, engine.players.length], ['ready', 1]);
  }
});

test('a microphone that gives nothing is named after 3 seconds, and the test then ends by itself', async () => {
  const { engine, one, clock } = made({ group: 'g' });
  engine.level = DIGITAL_SILENCE;
  await one.start();
  await clock.advance(2900);
  assert.equal(one.state.isSilent, false);
  await clock.advance(200);
  assert.deepEqual([one.state.step, one.state.isSilent], ['listening', true]);
  // Switched on meanwhile, it goes on.
  engine.level = QUIET;
  await clock.advance(200);
  assert.equal(one.state.isSilent, false);
  one.end();
  engine.level = DIGITAL_SILENCE;
  await one.start();
  await clock.advance(10100);
  assert.deepEqual([one.state.step, one.state.isSilent, one.choices.isHeld], ['off', true, false]);
  assert.ok(engine.recordings.every(({ isClosed }) => isClosed));
  assert.equal(engine.players.length, 0);
});

test('in a room the test mutes and deafens, and its end gives both back', async () => {
  const { engine, choices, one } = await ready({ group: 'g' });
  assert.deepEqual([choices.state.isMuted, choices.state.isDeafened], [true, true]);
  one.end();
  assert.deepEqual([choices.state.isMuted, choices.state.isDeafened], [false, false]);
  assert.deepEqual([one.state.step, engine.players[0].isOn], ['off', false]);
  const outside = made();
  await outside.one.start();
  assert.equal(outside.choices.isMicrophoneClosed, false);
});

test('mute, deafen, a room that is left or joined and 5 minutes each end the test', async () => {
  const ends = {
    mute: ({ choices }) => choices.switchMute(),
    deafen: ({ choices }) => choices.switchDeafen(),
    left: ({ place, one }) => ((place.group = null), one.roomChanged()),
    joined: ({ place, one }) => ((place.group = 'h'), one.roomChanged()),
    time: ({ clock }) => clock.advance(300000),
  };
  for (const [name, end] of Object.entries(ends)) {
    const all = await ready({ group: 'g' });
    all.one.roomChanged();
    assert.equal(all.one.state.step, 'ready');
    await end(all);
    assert.deepEqual([name, all.one.state.step, all.choices.isHeld, all.engine.players[0].isOn], [name, 'off', false, false]);
    // Who pressed mute or deafen had neither on, and has neither on now.
    assert.equal(all.choices.isMicrophoneClosed, false);
  }
});

test('a microphone that opens after the test ended is let go, and a refused one is told of', async () => {
  const { engine, one, errors, choices } = made({ group: 'g' });
  let open;
  engine.opening = new Promise((resolve) => (open = resolve));
  const starting = one.start();
  assert.equal(one.state.step, 'opening');
  one.end();
  open();
  await starting;
  assert.deepEqual([engine.recordings[0].isClosed, one.state.step, errors], [true, 'off', []]);
  engine.refuses = true;
  await one.start();
  assert.deepEqual([errors, one.state.step, choices.isHeld], [['NotAllowedError'], 'off', false]);
});

test('recording again drops the first words, and a recording that cannot be read is told of', async () => {
  const { engine, one, clock, errors } = await ready({ group: 'g' });
  await one.start();
  assert.deepEqual([one.state.step, one.state.bitrate, engine.players[0].isOn], ['listening', null, false]);
  assert.equal(one.choices.isHeld, true);
  one.play(HIGH);
  assert.equal(engine.players.length, 1);
  engine.recordings[1].sounds = async () => { throw Object.assign(new Error('odd'), { name: 'EncodingError' }); };
  await clock.advance(10100);
  await settle();
  assert.deepEqual([errors, one.state.step, one.choices.isHeld], [['EncodingError'], 'off', false]);
});
