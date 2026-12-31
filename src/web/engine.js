// The browser's WebRTC for the voice room: the microphone, one RTCPeerConnection for each link with
// the audio and video sections the apps' engines make, and the sounds of the room. Nothing is sent
// on the video section, and nothing that arrives on it is shown.
export const STUN_SERVERS = ['stun:stun.cloudflare.com:3478'];
const GATHERING_TIMEOUT = 2000;
// The notes of the two sounds, and how loud they are at most.
const LOW = 523.25;
const HIGH = 783.99;
const CHIME_SECONDS = 0.3;
const FIRST_NOTE_SECONDS = 0.11;
const CHIME_AMPLITUDE = 4700 / 32768;

// Another device's description as the browser may have it: one audio section, open both ways, that
// announces no streams, so that silencing the link silences all it sends. Where the section names
// RED, which carries each packet's sound twice, it comes first, since a browser sends the first
// format it knows.
export function received(sdp) {
  const lines = sdp.split(/\r\n|\r|\n/);
  let media = '';
  let audioLine = -1;
  let red = null;
  const kept = [];
  for (const line of lines) {
    const section = /^m=\s*(\w*)/i.exec(line);
    if (section) {
      media = section[1].toLowerCase();
      if (media === 'audio') {
        if (audioLine >= 0) throw new Error('a description with more than one audio section');
        audioLine = kept.length;
      }
    }
    if (media === 'audio' && /^a=ssrc(-group)?\b/i.test(line)) continue;
    if (media === 'audio') red ??= /^a=rtpmap:(\d+) red\/48000/i.exec(line)?.[1] ?? null;
    const isOneWay = /^a=(sendonly|inactive)\s*$/i.test(line);
    kept.push(isOneWay && (media === 'audio' || media === '') ? 'a=sendrecv' : line);
  }
  if (red !== null) {
    const [kind, port, protocol, ...formats] = kept[audioLine].split(' ');
    const others = formats.filter((format) => format !== red);
    if (others.length < formats.length)
      kept[audioLine] = [kind, port, protocol, red, ...others].join(' ');
  }
  return kept.join('\r\n');
}

// One sample of a sound, at a time in seconds: two notes, up for one who came and down for one who
// went, as chimes.h of the Linux engine makes them.
export function chimeSample(chime, at) {
  const isFirst = at < FIRST_NOTE_SECONDS;
  const since = isFirst ? at : at - FIRST_NOTE_SECONDS;
  const left = (isFirst ? FIRST_NOTE_SECONDS : CHIME_SECONDS) - at;
  if (left <= 0) return 0;
  const note = (chime === 'came') === isFirst ? LOW : HIGH;
  // Both ends of a note are drawn in, so that neither clicks.
  const edge = Math.min(1, since / 0.005, left / 0.02);
  return edge * Math.exp(-since / 0.12) * Math.sin(2 * Math.PI * note * since);
}

// Decibels below the loudest there is, as RFC 6464 counts them.
const loudnessOf = (level) =>
  level > 0 ? Math.min(127, Math.max(0, Math.round(-20 * Math.log10(level)))) : 127;

export class BrowserEngine {
  constructor({
    iceServers = [{ urls: STUN_SERVERS }],
    media = navigator.mediaDevices,
    makeContext = () => new AudioContext({ latencyHint: 'interactive' }),
  } = {}) {
    Object.assign(this, { iceServers, media, makeContext });
    this.links = new Set();
    this.track = null;
    this.isMicrophoneClosed = true;
    this.line = Promise.resolve();
    // Counts the ends of a room, so that a microphone that opens after one is let go again.
    this.ends = 0;
    // Called when the microphone is gone, such as one that was unplugged.
    this.onMicrophoneEnded = () => {};
  }

  // Gets the engine ready for a room. It fails when the microphone is wanted and refused.
  async start(wanted) {
    this.context ??= this.makeContext();
    this.context.resume().catch(() => {});
    await this.setMicrophone(wanted);
  }

  stop() {
    this.ends += 1;
    for (const link of [...this.links]) link.close();
    this.letGo();
    this.isMicrophoneClosed = true;
  }

  // Opens, changes or closes the microphone, one call after the other. A muted person's stays open
  // with its sound switched off, once it was open in this room: a browser may ask the person again
  // for one that is opened anew. No packet goes out meanwhile.
  setMicrophone(wanted) {
    const { ends } = this;
    const done = this.line.then(() => this.follow(wanted, ends));
    this.line = done.catch(() => {});
    return done;
  }

  async follow({ isMicrophoneClosed, microphone, suppressesNoise }, ends) {
    if (ends !== this.ends) return;
    if (!isMicrophoneClosed) {
      const isThere = (await this.microphones()).some((one) => one.id === microphone);
      if (ends !== this.ends) return;
      const settings = JSON.stringify([isThere ? microphone : null, suppressesNoise]);
      if (this.track?.readyState !== 'live' || this.settings !== settings) {
        this.letGo();
        await this.open(isThere ? microphone : null, suppressesNoise, ends);
        this.settings = settings;
      }
    }
    if (ends !== this.ends) return;
    this.isMicrophoneClosed = isMicrophoneClosed;
    if (this.track) this.track.enabled = !isMicrophoneClosed;
    await Promise.all([...this.links].map((link) => link.syncTrack()));
  }

  async open(microphone, noiseSuppression, ends) {
    const audio = { echoCancellation: true, noiseSuppression, autoGainControl: true };
    if (microphone) audio.deviceId = { exact: microphone };
    const stream = await this.media.getUserMedia({ audio, video: false });
    const [track] = stream.getAudioTracks();
    if (ends !== this.ends) {
      track?.stop();
      return;
    }
    if (!track) throw new Error('the microphone gave no sound');
    this.track = track;
    track.onended = () => this.track === track && this.onMicrophoneEnded();
    this.source = this.context.createMediaStreamSource(stream);
    this.analyser = this.context.createAnalyser();
    this.analyser.fftSize = 2048;
    this.source.connect(this.analyser);
  }

  letGo() {
    this.source?.disconnect();
    this.track?.stop();
    this.source = this.analyser = this.track = null;
  }

  // The microphones the browser names, each { id, name }. It names none before the person let the
  // page have one.
  async microphones() {
    const devices = await this.media.enumerateDevices().catch(() => []);
    return devices
      .filter((device) => device.kind === 'audioinput' && device.deviceId)
      .map((device) => ({ id: device.deviceId, name: device.label }));
  }

  // How loud the microphone is, after what the browser does to its sound, or null while closed.
  loudness() {
    if (!this.analyser || this.isMicrophoneClosed) return null;
    const samples = new Float32Array(this.analyser.fftSize);
    this.analyser.getFloatTimeDomainData(samples);
    return loudnessOf(Math.sqrt(samples.reduce((sum, one) => sum + one * one, 0) / samples.length));
  }

  play(chime) {
    const { context } = this;
    if (!context) return;
    const buffer = context.createBuffer(1, CHIME_SECONDS * context.sampleRate, context.sampleRate);
    const samples = buffer.getChannelData(0);
    for (let i = 0; i < samples.length; i++)
      samples[i] = CHIME_AMPLITUDE * chimeSample(chime, i / context.sampleRate);
    const player = context.createBufferSource();
    player.buffer = buffer;
    player.connect(context.destination);
    player.start();
  }

  makeLink() {
    const link = new BrowserLink(this);
    this.links.add(link);
    return link;
  }
}

class BrowserLink {
  constructor(engine) {
    this.engine = engine;
    this.onState = () => {};
    this.isPlaying = true;
    this.volume = 100;
    this.connection = new RTCPeerConnection({ iceServers: engine.iceServers });
    this.player = new Audio();
    this.player.autoplay = true;
    this.connection.ontrack = ({ track, receiver }) => {
      if (track.kind !== 'audio') return;
      this.receiver = receiver;
      track.enabled = this.isPlaying;
      this.stream = new MediaStream([track]);
      this.player.srcObject = this.stream;
      this.player.play().catch(() => {});
      this.setVolume(this.volume);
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
    for (const kind of ['audio', 'video'])
      this.connection.addTransceiver(kind, { direction: 'sendrecv' });
    return this.describe();
  }

  async answer(sdp) {
    await this.connection.setRemoteDescription({ type: 'offer', sdp: received(sdp) });
    return this.describe();
  }

  async accept(sdp) {
    await this.connection.setRemoteDescription({ type: 'answer', sdp: received(sdp) });
  }

  // The link's own description, once every address is in it, or after 2 seconds with the ones found
  // by then, as the apps send theirs.
  async describe() {
    const { connection } = this;
    for (const transceiver of connection.getTransceivers()) {
      transceiver.direction = 'sendrecv';
      if (transceiver.receiver.track.kind === 'video') nameOnlyVp8(transceiver);
    }
    await this.syncTrack();
    await connection.setLocalDescription();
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

  // Sends the microphone, or while it is closed no packet at all.
  async syncTrack() {
    const { track, isMicrophoneClosed } = this.engine;
    const sent = isMicrophoneClosed ? null : track;
    for (const { receiver, sender } of this.connection.getTransceivers())
      if (receiver.track.kind === 'audio' && sender.track !== sent) await sender.replaceTrack(sent);
  }

  setPlaying(isPlaying) {
    this.isPlaying = isPlaying;
    for (const { track } of this.connection.getReceivers())
      if (track.kind === 'audio') track.enabled = isPlaying;
  }

  // In percent. A media element plays at most as loud as the sound is, so what is louder goes
  // through a gain, and the element stays on without a sound of its own: Chrome hands a link's
  // sound to a gain only while an element plays it.
  setVolume(percent) {
    this.volume = percent;
    const isLouder = percent > 100;
    this.player.volume = Math.min(percent / 100, 1);
    this.player.muted = isLouder;
    if (isLouder && this.stream && !this.gain) {
      const { context } = this.engine;
      this.gain = context.createGain();
      this.source = context.createMediaStreamSource(this.stream);
      this.source.connect(this.gain).connect(context.destination);
    }
    if (this.gain) this.gain.gain.value = isLouder ? percent / 100 : 0;
  }

  // One look at the link's sound: a name for the newest packet, which is `newest` again while none
  // came, how loud its sender says it is, and how much else has arrived on the link.
  async sound(newest) {
    if (this.connection.signalingState === 'closed') return null;
    const [source] = this.receiver?.getSynchronizationSources() ?? [];
    const name = source ? `${source.source}/${source.rtpTimestamp}` : newest;
    if (name !== newest) {
      const { audioLevel } = source;
      return { newest: name, loudness: audioLevel === undefined ? null : loudnessOf(audioLevel), signs: 0 };
    }
    return { newest, loudness: null, signs: await this.signs() };
  }

  // A number that grows with whatever arrives on the link, the checks of the connection included.
  async signs() {
    let signs = 0;
    for (const report of (await this.connection.getStats()).values())
      if (report.type === 'candidate-pair')
        signs += (report.requestsReceived ?? 0) + (report.responsesReceived ?? 0) + (report.bytesReceived ?? 0);
    return signs;
  }

  close() {
    this.onState = () => {};
    this.connection.close();
    this.player.srcObject = null;
    this.source?.disconnect();
    this.gain?.disconnect();
    this.engine.links.delete(this);
  }
}

// VP8 and what repairs it, the one format every app lists: a device that shows no screen names no
// other.
function nameOnlyVp8(transceiver) {
  const formats = RTCRtpReceiver.getCapabilities('video')?.codecs ?? [];
  const kept = formats.filter(({ mimeType }) => /^video\/(vp8|rtx|red|ulpfec)$/i.test(mimeType));
  if (kept.some(({ mimeType }) => /vp8$/i.test(mimeType))) transceiver.setCodecPreferences?.(kept);
}
