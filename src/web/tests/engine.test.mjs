// What of the page's call engine needs no browser: what it gives the browser of another device's
// description, the sounds of the room, and when the microphone and the camera are opened, silenced
// and let go.
import assert from 'node:assert/strict';
import test from 'node:test';
import { BrowserEngine, BrowserLink, chimeSample, received } from '../engine.js';

const lines = (...parts) => `${parts.flat().join('\r\n')}\r\n`;
const session = ['v=0', 'o=- 1 2 IN IP4 127.0.0.1', 's=-', 't=0 0', 'a=group:BUNDLE 0 1'];
const audio = ['m=audio 9 UDP/TLS/RTP/SAVPF 111', 'c=IN IP4 0.0.0.0', 'a=mid:0', 'a=msid:s t', 'a=sendrecv'];
const announced = ['a=ssrc-group:FID 1 2', 'a=ssrc:1 cname:x', 'a=ssrc:2 cname:x'];
const video = ['m=video 9 UDP/TLS/RTP/SAVPF 96', 'a=mid:1', 'a=ssrc-group:FID 3 4', 'a=ssrc:3 cname:x', 'a=sendonly'];

test('the audio section announces no stream, is open both ways, and the rest stays as it was', () => {
  const clean = lines(session, audio, 'a=rtcp-mux', video);
  assert.equal(received(clean), clean);
  assert.equal(received(lines(session, audio, announced, 'a=rtcp-mux', video)), clean);
  assert.equal(received(lines(session, video, audio, announced)), lines(session, video, audio));
  for (const oneWay of ['a=sendonly', 'a=inactive']) {
    const muted = audio.map((line) => (line === 'a=sendrecv' ? oneWay : line));
    assert.equal(received(lines(session, muted, video)), lines(session, audio, video));
  }
  assert.equal(received(clean.replaceAll('\r\n', '\n')), clean);
});

test('a description with two audio sections is refused', () => {
  for (const second of [audio, ['M=AUDIO 9 RTP/AVP 0'], ['m=audio\t9 RTP/AVP 0']]) {
    assert.throws(() => received(lines(session, audio, video, second)), /more than one audio section/);
    assert.throws(() => received(lines(session, audio, second, video)), /more than one audio section/);
  }
});

test('sound sent twice comes first where the other device can', () => {
  const first = (formats) => ['m=audio 9 UDP/TLS/RTP/SAVPF ' + formats, 'a=rtpmap:111 opus/48000/2', 'a=rtpmap:63 red/48000/2'];
  assert.equal(received(lines(session, first('111 63'), video)), lines(session, first('63 111'), video));
  assert.equal(received(lines(session, first('63 111'), video)), lines(session, first('63 111'), video));
  // A format named and not offered is not added.
  assert.equal(received(lines(session, first('111'), video)), lines(session, first('111'), video));
});

test('the sounds of the room start and end without a click and never pass the loudest', () => {
  for (const chime of ['came', 'went']) {
    assert.equal(chimeSample(chime, 0), 0);
    assert.equal(chimeSample(chime, 0.3), 0);
    const samples = Array.from({ length: 14_400 }, (_, i) => chimeSample(chime, i / 48_000));
    const peak = Math.max(...samples.map(Math.abs));
    assert.ok(peak > 0.5 && peak <= 1, `${peak}`);
    const steps = samples.slice(1).map((one, i) => Math.abs(one - samples[i]));
    assert.ok(Math.max(...steps) < 0.11, `${Math.max(...steps)}`);
  }
  assert.notEqual(chimeSample('came', 0.05), chimeSample('went', 0.05));
});

// A browser's microphones: `asked` holds what each opening asked for.
class Media {
  asked = [];
  tracks = [];
  devices = [
    { kind: 'audioinput', deviceId: 'a', label: 'Desk' },
    { kind: 'audioinput', deviceId: 'b', label: 'Headset' },
    { kind: 'audiooutput', deviceId: 'c', label: 'Speaker' },
    { kind: 'audioinput', deviceId: '', label: '' },
    { kind: 'videoinput', deviceId: 'd', label: 'Webcam' },
  ];
  enumerateDevices = async () => this.devices;
  getUserMedia = async (wanted) => {
    this.asked.push(wanted);
    await this.held;
    if (this.refusal) throw this.refusal;
    const track = { readyState: 'live', enabled: true, stop: () => (track.readyState = 'ended') };
    this.tracks.push(track);
    return { getAudioTracks: () => [track], getVideoTracks: () => [track] };
  };
}
const node = () => ({ connect: (next) => next, disconnect() {} });
const makeContext = () => ({ resume: async () => {}, createMediaStreamSource: node, createAnalyser: node });
const engineOver = (media) => new BrowserEngine({ iceServers: [], media, makeContext });
const speaking = { isMicrophoneClosed: false, microphone: null, suppressesNoise: true };
const muted = { ...speaking, isMicrophoneClosed: true };

test('joining muted opens no microphone, and speaking then opens it once', async () => {
  const media = new Media();
  const engine = engineOver(media);
  await engine.start(muted);
  assert.equal(media.asked.length, 0);
  await engine.setMicrophone(speaking);
  assert.deepEqual(media.asked, [
    { audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true }, video: false },
  ]);
  // Muted, it stays open and silent, and is not asked for again.
  await engine.setMicrophone(muted);
  assert.deepEqual([media.tracks[0].readyState, media.tracks[0].enabled], ['live', false]);
  await engine.setMicrophone(speaking);
  assert.deepEqual([media.asked.length, media.tracks[0].enabled], [1, true]);
  engine.stop();
  assert.deepEqual([media.tracks[0].readyState, engine.track], ['ended', null]);
});

test('another microphone or noise suppression opens it anew, and one that is gone gives way', async () => {
  const media = new Media();
  const engine = engineOver(media);
  await engine.start(speaking);
  assert.deepEqual(await engine.microphones(), [{ id: 'a', name: 'Desk' }, { id: 'b', name: 'Headset' }]);
  await engine.setMicrophone({ ...speaking, microphone: 'b' });
  await engine.setMicrophone({ ...speaking, microphone: 'b', suppressesNoise: false });
  assert.deepEqual(media.asked.slice(1).map(({ audio }) => [audio.deviceId?.exact, audio.noiseSuppression]), [['b', true], ['b', false]]);
  assert.deepEqual(media.tracks.map((track) => track.readyState), ['ended', 'ended', 'live']);
  media.devices = media.devices.slice(0, 1);
  await engine.setMicrophone({ ...speaking, microphone: 'b', suppressesNoise: false });
  assert.equal(media.asked.at(-1).audio.deviceId, undefined);
  let ended = 0;
  engine.onMicrophoneEnded = () => (ended += 1);
  media.tracks[0].onended();
  assert.equal(ended, 0);
  media.tracks.at(-1).onended();
  assert.equal(ended, 1);
});

test('a microphone that opens after the room was left is let go', async () => {
  const media = new Media();
  let open;
  media.held = new Promise((resolve) => (open = resolve));
  const engine = engineOver(media);
  const starting = engine.start(speaking);
  while (!media.asked.length) await new Promise(setImmediate);
  engine.stop();
  open();
  await starting;
  assert.deepEqual([media.tracks[0].readyState, engine.track, engine.isMicrophoneClosed], ['ended', null, true]);
});

test('a room left while the microphones are listed opens none', async () => {
  const media = new Media();
  let list;
  media.enumerateDevices = () => new Promise((resolve) => (list = () => resolve(media.devices)));
  const engine = engineOver(media);
  const starting = engine.start(speaking);
  while (!list) await new Promise(setImmediate);
  engine.stop();
  list();
  await starting;
  assert.deepEqual([media.asked, engine.track], [[], null]);
});

test('a refused microphone fails the join and leaves none open', async () => {
  const media = new Media();
  media.refusal = Object.assign(new Error('no'), { name: 'NotAllowedError' });
  const engine = engineOver(media);
  await assert.rejects(engine.start(speaking), { name: 'NotAllowedError' });
  assert.deepEqual([engine.track, engine.loudness()], [null, null]);
  media.refusal = null;
  await engine.setMicrophone(speaking);
  assert.equal(engine.track.readyState, 'live');
});

// A link's sections for video as a browser has them once both sides agreed on the link.
const linkOver = (engine, ...directions) => {
  const link = Object.create(BrowserLink.prototype);
  const sections = directions.map((currentDirection) => {
    const sender = {
      track: null,
      replaced: 0,
      parameters: { encodings: [{}] },
      replaceTrack: async (track) => Object.assign(sender, { track, replaced: sender.replaced + 1 }),
      getParameters: () => sender.parameters,
      setParameters: async (parameters) => (sender.parameters = parameters),
    };
    return { currentDirection, sender, receiver: { track: { kind: 'video' } } };
  });
  const connection = {
    signalingState: 'stable',
    currentRemoteDescription: {},
    getTransceivers: () => [{ receiver: { track: { kind: 'audio' } }, sender: {} }, ...sections],
  };
  Object.assign(link, { engine, connection, sections });
  engine.links.add(link);
  return link;
};

test('a camera is shown to nobody before it is sent, and only where the other side shows one', async () => {
  const media = new Media();
  const engine = engineOver(media);
  const friend = linkOver(engine, 'sendrecv', 'sendrecv');
  const olderApp = linkOver(engine, 'sendrecv', 'sendonly');
  const oldest = linkOver(engine, 'sendrecv');
  assert.deepEqual([friend, olderApp, oldest].map((link) => link.showsCameras()), [true, false, false]);
  await engine.openCamera(null);
  assert.deepEqual(media.asked, [
    {
      audio: false,
      video: { width: { ideal: 1280 }, height: { ideal: 720 }, frameRate: { ideal: 30, max: 30 } },
    },
  ]);
  assert.equal(friend.sections[1].sender.track, null);
  await engine.sendCamera();
  const sent = (link) => link.sections.map(({ sender }) => sender.track);
  assert.deepEqual(sent(friend), [null, media.tracks[0]]);
  assert.deepEqual([sent(olderApp), sent(oldest)], [[null, null], [null]]);
  engine.closeCamera();
  await engine.syncCameras();
  assert.deepEqual([sent(friend), media.tracks[0].readyState], [[null, null], 'ended']);
});

test('each link gets half the picture once there are more than two', async () => {
  const engine = engineOver(new Media());
  const links = [linkOver(engine, 'sendrecv', 'sendrecv'), linkOver(engine, 'sendrecv', 'sendrecv')];
  const sizes = () => links.map((link) => link.sections[1].sender.parameters.encodings[0].scaleResolutionDownBy);
  await engine.openCamera(null);
  await engine.sendCamera();
  assert.deepEqual(sizes(), [1, 1]);
  links.push(linkOver(engine, 'sendrecv', 'sendrecv'));
  await engine.syncCameras();
  assert.deepEqual(sizes(), [2, 2, 2]);
});

test('the camera that was picked is opened, and one that opens after its closing is let go', async () => {
  const media = new Media();
  const engine = engineOver(media);
  assert.deepEqual(await engine.cameras(), [{ id: 'd', name: 'Webcam' }]);
  await engine.openCamera('d');
  assert.equal(media.asked[0].video.deviceId.exact, 'd');
  await engine.openCamera('gone');
  assert.equal(media.asked[1].video.deviceId, undefined);
  let open;
  media.held = new Promise((resolve) => (open = resolve));
  const opening = engine.openCamera(null);
  while (media.asked.length < 3) await new Promise(setImmediate);
  engine.stop();
  open();
  assert.equal(await opening, null);
  assert.deepEqual(media.tracks.map((track) => track.readyState), ['ended', 'ended', 'ended']);
  assert.equal(engine.camera, null);
});

test('a camera that is unplugged is told of once, and one that gave way is not', async () => {
  const media = new Media();
  const engine = engineOver(media);
  let ended = 0;
  engine.onCameraEnded = () => (ended += 1);
  await engine.openCamera(null);
  await engine.openCamera(null);
  media.tracks[0].onended();
  assert.equal(ended, 0);
  media.tracks[1].onended();
  assert.equal(ended, 1);
});

test('what the browser holds back plays once it may, and of the sounds only the newest', async () => {
  const players = [];
  const context = {
    state: 'suspended',
    allowed: false,
    sampleRate: 48_000,
    destination: {},
    createMediaStreamSource: node,
    createAnalyser: node,
    createBuffer: (_, length) => ({ getChannelData: () => new Float32Array(length), copyToChannel() {} }),
    createBufferSource: () => {
      const player = { isOn: false, connect: () => (player.isOn = true), disconnect: () => (player.isOn = false), start() {} };
      players.push(player);
      return player;
    },
    resume: async () => {
      if (context.allowed) context.state = 'running';
    },
  };
  const engine = new BrowserEngine({ iceServers: [], media: new Media(), makeContext: () => context });
  assert.equal(engine.isHeld(), false);
  await engine.start(muted);
  assert.equal(engine.isHeld(), true);
  const link = linkOver(engine);
  link.syncTrack = async () => {};
  let error = Object.assign(new Error('no press yet'), { name: 'NotAllowedError' });
  link.player = { play: async () => { if (error) throw error; } };
  await link.play();
  for (const chime of ['came', 'went', 'came']) engine.play(chime);
  assert.deepEqual(players.map(({ isOn }) => isOn), [false, false, true]);
  // An open microphone lets the page play.
  context.allowed = true;
  error = null;
  await engine.setMicrophone(speaking);
  await new Promise((resolve) => setTimeout(resolve));
  assert.deepEqual([context.state, link.isHeld, engine.isHeld()], ['running', false, false]);
  engine.play('went');
  assert.deepEqual(players.map(({ isOn }) => isOn), [false, false, true, true]);
  // A play that another one interrupts is not held back.
  error = Object.assign(new Error('a new load'), { name: 'AbortError' });
  await link.play();
  assert.equal(engine.isHeld(), false);
});
