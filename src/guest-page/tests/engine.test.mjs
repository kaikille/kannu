// What the page gives the browser of another device's description. The browser's WebRTC itself is
// checked by the Linux relay test, which runs the page in Chrome.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { BrowserEngine, received } from '../engine.js';

const lines = (...parts) => `${parts.flat().join('\r\n')}\r\n`;
const session = ['v=0', 'o=- 1 2 IN IP4 127.0.0.1', 's=-', 't=0 0', 'a=group:BUNDLE 0 1'];
const audio = ['m=audio 9 UDP/TLS/RTP/SAVPF 111', 'c=IN IP4 0.0.0.0', 'a=mid:0', 'a=msid:s t', 'a=sendrecv'];
const announced = ['a=ssrc-group:FID 1 2', 'a=ssrc:1 cname:x', 'a=ssrc:2 cname:x'];
const video = ['m=video 9 UDP/TLS/RTP/SAVPF 96', 'a=mid:1', 'a=ssrc-group:FID 3 4', 'a=ssrc:3 cname:x', 'a=ssrc:4 cname:x'];
const clean = lines(session, audio, 'a=rtcp-mux', video);

test('the audio section announces no stream and the rest stays as it was', () => {
  assert.equal(received(clean), clean);
  assert.equal(received(lines(session, audio, announced, 'a=rtcp-mux', video)), clean);
  // The video section first, and an audio section after it.
  assert.equal(received(lines(session, video, audio, announced)), lines(session, video, audio));
  // Written in ways one browser or another may read all the same.
  const odd = ['A=SSRC:1 cname:x', 'a=ssrc', 'a=ssrc 1', 'a=ssrc-group'];
  assert.equal(received(lines(session, audio, odd, video)), lines(session, audio, video));
  assert.equal(received(lines(session, audio, announced).replaceAll('\r\n', '\n')), lines(session, audio));
});

test('a description with two audio sections is refused', () => {
  const muted = ['m=audio 0 UDP/TLS/RTP/SAVPF 111', 'a=mid:2', 'a=inactive'];
  for (const second of [audio, muted, ['M=AUDIO 9 RTP/AVP 0'], ['m=audio\t9 RTP/AVP 0']]) {
    assert.throws(() => received(lines(session, audio, video, second)), /more than one audio section/);
    assert.throws(() => received(lines(session, audio, second, video)), /more than one audio section/);
  }
});

test('the browser gets each description only so', async (context) => {
  const given = [];
  class Connection {
    iceGatheringState = 'complete';
    signalingState = 'stable';
    localDescription = { sdp: 'own' };
    addTrack() {}
    getTransceivers() {
      return [];
    }
    async createAnswer() {}
    async setLocalDescription() {}
    async setRemoteDescription(description) {
      given.push(description);
    }
  }
  const before = { RTCPeerConnection: globalThis.RTCPeerConnection, Audio: globalThis.Audio };
  context.after(() => Object.assign(globalThis, before));
  Object.assign(globalThis, { RTCPeerConnection: Connection, Audio: class {} });
  const track = { stop() {} };
  const engine = new BrowserEngine({
    getMicrophone: async () => ({ getAudioTracks: () => [track], getTracks: () => [track] }),
  });
  await engine.start();
  const sent = lines(session, audio, announced, 'a=rtcp-mux', video);
  assert.equal(await engine.makeLink().answer(sent), 'own');
  await engine.makeLink().accept(sent);
  assert.deepEqual(given, [
    { type: 'offer', sdp: clean },
    { type: 'answer', sdp: clean },
  ]);
  const doubled = lines(session, audio, audio);
  await assert.rejects(engine.makeLink().answer(doubled), /more than one audio section/);
  await assert.rejects(engine.makeLink().accept(doubled), /more than one audio section/);
  assert.equal(given.length, 2);
});
