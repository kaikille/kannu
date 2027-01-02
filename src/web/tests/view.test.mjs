// What the page draws of its state, over the sessions of pages.mjs and the document of
// document.mjs: which screen is up, what a press does, and what stays in the page's elements.
import assert from 'node:assert/strict';
import test from 'node:test';
import { shortKey } from '../names.js';
import { MARK } from '../session.js';
import { TEXTS, changeVolumeOf, connection, groupProblem, inState, invited, nameProblem, percent, switchBody } from '../texts.js';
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
  // The way to a first chat and nothing else.
  const { npub } = page.session.state.account;
  assert.equal(page.view.content.querySelector('input').value, npub);
  assert.ok(page.button(TEXTS.copyKannuId));
  assert.ok(!page.button(TEXTS.askToKeep));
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
  await page.press(TEXTS.createAccount);
  assert.equal(page.session.state.screen, 'welcome');
  assert.match(page.dialogs.everything, /the disk is full/);
  await page.press(TEXTS.ok);
  store.setValue = setValue;
  await page.press(TEXTS.createAccount);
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
  await page.press(TEXTS.settings);
  await page.press(TEXTS.showRecoveryKey);
  const secret = page.session.secretKey();
  const { npub, name } = page.session.state.account;
  assert.ok(page.root.everything.includes(secret));
  page.view.askToSignOut();
  const leaving = page.press(TEXTS.signOut);
  const look = () => {
    for (const gone of [secret, npub, name, 'the secret of the chat', 'Friday'])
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

test('mute and deafen are in the corner, and their keys count, whatever is open', async (t) => {
  const { page, group } = await together(t);
  const { choices } = page.session;
  const { me } = page.view;
  for (const open of [null, 'settings', group]) {
    page.view.show(open);
    assert.deepEqual([pressKeys('KeyM'), choices.state.isMuted], [true, true]);
    await me.button(TEXTS.unmute).press();
    assert.equal(choices.state.isMuted, false);
    // The button was made anew with its new name, and the next press belongs to it.
    assert.equal(document.activeElement, me.button(TEXTS.mute));
  }
  assert.deepEqual([pressKeys('KeyD'), choices.state.isDeafened], [true, true]);
  // Deafened, the microphone is off too.
  assert.ok(me.button(TEXTS.undeafen) && me.button(TEXTS.unmute));
  assert.equal(pressKeys('KeyA'), false);
  page.session.set({ screen: 'signingOut' });
  assert.equal(pressKeys('KeyD'), false);
});

test('the picture in the corner opens a card on the account', async (t) => {
  const page = await opened(new Browser(t, new MemoryRelay()));
  await isDone(page.session);
  const { me, card } = page.view;
  const { id, npub, name } = page.session.state.account;
  assert.match(name, /^[A-Z][a-z]+ [A-Z][a-z]+$/);
  const who = me.querySelector('button');
  assert.match(who.textContent, new RegExp(`${name}${TEXTS.online}$`));
  const hue = (node) => node.querySelector('.picture').className.match(/hue-\d/)[0];
  assert.equal(hue(who), `hue-${parseInt(id.slice(-2), 16) % 8}`);
  assert.equal(page.button(TEXTS.switchAccount), undefined);
  await who.press();
  await card.button(TEXTS.changeName).press();
  assert.deepEqual([card.isOpen, page.view.open], [false, 'settings']);
  assert.equal(document.activeElement, page.view.content.querySelector('.name-form').querySelector('input'));
  await who.press();
  assert.ok(card.textContent.includes(name) && card.textContent.includes(shortKey(id)));
  assert.equal(hue(card), hue(who));
  let copied;
  navigator.clipboard = { writeText: async (text) => (copied = text) };
  await card.button(TEXTS.copyKannuId).press();
  assert.deepEqual([copied, Boolean(card.button(TEXTS.copied))], [npub, true]);
  await card.button(TEXTS.switchAccount).press();
  assert.equal(card.isOpen, false);
  assert.ok(page.dialogs.everything.includes(TEXTS.switchBody));
});

test('a name is typed in the settings, and what is typed stays until it is saved', async (t) => {
  const relay = new MemoryRelay();
  const page = await opened(new Browser(t, relay));
  await isDone(page.session);
  const { view, session } = page;
  const madeUp = session.state.account.name;
  await page.press(TEXTS.settings);
  const form = view.content.querySelector('.name-form');
  const input = form.querySelector('input');
  const isSaid = (words) => form.children.some((one) => !one.hidden && one.textContent === words);
  const heading = () => view.content.querySelector('.person').querySelector('h2').textContent;
  assert.deepEqual([heading(), input.value, input.placeholder], [madeUp, '', madeUp]);
  input.value = 'x'.repeat(61);
  await form.fire('submit');
  assert.ok(isSaid(nameProblem('tooLong')));
  input.value = ' Sam ';
  relay.refused.add(0);
  await form.fire('submit');
  assert.ok(isSaid(nameProblem('notPublished')) && !isSaid(nameProblem('tooLong')));
  // Whatever else is drawn anew, the field is the same one.
  await page.press(TEXTS.showRecoveryKey);
  await session.showAll();
  assert.equal(view.content.querySelector('.name-form'), form);
  assert.deepEqual([input.value, heading()], [' Sam ', madeUp]);
  relay.refused.clear();
  const saving = form.fire('submit');
  assert.ok(form.button(TEXTS.saving));
  // A second press meanwhile does nothing.
  await form.fire('submit');
  assert.ok(form.button(TEXTS.saving));
  await saving;
  assert.ok(form.button(TEXTS.save) && isSaid(TEXTS.nameSaved) && !isSaid(nameProblem('notPublished')));
  assert.equal(relay.events.filter((event) => event.kind === 0).length, 1);
  assert.deepEqual([heading(), input.value, input.placeholder], ['Sam', 'Sam', '']);
  assert.ok(view.me.textContent.includes('Sam'));
  assert.ok(view.content.querySelector('.person').querySelector('.detail').hidden);
  // A name from another device comes into a field that nobody typed in.
  await session.names.take([{ pubkey: session.member.id, created_at: 4e9, content: '{"name":"Alex"}' }]);
  assert.deepEqual([heading(), input.value], ['Alex', 'Alex']);
});

test('a first group is made from the empty page, and a friend is invited at the top of its chat', async (t) => {
  const relay = new MemoryRelay();
  const friend = await new Browser(t, relay).open();
  const page = await opened(new Browser(t, relay));
  await Promise.all([isDone(friend), isDone(page.session)]);
  const { view, session, dialogs } = page;
  const { npub } = friend.state.account;
  const form = () => dialogs.querySelector('.asking');
  const isSaid = (words) => form().children.some((one) => !one.hidden && one.textContent === words);
  const type = (written) => {
    form().querySelector('input').value = written;
    return form().fire('submit');
  };
  await view.content.button(TEXTS.newGroup).press();
  assert.equal(document.activeElement, form().querySelector('input'));
  await type(' ');
  assert.ok(isSaid(groupProblem('noName')));
  const making = type('Friday');
  assert.ok(form().button(TEXTS.creating));
  // A second press meanwhile does nothing.
  await form().fire('submit');
  await making;
  // The question is gone, and the group is open with its voice room in the list.
  assert.deepEqual([form(), session.state.chats.length, view.open], [null, 1, session.state.chats[0].id]);
  assert.ok(view.chats.button(TEXTS.voiceRoom));
  await page.press(TEXTS.invite);
  await type(session.secretKey());
  assert.ok(isSaid(invited('isRecoveryKey')));
  assert.equal(form().querySelector('input').value, '');
  await type('Sam');
  assert.ok(isSaid(invited('noKannuId')) && !isSaid(invited('isRecoveryKey')));
  assert.equal(form().querySelector('input').value, 'Sam');
  const inviting = type(npub);
  assert.ok(form().button(TEXTS.inviting));
  await inviting;
  // It stays open for the next friend.
  assert.ok(isSaid(invited('added')) && !isSaid(invited('noKannuId')));
  assert.equal(form().querySelector('input').value, '');
  await page.press(TEXTS.close);
  await until('the invitation is there', () => friend.state.invitations.length, 5);
  // With a chat there, the plus over the list makes the next one.
  await view.list.button(TEXTS.newGroup).press();
  await type('Saturday');
  assert.equal(session.state.chats.length, 2);
});

test('a group that was made after its question was closed waits in the list', async (t) => {
  const page = await opened(new Browser(t, new MemoryRelay()));
  await isDone(page.session);
  await page.view.list.button(TEXTS.newGroup).press();
  const form = page.dialogs.querySelector('.asking');
  form.querySelector('input').value = 'Friday';
  const making = form.fire('submit');
  await page.press(TEXTS.cancel);
  await making;
  assert.deepEqual([page.session.state.chats.length, page.view.open], [1, null]);
});

test('only an admin is offered to invite', async (t) => {
  const { ann, page, group } = await together(t);
  assert.ok(!page.button(TEXTS.invite));
  const other = drawn(ann);
  other.view.show(group);
  assert.ok(other.button(TEXTS.invite));
});

test('nothing over the page asks to save the key or to stay signed in, and the settings have both', async (t) => {
  const { page } = await together(t);
  const { session, view } = page;
  const said = () => view.notices.children.map((one) => one.textContent);
  assert.deepEqual([session.state.chats.length, session.state.isKept, said()], [1, false, []]);
  await page.press(TEXTS.settings);
  assert.deepEqual(said(), []);
  assert.ok(page.button(TEXTS.copyRecoveryKey));
  // A browser that says no is not asked again at every look.
  session.askToKeep = async () => session.set({ isKept: false, isKeepRefused: true });
  await page.press(TEXTS.askToKeep);
  assert.ok(!page.button(TEXTS.askToKeep) && view.content.textContent.includes(TEXTS.keepRefused));
  session.set({ isConnected: false });
  assert.deepEqual(said(), [TEXTS.noConnection]);
  assert.ok(view.me.textContent.includes(TEXTS.offline));
});

// Two groups of one person's own, with nothing open beside the list, and what the tests press.
async function inTwoGroups(t) {
  const page = await opened(new Browser(t, new MemoryRelay()));
  const { session, view } = page;
  await isDone(session);
  const groups = [];
  for (const name of ['Friday', 'Saturday']) groups.push((await session.createGroup(name)).group);
  const voice = (group) =>
    view.chats.querySelectorAll('.voice').find((one) => one.dataset.focus === `voice ${group}`);
  const isIn = (group) => until('the page is in the room', () => session.state.room.group === group, 5);
  return { page, session, view, groups, voice, isIn };
}

// Makes the window narrow until the test is over.
function narrow(t) {
  const { matchMedia } = globalThis;
  globalThis.matchMedia = () => ({ matches: false });
  t.after(() => (globalThis.matchMedia = matchMedia));
}

test('a press on a voice room in the list joins it, and the next one opens it', async (t) => {
  const { session, view, groups, voice, isIn } = await inTwoGroups(t);
  const [friday, saturday] = groups;
  view.show(saturday);
  assert.equal(voice(friday).title, TEXTS.joinVoiceRoom);
  voice(friday).focus();
  const pressed = voice(friday).press();
  assert.match(voice(friday).textContent, new RegExp(TEXTS.joining));
  await pressed;
  await isIn(friday);
  // What was open stays, and so does the focus.
  assert.equal(view.open, saturday);
  assert.equal(document.activeElement, voice(friday));
  assert.ok(voice(friday).classList.contains('is-here') && !voice(saturday).classList.contains('is-here'));
  assert.equal(voice(friday).title, TEXTS.showVoiceRoom);
  assert.match(view.call.textContent, /Friday/);
  await voice(friday).press();
  assert.deepEqual([view.open, session.state.room.group], [friday, friday]);
  assert.ok(view.roomBar.querySelector('.tiles'));
  await view.roomBar.button(TEXTS.leave).press();
  assert.deepEqual([session.state.room.group, document.activeElement], [null, voice(friday)]);
});

test('with nothing open beside the list, a join opens the chat', async (t) => {
  const { view, groups, voice, isIn } = await inTwoGroups(t);
  assert.equal(view.open, null);
  await voice(groups[0]).press();
  await isIn(groups[0]);
  assert.equal(view.open, groups[0]);
});

test('another voice room is joined after a question, until the person wants none', async (t) => {
  const { page, session, groups, voice, isIn } = await inTwoGroups(t);
  const [friday, saturday] = groups;
  await voice(friday).press();
  await isIn(friday);
  await voice(saturday).press();
  const question = page.dialogs.querySelector('dialog');
  assert.ok(question.textContent.includes(switchBody('Friday', 'Saturday')));
  await page.press(TEXTS.cancel);
  assert.deepEqual([page.dialogs.querySelector('dialog'), session.state.room.group], [null, friday]);
  await voice(saturday).press();
  await page.press(TEXTS.switchRoom);
  await isIn(saturday);
  await voice(friday).press();
  const tick = page.dialogs.querySelector('input');
  tick.checked = true;
  await tick.fire('change');
  await page.press(TEXTS.switchRoom);
  await isIn(friday);
  await voice(saturday).press();
  assert.equal(page.dialogs.querySelector('dialog'), null);
  await isIn(saturday);
  await page.press(TEXTS.settings);
  await page.press(TEXTS.askAgain);
  assert.ok(!page.button(TEXTS.askAgain));
  await voice(friday).press();
  assert.ok(page.button(TEXTS.switchRoom));
});

test('in a narrow window a voice room opens first, with Join and Mute', async (t) => {
  const { page, session, view, groups, voice, isIn } = await inTwoGroups(t);
  narrow(t);
  await voice(groups[0]).press();
  assert.deepEqual([view.open, session.state.room.group], [groups[0], null]);
  assert.ok(view.roomBar.classList.contains('is-away'));
  await view.roomBar.button(TEXTS.mute).press();
  assert.ok(session.choices.state.isMuted && view.roomBar.button(TEXTS.unmute));
  await view.roomBar.button(TEXTS.unmute).press();
  view.roomBar.button(TEXTS.join).focus();
  await page.press(TEXTS.join);
  await isIn(groups[0]);
  assert.ok(!view.roomBar.classList.contains('is-away'));
  assert.equal(document.activeElement, view.roomBar.button(TEXTS.mute));
  await view.roomBar.button(TEXTS.leave).press();
  assert.equal(document.activeElement, view.roomBar.button(TEXTS.join));
});

test('a group this browser is not in has no voice room in the list', async (t) => {
  const { session, groups, voice } = await inTwoGroups(t);
  const [friday, saturday] = groups;
  session.set({ chats: session.state.chats.map((one) => (one.id === friday ? { ...one, isIn: false } : one)) });
  assert.deepEqual([voice(friday), Boolean(voice(saturday))], [undefined, true]);
});

test('the corner leaves the room and keeps the focus', async (t) => {
  const { page, view, groups, voice, isIn } = await inTwoGroups(t);
  await voice(groups[0]).press();
  await isIn(groups[0]);
  assert.ok(view.home.classList.contains('is-in-room'));
  await page.view.call.button(TEXTS.leave).press();
  assert.equal(document.activeElement, view.me.querySelector('button'));
  assert.equal(view.call.textContent, '');
  assert.ok(!view.home.classList.contains('is-in-room'));
});

test('who is in the voice room stands under its chat, and in a tile each in the open room', async (t) => {
  const { ann, ben, page, group } = await together(t);
  const { roomBar, chats } = page.view;
  const name = ann.state.account.name;
  const lines = () => chats.querySelectorAll('.inside').flatMap((list) => list.children);
  const tiles = () => roomBar.querySelectorAll('.tiles').flatMap((list) => list.children);
  const names = (all) => all.map((one) => one.querySelector('.name')?.textContent);
  const states = (all) => all.map((one) => one.querySelector('.detail').textContent);
  const marks = (all) => all.map((one) => one.querySelector('.mark').children.length);
  assert.deepEqual(lines(), []);
  await ann.join(group);
  await until('ann is seen', () => lines().length === 1, 5);
  // From outside the room nothing tells more than who is there.
  assert.deepEqual([names(lines()), states(lines()), marks(lines())], [[name], [''], [0]]);
  assert.match(roomBar.textContent, new RegExp(name));
  await page.press(TEXTS.voiceRoom);
  await until('ann has a tile', () => names(tiles()).includes(name), 5);
  assert.deepEqual([names(tiles()), names(lines())], [[TEXTS.you, name], [TEXTS.you, name]]);
  for (const [press, state, marked] of [
    [TEXTS.mute, TEXTS.muted, 1],
    [TEXTS.deafen, TEXTS.deafened, 1],
    [TEXTS.undeafen, TEXTS.muted, 1],
    [TEXTS.unmute, '', 0],
  ]) {
    await roomBar.button(press).press();
    for (const all of [tiles(), lines()]) assert.deepEqual([states(all)[0], marks(all)[0]], [state, marked]);
  }
  // A person's volume is in their own tile, and the slider outlives each change.
  const [own, other] = tiles();
  assert.equal(own.querySelector('input'), null);
  assert.equal(other.querySelector('summary').attributes.get('aria-label'), changeVolumeOf(name));
  const slider = other.querySelector('input');
  slider.value = '150';
  await slider.fire('input');
  assert.equal(ben.choices.volume(ann.state.account.id), 150);
  assert.deepEqual([tiles()[1], other.querySelector('input')], [other, slider]);
  assert.equal(other.querySelector('.set').textContent, percent(150));
  await other.querySelector('.percent').press();
  assert.deepEqual([slider.value, other.querySelector('.set').textContent], ['100', '']);
  await ann.room.leave();
  await until('ann is gone', () => names(lines()).length === 1, 5);
  assert.ok(roomBar.textContent.includes(TEXTS.nobodyElse));
  assert.ok(page.view.call.textContent.includes(inState(connection('alone'))));
});

test('the picker of a microphone starts at the system default and goes back to it', async (t) => {
  const { page } = await together(t);
  const { choices, engine } = page.session;
  engine.microphones = async () => [{ id: 'desk', name: 'Desk' }];
  await page.press(TEXTS.voiceRoom);
  assert.equal(page.root.querySelector('select'), null);
  await page.press(TEXTS.sound);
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
