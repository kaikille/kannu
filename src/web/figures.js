// What a link uses, worked out from what the browser counts of it. "What a call uses" in
// src/docs/web.md has the rules.

// How many looks a figure spans. With one look a second it is the mean of 2 seconds.
const LOOKS = 3;

// What one half of a link's section, its sender or its receiver, counted up to now.
export function countsOf(reports) {
  const counts = { at: 0, bytes: 0, headers: 0, codec: null, width: 0, height: 0, pictures: 0 };
  for (const report of reports.values()) {
    const isOut = report.type === 'outbound-rtp';
    if (!isOut && report.type !== 'inbound-rtp') continue;
    counts.at = Math.max(counts.at, report.timestamp);
    counts.bytes += (isOut ? report.bytesSent : report.bytesReceived) ?? 0;
    counts.headers += (isOut ? report.headerBytesSent : report.headerBytesReceived) ?? 0;
    counts.codec ??= reports.get(report.codecId) ?? null;
    counts.width ||= report.frameWidth ?? 0;
    counts.height ||= report.frameHeight ?? 0;
    counts.pictures ||= report.framesPerSecond ?? 0;
  }
  return counts;
}

// The format that the browser names, such as audio/opus. RED is a wrapper that holds each packet of
// Opus with the one before it.
function formatOf({ mimeType, clockRate, sdpFmtpLine = '' }) {
  const name = mimeType.split('/')[1];
  const isTwice = /^red$/i.test(name);
  return {
    codec: isTwice || /^opus$/i.test(name) ? 'Opus' : name.toUpperCase(),
    isTwice,
    sampleRate: clockRate ?? 0,
    isStereo: /(^|;)\s*stereo=1/.test(sdpFmtpLine),
  };
}

// What went through between two looks, in bits a second: `bitrate` with the headers and `payload`
// without them. Null while nothing does.
export function figureOf(before, now) {
  const seconds = (now.at - before.at) / 1000;
  const bytes = now.bytes - before.bytes;
  if (!(seconds > 0) || bytes <= 0) return null;
  const payload = Math.round((bytes * 8) / seconds);
  const headers = Math.max(0, now.headers - before.headers);
  const { width, height, pictures, codec } = now;
  return {
    bitrate: payload + Math.round((headers * 8) / seconds),
    payload,
    width,
    height,
    pictures: Math.round(pictures),
    ...(codec?.mimeType ? formatOf(codec) : { codec: '', isTwice: false, sampleRate: 0, isStereo: false }),
  };
}

// The figures of one link, from its newest looks.
export class Figures {
  constructor() {
    this.looks = [];
  }

  look(counts) {
    this.looks = [...this.looks, counts].slice(-LOOKS);
  }

  // { sound, camera }, each { sent, got }, or null before the second look.
  read() {
    if (this.looks.length < 2) return null;
    const before = this.looks[0];
    const now = this.looks.at(-1);
    const both = (kind) => ({
      sent: figureOf(before[kind].sent, now[kind].sent),
      got: figureOf(before[kind].got, now[kind].got),
    });
    return { sound: both('sound'), camera: both('camera') };
  }
}
