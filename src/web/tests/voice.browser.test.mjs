// The voice room of the page in a browser, with the call engine of the apps at the other end. It runs
// only with KANNU_TEST_BROWSER and KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { isDeepStrictEqual } from 'node:util';
import { TEXTS, changeVolumeOf, connection, deleteQuestion, percent, switchBody, voiceRoomOf, volumeOf, withoutCameras } from '../texts.js';
import {
  HEARD, beginnings, camerasOf, countsOf, delays, faults, gate, isFirefox, isOff, isWhole, middle, rates, startCall, until,
  valueOf, wait,
} from './voice.mjs';

const options = { skip: isOff ? 'KANNU_TEST_BROWSER or KANNU_TEST_RELAY is not set' : false };
const pictures = process.env.KANNU_TEST_PICTURES;
const CONNECTED = connection('connected');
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
    const isSaid = (await page.text()).includes(CONNECTED) && (await isWhole(page));
    return people.length && people.every((one) => one.link === 'connected') && isSaid;
  }, seconds);
// Firefox opens a connection with some 25 packets that hold no sound, to learn how fast it is, all in its
// first tenth of a second. So the packets of sound are counted from a second later.
const settled = async () => {
  await connected();
  await wait(1000);
};
const appSees = (what, look, seconds) => until(what, async () => look((await call.room()).people[0] ?? {}), seconds);
const openRoom = (shown = page) => shown.run(() => document.querySelector('.content h1')?.textContent);
const openDevices = (shown, kind) =>
  shown.run(
    (kind) => window.seenByTest[kind].flatMap((one) => one.getTracks()).filter((one) => one.readyState === 'live').length,
    kind,
  );
// Whether a picture runs in a tile of the open room: the person's own is the first.
const seesFace = (shown, at) =>
  shown.run((at) => {
    const video = document.querySelector(`.tiles > li:nth-child(${at}) video`);
    return Boolean(video) && !video.hidden && video.videoWidth > 0 && video.currentTime > 0;
  }, at);
const seesOther = (shown) => seesFace(shown, 2);
// One press, and nothing on the page asks anything more.
async function turnCameraOn(shown) {
  await shown.press(TEXTS.cameraOn);
  await until('the own camera shows', () => seesFace(shown, 1));
  assert.equal(await shown.run(() => document.querySelectorAll('dialog[open]').length), 0);
}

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
        across: found.map(({ left, right }) => Math.round((left + right) / 2)),
        down: found.map(({ top, bottom }) => Math.round((top + bottom) / 2)),
        isCovered: found.some(({ top, bottom }) => top < slider.bottom && bottom > slider.top),
      };
    });
  // Side by side in a wide window, and one over the other in a narrow one.
  for (const [size, one, other] of [[[1440, 730], 'down', 'across'], [[390, 844], 'across', 'down']]) {
    await page.resize(...size);
    const found = await places();
    assert.equal(found.down.length, 2);
    assert.equal(found[one][0], found[one][1], `the pictures stand in one line at ${size}`);
    assert.ok(found[other][0] < found[other][1], `the own picture comes first at ${size}`);
    assert.equal(found.isCovered, false, `the slider covers no picture at ${size}`);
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
  const shown = await page.run(() => [...document.querySelectorAll('.sound .microphone option')].map((one) => one.innerText));
  say('the microphones to pick from', shown);
  assert.equal(await page.run(() => document.querySelector('.sound .microphone').selectedOptions[0]?.innerText), TEXTS.systemDefault);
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
      const pick = document.querySelector('.sound .microphone');
      pick.value = [...pick.options].at(-1).value;
      pick.dispatchEvent(new Event('change', { bubbles: true }));
      return pick.value;
    });
    await until('the picked microphone is open', async () => (await settings()).deviceId === id);
  }
  await wait(1000);
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('the settings show what the call uses, and the microphone test plays to nobody else', options, async () => {
  await settled();
  await page.press(TEXTS.settings);
  const cells = () =>
    page.run(() => [...document.querySelectorAll('.figures tbody tr:first-child td')].map((one) => one.innerText));
  const shown = await until('the sound of both ways is counted', async () => {
    const found = await cells();
    return found.length === 2 && found.every((one) => /kbps/.test(one)) && found;
  });
  say('the sound, as the settings show it', shown);
  assert.ok(shown.every((one) => /Opus, 48 kHz, mono/.test(one)));
  // 96 kbit/s and the headers, once or twice.
  const sent = Number(/^(\d+) kbps/.exec(shown[0])[1]);
  assert.ok(sent > 80 && sent < 240, `${sent}`);
  await picture('call-quality');
  const open = await openDevices(page, 'streams');
  await page.press(TEXTS.testMicrophone);
  await page.sees(TEXTS.testListening);
  await picture('microphone-test-listening');
  await appSees('the app knows that the page hears nobody', (one) => one.isDeafened);
  const before = (await call.room()).links[0].received;
  await wait(2000);
  assert.equal((await call.room()).links[0].received, before);
  // The browsers' made-up microphones never pause, so 10 seconds end the recording.
  await until('the words play', () => page.run(() => document.querySelector('.bitrates [aria-pressed=true]') !== null), 20);
  assert.equal(await openDevices(page, 'streams'), open);
  await page.press('256 kbps');
  await picture('microphone-test-ready');
  assert.equal(await page.run(() => document.querySelector('.bitrates [aria-pressed=true]').textContent), '256 kbps');
  await page.press(TEXTS.stopTest);
  await appSees('the page is heard again', (one) => !one.isDeafened && !one.isMuted);
  await until('packets arrive again', async () => (await call.room()).links[0].received > before + 25);
  await page.press(TEXTS.back);
  assert.deepEqual(faults(page), []);
});

test('the app leaves and comes back, and so does the page', options, async () => {
  await call.host.do('room-leave');
  await page.sees(TEXTS.nobodyElse);
  await call.host.do('room-join', { group: call.group });
  await settled();
  assert.ok(bothWays(await rates(call, page, 5)));
  await page.press(TEXTS.leave);
  await until('the app is alone', async () => (await call.room()).people.length === 0);
  assert.equal(await openDevices(page, 'streams'), 0, 'a microphone is still open');
  await page.press(ROOM);
  await settled();
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('one press turns the camera on, and beside an app without cameras the sound goes on', options, async () => {
  await turnCameraOn(page);
  assert.equal(await openDevices(page, 'cameras'), 1);
  await page.sees(withoutCameras([app]));
  const found = await rates(call, page, 5);
  say('with the camera on beside an app', found);
  assert.ok(bothWays(found));
  await picture('camera-beside-an-app');
  await page.press(TEXTS.cameraOff);
  await until('the camera is closed', async () => (await openDevices(page, 'cameras')) === 0);
  assert.ok(bothWays(await rates(call, page, 5)));
});

test('another voice room is joined after a question', options, async () => {
  await page.press(TEXTS.newRoom);
  await page.sees(TEXTS.switchQuestion);
  const made = await openRoom();
  await page.sees(switchBody('Voice', made));
  await picture('room-switch');
  await page.press(TEXTS.cancel);
  assert.ok(bothWays(await rates(call, page, 5)));
  await page.press(voiceRoomOf(made));
  await page.press(TEXTS.switchRoom);
  await until('the app is alone', async () => (await call.room()).people.length === 0);
  await page.sees(TEXTS.nobodyElse);
  await page.press(ROOM);
  await page.press(TEXTS.switchRoom);
  await connected();
  assert.equal(await openRoom(), 'Voice');
  await picture('two-rooms');
});

test('one press joins in a narrow window too, and Join and Mute are there after a leave', options, async () => {
  await page.press(TEXTS.leave);
  await page.resize(390, 844);
  await page.press(TEXTS.back);
  await picture('list-with-voice-rooms');
  await page.resize(390, 844);
  await page.press(ROOM);
  await connected();
  await picture('room-after-one-press');
  await page.resize(390, 844);
  await page.press(TEXTS.leave);
  await page.press(TEXTS.mute);
  await page.press(TEXTS.unmute);
  const middles = await page.run(() =>
    [...document.querySelectorAll('.room-head button')].map((one) => {
      const { top, bottom } = one.getBoundingClientRect();
      return Math.round((top + bottom) / 2);
    }),
  );
  assert.deepEqual([middles.length, new Set(middles).size], [2, 1]);
  await until('the app is alone', async () => (await call.room()).people.length === 0);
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
  // In the small tiles of a narrow window each name stands clear of the picture over it.
  await page.resize(390, 844);
  const gaps = await page.run(() =>
    [...document.querySelectorAll('.tiles > li')].map((one) => {
      const [round, tag] = ['.picture', '.tag'].map((part) => one.querySelector(part).getBoundingClientRect());
      return tag.top - round.bottom;
    }),
  );
  assert.equal(gaps.length, 3);
  assert.ok(gaps.every((one) => one > 0), `${gaps}`);
  await page.resize(1440, 730);
  assert.deepEqual([...faults(page), ...faults(second)], []);
});

test('two people with nothing but the page: one makes a room and sends its link, and they talk and see each other', options, async () => {
  const maker = await call.browser.page(call.address, { isApart: true });
  await maker.press(TEXTS.newRoom);
  await maker.press(TEXTS.inviteFriends);
  const link = await valueOf(maker, TEXTS.inviteLink);
  await picture('invite-link', maker);
  await maker.press(TEXTS.close);
  // The friend's page comes up in front of the maker's, and Firefox gives the microphone and the
  // camera to a page in front alone, so each asks for its own while it is there.
  const opened = Date.now();
  const friend = await call.browser.page(link, { isApart: true });
  const pages = [maker, friend];
  await until('they are connected', async () => (await Promise.all(pages.map(isWhole))).every(Boolean), 90);
  say('from the link to the call with nothing pressed, in ms', Date.now() - opened);
  // The microphone is on, so the browser lets the friend hear the others before any press.
  await wait(1000);
  for (const shown of pages) assert.ok(!(await shown.text()).includes(TEXTS.turnOnSound));
  const received = async () => (await Promise.all(pages.map(countsOf))).map(([one]) => one.received);
  const packets = async () => {
    const before = await received();
    await wait(5000);
    return (await received()).map((count, i) => (count - before[i]) / 5);
  };
  const quiet = await packets();
  say('packets a second into each page from the other', quiet);
  assert.ok(quiet.every(talking));

  for (const shown of [friend, maker]) {
    await shown.comeForward();
    await turnCameraOn(shown);
  }
  await until('the maker sees the friend', () => seesOther(maker));
  await picture('cameras', maker);
  await friend.comeForward();
  await until('the friend sees the maker', () => seesOther(friend));
  const before = await Promise.all(pages.map(camerasOf));
  const loud = await packets();
  const later = await Promise.all(pages.map(camerasOf));
  say('the cameras', later);
  say('pictures a second into each page', later.map(({ decoded }, i) => (decoded - before[i].decoded) / 5));
  say('packets of sound a second beside them', loud);
  assert.ok(loud.every(talking));
  assert.ok(later.every(({ decoded }, i) => decoded > before[i].decoded));
  await picture('cameras-at-the-friend', friend);

  // The friend's page is in front, so its camera goes out whole, and less of it once it is not.
  const sendsOf = async (shown) => (await camerasOf(shown)).given;
  const [whole, less] = [[[1920 / 1888, 4000000]], [[1.5, 1200000]]];
  const turn = (shown, isInFront) =>
    shown.run((is) => {
      document.hasFocus = () => is;
      dispatchEvent(new Event(is ? 'focus' : 'blur'));
    }, isInFront);
  await until('the friend sends the largest picture', async () => isDeepStrictEqual(await sendsOf(friend), whole), 60);
  await until('it arrives at the maker', async () => (await camerasOf(maker)).arriving.some(([width, height]) => width === 1888 && height === 1062), 60);
  const beforeTurn = (await countsOf(maker))[0];
  await turn(friend, false);
  await until('the friend sends less', async () => isDeepStrictEqual(await sendsOf(friend), less), 5);
  await until('the maker gets the smaller one', async () => (await camerasOf(maker)).arriving.every(([width]) => width <= 1280), 20);
  const turned = Date.now();
  await turn(friend, true);
  await until('the friend sends the largest again', async () => isDeepStrictEqual(await sendsOf(friend), whole), 60);
  say('from in front again to the largest picture, in ms', Date.now() - turned);
  const afterTurn = (await countsOf(maker))[0];
  say('sound packets lost meanwhile', afterTurn.lost - beforeTurn.lost);
  say('what each page says of being in front', await Promise.all(pages.map((shown) => shown.run(() => [document.hasFocus(), document.visibilityState]))));

  await friend.press(changeVolumeOf(await friend.run(() => document.querySelector('.tiles > li:nth-child(2) .name').textContent)));
  await friend.press(TEXTS.showTheirCamera);
  await until('the friend has hidden the camera', async () => !(await seesOther(friend)));
  await friend.press(TEXTS.showTheirCamera);
  await until('the friend sees it again', () => seesOther(friend));
  await friend.press(TEXTS.cameraOff);
  await until("the friend's camera is off", async () => (await openDevices(friend, 'cameras')) === 0);
  await until('the maker sees it no more', async () => !(await seesOther(maker)));

  await friend.press(TEXTS.rename);
  await friend.type('Friday\n');
  await until('both see the new name', async () => (await Promise.all(pages.map(openRoom))).every((one) => one === 'Friday'));
  await friend.press(TEXTS.settings);
  await friend.press(TEXTS.name);
  await friend.type('Kim\n');
  await friend.sees(TEXTS.nameSaved);
  await maker.sees('Kim', 10);
  // The link of the room they are in leads back into it with nothing to press.
  await friend.go(link);
  await until('the friend is in the room', () => isWhole(friend), 60);

  await maker.comeForward();
  await picture('list-with-a-bin', maker);
  await maker.press(TEXTS.deleteRoom);
  await maker.sees(deleteQuestion('Friday'));
  await picture('delete', maker);
  await maker.press(TEXTS.deleteIt);
  for (const shown of pages) await shown.sees(TEXTS.startTitle);
  for (const shown of pages) assert.equal(await openDevices(shown, 'streams'), 0, 'a microphone is still open');
  // Nobody is there any more to let anyone in.
  await friend.go(link);
  await friend.sees(TEXTS.arrivalTitle);
  await picture('invited', friend);
  await friend.sees(TEXTS.arrivalLong, 60);
  await friend.press(TEXTS.notNow);
  await friend.sees(TEXTS.startTitle);
  assert.deepEqual(pages.flatMap(faults), []);
});
