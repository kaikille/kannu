// The browser's WebRTC for the voice room: the microphone, the camera, one RTCPeerConnection for
// each link, and the sounds of the room. A link has an audio section and two for video, the first a
// screen's and the second a camera's. Nothing is sent on the screen's, and nothing that arrives on
// it is shown.
import { countsOf } from './figures.js';
import { PICTURES, Spare, VOICE_BITRATE } from './quality.js';

export const STUN_SERVERS = ['stun:stun.cloudflare.com:3478'];
const GATHERING_TIMEOUT = 2000;
// The notes of the two sounds, and how loud they are at most.
const LOW = 523.25;
const HIGH = 783.99;
const CHIME_SECONDS = 0.3;
const FIRST_NOTE_SECONDS = 0.11;
const CHIME_AMPLITUDE = 4700 / 32768;
// With more links than these each gets a small picture, since it goes out once for everyone there.
const LINKS_WITH_WHOLE_PICTURE = 2;
// What a recorder is asked for, the first that it can: Opus, in one wrapper or the other.
const RECORDINGS = ['audio/webm;codecs=opus', 'audio/ogg;codecs=opus'];

// Another device's description as the browser may have it: one audio section, open both ways, that
// announces no streams, so that silencing the link silences all it sends. Where the section names
// RED, which carries each packet's sound twice, it comes first, since a browser sends the first
// format it knows. A browser gives Opus the bits a second that the other side names as its most, so
// the description is given ours where that side names none.
export function received(sdp) {
  const lines = sdp.split(/\r\n|\r|\n/);
  let media = '';
  let audioLine = -1;
  let red = null;
  let opus = null;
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
    if (media === 'audio') {
      red ??= /^a=rtpmap:(\d+) red\/48000/i.exec(line)?.[1] ?? null;
      opus ??= /^a=rtpmap:(\d+) opus\/48000/i.exec(line)?.[1] ?? null;
    }
    const isOneWay = /^a=(sendonly|inactive)\s*$/i.test(line);
    kept.push(isOneWay && (media === 'audio' || media === '') ? 'a=sendrecv' : line);
  }
  if (red !== null) {
    const [kind, port, protocol, ...formats] = kept[audioLine].split(' ');
    const others = formats.filter((format) => format !== red);
    if (others.length < formats.length)
      kept[audioLine] = [kind, port, protocol, red, ...others].join(' ');
  }
  if (opus !== null) {
    const most = `maxaveragebitrate=${VOICE_BITRATE}`;
    const settings = kept.findIndex((line) => line.startsWith(`a=fmtp:${opus} `));
    const format = kept.findIndex((line) => line.startsWith(`a=rtpmap:${opus} `));
    if (settings < 0) kept.splice(format + 1, 0, `a=fmtp:${opus} ${most}`);
    else if (!/maxaveragebitrate=/i.test(kept[settings])) kept[settings] += `;${most}`;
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
    spare = new Spare(),
    Recorder = globalThis.MediaRecorder,
  } = {}) {
    Object.assign(this, { iceServers, media, makeContext, spare, Recorder });
    spare.onChange = () => this.syncCameras();
    spare.encoded = () => this.encoded();
    this.links = new Set();
    this.track = null;
    this.isMicrophoneClosed = true;
    // Whether the microphone is recorded for its owner alone. No link gets it for that.
    this.isRecording = false;
    this.line = Promise.resolve();
    // Counts the ends of a room, so that a microphone that opens after one is let go again.
    this.ends = 0;
    // Called when the microphone is gone, such as one that was unplugged.
    this.onMicrophoneEnded = () => {};
    this.camera = null;
    this.isCameraSent = false;
    // The newest sound of the room that waits until the browser lets the page play.
    this.waiting = null;
    // Counts the closings of the camera, so that one that opens after its closing is let go again.
    this.cameraEnds = 0;
    this.onCameraEnded = () => {};
  }

  // Gets the engine ready for a room. It fails when the microphone is wanted and refused.
  async start(wanted) {
    this.context ??= this.makeContext();
    this.wake();
    await this.setMicrophone(wanted);
  }

  // A browser plays a page's sound only once the person pressed something on the page, or while the
  // page has the microphone. Until then the sound is held, and this plays it when it may.
  wake() {
    if (this.context?.state === 'suspended') this.context.resume().catch(() => {});
    for (const link of this.links) if (link.isHeld) link.play();
  }

  isHeld() {
    return this.context?.state === 'suspended' || [...this.links].some((link) => link.isHeld);
  }

  stop() {
    this.ends += 1;
    for (const link of [...this.links]) link.close();
    this.letGo();
    this.isMicrophoneClosed = true;
    this.closeCamera();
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
    if (!isMicrophoneClosed) await this.openWith(microphone, suppressesNoise, ends);
    if (ends !== this.ends) return;
    this.isMicrophoneClosed = isMicrophoneClosed;
    if (this.track) this.track.enabled = !isMicrophoneClosed || this.isRecording;
    await Promise.all([...this.links].map((link) => link.syncTrack()));
  }

  // Opens the microphone with these settings, unless it is open with them already.
  async openWith(microphone, suppressesNoise, ends) {
    const isThere = (await this.microphones()).some((one) => one.id === microphone);
    if (ends !== this.ends) return;
    const settings = JSON.stringify([isThere ? microphone : null, suppressesNoise]);
    if (this.track?.readyState === 'live' && this.settings === settings) return;
    this.letGo();
    await this.open(isThere ? microphone : null, suppressesNoise, ends);
    this.settings = settings;
  }

  canRecord() {
    return RECORDINGS.some((type) => this.Recorder?.isTypeSupported(type));
  }

  // Records the microphone for its owner alone, opened as for a call and packed at each of these
  // bitrates at once. What was asked of the microphone before is done first, so that a room that
  // silenced it gets none of this. Gives null when the room ended meanwhile.
  record({ microphone, suppressesNoise }, bitrates) {
    this.context ??= this.makeContext();
    this.wake();
    const { ends } = this;
    const opened = this.line.then(async () => {
      const wasOpen = this.track?.readyState === 'live';
      await this.openWith(microphone, suppressesNoise, ends);
      if (ends !== this.ends) return null;
      const { track } = this;
      this.isRecording = track.enabled = true;
      try {
        return new Recording(this, bitrates, wasOpen);
      } catch (error) {
        this.endRecording(track, wasOpen);
        throw error;
      }
    });
    this.line = opened.catch(() => {});
    return opened;
  }

  // The microphone goes back to what the room has of it, or is let go. A room that asked for it
  // just before keeps it.
  endRecording(track, wasOpen) {
    this.isRecording = false;
    this.line = this.line.then(() => {
      if (this.track !== track || this.isRecording) return;
      if (this.isMicrophoneClosed && !wasOpen) this.letGo();
      else track.enabled = !this.isMicrophoneClosed;
    });
  }

  // Plays a recorded sound from a place on, in seconds.
  playSound(sound, from, onEnd) {
    const { context } = this;
    const player = context.createBufferSource();
    player.buffer = sound;
    player.connect(context.destination);
    player.onended = onEnd;
    player.start(0, from);
    const startedAt = context.currentTime - from;
    return {
      place: () => context.currentTime - startedAt,
      stop: () => {
        player.onended = null;
        player.stop();
      },
    };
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
    this.stream = stream;
    track.onended = () => this.track === track && this.onMicrophoneEnded();
    this.source = this.context.createMediaStreamSource(stream);
    this.analyser = this.context.createAnalyser();
    this.analyser.fftSize = 2048;
    this.source.connect(this.analyser);
    this.wake();
  }

  letGo() {
    this.source?.disconnect();
    this.track?.stop();
    this.source = this.analyser = this.track = this.stream = null;
  }

  // The microphones the browser names, each { id, name }. It names none before the person let the
  // page have one.
  microphones() {
    return this.devices('audioinput');
  }

  cameras() {
    return this.devices('videoinput');
  }

  async devices(kind) {
    const devices = await this.media.enumerateDevices().catch(() => []);
    return devices
      .filter((device) => device.kind === kind && device.deviceId)
      .map((device) => ({ id: device.deviceId, name: device.label }));
  }

  // Opens the camera that was picked, or the browser's own choice without one, and gives its
  // picture for the person alone: no link gets it before `sendCamera`. It gives null when the
  // camera was closed meanwhile, and fails when it is refused.
  async openCamera(camera) {
    this.closeCamera();
    const { cameraEnds } = this;
    const isThere = (await this.cameras()).some((one) => one.id === camera);
    if (cameraEnds !== this.cameraEnds) return null;
    // The camera keeps the size it starts with, since a change of it would halt the picture for a
    // moment, and what is not sent is scaled away.
    const isLarge = !this.spare.isPhone();
    const video = {
      width: { ideal: isLarge ? 1920 : 1280 },
      height: { ideal: isLarge ? 1080 : 720 },
      frameRate: { ideal: 30, max: 30 },
    };
    if (isThere) video.deviceId = { exact: camera };
    const stream = await this.media.getUserMedia({ audio: false, video });
    const [track] = stream.getVideoTracks();
    if (cameraEnds !== this.cameraEnds) {
      track?.stop();
      return null;
    }
    if (!track) throw new Error('the camera gave no picture');
    this.camera = track;
    track.onended = () => this.camera === track && this.onCameraEnded();
    this.spare.start();
    return stream;
  }

  async sendCamera() {
    this.isCameraSent = this.camera !== null;
    await this.syncCameras();
  }

  closeCamera() {
    this.cameraEnds += 1;
    this.spare.stop();
    this.camera?.stop();
    this.camera = null;
    this.isCameraSent = false;
    this.syncCameras();
  }

  async syncCameras() {
    await Promise.all([...this.links].map((link) => link.syncCamera().catch(() => {})));
  }

  // What each link gets of the camera now.
  picture() {
    if (this.links.size > LINKS_WITH_WHOLE_PICTURE) return PICTURES.many;
    return this.spare.isFree ? PICTURES.spare : PICTURES.usual;
  }

  // What all links encoded of the camera since the last look.
  async encoded() {
    const none = { time: 0, pictures: 0, pixels: 0 };
    const looks = await Promise.all([...this.links].map((link) => link.encoded().catch(() => none)));
    return looks.reduce(
      (all, one) => ({
        time: all.time + one.time,
        pictures: all.pictures + one.pictures,
        pixels: all.pixels + one.pixels,
      }),
      none,
    );
  }

  // How loud the microphone is, after what the browser does to its sound, or null while closed.
  loudness() {
    if (!this.analyser || (this.isMicrophoneClosed && !this.isRecording)) return null;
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
    // All that came while the sound was held would play at once.
    const isWaiting = context.state === 'suspended';
    if (isWaiting) this.waiting?.disconnect();
    this.waiting = isWaiting ? player : null;
    player.start();
  }

  makeLink() {
    const link = new BrowserLink(this);
    this.links.add(link);
    this.syncCameras();
    return link;
  }
}

// The microphone's sound, packed once for each bitrate.
class Recording {
  constructor(engine, bitrates, wasOpen) {
    const { Recorder, stream, track } = engine;
    Object.assign(this, { engine, track, wasOpen, isClosed: false });
    const mimeType = RECORDINGS.find((type) => Recorder.isTypeSupported(type));
    this.recorders = bitrates.map(
      (audioBitsPerSecond) => new Recorder(stream, { mimeType, audioBitsPerSecond }),
    );
    this.packed = Promise.all(
      this.recorders.map(
        (recorder) =>
          new Promise((resolve, reject) => {
            const parts = [];
            recorder.ondataavailable = ({ data }) => parts.push(data);
            recorder.onstop = () => resolve(new Blob(parts));
            recorder.onerror = ({ error }) => reject(error);
          }),
      ),
    );
    this.packed.catch(() => {});
    for (const recorder of this.recorders) recorder.start();
  }

  close() {
    if (this.isClosed) return;
    this.isClosed = true;
    for (const recorder of this.recorders) if (recorder.state !== 'inactive') recorder.stop();
    this.engine.endRecording(this.track, this.wasOpen);
  }

  // Ends the recording and resolves to its sounds, in the order of the bitrates.
  async sounds() {
    this.close();
    const packed = await this.packed;
    return Promise.all(
      packed.map(async (blob) => this.engine.context.decodeAudioData(await blob.arrayBuffer())),
    );
  }
}

export class BrowserLink {
  constructor(engine) {
    this.engine = engine;
    this.onState = () => {};
    this.isPlaying = true;
    this.isHeld = false;
    this.volume = 100;
    this.cameraLine = Promise.resolve();
    this.connection = new RTCPeerConnection({ iceServers: engine.iceServers });
    this.player = new Audio();
    this.player.autoplay = true;
    this.connection.ontrack = ({ track, receiver }) => {
      if (track.kind !== 'audio') return;
      this.receiver = receiver;
      track.enabled = this.isPlaying;
      this.stream = new MediaStream([track]);
      this.player.srcObject = this.stream;
      this.play();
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
    for (const kind of ['audio', 'video', 'video'])
      this.connection.addTransceiver(kind, { direction: 'sendrecv' });
    return this.describe();
  }

  async answer(sdp) {
    await this.connection.setRemoteDescription({ type: 'offer', sdp: received(sdp) });
    const description = await this.describe();
    await this.syncCamera();
    return description;
  }

  async accept(sdp) {
    await this.connection.setRemoteDescription({ type: 'answer', sdp: received(sdp) });
    await this.syncCamera();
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

  // The link's section for a camera, or null on a link without one.
  cameraSection() {
    const videos = this.connection
      .getTransceivers()
      .filter(({ receiver }) => receiver.track.kind === 'video');
    return videos[1] ?? null;
  }

  // Whether the other side shows a camera, or null while the two have not agreed on the link yet.
  // An app that knows nothing of cameras answers that it only receives on the section.
  showsCameras() {
    const { signalingState, currentRemoteDescription } = this.connection;
    if (signalingState !== 'stable' || !currentRemoteDescription) return null;
    return this.cameraSection()?.currentDirection === 'sendrecv';
  }

  // Sends the camera where the other side shows it, or no picture at all. One call waits for the
  // other, since a browser refuses settings that another change has overtaken.
  syncCamera() {
    const done = this.cameraLine.then(() => this.followCamera());
    this.cameraLine = done.catch(() => {});
    return done;
  }

  async followCamera() {
    const sender = this.cameraSection()?.sender;
    if (!sender || this.connection.signalingState === 'closed') return;
    const { camera, isCameraSent } = this.engine;
    const sent = isCameraSent && this.showsCameras() ? camera : null;
    if (sender.track !== sent) await sender.replaceTrack(sent);
    if (!sent) return;
    const parameters = sender.getParameters();
    if (!parameters.encodings?.length) return;
    const { pixels, maxBitrate } = this.engine.picture();
    const { width = 0, height = 0 } = sent.getSettings();
    Object.assign(parameters.encodings[0], {
      scaleResolutionDownBy: Math.max(1, Math.sqrt((width * height) / pixels)),
      maxBitrate,
      priority: 'very-low',
    });
    await sender.setParameters(parameters);
  }

  // What the link encoded of the camera since the last look: the time in seconds, the pictures and
  // the pixels. Safari does not say the time.
  async encoded() {
    const look = { time: 0, pictures: 0, size: 0 };
    const reports = (await this.cameraSection()?.sender.getStats()) ?? new Map();
    for (const report of reports.values()) {
      if (report.type !== 'outbound-rtp' || !(report.totalEncodeTime > 0)) continue;
      look.time += report.totalEncodeTime;
      look.pictures += report.framesEncoded;
      look.size = report.frameWidth * report.frameHeight;
    }
    const last = this.lastEncoded ?? look;
    this.lastEncoded = look;
    const pictures = look.pictures - last.pictures;
    return { time: look.time - last.time, pictures, pixels: pictures * look.size };
  }

  // The other side's camera: its picture, and a number that grows with each picture that arrived.
  async face() {
    const section = this.cameraSection();
    if (!section || this.connection.signalingState === 'closed') return null;
    this.faceStream ??= new MediaStream([section.receiver.track]);
    let pictures = 0;
    for (const report of (await section.receiver.getStats()).values())
      if (report.type === 'inbound-rtp') pictures += report.framesDecoded ?? 0;
    return { stream: this.faceStream, pictures };
  }

  // What the browser counted of the link's sound and camera, each { sent, got }.
  async counts() {
    const sound = this.connection
      .getTransceivers()
      .find(({ receiver }) => receiver.track.kind === 'audio');
    const both = async (section) => {
      const [sent, got] = await Promise.all(
        [section?.sender, section?.receiver].map(async (half) => countsOf((await half?.getStats()) ?? new Map())),
      );
      return { sent, got };
    };
    const [ofSound, ofCamera] = await Promise.all([both(sound), both(this.cameraSection())]);
    return { sound: ofSound, camera: ofCamera };
  }

  async play() {
    try {
      await this.player.play();
      this.isHeld = false;
    } catch (error) {
      this.isHeld = error.name === 'NotAllowedError';
    }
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
    this.engine.syncCameras();
  }
}

// VP8 and what repairs it, the one format every app lists: a device that shows no screen names no
// other.
function nameOnlyVp8(transceiver) {
  const formats = RTCRtpReceiver.getCapabilities('video')?.codecs ?? [];
  const kept = formats.filter(({ mimeType }) => /^video\/(vp8|rtx|red|ulpfec)$/i.test(mimeType));
  if (kept.some(({ mimeType }) => /vp8$/i.test(mimeType))) transceiver.setCodecPreferences?.(kept);
}
