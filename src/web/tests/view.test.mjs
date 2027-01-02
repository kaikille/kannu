// What the page draws of its state, over the sessions of pages.mjs and the document of
// document.mjs: which screen is up, what a press does, and what stays in the page's elements.
import assert from 'node:assert/strict';
import test from 'node:test';
import { shortKey } from '../names.js';
import { MicrophoneTest } from '../microphone-test.js';
import { MARK } from '../session.js';
import { TEXTS, changeVolumeOf, connection, deleteQuestion, deleteRoomOf, roomProblem, invited, nameProblem, percent, switchBody, testReady, withoutCameras } from '../texts.js';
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

// The page with its messages, which it keeps to itself for now.
const withMessages = { showsMessages: true };

// Two members in one group, the second one's page drawn.
async function together(t, settings) {
  const all = await pair(t, settings);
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
  // The way to a first voice room and nothing else.
  assert.ok(page.view.content.button(TEXTS.newRoom));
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
  const { ann, page, group } = await together(t, withMessages);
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
  const { ann, ben, page, group } = await together(t, withMessages);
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

// What the question that is open asks for, and how to answer it.
function asking({ dialogs }) {
  const form = () => dialogs.querySelector('.asking');
  const isSaid = (words) => form().children.some((one) => !one.hidden && one.textContent === words);
  const type = (written) => {
    form().querySelector('input').value = written;
    return form().fire('submit');
  };
  return { form, isSaid, type };
}

test('one press on the empty page makes a voice room, joins it and offers its link', async (t) => {
  const relay = new MemoryRelay();
  const friend = await new Browser(t, relay).open();
  const page = await opened(new Browser(t, relay));
  const { view, session, dialogs } = page;
  // A new account needs not wait for anything first.
  const pressed = view.content.button(TEXTS.newRoom);
  const places = [];
  const { onChange } = session;
  session.onChange = (state) => {
    onChange(state);
    places.push(view.content.querySelector('h1')?.textContent);
  };
  await Promise.all([pressed.press(), pressed.press()]);
  await until('the person is in', () => session.state.room.group, 5);
  // Nothing else shows between the start and the room.
  assert.deepEqual([...new Set(places)], [TEXTS.startTitle, session.state.chats[0].name]);
  session.onChange = onChange;
  const [chat] = session.state.chats;
  assert.deepEqual([session.state.chats.length, view.open, session.state.room.group], [1, chat.id, chat.id]);
  assert.equal(chat.name, `${session.state.account.name}'s room`);
  assert.ok(view.roomBar.textContent.includes(TEXTS.nobodyElse));
  await Promise.all([isDone(friend), isDone(session)]);
  let copied;
  navigator.clipboard = { writeText: async (text) => (copied = text) };
  await page.press(TEXTS.inviteFriends);
  assert.equal(document.activeElement, dialogs.button(TEXTS.copyLink));
  await page.press(TEXTS.copyLink);
  assert.equal(copied, await session.inviteLink(chat.id));
  assert.equal(dialogs.querySelector('.link').querySelector('input').value, copied);
  // A Kannu ID does too.
  const { form, isSaid, type } = asking(page);
  await type(session.secretKey());
  assert.ok(isSaid(invited('isRecoveryKey')));
  assert.equal(form().querySelector('input').value, '');
  await type('Sam');
  assert.ok(isSaid(invited('noKannuId')) && !isSaid(invited('isRecoveryKey')));
  assert.equal(form().querySelector('input').value, 'Sam');
  const inviting = type(friend.state.account.npub);
  assert.ok(form().button(TEXTS.inviting));
  await inviting;
  // It stays open for the next friend.
  assert.ok(isSaid(invited('added')) && !isSaid(invited('noKannuId')));
  await page.press(TEXTS.close);
  await until('the invitation is there', () => friend.state.invitations.length, 5);
  // With a room there, the plus over the list makes the next one, after the question of a switch.
  await view.list.button(TEXTS.newRoom).press();
  assert.equal(session.state.chats.length, 2);
  await page.press(TEXTS.switchRoom);
  await until('the next one is joined', () => session.state.room.group === view.open && view.open !== chat.id, 5);
});

test('a voice room or a link that could not be made says so', async (t) => {
  const page = await opened(new Browser(t, new MemoryRelay()));
  const { session } = page;
  await isDone(session);
  const { create } = session.member;
  session.member.create = async () => { throw new Error('no'); };
  await page.press(TEXTS.newRoom);
  assert.equal(session.state.chats.length, 0);
  assert.ok(page.dialogs.textContent.includes(roomProblem()));
  await page.press(TEXTS.ok);
  session.member.create = create;
  await page.press(TEXTS.newRoom);
  session.doors.linkTo = async () => { throw new Error('no'); };
  await page.press(TEXTS.inviteFriends);
  assert.ok(page.dialogs.textContent.includes(TEXTS.linkNotMade));
});

test('whoever may invite may rename, and the name is there for everyone', async (t) => {
  const { ann, page, group } = await together(t);
  const { view, session, dialogs } = page;
  await view.content.button(TEXTS.rename).press();
  const { form, isSaid, type } = asking(page);
  assert.equal(form().querySelector('input').value, 'Friday');
  await type(' ');
  assert.ok(isSaid(roomProblem('noName')));
  const saving = type('Movie night');
  assert.ok(form().button(TEXTS.saving));
  await saving;
  assert.deepEqual([dialogs.querySelector('dialog'), view.heading.textContent], [null, 'Movie night']);
  await until('the other sees it', () => ann.state.chats[0].name === 'Movie night', 5);
  // A group that an app made can have members who may do neither.
  session.set({ chats: session.state.chats.map((one) => ({ ...one, isAdmin: false })) });
  assert.equal(view.open, group);
  for (const no of [TEXTS.rename, TEXTS.invite, TEXTS.deleteRoom]) assert.ok(!view.content.button(no), no);
  assert.ok(!view.chats.querySelector('.bin'));
});

test('an invite link leads into the voice room with nothing to press', async (t) => {
  const relay = new MemoryRelay();
  const host = drawn(new Browser(t, relay).page());
  await host.session.start();
  await host.press(TEXTS.newRoom);
  const link = await host.session.inviteLink(host.view.open);
  const session = new Browser(t, relay).page();
  session.address.written = link.split('#')[1];
  const page = drawn(session);
  session.onEnter = (group) => page.view.enter(group);
  await session.start();
  const { cover, home } = page.view;
  assert.deepEqual([cover.hidden, home.hidden], [false, true]);
  assert.ok([TEXTS.arrivalSettingUp, TEXTS.arrivalAsking].some((said) => cover.textContent.includes(said)));
  assert.deepEqual(cover.querySelectorAll('input'), []);
  assert.deepEqual(cover.querySelectorAll('button').map((one) => one.textContent), [TEXTS.notNow]);
  await until('both are in', () => session.state.room.participants.length === 1, 8);
  assert.deepEqual([cover.hidden, home.hidden, page.view.open], [true, false, session.state.room.group]);
  assert.match(page.view.roomBar.textContent, new RegExp(host.session.state.account.name));
  // The link of the room they are in changes nothing and asks nothing.
  session.openLink(link);
  assert.deepEqual([cover.hidden, page.view.dialog, session.state.room.participants.length], [true, null, 1]);
  // A link that is no good says so and leads to the page.
  session.openLink('nonsense');
  assert.ok(cover.textContent.includes(TEXTS.arrivalUnreadable));
  await page.press(TEXTS.ok);
  assert.ok(cover.hidden);
});

test('whoever comes by a link without a microphone has the room before them, with Join and Mute', async (t) => {
  const { session, view, groups } = await inTwoGroups(t);
  session.engine.refuses = true;
  const link = await session.inviteLink(groups[0]);
  session.onEnter = (group) => view.enter(group);
  session.openLink(link);
  await until('the page says why', () => view.dialogs.textContent.includes(TEXTS.ok), 5);
  assert.deepEqual([view.open, session.state.room.group], [groups[0], null]);
  await view.dialogs.button(TEXTS.ok).press();
  await view.roomBar.button(TEXTS.mute).press();
  await view.roomBar.button(TEXTS.join).press();
  await until('they are in without one', () => session.state.room.group === groups[0], 5);
});

test('sound the browser holds back is a press away', async (t) => {
  const { session, view, groups, voice, isIn } = await inTwoGroups(t);
  const { engine } = session;
  await voice(groups[0]).press();
  await isIn(groups[0]);
  const held = () => view.roomBar.button(TEXTS.turnOnSound);
  await wait(300);
  assert.equal(held(), undefined);
  engine.holds = true;
  await until('the room says so', held, 5);
  await held().press();
  await until('it is heard', () => !held(), 5);
  // Any press does it, and who hears nobody is told nothing.
  for (const press of ['click', 'keydown']) {
    engine.holds = true;
    for (const heard of [listeners[press]].flat()) heard({ key: 'Tab', target: document.body });
    assert.equal(engine.holds, false, press);
  }
  session.choices.switchDeafen();
  engine.holds = true;
  await wait(500);
  assert.equal(held(), undefined);
});

test('a voice room is deleted from its row or from the open room, after one question', async (t) => {
  const { page, session, view, groups, voice, isIn } = await inTwoGroups(t);
  const [friday, saturday] = groups;
  const { dialogs } = page;
  await voice(friday).press();
  await isIn(friday);
  const bin = view.chats.button(deleteRoomOf('Friday'));
  await bin.press();
  assert.ok(dialogs.textContent.includes(deleteQuestion('Friday')) && dialogs.textContent.includes(TEXTS.deleteBody));
  assert.equal(document.activeElement, dialogs.button(TEXTS.cancel));
  await page.press(TEXTS.cancel);
  assert.deepEqual([view.dialog, session.state.chats.length, session.state.room.group], [null, 2, friday]);
  // One that fails says so and leaves the room as it was.
  const { deleteGroup } = session.member;
  session.member.deleteGroup = async () => { throw new Error('no relay'); };
  await bin.press();
  await dialogs.button(TEXTS.deleteIt).press();
  assert.ok(dialogs.textContent.includes(TEXTS.notDeleted));
  assert.deepEqual([session.state.chats.length, session.state.room.group], [2, friday]);
  session.member.deleteGroup = deleteGroup;
  const deleting = dialogs.button(TEXTS.deleteIt).press();
  assert.ok(dialogs.button(TEXTS.deleting));
  await deleting;
  await until('it is gone', () => session.state.chats.length === 1, 5);
  assert.deepEqual([view.dialog, view.open, session.state.room.group], [null, null, null]);
  assert.equal(document.activeElement, view.list.querySelector('.new-group'));
  view.show(saturday);
  await view.content.button(TEXTS.deleteRoom).press();
  await dialogs.button(TEXTS.deleteIt).press();
  await until('both are gone', () => session.state.chats.length === 0, 5);
  assert.ok(view.content.button(TEXTS.newRoom));
});

test('one press turns a camera on for everyone, and each can hide it', async (t) => {
  const { ann, ben, page, group } = await together(t);
  const { view, session, dialogs } = page;
  const { engine } = session;
  engine.cameras = async () => [{ id: 'web', name: 'Web' }];
  await ann.join(group);
  await page.press('Friday');
  await until('they meet', () => ben.state.room.participants.length === 1 && engine.links.length, 5);
  const link = engine.links.at(-1);
  link.onState('connected');
  const tiles = () => view.roomBar.querySelectorAll('.tiles')[0].children;
  const faces = () => tiles().map((one) => one.querySelector('video')).map((one) => (one.hidden ? null : one.srcObject));
  assert.deepEqual(faces(), [null, null]);
  // Its button stays off while the browser asks, and a second press then takes the first one back.
  let answer;
  engine.cameraOpening = new Promise((resolve) => (answer = resolve));
  const asked = view.roomBar.button(TEXTS.cameraOn).press();
  await view.roomBar.button(TEXTS.cameraOn).press();
  answer();
  await asked;
  assert.deepEqual([engine.camera, session.state.room.camera, faces()], ['closed', 'off', [null, null]]);
  await view.call.button(TEXTS.cameraOn).press();
  assert.deepEqual([engine.camera, faces()[0], dialogs.querySelector('dialog')], ['sent', 'own face 2', null]);
  await page.press(TEXTS.sound);
  const pick = page.root.querySelector('.camera');
  assert.deepEqual(pick.querySelectorAll('option').map((one) => one.textContent), [TEXTS.systemDefault, 'Web']);
  pick.value = 'web';
  await pick.fire('change');
  await until('the other camera shows', () => faces()[0] === 'own face 3', 5);
  assert.deepEqual([engine.asked.at(-1), engine.camera], ['web', 'sent']);
  await view.roomBar.button(TEXTS.cameraOff).press();
  assert.deepEqual([engine.camera, faces()[0]], ['closed', null]);
  link.shows = false;
  await view.roomBar.button(TEXTS.cameraOn).press();
  assert.deepEqual([engine.camera, faces()[0], dialogs.querySelector('dialog')], ['sent', 'own face 4', null]);
  assert.ok(view.roomBar.textContent.includes(withoutCameras([ann.state.account.name])));
  link.shows = true;
  await until('the face of the other shows', () => ((link.pictures += 1), faces()[1]), 5);
  const video = tiles()[1].querySelector('video');
  for (const [event, isThere] of [['loadeddata', true], ['emptied', false], ['loadeddata', true]]) {
    await video.fire(event);
    assert.equal(video.classList.contains('has-picture'), isThere);
  }
  const hide = tiles()[1].querySelector('.their-camera');
  hide.checked = false;
  await hide.fire('change');
  assert.deepEqual([faces()[1], tiles()[1].querySelector('.film').children.length], [null, 1]);
  hide.checked = true;
  await hide.fire('change');
  assert.ok(faces()[1]);
  assert.equal(view.roomBar.querySelector('.unseen'), null);
  // One that is unplugged is off, with a line that says so.
  engine.onCameraEnded();
  assert.equal(session.state.room.camera, 'off');
  assert.ok(dialogs.textContent.includes(TEXTS.lostCamera));
  await page.press(TEXTS.ok);
  engine.refusesCamera = true;
  await view.roomBar.button(TEXTS.cameraOn).press();
  assert.ok(dialogs.textContent.includes(TEXTS.refusedCamera));
});

// The part of the settings under this heading.
const partOf = (view, heading) =>
  view.content.querySelectorAll('.part').find((one) => one.querySelector('h2')?.textContent === heading);

test('the settings show what a call uses, person by person, and only while they are open', async (t) => {
  const { page, ann, group } = await together(t);
  const { session, view } = page;
  const shown = () => partOf(view, TEXTS.callQuality).textContent;
  const followed = [];
  const { followFigures } = session.room;
  session.room.followFigures = (isFollowed) => (followed.push(isFollowed), followFigures.call(session.room, isFollowed));
  await page.press(TEXTS.settings);
  assert.ok(shown().includes(TEXTS.callQualityNowhere));
  await session.join(group);
  assert.ok(shown().includes(TEXTS.callQualityAlone));
  await ann.join(group);
  await until('a link to the other', () => session.engine.links.length, 5);
  const { last } = session.engine;
  const opus = { mimeType: 'audio/opus', clockRate: 48000 };
  const vp8 = { mimeType: 'video/VP8', clockRate: 90000 };
  let at = 0;
  last.counts = async () => {
    at += 1000;
    const half = (rate, codec, size) => ({
      at, bytes: (rate * at) / 8, headers: 0, codec, width: 0, height: 0, pictures: 0, ...size,
    });
    return {
      sound: { sent: half(97, opus), got: half(33, opus) },
      camera: { sent: half(4100, vp8, { width: 1888, height: 1062, pictures: 30 }), got: half(0, null) },
    };
  };
  last.onState('connected');
  await until('the figures', () => shown().includes('97 kbps'), 5);
  const table = partOf(view, TEXTS.callQuality).querySelector('table');
  assert.equal(table.querySelector('caption').textContent, session.state.room.figures[0].name);
  const cells = table.querySelectorAll('td').slice(1).map((cell) => cell.children.map((line) => line.textContent));
  assert.deepEqual(cells, [
    ['97 kbps', 'Opus, 48 kHz, mono', '97 kbps of sound'],
    ['33 kbps', 'Opus, 48 kHz, mono'],
    ['4.1 Mbps', '1888 x 1062, 30 fps', 'VP8'],
    [TEXTS.nothingNow],
  ]);
  view.show(null);
  assert.deepEqual([followed, session.state.room.figures], [[true, false], []]);
});

test('the microphone test goes through its steps in the settings and ends with them', async (t) => {
  const page = await opened(new Browser(t, new MemoryRelay()));
  const { session, view } = page;
  const { engine } = session;
  const timing = { look: 2, pause: 20, longest: 400, silentAfter: 50, before: 4 };
  const { onChange, onFail, choices, room } = session.microphoneTest;
  session.microphoneTest = new MicrophoneTest({ engine, choices, room, onChange, onFail, timing });
  const part = () => partOf(view, TEXTS.microphoneTest);
  const said = () => part().querySelector('.said').textContent;
  const pressed = () =>
    part().querySelector('.bitrates').children.filter((one) => one.attributes.get('aria-pressed') === 'true');
  await page.press(TEXTS.settings);
  const meter = part().querySelector('meter');
  assert.deepEqual([said(), meter.hidden, page.button(TEXTS.testAgain)], ['', true, undefined]);
  engine.level = 20;
  await page.press(TEXTS.testMicrophone);
  await until('it listens', () => said() === TEXTS.testListening && meter.value > 0, 5);
  assert.deepEqual([part().querySelector('meter') === meter, meter.hidden], [true, false]);
  await wait(20);
  engine.level = 70;
  await until('it plays', () => pressed().length, 5);
  assert.deepEqual([said(), pressed().map((one) => one.textContent)], [testReady(96000, 256000), ['96 kbps, as in calls']]);
  await page.press('256 kbps');
  assert.deepEqual(pressed().map((one) => one.textContent), ['256 kbps']);
  await page.press(TEXTS.testAgain);
  assert.equal(document.activeElement.textContent, TEXTS.stopTest);
  assert.equal(engine.players.at(-1).isOn, false);
  await page.press(TEXTS.stopTest);
  assert.deepEqual([said(), session.state.microphoneTest.step], ['', 'off']);
  await page.press(TEXTS.testMicrophone);
  view.show(null);
  assert.deepEqual([session.state.microphoneTest.step, engine.recordings.every((one) => one.isClosed)], ['off', true]);
});

test('a microphone refused to the test is named, and a browser without a recorder has no button', async (t) => {
  const page = await opened(new Browser(t, new MemoryRelay()));
  const { session, view } = page;
  session.engine.refuses = true;
  await page.press(TEXTS.settings);
  await page.press(TEXTS.testMicrophone);
  assert.ok(page.dialogs.textContent.includes(TEXTS.refusedTest));
  assert.ok(page.button(TEXTS.testMicrophone));
  view.show(null);
  session.engine.records = false;
  await page.press(TEXTS.settings);
  assert.ok(partOf(view, TEXTS.microphoneTest).textContent.includes(TEXTS.cannotTest));
  assert.ok(!page.button(TEXTS.testMicrophone));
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
async function inTwoGroups(t, settings) {
  const page = await opened(new Browser(t, new MemoryRelay(), settings));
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

test('a press on a voice room in the list joins it and opens it', async (t) => {
  const { session, view, groups, voice, isIn } = await inTwoGroups(t);
  const [friday, saturday] = groups;
  assert.deepEqual(view.chats.children.map((one) => one.textContent), ['Friday', 'Saturday']);
  view.show(saturday);
  assert.equal(voice(saturday).attributes.get('aria-current'), 'true');
  await voice(friday).press();
  await isIn(friday);
  assert.deepEqual([view.open, voice(friday).attributes.get('aria-current')], [friday, 'true']);
  // Nothing of a message is on the page.
  assert.deepEqual(['textarea', '.messages', '.row'].flatMap((one) => view.home.querySelectorAll(one)), []);
  await view.roomBar.button(TEXTS.leave).press();
  assert.deepEqual([session.state.room.group, view.roomBar.textContent], [null, `${TEXTS.nobodyIn}${TEXTS.join}`]);
  await view.roomBar.button(TEXTS.join).press();
  await isIn(friday);
});

test('with messages a press on a voice room joins it, and the next one opens it', async (t) => {
  const { session, view, groups, voice, isIn } = await inTwoGroups(t, withMessages);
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

test('in a narrow window too one press joins, and Join and Mute are there after a leave', async (t) => {
  const { page, session, view, groups, voice, isIn } = await inTwoGroups(t);
  narrow(t);
  voice(groups[0]).focus();
  await voice(groups[0]).press();
  await isIn(groups[0]);
  assert.deepEqual([view.open, document.activeElement], [groups[0], view.roomBar.button(TEXTS.mute)]);
  await view.roomBar.button(TEXTS.leave).press();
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

test('an empty room says so only once the others of it had time to show', async (t) => {
  const { page } = await together(t);
  const place = () => page.view.roomBar.querySelector('.nobody');
  await page.press('Friday');
  await until('the person is in', () => place(), 5);
  assert.equal(place().textContent, '');
  await until('the page says that nobody is', () => place().textContent.includes(TEXTS.nobodyElse), 5);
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
  await page.press('Friday');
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
  // Alone in a room a person is in it all the same.
  assert.ok(page.view.call.textContent.startsWith(connection('connected')));
});

test('the picker of a microphone starts at the system default and goes back to it', async (t) => {
  const { page } = await together(t);
  const { choices, engine } = page.session;
  engine.microphones = async () => [{ id: 'desk', name: 'Desk' }];
  await page.press('Friday');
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
  const { ann, page, group } = await together(t, withMessages);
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
