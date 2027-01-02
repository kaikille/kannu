// What a call uses, worked out from what a browser counts, and how the page says it.
import assert from 'node:assert/strict';
import test from 'node:test';
import { Figures, countsOf, figureOf } from '../figures.js';
import { allUse, cameraUse, rate, soundUse } from '../texts.js';

const opus = { id: 'o', type: 'codec', mimeType: 'audio/opus', clockRate: 48000, sdpFmtpLine: 'minptime=10;useinbandfec=1' };
const red = { id: 'r', type: 'codec', mimeType: 'audio/red', clockRate: 48000, sdpFmtpLine: '111/111' };
const vp8 = { id: 'v', type: 'codec', mimeType: 'video/VP8', clockRate: 90000 };
const reportsOf = (...all) => new Map(all.map((one) => [one.id, one]));
// A second after second of sound: 12000 bytes of it and 50 headers of 12 bytes.
const sound = (second, codec = opus) =>
  countsOf(
    reportsOf(codec, {
      id: 's', type: 'outbound-rtp', codecId: codec.id, timestamp: 1000 * second,
      bytesSent: 12000 * second, headerBytesSent: 600 * second,
    }),
  );
const nothing = countsOf(new Map());

test('what a browser counts becomes bits a second, with the headers and without', () => {
  const figure = figureOf(sound(1), sound(3));
  assert.deepEqual([figure.bitrate, figure.payload], [100800, 96000]);
  assert.deepEqual(soundUse(figure, true), ['101 kbps', 'Opus, 48 kHz, mono', '96 kbps of sound']);
  assert.deepEqual(soundUse(figure, false), ['101 kbps', 'Opus, 48 kHz, mono']);
});

test('sound sent twice says so, and how much of it is the voice', () => {
  const figure = figureOf(sound(1, red), sound(2, red));
  assert.deepEqual(soundUse(figure, true), [
    '101 kbps', 'Opus, 48 kHz, mono', '48 kbps of sound, sent twice in case some is lost',
  ]);
});

test('stereo is told only where the format has it', () => {
  const stereo = { ...opus, sdpFmtpLine: 'minptime=10; stereo=1' };
  const only = { ...opus, sdpFmtpLine: 'sprop-stereo=1' };
  assert.equal(figureOf(sound(1, stereo), sound(2, stereo)).isStereo, true);
  assert.equal(figureOf(sound(1, only), sound(2, only)).isStereo, false);
});

test('a camera names its picture, and one that a browser tells less of leaves that out', () => {
  const camera = (second, size) =>
    countsOf(
      reportsOf(vp8, {
        id: 'c', type: 'inbound-rtp', codecId: 'v', timestamp: 1000 * second,
        bytesReceived: 500000 * second, headerBytesReceived: 12500 * second, ...size,
      }),
    );
  const size = { frameWidth: 1888, frameHeight: 1062, framesPerSecond: 29.97 };
  assert.deepEqual(cameraUse(figureOf(camera(1, size), camera(2, size))), ['4.1 Mbps', '1888 x 1062, 30 fps', 'VP8']);
  assert.deepEqual(cameraUse(figureOf(camera(1), camera(2))), ['4.1 Mbps', 'VP8']);
});

test('nothing sent, no time between two looks and a count that began anew give no figure', () => {
  assert.equal(figureOf(nothing, nothing), null);
  assert.equal(figureOf(sound(2), sound(2)), null);
  assert.equal(figureOf(sound(3), { ...sound(1), at: 4000 }), null);
});

test('the figures need a second look and follow the newest 2 seconds', () => {
  const figures = new Figures();
  const look = (sent) => figures.look({ sound: { sent, got: nothing }, camera: { sent: nothing, got: nothing } });
  look(sound(1));
  assert.equal(figures.read(), null);
  look(sound(2));
  const first = figures.read();
  assert.deepEqual([first.sound.sent.payload, first.sound.got, first.camera], [96000, null, { sent: null, got: null }]);
  // Silence: the same bytes, two seconds on.
  look({ ...sound(2), at: 3000 });
  assert.equal(figures.read().sound.sent.payload, 48000);
  look({ ...sound(2), at: 4000 });
  assert.equal(figures.read().sound.sent, null);
});

test('a rate is in kbps below 1000 and in Mbps from there on', () => {
  assert.deepEqual([400, 999_400, 999_600, 4_123_456].map(rate), ['0 kbps', '999 kbps', '1.0 Mbps', '4.1 Mbps']);
  assert.equal(allUse(1_500_000, 97_000), 'In all, you send 1.5 Mbps and get 97 kbps.');
});
