// What the page draws of its state, over the sessions of pages.mjs and the document of
// document.mjs: which screen is up, what a press does, and what stays in the page's elements.
import assert from 'node:assert/strict';
import test from 'node:test';
import { MARK } from '../session.js';
import { TEXTS } from '../texts.js';
import { View } from '../view.js';
import { listeners, pressKeys } from './document.mjs';
import { Browser, isDone, pair, quick, text } from './pages.mjs';
import { until, wait } from './peers.mjs';
import { MemoryRelay } from './relay.mjs';

// Draws a session, one that already runs too.
function drawn(session) {
  const [root, dialogs] = [document.createElement('div'), document.createElement('div')];
  document.body.replaceChildren(root, dialogs);
  for (const name of Object.keys(listeners)) delete listeners[name];
  const view = new View({ session, root, dialogs });
  view.start();
  session.onChange = (state) => view.draw(state);
  view.draw(session.state);
  const button = (words) => dialogs.button(words) ?? root.button(words);
  const press = (words) => {
    const found = button(words);
    assert.ok(found, `no button ${words}`);
    return found.press();
  };
  return { session, view, root, dialogs, button, press };
}

async function opened(browser) {
  const page = drawn(browser.page());
  await page.session.start();
  return page;
}

// Two members in one group, the second one's page drawn.
async function together(t) {
  const all = await pair(t);
  const page = drawn(all.ben);
  await page.press(TEXTS.accept);
  await until('both are in', () => all.ann.state.chats[0]?.memberCount === 2, 5);
  return { ...all, page };
}

test('the first visit draws the chats, and a start with a mute that was kept does too', async (t) => {
  const browser = new Browser(t, new MemoryRelay());
  const page = await opened(browser);
  assert.equal(page.session.state.screen, 'chats');
  assert.deepEqual([page.view.cover.hidden, page.view.home.hidden], [true, false]);
  assert.match(page.root.everything, new RegExp(TEXTS.noChats));
  // Both the advice to keep a copy and the words on a sign-in that may not last.
  assert.ok(page.button(TEXTS.haveACopy) && page.button(TEXTS.askToKeep));
  await isDone(page.session);
  page.session.choices.switchMute();
  await page.session.store.setValue('after', 1);
  page.session.close();
  const again = await opened(browser);
  assert.deepEqual([again.session.state.screen, again.session.state.room.isMuted], ['chats', true]);
});

test('each screen without an account leads on, and a second press does no harm', async (t) => {
  const relay = new MemoryRelay();
  const browser = new Browser(t, relay);
  const page = await opened(browser);
  await isDone(page.session);
  relay.down();
  await page.session.signOut(undefined);
  assert.equal(page.session.state.screen, 'notice');
  const ok = page.button(TEXTS.ok);
  await Promise.all([ok.press(), ok.press()]);
  assert.equal(page.session.state.screen, 'welcome');
  // A key that could not be made leaves the button to press again.
  const { store } = page.session;
  const { setValue } = store;
  store.setValue = async () => { throw new Error('the disk is full'); };
  await page.press(TEXTS.createKey);
  assert.equal(page.session.state.screen, 'welcome');
  assert.match(page.dialogs.everything, /the disk is full/);
  await page.press(TEXTS.ok);
  store.setValue = setValue;
  await page.press(TEXTS.createKey);
  assert.equal(page.session.state.screen, 'chats');
  page.session.close();
  browser.marks.setItem(MARK, JSON.stringify({ left: { isInterrupted: true } }));
  const asked = await opened(browser);
  const stay = asked.button(TEXTS.staySignedIn);
  await Promise.all([stay.press(), stay.press()]);
  assert.equal(asked.session.state.screen, 'chats');
});

test('after signing out nothing of the account stands in the page, hidden or not', async (t) => {
  const { ann, page, group } = await together(t);
  await ann.chats.send(group, 'the secret of the chat');
  await until('it is there', () => /the secret of the chat/.test(page.root.everything), 5);
  await page.press(TEXTS.yourKey);
  await page.press(TEXTS.showSecretKey);
  const secret = page.session.secretKey();
  const { npub } = page.session.state.account;
  assert.ok(page.root.everything.includes(secret));
  page.view.askToSignOut();
  const leaving = page.press(TEXTS.signOut);
  const look = () => {
    for (const gone of [secret, npub, 'the secret of the chat', 'Friday'])
      assert.ok(!document.body.everything.includes(gone), gone);
  };
  await until('it leaves', () => page.session.state.screen === 'signingOut', 5);
  look();
  await leaving;
  assert.equal(page.session.state.screen, 'chats');
  look();
});

test('an invitation opens its chat, but not over one that was opened meanwhile', async (t) => {
  const { ann, ben, page, group } = await together(t);
  assert.equal(page.view.open, group);
  const other = await ann.member.create('Saturday');
  await ann.member.invite(other, ben.member.id);
  await until('the invitation is there', () => page.button(TEXTS.accept), 5);
  page.view.show(null);
  const accepting = page.press(TEXTS.accept);
  page.view.show(group);
  page.view.input.value = 'half a sent';
  await accepting;
  assert.deepEqual([page.view.open, page.view.input.value], [group, 'half a sent']);
  assert.equal(ben.state.chats.length, 2);
});

test('the keys for mute and deafen count in a chat and in a room alone', async (t) => {
  const { page, group } = await together(t);
  const isMuted = () => page.session.choices.state.isMuted;
  page.view.show(null);
  assert.deepEqual([pressKeys('KeyM'), isMuted()], [false, false]);
  page.view.show('key');
  assert.deepEqual([pressKeys('KeyM'), isMuted()], [false, false]);
  page.view.show(group);
  assert.deepEqual([pressKeys('KeyM'), isMuted()], [true, true]);
  await page.press(TEXTS.join);
  page.view.show('key');
  assert.deepEqual([pressKeys('KeyM'), isMuted()], [true, false]);
  assert.deepEqual([pressKeys('KeyD'), page.session.choices.state.isDeafened], [true, true]);
  assert.equal(pressKeys('KeyA'), false);
});

test('joining and leaving keep the focus where the next press belongs', async (t) => {
  const { page } = await together(t);
  const focused = () => document.activeElement.textContent;
  await page.press(TEXTS.join);
  assert.equal(focused(), TEXTS.mute);
  assert.ok(page.view.home.classList.contains('is-in-room'));
  await page.view.roomBar.button(TEXTS.leave).press();
  assert.equal(focused(), TEXTS.join);
  assert.ok(!page.view.home.classList.contains('is-in-room'));
});

test('the picker of a microphone starts at the system default and goes back to it', async (t) => {
  const { page } = await together(t);
  const { choices, engine } = page.session;
  engine.microphones = async () => [{ id: 'desk', name: 'Desk' }];
  await page.press(TEXTS.join);
  const pick = page.root.querySelector('select');
  const options = pick.querySelectorAll('option');
  assert.deepEqual(options.map((one) => one.textContent), [TEXTS.systemDefault, 'Desk']);
  assert.equal(pick.picked, options[0]);
  for (const [at, kept] of [[1, 'desk'], [0, null]]) {
    pick.value = options[at].value;
    await pick.fire('change');
    assert.equal(choices.state.microphone, kept);
  }
});

test('what others write is only ever text', async (t) => {
  const { ann, page, group } = await together(t);
  const code = '<img src=x onerror=alert(1)><script>alert(2)</script>';
  await ann.chats.send(group, `${code} javascript:alert(3) https://example.org/a`);
  await until('it is there', () => text(page.session, group).length === 1, 5);
  assert.ok(page.root.everything.includes(code));
  assert.deepEqual(['img', 'script'].flatMap((tag) => page.root.querySelectorAll(tag)), []);
  assert.deepEqual(page.root.querySelectorAll('a').map((one) => one.href), ['https://example.org/a']);
});

test('an account that waits for a yes has no missing connection', async (t) => {
  const browser = new Browser(t, new MemoryRelay());
  const page = await opened(browser);
  page.session.set({ setup: 'asking' });
  assert.ok(page.button(TEXTS.publishList));
  await wait(6 * quick.connectionCheck);
  assert.ok(!page.root.everything.includes(TEXTS.noConnection));
});
