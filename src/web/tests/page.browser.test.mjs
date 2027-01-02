// The page in a browser, with a member who runs the apps' own library. It runs only with
// KANNU_TEST_BROWSER and KANNU_TEST_RELAY; src/web/CLAUDE.md has the commands.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { generateSecretKey, nsecOf, readSecretKey, signerOf } from '../keys.js';
import { serve } from '../serve.mjs';
import { TEXTS, invited } from '../texts.js';
import { AppMember, Browser, faults, gate, isFirefox, isOff, until, wait } from './voice.mjs';

const options = { skip: isOff && 'KANNU_TEST_BROWSER or KANNU_TEST_RELAY is not set' };
const pictures = process.env.KANNU_TEST_PICTURES;

const GROUP = 'Riverside weekend';
const HOSTILE_GROUP = '<img src=x onerror="window.ran=1">';
const HOSTILE = '<script>window.ran = 2</script> <img src=x onerror=window.ran=3> javascript:window.ran=4';
const LINKS = 'see https://example.com/a?b=1 and http://example.org';
const WORDS = 'the boat leaves at nine';
const REPLY = 'I bring the coffee';
const DRAFT = 'never sent this one';
const NAME = 'Robin of the river';
const OWN_ROOM = 'Saturday market';
const NEXT_ROOM = 'Sunday market';

let server;
let origin;
let host;
let browser;
let page;
let group;
// What must never lie readable in the browser: the names of the values, for a failure's message.
const secrets = {};

// The page hides its messages for now. Their tests have them, and the first visit is as it is for all.
const firstAddress = () => `${origin}/?relay=${encodeURIComponent(gate.url)}`;
const address = () => `${firstAddress()}&messages`;
const value = (label) =>
  page.run((wanted) => document.querySelector(`[aria-label="${wanted}"]`)?.value ?? null, label);
const chatsAtHost = async () => (await host.do('events', { group })).filter((one) => one.kind === 9);
const picture = async (name) => {
  if (!pictures) return;
  const kind = isFirefox ? 'firefox' : 'chrome';
  await page.picture(path.join(pictures, `${name}-${kind}-wide.png`));
  await page.picture(path.join(pictures, `${name}-${kind}-phone.png`), 390, 844);
};

const pressPicture = async () => page.click(await page.run(() => {
  const { x, y } = document.querySelector('.who .picture').getBoundingClientRect();
  return { x: x + 10, y: y + 10 };
}));

async function readKeys() {
  await page.press(TEXTS.settings);
  const npub = await until('the Kannu ID is shown', () => value(TEXTS.kannuId));
  await page.press(TEXTS.showRecoveryKey);
  const nsec = await until('the recovery key is shown', () => value(TEXTS.recoveryKey));
  return { npub, nsec };
}

function keep(name, text) {
  secrets[`${name}`] = Buffer.from(text, 'utf8');
  secrets[`${name} as UTF-16`] = Buffer.from(text, 'utf16le');
}

function keepKey(name, nsec) {
  const bytes = Buffer.from(readSecretKey(nsec));
  keep(`${name} as nsec`, nsec);
  keep(`${name} as hex`, bytes.toString('hex'));
  secrets[`${name} as bytes`] = bytes;
}

before(async () => {
  if (options.skip) return;
  server = await serve(0);
  origin = `http://127.0.0.1:${server.address().port}`;
  [host, browser] = await Promise.all([AppMember.start('host'), Browser.open()]);
  console.log(`  ${browser.version}`);
  page = await browser.page(firstAddress());
});

after(async () => {
  await Promise.all([browser?.remove(), host?.stop()]);
  server?.close();
  gate?.close();
});

test('the first visit makes an account and offers a voice room', options, async () => {
  await page.sees(TEXTS.startHint);
  await page.sees(TEXTS.online);
  assert.doesNotMatch(await page.text(), new RegExp(TEXTS.askToKeep));
  await picture('first-visit');
  const isCardOpen = () => page.run(() => document.querySelector('.card').matches(':popover-open'));
  await pressPicture();
  await until('the card is open', isCardOpen);
  await page.sees(TEXTS.copyKannuId);
  await picture('card');
  await pressPicture();
  await until('the card is closed', async () => !(await isCardOpen()));
  const { npub, nsec } = await readKeys();
  assert.match(npub, /^npub1[a-z0-9]{58}$/);
  keepKey('the key', nsec);
  await picture('settings');
  await page.press(TEXTS.hide);
  await until('the recovery key is gone', async () => (await value(TEXTS.recoveryKey)) === null);
  page.npub = npub;
  page.id = signerOf(readSecretKey(nsec)).id;
  // This also leaves the settings, which a narrow window shows in the place of the list.
  await page.go(address());
  await page.sees(TEXTS.startHint);
});

test('an invitation from an app is accepted, and both sides read each other', options, async () => {
  group = await host.do('create', { name: GROUP });
  await until('the host can invite the page', async () => (await host.do('invite', { group, member: page.npub })) === 'added', 60);
  await page.sees(TEXTS.invitations);
  await picture('invitation');
  await page.press(TEXTS.accept);
  await page.sees(TEXTS.noMessages);
  await host.do('send', { group, text: WORDS });
  await page.sees(WORDS);
  // The chat's field has the focus once the chat is open.
  await page.type(`${REPLY}\n`);
  await until('the host reads the page', async () => (await chatsAtHost()).some((one) => one.content === REPLY));
  assert.equal(await value(TEXTS.message), '');
  for (const [name, text] of Object.entries({ 'a group name': GROUP, 'a message': WORDS, 'an own message': REPLY, 'a draft': DRAFT }))
    keep(name, text);
  await picture('chat');
});

test('a text of a chat or a name of a group never runs as code', options, async () => {
  await host.do('send', { group, text: HOSTILE });
  await host.do('send', { group, text: LINKS });
  await host.do('rename', { group, name: HOSTILE_GROUP });
  await page.sees(HOSTILE);
  await page.sees(LINKS);
  await page.sees(HOSTILE_GROUP);
  const found = await page.run(() => ({
    ran: window.ran ?? null,
    strangers: [...document.querySelectorAll('script, img, iframe, style')].filter((one) => one.getAttribute('src') !== 'main.js').length,
    links: [...document.links].map(({ href, rel, target }) => [href, rel, target]),
    title: document.title,
  }));
  assert.equal(found.ran, null);
  assert.equal(found.strangers, 0);
  assert.deepEqual(found.links, [
    ['https://example.com/a?b=1', 'noopener noreferrer', '_blank'],
    ['http://example.org/', 'noopener noreferrer', '_blank'],
  ]);
  await host.do('rename', { group, name: GROUP });
  await page.sees(GROUP);
});

test('the policy refuses code, pictures and addresses from elsewhere', options, async () => {
  const outcomes = await page.run(async () => {
    const load = (tag, properties) =>
      new Promise((resolve) => {
        const node = document.createElement(tag);
        node.onload = () => resolve('loaded');
        node.onerror = () => resolve('refused');
        try {
          Object.assign(node, properties);
          document.head.append(node);
        } catch (error) {
          resolve(`refused: ${error.name}`);
        }
        setTimeout(() => resolve('nothing'), 3000);
      });
    const attempt = async (work) => {
      try {
        await work();
        return 'worked';
      } catch (error) {
        return `refused: ${error.name}`;
      }
    };
    const outcomes = {
      image: await load('img', { src: 'http://127.0.0.1:1/x.png' }),
      frame: await load('iframe', { src: 'https://example.com/' }),
      evaluated: await attempt(() => (0, eval)('window.ran = 5')),
      made: await attempt(() => new Function('window.ran = 6')()),
      html: await attempt(() => (document.createElement('div').innerHTML = '<b>x</b>')),
      fetched: await attempt(() => fetch('https://example.com/')),
      own: await attempt(() => fetch('/main.js')),
      module: await attempt(() => import('https://example.com/x.js')),
      script: await load('script', { src: 'https://example.com/x.js' }),
      inline: await load('script', { textContent: 'window.ran = 7' }),
      form: await attempt(() => {
        const form = document.createElement('form');
        form.action = 'https://example.com/';
        document.body.append(form);
        form.submit();
        form.remove();
      }),
    };
    await new Promise((resolve) => setTimeout(resolve, 300));
    return { ...outcomes, ran: window.ran ?? null, violations: window.seenByTest.violations, at: location.href };
  });
  console.log(`  ${JSON.stringify({ ...outcomes, violations: outcomes.violations.length })}`);
  const { ran, violations, at, ...tries } = outcomes;
  assert.equal(ran, null);
  assert.equal(at, address());
  // Chrome says nothing of a form that it did not send, and that an empty frame has loaded.
  for (const [name, outcome] of Object.entries(tries))
    assert.ok(['form', 'frame'].includes(name) || !/^(worked|loaded)$/.test(outcome), `${name} ${outcome}`);
  for (const directive of ['img-src', 'frame-src', 'script-src', 'connect-src', 'form-action'])
    assert.ok(violations.some((one) => one.startsWith(directive)), `no refusal by ${directive}: ${violations.join('; ')}`);
  await page.reload();
});

test('a reload keeps the person signed in, with their chats', options, async () => {
  await page.sees(GROUP);
  await picture('chats');
  assert.equal(await page.run(() => window.seenByTest.violations.length), 0);
  await page.press(TEXTS.settings);
  assert.equal(await until('the Kannu ID is shown', () => value(TEXTS.kannuId)), page.npub);
  await host.do('send', { group, text: 'and after the reload' });
  await page.sees('and after the reload');
});

test('a name that is picked in the settings shows here and in the app', options, async () => {
  const names = () => page.run(() => ['.person h2', '.who .name'].map((one) => document.querySelector(one).innerText));
  const [madeUp] = await names();
  assert.equal((await host.do('names', { group }))[page.id], madeUp);
  await pressPicture();
  await page.press(TEXTS.changeName);
  // The field has the focus.
  await page.type(`${NAME}\n`);
  await page.sees(TEXTS.nameSaved);
  assert.deepEqual(await names(), [NAME, NAME]);
  await until('the app shows the name', async () => (await host.do('names', { group }))[page.id] === NAME);
  keep('the own name', NAME);
  await picture('name');
});

test('what the browser keeps is unreadable, and its lock cannot be read out', options, async () => {
  const kept = await page.run(async () => {
    const answer = (request) => new Promise((resolve, reject) => {
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
    const found = { stores: [], bytes: [], lock: null, marks: { ...localStorage }, session: { ...sessionStorage } };
    for (const { name } of await indexedDB.databases()) {
      const database = await answer(indexedDB.open(name));
      for (const store of database.objectStoreNames) {
        const reading = database.transaction(store).objectStore(store);
        const [keys, values] = await Promise.all([answer(reading.getAllKeys()), answer(reading.getAll())]);
        found.stores.push([name, store, keys.length]);
        for (const [i, one] of values.entries()) {
          if (one instanceof CryptoKey) {
            const exported = await Promise.all(
              ['raw', 'jwk'].map((format) => crypto.subtle.exportKey(format, one).then(() => 'given', (error) => error.name)),
            );
            found.lock = { isExtractable: one.extractable, usages: [...one.usages].sort(), exported };
          } else {
            const parts = one instanceof Uint8Array || one instanceof ArrayBuffer ? [one] : Object.values(one);
            for (const part of [keys[i], ...parts]) {
              const isBytes = part instanceof ArrayBuffer || ArrayBuffer.isView(part);
              const bytes = isBytes ? new Uint8Array(part.buffer ?? part) : new TextEncoder().encode(JSON.stringify(part));
              found.bytes.push(bytes.toBase64?.() ?? btoa(Array.from(bytes, (byte) => String.fromCharCode(byte)).join('')));
            }
          }
        }
      }
      database.close();
    }
    return found;
  });
  console.log(`  ${JSON.stringify(kept.stores)} ${JSON.stringify(kept.lock)}`);
  assert.deepEqual(kept.lock, {
    isExtractable: false,
    usages: ['decrypt', 'encrypt'],
    exported: ['InvalidAccessError', 'InvalidAccessError'],
  });
  assert.deepEqual([kept.marks, kept.session], [{}, {}]);
  assert.ok(kept.bytes.length > 20);
  const all = Buffer.concat(kept.bytes.map((one) => Buffer.from(one, 'base64')));
  for (const [name, bytes] of Object.entries(secrets)) assert.equal(all.includes(bytes), false, name);
});

test('the browser is asked to keep the data', options, async () => {
  const [before, answer, after] = await page.run(async () => [
    await navigator.storage.persisted(), await navigator.storage.persist(), await navigator.storage.persisted(),
  ]);
  console.log(`  kept before ${before}, asked ${answer}, kept after ${after}`);
  assert.equal(after, answer);
});

test('a store of 10,000 rows opens in good time', options, async () => {
  const took = await page.run(async () => {
    const { Store } = await import(new URL('store.js', location.href).href);
    const name = 'speed';
    const full = await Store.open({ name });
    for (let i = 0; i < 20; i++)
      await Promise.all(Array.from({ length: 500 }, (_, j) => full.setValue(`${i} ${j}`, 'x'.repeat(400))));
    full.close();
    const start = performance.now();
    const again = await Store.open({ name });
    const took = performance.now() - start;
    await again.erase();
    return took;
  });
  console.log(`  opened 10,000 rows in ${Math.round(took)} ms`);
  assert.ok(took < 5000);
});

test('a second tab waits until the first is closed', options, async () => {
  const second = await browser.page(address());
  await second.sees(TEXTS.elsewhereTitle);
  await page.go('about:blank');
  await second.sees(GROUP);
  await page.go(address());
  await page.sees(TEXTS.elsewhereTitle);
  await second.go('about:blank');
  await page.sees(GROUP);
});

test('the page does not start inside a frame', options, async () => {
  const text = await page.run(
    (at) =>
      new Promise((resolve) => {
        const frame = document.createElement('iframe');
        frame.src = at;
        frame.onload = () => setTimeout(() => resolve(frame.contentDocument?.body?.innerText ?? 'no page'), 1500);
        document.body.append(frame);
        setTimeout(() => resolve('no page'), 4000);
      }),
    address(),
  );
  assert.ok(['', 'no page'].includes(text.trim()), text);
  await page.reload();
  await page.sees(GROUP);
});

// Firefox packs its record of the open tabs in LZ4 behind a head of its own.
function unpackLz4(file) {
  const out = Buffer.alloc(file.readUInt32LE(8));
  let at = 12;
  let to = 0;
  const more = (length) => {
    let whole = length;
    if (length === 15) for (let next = 255; next === 255; whole += next) next = file[at++];
    return whole;
  };
  while (at < file.length) {
    const token = file[at++];
    const literals = more(token >> 4);
    file.copy(out, to, at, at + literals);
    at += literals;
    to += literals;
    if (at >= file.length) break;
    const back = file.readUInt16LE(at);
    at += 2;
    for (let left = more(token & 15) + 4; left > 0; left--, to++) out[to] = out[to - back];
  }
  return out;
}

// The files of the profile that hold one of the bytes, each named with what it holds.
function readable(folder, wanted) {
  const found = [];
  for (const entry of fs.readdirSync(folder, { recursive: true, withFileTypes: true })) {
    if (!entry.isFile()) continue;
    const file = path.join(entry.parentPath, entry.name);
    let bytes = fs.readFileSync(file);
    if (bytes.subarray(0, 8).toString('latin1') === 'mozLz40\0') bytes = unpackLz4(bytes);
    for (const [name, one] of Object.entries(wanted))
      if (bytes.includes(one)) found.push(`${name} in ${path.relative(folder, file)}`);
  }
  return found;
}

test('the browser is closed and opened again, and its files hold nothing readable', options, async () => {
  await page.press(GROUP);
  await page.type(DRAFT);
  await page.press(TEXTS.settings);
  await page.press(TEXTS.showRecoveryKey);
  await until('the recovery key is shown', () => value(TEXTS.recoveryKey));
  // The browser writes down what its tabs show, with the text of their fields, every 15 seconds.
  await wait(20000);
  assert.deepEqual(faults(page), []);
  const { profile } = browser;
  const wanted = { ...secrets, 'the address of the page': Buffer.from(origin) };
  const whileOpen = readable(profile, wanted);
  await browser.close();
  const whenClosed = readable(profile, wanted);
  console.log(`  the search finds ${[...new Set([...whileOpen, ...whenClosed])].filter((one) => one.startsWith('the address')).length} files with the page's address`);
  const isSecret = (one) => !one.startsWith('the address');
  assert.ok(whenClosed.some((one) => !isSecret(one)), 'the search finds nothing at all');
  assert.deepEqual([...whileOpen, ...whenClosed].filter(isSecret), []);
  browser = await Browser.open({ profile });
  const { npub, id } = page;
  page = Object.assign(await browser.page(address()), { npub, id });
  await page.sees(GROUP);
  await page.sees(`Draft: ${DRAFT}`);
});

test('without a relay the page says so and opens the chats it has', options, async () => {
  gate.shut();
  await page.go(address());
  await page.sees(TEXTS.noConnection, 40);
  await page.press(GROUP);
  await page.sees(WORDS);
  await picture('no-relay');
  await page.press(TEXTS.message);
  await page.type(' but this waits\n');
  await page.sees(TEXTS.notSent, 90);
  await picture('not-sent');
  gate.open();
  await page.go(address());
  await page.press(GROUP);
  await page.press(TEXTS.sendAgain);
  await until('the host reads what waited', async () => (await chatsAtHost()).some((one) => one.content === `${DRAFT} but this waits`));
});

test('signing out leaves the group and nothing behind', options, async () => {
  await page.press(TEXTS.settings);
  await page.press(TEXTS.signOut);
  await page.sees(TEXTS.signOutQuestion);
  await picture('sign-out');
  await page.press(TEXTS.cancel);
  assert.equal(await value(TEXTS.kannuId), page.npub);
  await page.press(TEXTS.signOut);
  await until('the question is up', () => page.run(() => document.querySelector('dialog[open]') !== null));
  const place = await page.run((wanted) => {
    const yes = [...document.querySelectorAll('dialog button')].find((one) => one.innerText === wanted);
    const { x, y, width, height } = yes.getBoundingClientRect();
    return { x: x + width / 2, y: y + height / 2 };
  }, TEXTS.signOut);
  await page.click(place);
  await page.sees(TEXTS.noChats, 90);
  await until('the host sees the page gone', async () => !(page.id in (await host.roster(group)).devices), 60);
  const { npub, nsec } = await readKeys();
  assert.notEqual(npub, page.npub);
  const next = readSecretKey(nsec);
  assert.notDeepEqual(Buffer.from(next), secrets['the key as bytes']);
  assert.deepEqual(await page.run(() => ({ ...localStorage })), {});
});

test('a key the person already has signs them in', options, async () => {
  const key = generateSecretKey();
  await page.press(TEXTS.switchAccount);
  await page.sees(TEXTS.switchBody);
  await page.type('nsec1thisisnone\n');
  await page.sees(TEXTS.notAKey);
  await picture('another-account');
  await page.run(() => (document.querySelector('dialog input').value = ''));
  await page.type(`${nsecOf(key)}\n`);
  await page.sees(TEXTS.noChats, 90);
  await until('the question is over', () => page.run(() => document.querySelector('dialog[open]') === null), 90);
  assert.equal((await readKeys()).npub, signerOf(key).npub);
});

test('a voice room that is made here takes a friend who has an app, and both can rename it', options, async () => {
  const heading = () => page.run(() => document.querySelector('.content h1').textContent);
  await page.press(TEXTS.newRoom);
  await page.sees(TEXTS.nobodyElse);
  // The corner says in one line that the person is in, also while nobody else is.
  const [height, line] = await page.run(() => {
    const state = document.querySelector('.call-box .call-state');
    return [state.offsetHeight, parseFloat(getComputedStyle(state).lineHeight)];
  });
  assert.ok(height > 0 && height < 2 * line, `${height} px high, with lines of ${line}`);
  await picture('own-room');
  await page.press(TEXTS.invite);
  await page.sees(TEXTS.linkHint);
  await picture('invite');
  await page.press(TEXTS.orKannuId);
  await page.press(TEXTS.friendsKannuId);
  await page.type('npub1nobody\n');
  await page.sees(invited('noKannuId'));
  await picture('invite-wrong');
  await page.run(() => (document.querySelector('.by-id input').value = ''));
  await page.type(`${host.npub}\n`);
  await page.sees(invited('added'));
  await picture('invite-sent');
  await page.press(TEXTS.close);
  const own = await until('the friend has the invitation', async () => (await host.do('invitations')).find((one) => one !== group));
  await host.do('accept', { group: own });
  await host.do('send', { group: own, text: WORDS });
  await page.sees(WORDS);
  await page.press(TEXTS.message);
  await page.type(`${REPLY}\n`);
  await until('the friend reads the page', async () =>
    (await host.do('events', { group: own })).some((one) => one.content === REPLY),
  );
  await page.press(TEXTS.rename);
  await picture('rename');
  await page.type(`${OWN_ROOM}\n`);
  await until('the room has the name that was typed', async () => (await heading()) === OWN_ROOM);
  await host.do('rename', { group: own, name: NEXT_ROOM });
  await until("the room has the friend's name", async () => (await heading()) === NEXT_ROOM);
  await page.press(TEXTS.leave);
  assert.deepEqual(faults(page), []);
  assert.deepEqual(await page.run(() => window.seenByTest.violations), []);
});
