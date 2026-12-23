// The browser's WebRTC for a guest room: the microphone and one RTCPeerConnection per link, with
// the audio and video sections the apps' engines make, and nothing sent on the video one.
export const STUN_SERVERS = ['stun:stun.cloudflare.com:3478'];
const GATHERING_TIMEOUT = 2000;

const microphone = () =>
  navigator.mediaDevices.getUserMedia({
    audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true },
    video: false,
  });

// Another device's description as the browser may have it, with exactly one stream of sound to
// play. A link's sound is switched off by its track, and libwebrtc holds that switch only for the
// streams the audio section announces, so one that came under another number would be heard.
export function received(sdp) {
  const lines = sdp.split(/\r\n|\r|\n/);
  let media = '';
  let sounds = 0;
  const kept = lines.filter((line) => {
    const section = /^m=\s*(\w*)/i.exec(line);
    if (section) {
      media = section[1].toLowerCase();
      if (media === 'audio') sounds += 1;
    }
    return media !== 'audio' || !/^a=ssrc\b/i.test(line);
  });
  if (sounds > 1) throw new Error('a description with more than one audio section');
  return kept.join('\r\n');
}

export class BrowserEngine {
  constructor({ iceServers = [{ urls: STUN_SERVERS }], getMicrophone = microphone } = {}) {
    this.iceServers = iceServers;
    this.getMicrophone = getMicrophone;
    this.links = new Set();
    this.stream = null;
    this.isMuted = false;
  }

  async start() {
    if (this.stream) return;
    this.stream = await this.getMicrophone();
    this.track = this.stream.getAudioTracks()[0];
    if (!this.track) throw new Error('the microphone gave no sound');
    this.track.enabled = !this.isMuted;
  }

  stop() {
    for (const link of [...this.links]) link.close();
    for (const track of this.stream?.getTracks() ?? []) track.stop();
    this.stream = null;
    this.track = null;
    this.isMuted = false;
  }

  // A muted microphone sends silence, as the apps' engines do.
  setMuted(isMuted) {
    this.isMuted = isMuted;
    if (this.track) this.track.enabled = !isMuted;
  }

  makeLink() {
    const link = new BrowserLink(this);
    this.links.add(link);
    return link;
  }

  // Audio packets received and sent on every open link, for the tests and the room's view.
  async stats() {
    let received = 0;
    let sent = 0;
    for (const link of this.links) {
      const counts = await link.stats();
      received += counts.received;
      sent += counts.sent;
    }
    return { links: this.links.size, received, sent };
  }
}

class BrowserLink {
  constructor(engine) {
    this.engine = engine;
    this.onState = () => {};
    this.isPlaying = true;
    this.connection = new RTCPeerConnection({ iceServers: engine.iceServers });
    // As addTrack, not addTransceiver, so that an offer's audio section takes it over.
    this.connection.addTrack(engine.track, engine.stream);
    this.player = new Audio();
    this.player.autoplay = true;
    this.connection.ontrack = ({ track, streams }) => {
      if (track.kind !== 'audio') return;
      track.enabled = this.isPlaying;
      this.player.srcObject = streams[0] ?? new MediaStream([track]);
      this.player.play().catch(() => {});
    };
    this.connection.onconnectionstatechange = () => {
      const state = {
        connected: 'connected',
        failed: 'failed',
        // WebRTC keeps trying a link that lost its packets, and reports failed when it gives up.
        connecting: 'connecting',
        disconnected: 'connecting',
      }[this.connection.connectionState];
      if (state) this.onState(state);
    };
  }

  async offer() {
    this.connection.addTransceiver('video', { direction: 'sendrecv' });
    await this.connection.setLocalDescription(await this.connection.createOffer());
    return this.described();
  }

  async answer(sdp) {
    await this.connection.setRemoteDescription({ type: 'offer', sdp: received(sdp) });
    for (const transceiver of this.connection.getTransceivers())
      if (transceiver.receiver.track.kind === 'video') transceiver.direction = 'sendrecv';
    await this.connection.setLocalDescription(await this.connection.createAnswer());
    return this.described();
  }

  async accept(sdp) {
    await this.connection.setRemoteDescription({ type: 'answer', sdp: received(sdp) });
  }

  // The local description once every candidate is in it, or after 2 seconds with the ones found
  // by then, as the apps send theirs.
  async described() {
    const connection = this.connection;
    if (connection.iceGatheringState !== 'complete')
      await new Promise((resolve) => {
        const timer = setTimeout(resolve, GATHERING_TIMEOUT);
        connection.addEventListener('icegatheringstatechange', () => {
          if (connection.iceGatheringState !== 'complete') return;
          clearTimeout(timer);
          resolve();
        });
      });
    if (connection.signalingState === 'closed') throw new Error('the link was closed');
    return connection.localDescription.sdp;
  }

  setPlaying(isPlaying) {
    this.isPlaying = isPlaying;
    for (const receiver of this.connection.getReceivers())
      if (receiver.track.kind === 'audio') receiver.track.enabled = isPlaying;
  }

  async stats() {
    let received = 0;
    let sent = 0;
    if (this.connection.signalingState === 'closed') return { received, sent };
    for (const report of (await this.connection.getStats()).values()) {
      if (report.kind !== 'audio') continue;
      if (report.type === 'inbound-rtp') received += report.packetsReceived ?? 0;
      if (report.type === 'outbound-rtp') sent += report.packetsSent ?? 0;
    }
    return { received, sent };
  }

  close() {
    this.onState = () => {};
    this.connection.close();
    this.player.srcObject = null;
    this.engine.links.delete(this);
  }
}
