// The voice room of the page in a browser, with the call engine of the apps at the other end. It runs
// only with KANNU_TEST_BROWSER and KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { TEXTS, changeVolumeOf, connection, inState, invited, percent, switchBody, voiceRoomOf, volumeOf } from '../texts.js';
import {
  HEARD, beginnings, countsOf, delays, faults, gate, isFirefox, isOff, kannuIdOf, middle, rates, startCall, until, wait,
} from './voice.mjs';

const options = { skip: isOff ? 'KANNU_TEST_BROWSER or KANNU_TEST_RELAY is not set' : false };
const pictures = process.env.KANNU_TEST_PICTURES;
const CONNECTED = inState(connection('connected'));
const ROOM = voiceRoomOf('Voice');
let call;
let page;
// What the page calls the app's member, whose library gives an account a name of its own making.
let app;

const say = (what, values) =>
  console.log(`  ${what}: ${JSON.stringify(values, (_, one) => (typeof one === 'number' ? Math.round(one * 100) / 100 : one))}`);
const picture = async (name, shown = page) => {
  if (!pictures) return;
  const kind = isFirefox ? 'firefox' : 'chrome';
  await shown.picture(path.join(pictures, `${name}-${kind}-wide.png`));
  await shown.picture(path.join(pictures, `${name}-${kind}-phone.png`), 390, 844);
};
const talking = (one) => one >= 45 && one <= 55;
const bothWays = (found) => ['pageSent', 'appReceived', 'appSent', 'pageReceived'].every((name) => talking(found[name]));
const connected = (seconds = 30) =>
  until('both sides are connected', async () => {
    const { people } = await call.room();
    return people.length && people.every((one) => one.link === 'connected') && (await page.text()).includes(CONNECTED);
  }, seconds);
const appSees = (what, look, seconds) => until(what, async () => look((await call.room()).people[0] ?? {}), seconds);

before(async () => {
  if (isOff) return;
  call = await startCall('Voice');
  page = await call.enter();
});
after(() => call?.end());

test('the page joins the room an app is in, and sound goes both ways', options, async () => {
  await call.host.do('room-join', { group: call.group });
  app = await until('the list says who is in the room', () => page.run(() => document.querySelector('.inside .name')?.textContent));
  assert.match(app, /^\p{L}+( \p{L}+)+$/u);
  await picture('room-seen');
  const pressed = Date.now();
  await page.press(ROOM);
  await connected();
  say('connected after the press, in ms', Date.now() - pressed);
  await wait(3000);
  const found = await rates(call, page);
  say('over 10 seconds', found);
  assert.ok(bothWays(found));
  assert.equal(found.lost, 0);
  assert.ok(found.energy > 0);
  const [{ addresses, trip }] = await countsOf(page);
  say('the addresses in the page\'s description', addresses);
  say('round trip in ms', trip * 1000);
  assert.ok(addresses.every((one) => /^(127\.|::1$|192\.0\.2\.1$|.+\.local$)/.test(one)), addresses.join(' '));
  await picture('room');
  await page.press(TEXTS.sound);
  await picture('room-sound');
});

// Each side is timed with the other muted: with both sending, the canceller of echoes takes some of
// one's sound for an echo of the other's.
test('how long the sound takes, each way', options, async () => {
  const choose = (muted) => call.host.do('room-choose', { muted, deafened: false });
  if (!isFirefox) {
    // Chrome's made-up microphone beeps twice a second.
    await choose(true);
    const [own, heard] = await Promise.all([
      beginnings(page, 'own', 20),
      call.host.do('room-hear', { seconds: 20, loudness: HEARD }),
    ]);
    await choose(false);
    const found = delays(own, heard);
    say('from the page to the app, in ms', { beeps: own.length, heard: heard.length, middle: middle(found), most: Math.max(...found) });
    assert.ok(found.length >= 30);
    assert.ok(middle(found) < 250);
  }
  await page.press(TEXTS.mute);
  const listening = beginnings(page, 'others', 24);
  await wait(1000);
  const opened = [];
  for (let i = 0; i < 10; i++) {
    await choose(true);
    await wait(1000);
    opened.push(await choose(false));
    await wait(1000);
  }
  const found = delays(opened, await listening, 900);
  await page.press(TEXTS.unmute);
  say('from an unmute at the app to the sound at the page, in ms', { times: found.length, middle: middle(found), most: Math.max(...found) });
  assert.ok(found.length >= 9);
  assert.ok(middle(found) < 400);
});

test('muting at the page stops its packets, and the sound is back at once', options, async () => {
  await page.press(TEXTS.mute);
  await appSees('the app sees the page muted', (one) => one.isMuted);
  await page.sees(TEXTS.muted);
  const quiet = await rates(call, page, 3);
  say('while muted', quiet);
  assert.equal(quiet.pageSent, 0);
  assert.ok(talking(quiet.pageReceived));
  await picture('muted');
  await call.host.do('room-choose', { muted: true, deafened: false });
  const opened = [];
  const hearing = call.host.do('room-hear', { seconds: 12, loudness: HEARD });
  for (let i = 0; i < 5; i++) {
    await wait(1000);
    opened.push(Date.now());
    await page.press(TEXTS.unmute);
    await wait(1000);
    if (i < 4) await page.press(TEXTS.mute);
  }
  const found = delays(opened, await hearing, 1500);
  await call.host.do('room-choose', { muted: false, deafened: false });
  // Chrome's beep comes up to half a second after the press, and Firefox's tone is always there.
  say('from a press of Unmute to the sound at the app, in ms', found);
  assert.ok(found.length >= 4);
  await appSees('the app sees the page unmuted', (one) => one.link === 'connected' && !one.isMuted);
});

test('deafening stops both ways and tells the app', options, async () => {
  await page.press(TEXTS.deafen);
  await appSees('the app sees the page deafened', (one) => one.isDeafened);
  const tracks = await page.run(() =>
    window.seenByTest.connections.flatMap((one) =>
      one.connectionState === 'closed' ? [] : one.getReceivers().filter(({ track }) => track.kind === 'audio').map(({ track }) => track.enabled),
    ),
  );
  assert.deepEqual(tracks, [false]);
  assert.equal((await rates(call, page, 2)).pageSent, 0);
  await page.press(TEXTS.undeafen);
  await appSees('the app sees that the page hears again', (one) => !one.isDeafened && !one.isMuted);
  await call.host.do('room-choose', { muted: false, deafened: true });
  await page.sees(TEXTS.deafened);
  await call.host.do('room-choose', { muted: false, deafened: false });
  await until('the page sees that the app hears again', async () => !(await page.text()).includes(TEXTS.deafened));
});

test('the volume of a person', options, async () => {
  const set = async (value) => {
    await page.run((label, value) => {
      const slider = document.querySelector(`[aria-label="${label}"]`);
      slider.value = value;
      slider.dispatchEvent(new Event('input', { bubbles: true }));
    }, volumeOf(app), String(value));
    await page.sees(percent(value));
  };
  const heard = () =>
    page.run(async () => {
      const { players, gains } = window.seenByTest;
      const player = players.at(-1);
      const gain = gains.at(-1);
      if (!gain) return { volume: player.volume, muted: player.muted };
      // As loud as what comes out of the gain is, beside what arrives.
      const analyser = gain.context.createAnalyser();
      gain.connect(analyser);
      const samples = new Float32Array(analyser.fftSize);
      await new Promise((resolve) => setTimeout(resolve, 500));
      analyser.getFloatTimeDomainData(samples);
      gain.disconnect(analyser);
      return { volume: player.volume, muted: player.muted, gain: gain.gain.value, peak: Math.max(...samples.map(Math.abs)) };
    });
  await page.press(changeVolumeOf(app));
  const places = () =>
    page.run(() => {
      const box = (one) => one.getBoundingClientRect();
      const found = [...document.querySelectorAll('.tiles .picture')].map(box);
      const slider = box(document.querySelector('.volume[open] div'));
      return {
        middles: found.map(({ top, bottom }) => Math.round((top + bottom) / 2)),
        isCovered: found.some(({ top }) => top < slider.bottom),
      };
    });
  for (const size of [[1440, 730], [390, 844]]) {
    await page.resize(...size);
    const { middles, isCovered } = await places();
    assert.equal(middles.length, 2);
    assert.equal(middles[0], middles[1], `the pictures stand at one height at ${size}`);
    assert.equal(isCovered, false, `the slider covers no picture at ${size}`);
  }
  await page.resize(1440, 730);
  await set(50);
  assert.deepEqual(await heard(), { volume: 0.5, muted: false });
  await set(200);
  await picture('room-volume');
  const loud = await heard();
  say('at 200 %', loud);
  assert.deepEqual([loud.muted, loud.gain], [true, 2]);
  // The app's hum peaks at 1000 of 32768, 0.03, and leaves the gain twice as loud.
  assert.ok(loud.peak > 0.04, String(loud.peak));
  await page.press(percent(200));
  await page.sees(percent(100));
  assert.deepEqual((await heard()).muted, false);
  await page.press(changeVolumeOf(app));
});

test('another microphone, and noise suppression off', options, async () => {
  const shown = await page.run(() => [...document.querySelectorAll('.sound option')].map((one) => one.innerText));
  say('the microphones to pick from', shown);
  assert.equal(await page.run(() => document.querySelector('.sound select').selectedOptions[0]?.innerText), TEXTS.systemDefault);
  // What the page asked for, which the made-up microphone of Firefox takes and does not do.
  const settings = () =>
    page.run(() => {
      const { asked, streams } = window.seenByTest;
      const { noiseSuppression, echoCancellation, autoGainControl } = asked.at(-1);
      const track = streams.at(-1).getAudioTracks()[0];
      const given = track.getSettings();
      return {
        deviceId: given.deviceId, noiseSuppression, echoCancellation, autoGainControl,
        given: [given.noiseSuppression, given.echoCancellation, given.autoGainControl], count: streams.length,
      };
    });
  const first = await settings();
  say('the microphone at first', { ...first, deviceId: first.deviceId.length });
  assert.equal(first.noiseSuppression, true);
  await page.press(TEXTS.noiseSuppression);
  const second = await until('the microphone is opened anew', async () => {
    const now = await settings();
    return now.count > first.count && now;
  });
  assert.equal(second.noiseSuppression, false);
  assert.equal(second.echoCancellation, true);
  if (!isFirefox) assert.deepEqual([first.given, second.given], [[true, true, true], [false, true, true]]);
  if (shown.length > 1) {
    const id = await page.run(() => {
      const pick = document.querySelector('.sound select');
      pick.value = [...pick.options].at(-1).value;
      pick.dispatchEvent(new Event('change', { bubbles: true }));
      return pick.value;
    });
    await until('the picked microphone is open', async () => (await settings()).deviceId === id);
  }
  await wait(1000);
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('the app leaves and comes back, and so does the page', options, async () => {
  await call.host.do('room-leave');
  await page.sees(TEXTS.nobodyElse);
  await call.host.do('room-join', { group: call.group });
  await connected();
  assert.ok(bothWays(await rates(call, page, 5)));
  await page.press(TEXTS.leave);
  await until('the app is alone', async () => (await call.room()).people.length === 0);
  const live = await page.run(() => window.seenByTest.streams.flatMap((one) => one.getTracks()).filter((one) => one.readyState === 'live').length);
  assert.equal(live, 0, 'a microphone is still open');
  await page.press(ROOM);
  await connected();
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('another voice room is joined after a question, and the chat that is open stays', options, async () => {
  const other = voiceRoomOf('Saturday');
  const isAlone = () => until('the app is alone', async () => (await call.room()).people.length === 0);
  await page.press(TEXTS.newGroup);
  await page.type('Saturday\n');
  await page.press(other);
  await page.sees(switchBody('Voice', 'Saturday'));
  await picture('room-switch');
  await page.press(TEXTS.cancel);
  assert.ok(bothWays(await rates(call, page, 5)));
  await page.press(other);
  await page.press(TEXTS.switchRoom);
  await isAlone();
  await page.sees(TEXTS.nobodyElse);
  await page.press(ROOM);
  await page.press(TEXTS.switchRoom);
  await connected();
  const open = () => page.run(() => document.querySelector('.content h1').textContent);
  assert.equal(await open(), 'Saturday');
  await picture('room-beside-another-chat');
  await page.press(ROOM);
  await until('the room is open', async () => (await open()) === 'Voice');
});

test('a narrow window opens the room first, with Join and Mute', options, async () => {
  await page.press(TEXTS.leave);
  await page.resize(390, 844);
  await page.press(TEXTS.back);
  await picture('list-with-voice-rooms');
  await page.resize(390, 844);
  await page.press(ROOM);
  await page.press(TEXTS.mute);
  await page.press(TEXTS.unmute);
  const middles = await page.run(() =>
    [...document.querySelectorAll('.room-head button')].map((one) => {
      const { top, bottom } = one.getBoundingClientRect();
      return Math.round((top + bottom) / 2);
    }),
  );
  assert.deepEqual([middles.length, new Set(middles).size], [2, 1]);
  assert.equal((await call.room()).people.length, 0);
  await page.press(TEXTS.join);
  await connected();
  await page.resize(1440, 730);
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('the sound goes on without the relay, and the room is whole after it', options, async () => {
  gate.shut();
  const without = await rates(call, page, 25);
  say('25 seconds without the relay', without);
  assert.ok(bothWays(without));
  await page.sees(TEXTS.noConnection);
  await picture('room-without-a-relay');
  gate.open();
  await until('the page has the relay again', async () => !(await page.text()).includes(TEXTS.noConnection), 60);
  assert.ok(bothWays(await rates(call, page, 5)));
  await call.host.do('room-leave');
  await page.sees(TEXTS.nobodyElse, 60);
  await call.host.do('room-join', { group: call.group });
  await connected(60);
});

test('a page that is closed goes out of the room', options, async () => {
  await page.go('about:blank');
  const closed = Date.now();
  await until('the app does not count it as connected', async () => !(await call.room()).people.some((one) => one.link === 'connected'), 60);
  say('the app lost the page after, in ms', Date.now() - closed);
  say('what the app shows then', (await call.room()).people);
  await page.go(call.address);
  await page.press(ROOM);
  await connected(60);
});

test('two pages and an app in one room', options, async () => {
  const second = await call.enter(true);
  await second.press(ROOM);
  await until('each has two links', async () => {
    const { people } = await call.room();
    const links = await Promise.all([countsOf(page), countsOf(second)]);
    return people.filter((one) => one.link === 'connected').length === 2 && links.every((one) => one.filter(({ state }) => state === 'connected').length === 2);
  }, 60);
  const look = () => Promise.all([countsOf(page), countsOf(second)]);
  const before = await look();
  await wait(5000);
  const later = await look();
  const each = later.flatMap((links, i) => links.map((link, j) => (link.received - before[i][j].received) / 5));
  say('packets a second into each page from each of the others', each);
  assert.equal(each.length, 4);
  assert.ok(each.every(talking));
  await picture('room-of-three');
  assert.deepEqual([...faults(page), ...faults(second)], []);
});

test('two people with nothing but the page: one makes a group, invites the other, and they talk', options, async () => {
  const maker = await call.browser.page(call.address, { isApart: true });
  await maker.press(TEXTS.newGroup);
  await maker.type('Friday\n');
  await maker.press(voiceRoomOf('Friday'));
  await maker.sees(TEXTS.nobodyElse);
  // The friend's page comes up in front of the maker's, and Firefox gives the microphone to a page in
  // front alone, so each joins while it is there.
  const friend = await call.browser.page(call.address, { isApart: true });
  const npub = await kannuIdOf(friend);
  await maker.press(TEXTS.invite);
  await until('the friend can be invited', async () => {
    await maker.run(() => (document.querySelector('dialog input').value = ''));
    await maker.type(`${npub}\n`);
    await wait(1000);
    return (await maker.text()).includes(invited('added'));
  }, 60);
  await maker.press(TEXTS.close);
  await friend.press(TEXTS.accept, 60);
  await friend.press(voiceRoomOf('Friday'));
  const pages = [maker, friend];
  await until('they are connected', async () => (await Promise.all(pages.map((one) => one.text()))).every((one) => one.includes(CONNECTED)), 60);
  const received = async () => (await Promise.all(pages.map(countsOf))).map(([link]) => link.received);
  const before = await received();
  await wait(5000);
  const each = (await received()).map((count, i) => (count - before[i]) / 5);
  say('packets a second into each page from the other', each);
  assert.ok(each.every(talking));
  await picture('room-made-here', maker);
  assert.deepEqual(pages.flatMap(faults), []);
});
