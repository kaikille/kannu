// Ten minutes of a call with the page behind another tab. It runs only with KANNU_TEST_BROWSER and
// KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { voiceRoomOf } from '../texts.js';
import { faults, isOff, isWhole as showsWhole, rates, startCall, until, wait } from './voice.mjs';

const options = { skip: isOff ? 'KANNU_TEST_BROWSER or KANNU_TEST_RELAY is not set' : false };
const MINUTES = Number(process.env.KANNU_TEST_MINUTES ?? 10);
let call;
let page;

before(async () => {
  if (isOff) return;
  call = await startCall('Background');
  page = await call.enter();
});
after(() => call?.end());

test('a call goes on while the page is behind another tab', options, async () => {
  const { host, group } = call;
  const isWhole = async () => (await call.room()).people[0]?.link === 'connected';
  await host.do('room-join', { group });
  await page.press(voiceRoomOf('Background'));
  await until('the call is connected', isWhole);
  await page.hide();
  // How late the page's own timers come, by a timer of a second.
  await page.run(() => {
    window.lateness = 0;
    let due = performance.now() + 1000;
    setInterval(() => {
      window.lateness = Math.max(window.lateness, performance.now() - due);
      due = performance.now() + 1000;
    }, 1000);
  });
  for (let minute = 1; minute <= MINUTES; minute++) {
    const found = await rates(call, page, 40);
    const lateness = await page.run(() => {
      const { lateness } = window;
      window.lateness = 0;
      return Math.round(lateness);
    });
    console.log(`  minute ${minute}: ${JSON.stringify(found, (_, one) => (typeof one === 'number' ? Math.round(one * 10) / 10 : one))}, timers at most ${lateness} ms late`);
    for (const name of ['pageSent', 'appReceived', 'appSent', 'pageReceived']) assert.ok(found[name] >= 45 && found[name] <= 55, `${name} ${found[name]}`);
    assert.equal(found.lost, 0);
    // The other side leaves and comes back, which the hidden page has to answer.
    await host.do('room-leave');
    await wait(3000);
    const joined = Date.now();
    await host.do('room-join', { group });
    await until('the call is connected again', isWhole);
    console.log(`  connected again after ${Date.now() - joined} ms`);
    await wait(Math.max(0, 14000 - (Date.now() - joined)));
  }
  assert.equal(await page.run(() => document.visibilityState), 'hidden');
  await page.show();
  await until('the page shows the call as connected', () => showsWhole(page));
  assert.deepEqual(faults(page), []);
});
