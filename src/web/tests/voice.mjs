// What the tests in a browser share: the relay behind a gate that can shut, and for the voice room's a
// page and a member of the apps in one group, and how they listen to each other. The times are those
// of this computer's one clock.
import { serve } from '../serve.mjs';
import { TEXTS } from '../texts.js';
import { openGate } from './gate.mjs';

export const isOff = !process.env.KANNU_TEST_BROWSER || !process.env.KANNU_TEST_RELAY;
export const gate = isOff ? null : await openGate(process.env.KANNU_TEST_RELAY);
// The relay is behind the gate for both sides, whose modules read its address as they load.
if (gate) process.env.KANNU_TEST_RELAY = gate.url;
export const { Browser, isFirefox } = await import('./browsers.mjs');
export const { AppMember, until, wait } = await import('./peers.mjs');

// What the browser said went wrong, apart from what the tests bring about: what the page's policy
// refused, which they count themselves, and a relay that does not answer or goes away.
export const faults = (page) =>
  page.problems.filter((one) => !/Content[- ]Security[- ]Policy|requires 'Trusted|WebSocket connection to|establish a connection|connection to ws\S+ was interrupted/.test(one));

// The app's own hum is this loud, and the browsers' beep or tone louder: decibels below the loudest.
export const HEARD = 45;

// The value of the field that has the name, once the page shows it.
export const valueOf = (page, name) =>
  until(`the page shows ${name}`, () =>
    page.run((label) => document.querySelector(`[aria-label="${label}"]`)?.value, name),
  );

export async function kannuIdOf(page) {
  await page.press(TEXTS.settings);
  const npub = await valueOf(page, TEXTS.kannuId);
  await page.press(TEXTS.back);
  return npub;
}

// Whether the page shows somebody else in the open room, and everyone there is connected to it.
export const isWhole = (page) =>
  page.run(() => {
    const people = [...document.querySelectorAll('.tiles > li:not(.nobody)')];
    return people.length > 1 && !people.some((one) => one.matches('.is-waiting'));
  });

export async function startCall(name) {
  const server = await serve(0);
  const address = `http://127.0.0.1:${server.address().port}/?relay=${encodeURIComponent(gate.url)}`;
  const [host, browser] = await Promise.all([AppMember.start('host'), Browser.open()]);
  console.log(`  ${browser.version}`);
  const group = await host.do('create', { name });
  const call = { server, host, browser, group, address };
  call.enter = async (isApart) => {
    const page = await browser.page(address, { isApart });
    await page.sees(TEXTS.startHint);
    const npub = await kannuIdOf(page);
    await until('the host can invite the page', async () => (await host.do('invite', { group, member: npub })) === 'added', 60);
    await page.press(TEXTS.accept, 60);
    await until('the room is open', () => page.run(() => document.querySelector('.room-head .join') !== null));
    return page;
  };
  call.room = () => host.do('room', { group });
  call.end = async () => {
    await Promise.all([browser.remove(), host.stop()]);
    server.close();
    gate.close();
  };
  return call;
}

// What the page's links have sent and received so far, the closed ones left out.
export const countsOf = (page) =>
  page.run(async () => {
    const found = [];
    for (const connection of window.seenByTest.connections) {
      if (connection.connectionState === 'closed') continue;
      const link = { state: connection.connectionState, sent: 0, received: 0, lost: 0, delay: 0, played: 0, trip: null };
      const reports = [...(await connection.getStats()).values()];
      for (const one of reports) {
        if (one.type === 'outbound-rtp' && one.kind === 'audio') {
          link.sent += one.packetsSent;
          link.bytes = one.bytesSent;
        }
        if (one.type === 'inbound-rtp' && one.kind === 'audio') {
          link.received += one.packetsReceived;
          link.lost += one.packetsLost;
          link.delay = one.jitterBufferDelay ?? 0;
          link.played = one.jitterBufferEmittedCount ?? 0;
          link.concealed = one.concealedSamples ?? null;
          link.samples = one.totalSamplesReceived ?? null;
        }
        if (one.type === 'candidate-pair' && one.nominated) link.trip = one.currentRoundTripTime ?? null;
      }
      const local = connection.localDescription?.sdp ?? '';
      link.addresses = [...local.matchAll(/^a=candidate:(?:\S+ ){4}(\S+)/gm)].map(([, at]) => at);
      found.push(link);
    }
    return found;
  });

// The pictures of cameras that the page has taken apart so far, and how large its links send them.
export const camerasOf = (page) =>
  page.run(async () => {
    const found = { decoded: 0, arriving: [], leaving: [], given: [] };
    for (const connection of window.seenByTest.connections) {
      if (connection.connectionState === 'closed') continue;
      for (const sender of connection.getSenders()) {
        if (sender.track?.kind !== 'video') continue;
        const [{ scaleResolutionDownBy, maxBitrate }] = sender.getParameters().encodings;
        found.given.push([scaleResolutionDownBy, maxBitrate]);
      }
      for (const one of (await connection.getStats()).values()) {
        if (one.kind !== 'video') continue;
        if (one.type === 'inbound-rtp' && one.framesDecoded) {
          found.decoded += one.framesDecoded;
          found.arriving.push([one.frameWidth, one.frameHeight]);
        }
        if (one.type === 'outbound-rtp' && one.framesEncoded) found.leaving.push([one.frameWidth, one.frameHeight]);
      }
    }
    return found;
  });

// The packets a second each way between two looks at both sides, by both sides' own counts.
export async function rates(call, page, seconds = 10) {
  const look = async () => {
    const [[link], room] = await Promise.all([countsOf(page), call.room()]);
    return { at: Date.now(), link, app: room.links[0] };
  };
  const before = await look();
  await wait(seconds * 1000);
  const after = await look();
  const each = (read) => (read(after) - read(before)) / ((after.at - before.at) / 1000);
  const emitted = after.link.played - before.link.played;
  return {
    pageSent: each((one) => one.link.sent),
    appReceived: each((one) => one.app.received),
    appSent: each((one) => one.app.sent),
    pageReceived: each((one) => one.link.received),
    lost: after.link.lost - before.link.lost,
    concealed: after.link.samples ? (after.link.concealed - before.link.concealed) / (after.link.samples - before.link.samples) : null,
    // How long the page's buffer holds the sound before it plays it, in milliseconds.
    buffered: emitted ? ((after.link.delay - before.link.delay) / emitted) * 1000 : null,
    energy: after.app.played - before.app.played,
  };
}

// Listens in the page for some seconds, to its own microphone or to the sound that arrives, and gives
// the times at which a sound began after a quiet of at least 100 ms.
export const beginnings = (page, whose, seconds, threshold = 0.004) =>
  page.run(
    async (whose, seconds, threshold) => {
      const { connections, streams } = window.seenByTest;
      const link = connections.findLast((one) => one.connectionState === 'connected');
      const track =
        whose === 'own' ? streams.at(-1).getAudioTracks()[0] : link.getReceivers().find((one) => one.track.kind === 'audio').track;
      const context = new AudioContext({ latencyHint: 'interactive' });
      await context.resume();
      const source = context.createMediaStreamSource(new MediaStream([track]));
      const analyser = context.createAnalyser();
      analyser.fftSize = 256;
      source.connect(analyser);
      const samples = new Float32Array(analyser.fftSize);
      const found = [];
      let heardAt = 0;
      const now = () => performance.timeOrigin + performance.now();
      for (const end = now() + seconds * 1000; now() < end; ) {
        analyser.getFloatTimeDomainData(samples);
        const at = now();
        if (samples.some((one) => Math.abs(one) > threshold)) {
          if (at - heardAt >= 100) found.push(at);
          heardAt = at;
        }
        await new Promise((resolve) => setTimeout(resolve, 2));
      }
      source.disconnect();
      await context.close();
      return found;
    },
    whose,
    seconds,
    threshold,
  );

// How long after each beginning on one side the next one came on the other, in milliseconds.
export function delays(from, to, longest = 450) {
  return from
    .map((at) => to.find((one) => one >= at - 5 && one - at < longest) - at)
    .filter((one) => !Number.isNaN(one));
}

export const middle = (values) => values.toSorted((one, other) => one - other)[Math.floor(values.length / 2)];
