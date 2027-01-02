// Draws the page from the session's state and hands on what the person does. It holds no rule of a
// chat or a call: those are in session.js and in what it uses.
import { MAX_VOLUME, NORMAL_VOLUME } from './choices.js';
import { change, fill, make } from './dom.js';
import { icon } from './icons.js';
import { read as readLink } from './links.js';
import { BITRATES } from './microphone-test.js';
import { shortKey } from './names.js';
import { VOICE_BITRATE } from './quality.js';
import { dayStarts, messageParts } from './text.js';
import * as words from './texts.js';

const { TEXTS } = words;
// How many of a chat's messages are drawn at first, and how many more near the oldest of them.
const SHOWN = 60;
// Within this many pixels the end of a chat counts as on the screen, and its beginning as near.
const NEAR_END = 40;
const NEAR_START = 200;
// One person's messages this close together stand under one name.
const TOGETHER = 300;
// How many colours page.css has for pictures, and how long a button says that it copied.
const HUES = 8;
const COPIED = 2000;

const button = (text, press, properties = {}) =>
  make('button', { type: 'button', onclick: press, ...properties }, text);
const text = (tag, value, properties = {}) => make(tag, properties, value);
const buttons = (...all) => make('div', { className: 'buttons' }, ...all);
const iconButton = (name, label, press, properties = {}) => {
  const given = { type: 'button', title: label, 'aria-label': label, onclick: press, ...properties };
  return make('button', { ...given, className: `icon-button ${given.className ?? ''}` }, icon(name));
};
// An account and a group have a picture made here, since the page loads none: the first letter of the
// name on a colour that the id picks.
const hue = (id) => `hue-${parseInt(id.slice(-2), 16) % HUES}`;
const picture = (id, name, className = '') =>
  make(
    'span',
    { className: `picture ${hue(id)} ${className}`, 'aria-hidden': 'true' },
    words.initial(name),
  );
// Someone in a voice room, as the list and the open room draw them. Of a room this browser is not in
// nothing tells more than who is there.
const seenOf = (one) => ({
  key: one.key,
  account: one.account,
  initial: words.initial(one.name),
  name: words.person(one),
});
const markOf = ({ isMuted, isDeafened }) =>
  isDeafened ? 'headphonesOff' : isMuted ? 'microphoneOff' : null;
const nameSpan = () => make('span', { className: 'name' });
const makeLine = ({ account, initial }) =>
  make(
    'li',
    {},
    picture(account, initial),
    nameSpan(),
    make('span', { className: 'detail' }),
    make('span', { className: 'film' }),
    make('span', { className: 'mark' }),
  );

function drawPerson(node, one) {
  const { initial, name, state = '', mark, isSpeaking, isWaiting, hasCamera, isFaceHidden, volume } = one;
  const part = (className) => node.querySelector(`.${className}`);
  node.classList.toggle('is-speaking', Boolean(isSpeaking));
  node.classList.toggle('is-waiting', Boolean(isWaiting));
  node.classList.toggle('has-face', Boolean(hasCamera && !isFaceHidden));
  change(part('picture'), {}, initial);
  change(part('name'), {}, name);
  change(part('detail'), {}, state);
  change(part('mark'), { title: mark ? state : '' });
  fill(part('mark'), [mark && { key: mark, make: () => icon(mark) }]);
  change(part('film'), { title: hasCamera ? TEXTS.hasCameraOn : '' });
  fill(part('film'), [hasCamera && { key: 'camera', make: () => icon('camera') }]);
  // A line in the list has no slider.
  const slider = node.querySelector('input');
  if (!slider) return;
  const isNormal = volume === NORMAL_VOLUME;
  const said = words.percent(volume);
  const label = words.changeVolumeOf(name);
  change(node.querySelector('summary'), { title: label, 'aria-label': label });
  change(part('set'), {}, isNormal ? '' : said);
  change(slider, {
    value: String(volume),
    'aria-label': words.volumeOf(name),
    'aria-valuetext': said,
  });
  change(part('percent'), { disabled: isNormal }, said);
  change(part('their-camera'), { checked: !isFaceHidden });
}

function drawState(node, connection) {
  change(node, {}, words.connection(connection));
  node.classList.toggle('is-connected', connection === 'connected' || connection === 'alone');
}

function drawVoice(node, { name, label, isHere, isJoining, isOpen }) {
  node.classList.toggle('is-here', isHere);
  change(node, {
    title: isHere ? TEXTS.showVoiceRoom : TEXTS.joinVoiceRoom,
    'aria-label': words.voiceRoomOf(name),
    'aria-current': isOpen ? 'true' : null,
  });
  change(node.querySelector('.name'), {}, label);
  change(node.querySelector('.detail'), {}, isJoining ? TEXTS.joining : '');
}

// A narrow window shows the list and what stands beside it in turns, as page.css has it.
const isWide = () => matchMedia('(min-width: 45rem)').matches;

const field = (value, label) =>
  make('input', { type: 'text', readOnly: true, autocomplete: 'off', value, 'aria-label': label });

export class View {
  constructor({ session, root, dialogs }) {
    Object.assign(this, { session, root, dialogs });
    this.screen = null;
    // What stands beside the list: a chat's id, 'settings' or null for nothing.
    this.open = null;
    this.isSecretShown = false;
    this.isSoundOpen = false;
    this.isStarting = false;
    this.shown = SHOWN;
    // What the messages were drawn from last.
    this.drawn = null;
    this.microphones = [];
    this.cameras = [];
    // By the key of a person in the open room, the element that shows their camera.
    this.faces = new Map();
  }

  // Off, the page is about voice alone: a chat shows as its voice room, and no message is drawn.
  get showsMessages() {
    return this.session.settings.showsMessages;
  }

  start() {
    this.cover = make('main', { className: 'cover' });
    const kind = this.showsMessages ? 'home' : 'home is-voice';
    this.home = make('div', { className: kind, hidden: true });
    this.root.append(this.cover, this.home);
    this.makeHome();
    addEventListener('keydown', (event) => this.keyDown(event));
    // Any press lets the browser play what it held back.
    for (const press of ['click', 'keydown']) addEventListener(press, () => this.session.engine.wake());
    addEventListener('focus', () => this.read());
    document.addEventListener('visibilitychange', () => this.read());
  }

  draw(state) {
    const { why, notice, arrival, setup } = state;
    const screen = state.screen === 'chats' && arrival ? 'arrival' : state.screen;
    const isHome = screen === 'chats';
    this.cover.hidden = isHome;
    this.home.hidden = !isHome;
    if (this.screen !== screen) {
      this.screen = screen;
      this.closeDialog();
      this.card.hidePopover();
    }
    if (isHome) this.drawHome(state);
    else {
      const wasInSettings = this.open === 'settings';
      this.open = this.input = this.drawn = null;
      if (wasInSettings) this.session.settingsAre(false);
      this.isSecretShown = false;
      // Hidden is not gone: the key and the chats would still stand in the page's elements.
      const { content, notices, invitations, chats, call, me, card } = this;
      for (const part of [content, notices, invitations, chats, call, me, card]) fill(part, []);
      this.faces.clear();
      const cover = { key: screen, value: { why, notice }, make: () => this.makeCover(state) };
      if (screen === 'arrival') {
        cover.key = `arrival ${arrival.step}`;
        cover.value = { arrival, setup };
        cover.make = () => this.makeArrival(state);
      }
      fill(this.cover, [cover]);
    }
    this.drawError(state);
  }

  // What fills the page while no account's chats are shown

  makeCover({ screen, why, notice }) {
    const { session } = this;
    const box = (heading, ...content) =>
      make('section', { className: 'box' }, text('h1', heading), ...content);
    switch (screen) {
      case 'opening':
        return text('p', TEXTS.opening, { className: 'quiet', role: 'status' });
      case 'elsewhere':
        return box(
          TEXTS.elsewhereTitle,
          why === 'link' && text('p', TEXTS.elsewhereLink),
          text('p', TEXTS.elsewhere),
        );
      case 'broken':
        return box(
          why === 'failed' ? TEXTS.failedTitle : TEXTS.brokenTitle,
          text('p', TEXTS[why]),
          why === 'damaged'
            ? button(TEXTS.startOver, () => this.askToStartOver(), { className: 'danger' })
            : button(TEXTS.reload, () => location.reload()),
        );
      case 'signingOut':
        return box(TEXTS.signingOut, text('p', TEXTS.signingOutBody, { role: 'status' }));
      case 'unfinished':
        return box(
          TEXTS.unfinishedTitle,
          text('p', TEXTS.unfinished),
          buttons(
            button(TEXTS.signOut, () => session.finishSigningOut(), { className: 'danger' }),
            button(TEXTS.staySignedIn, () => session.staySignedIn(), { className: 'second' }),
          ),
        );
      case 'notice':
        return box(
          TEXTS.signedOut,
          ...words.leftBehind(notice).map((one) => text('p', one)),
          button(TEXTS.ok, () => session.goOn()),
        );
      default:
        return box('Kannu', text('p', TEXTS.welcome), this.makeWelcome());
    }
  }

  // What stands in the way of an invite link: a wait until someone lets the person in, or a link that
  // leads nowhere.
  makeArrival({ arrival: { step, isLong }, setup }) {
    const { session } = this;
    const box = (heading, ...content) =>
      make('section', { className: 'box arrival' }, text('h1', heading), ...content);
    const leave = (label, properties = {}) => button(label, () => session.closeArrival(), properties);
    if (step !== 'asking')
      return box(
        TEXTS.arrivalTitle,
        text('p', step === 'expired' ? TEXTS.arrivalExpired : TEXTS.arrivalUnreadable),
        leave(TEXTS.ok),
      );
    const mayPublish = setup === 'asking';
    const waiting = isLong ? TEXTS.arrivalLong : TEXTS.arrivalAsking;
    const said = setup === 'done' ? waiting : TEXTS.arrivalSettingUp;
    return box(
      TEXTS.arrivalTitle,
      text('p', mayPublish ? TEXTS.askToPublish : said, { role: 'status' }),
      buttons(
        mayPublish && button(TEXTS.publishList, () => session.publish(true)),
        leave(TEXTS.notNow, { className: 'second' }),
      ),
    );
  }

  makeWelcome() {
    const { session } = this;
    const place = make('div', { className: 'choices' });
    const choose = () =>
      place.replaceChildren(
        button(TEXTS.createAccount, async ({ currentTarget: pressed }) => {
          pressed.disabled = true;
          await session.createKey();
          pressed.disabled = false;
        }),
        button(TEXTS.useRecoveryKey, type, { className: 'second' }),
      );
    const signIn = async (typed) => {
      if (!(await session.useKey(typed))) return TEXTS.notAKey;
      session.askToKeep();
      return null;
    };
    const type = () => {
      place.replaceChildren(this.makeKeyForm(TEXTS.recoveryKeyField, TEXTS.signIn, signIn, choose));
      place.querySelector('input').focus();
    };
    choose();
    return place;
  }

  // A field for a secret key. `take` gets what was typed and gives what is wrong with it, or null.
  makeKeyForm(label, action, take, back) {
    const input = make('input', {
      type: 'password',
      autocomplete: 'off',
      spellcheck: false,
      placeholder: label,
      'aria-label': label,
    });
    const wrong = make('p', { className: 'wrong', role: 'alert', hidden: true });
    const submit = make('button', { type: 'submit' }, action);
    const onsubmit = async (event) => {
      event.preventDefault();
      submit.disabled = true;
      const problem = await take(input.value);
      submit.disabled = false;
      change(wrong, { hidden: !problem }, problem ?? '');
      if (!problem) input.value = '';
    };
    const goBack = button(TEXTS.back, back, { className: 'second' });
    return make('form', { className: 'key-form', onsubmit }, input, wrong, buttons(submit, goBack));
  }

  // The list, with what stands above and below it

  makeHome() {
    this.notices = make('div', { className: 'notices' });
    this.invitations = make('div', { className: 'invitations' });
    this.chats = make('ul', { className: 'chats' });
    this.list = make(
      'nav',
      { className: 'list', 'aria-label': TEXTS.chats },
      make(
        'header',
        {},
        text('h1', TEXTS.chats),
        iconButton('plus', TEXTS.newRoom, () => this.newRoom(), { className: 'new-group' }),
      ),
      make('div', { className: 'scrolled' }, this.invitations, this.chats),
    );
    this.call = make('div', { className: 'call' });
    this.me = make('section', { className: 'me', 'aria-label': TEXTS.account });
    this.card = make('div', {
      className: 'card',
      popover: 'auto',
      role: 'dialog',
      'aria-label': TEXTS.account,
    });
    this.foot = make(
      'div',
      { className: 'foot' },
      make('div', { className: 'foot-box' }, this.call, this.me),
      this.card,
    );
    this.content = make('main', { className: 'content' });
    this.home.append(this.notices, this.list, this.foot, this.content);
  }

  focusOn(name) {
    [...this.home.querySelectorAll('[data-focus]')]
      .find((one) => one.dataset.focus === name)
      ?.focus();
  }

  // Opens a chat, the settings or nothing beside the list.
  show(open) {
    const before = this.open;
    this.session.chats?.flush().catch((error) => this.session.log(`a draft: ${error.message}`));
    this.open = open;
    this.shown = SHOWN;
    this.isSecretShown = false;
    this.drawn = null;
    this.session.settingsAre(open === 'settings');
    this.draw(this.session.state);
    if (open === null) this.focusOn(before);
    else if (open === 'settings') this.content.querySelector('.back').focus();
    // On a phone a field with the focus would bring its keyboard up over the messages.
    else if (isWide()) this.input?.focus();
  }

  drawHome(whole) {
    // Of a chat this person is not in any more only its messages are left.
    const chats = this.showsMessages ? whole.chats : whole.chats.filter(({ isIn }) => isIn);
    const state = { ...whole, chats };
    const chat = chats.find((one) => one.id === this.open);
    if (this.open !== 'settings' && !chat) this.open = null;
    const { classList } = this.home;
    classList.toggle('is-open', this.open !== null);
    classList.toggle('is-empty', !state.chats.length || this.isStarting);
    classList.toggle('has-call', state.room.group !== null);
    classList.toggle('is-in-room', chat !== undefined && chat.id === state.room.group);
    this.drawNotices(state);
    this.drawInvitations(state);
    this.drawChats(state);
    this.drawCall(state);
    this.drawMe(state);
    if (!chat) this.input = null;
    fill(this.content, [this.paneOf(chat, state)]);
    if (chat) this.drawChat(chat, state);
    if (this.open === 'settings') this.drawSettings(state);
  }

  paneOf(chat, { account, chats }) {
    if (chat) return { key: chat.id, make: () => this.makeChat(chat) };
    if (this.open === 'settings') return { key: 'settings', make: () => this.makeSettings() };
    if (chats.length && !this.isStarting)
      return { key: 'none', make: () => text('p', TEXTS.pickAChat, { className: 'quiet' }) };
    return { key: 'start', value: account.isMade, make: () => this.makeStart(account) };
  }

  // What someone without a chat sees in the place of one.
  makeStart({ isMade }) {
    return make(
      'section',
      { className: 'start' },
      text('h1', TEXTS.startTitle),
      text('p', TEXTS.startHint),
      button(TEXTS.newRoom, () => this.newRoom(), { className: 'start-group' }),
      !isMade && text('p', TEXTS.secondDevice, { className: 'detail' }),
    );
  }

  // One press makes a voice room, opens it and joins it.
  async newRoom() {
    if (this.isMaking) return;
    this.isMaking = true;
    // The start stays until the first room opens in its place.
    this.isStarting = this.content.querySelector('.start') !== null;
    const { group } = await this.session.createRoom();
    this.isMaking = this.isStarting = false;
    if (group) await this.enter(group);
    else this.session.fail(new Error('no voice room was made'), 'room');
  }

  enter(group) {
    this.show(group);
    return this.session.state.room.group === group ? null : this.join(group);
  }

  makeKannuId(npub) {
    return make(
      'div',
      { className: 'copied' },
      field(npub, TEXTS.kannuId),
      this.makeCopy(TEXTS.copyKannuId, npub),
    );
  }

  // A button that copies and then says so for a while.
  makeCopy(label, value, properties = {}, ...before) {
    const said = make('span', { 'aria-live': 'polite' }, label);
    const press = async () => {
      try {
        await navigator.clipboard.writeText(value);
        change(said, {}, TEXTS.copied);
        setTimeout(() => change(said, {}, label), COPIED);
      } catch (error) {
        this.session.fail(error);
      }
    };
    return make('button', { type: 'button', onclick: press, ...properties }, ...before, said);
  }

  // One line over the whole page at a time, the most pressing one.
  drawNotices(state) {
    fill(this.notices, [this.noticeOf(state)]);
  }

  noticeOf({ isConnected, setup }) {
    const { session } = this;
    const note = (key, said, press, action) => ({
      key,
      make: () =>
        make(
          'div',
          { className: `note ${key}`, role: 'status' },
          text('p', said),
          press && button(action, press),
        ),
    });
    if (!isConnected) return note('connection', TEXTS.noConnection);
    if (setup === 'asking')
      return note('asking', TEXTS.askToPublish, () => session.publish(true), TEXTS.publishList);
    if (setup === 'publishing') return note('publishing', TEXTS.publishing);
    return null;
  }

  drawInvitations({ invitations }) {
    fill(this.invitations, [
      invitations.length > 0 && { key: 'title', make: () => text('h2', TEXTS.invitations) },
      ...invitations.map((one) => ({
        key: one.id,
        value: one,
        make: () => this.makeInvitation(one),
      })),
    ]);
  }

  makeInvitation({ id, name, from }) {
    const { session } = this;
    const answers = [];
    const answer = (words, act, properties) => {
      const press = async () => {
        for (const one of answers) one.disabled = true;
        await act().catch((error) => session.fail(error, 'accept'));
        for (const one of answers) one.disabled = false;
      };
      answers.push(button(words, press, properties));
    };
    answer(TEXTS.accept, async () => {
      const { open } = this;
      const group = await session.accept(id);
      // Who opened something else meanwhile is left there, perhaps in the middle of a text.
      if (group && this.open === open) this.show(group);
    });
    answer(TEXTS.decline, () => session.decline(id), { className: 'second' });
    return make(
      'div',
      { className: 'invitation' },
      picture(id, words.title({ name }), 'group'),
      make(
        'div',
        {},
        text('p', words.title({ name }), { className: 'name' }),
        text('p', words.invitedBy(from), { className: 'detail' }),
      ),
      buttons(...answers),
    );
  }

  drawChats({ chats, room }) {
    const now = new Date();
    const rowOf = (chat) => {
      const value = {
        name: words.title(chat),
        preview: words.preview(chat),
        time: chat.last ? words.when(chat.last.sentAt, now) : '',
        unread: chat.unread,
        isOpen: this.open === chat.id,
      };
      const isHere = room.group === chat.id;
      const voice = chat.isIn && {
        name: value.name,
        label: this.showsMessages ? TEXTS.voiceRoom : value.name,
        isHere,
        isJoining: this.joining === chat.id,
        isOpen: !this.showsMessages && value.isOpen,
      };
      const people = isHere ? this.peopleOf(room) : (room.seen[chat.id] ?? []).map(seenOf);
      const update = (node) =>
        fill(node, [
          this.showsMessages && { key: 'row', value, make: () => this.makeRow(chat.id, value) },
          voice && {
            key: 'voice',
            value: voice,
            make: () => this.makeVoice(chat.id),
            update: drawVoice,
          },
          chat.isAdmin && { key: 'bin', value: value.name, make: () => this.makeBin(chat.id, value.name) },
          people.length && {
            key: 'people',
            value: people,
            make: () => make('ul', { className: 'inside', 'aria-label': TEXTS.inVoiceRoom }),
            update: (list) => fill(list, people.map((one) => this.rowOf(one, makeLine))),
          },
        ]);
      return { key: chat.id, value: [value, voice, people, chat.isAdmin], make: () => make('li'), update };
    };
    const none = () => make('li', { className: 'none' }, TEXTS.noChats);
    fill(this.chats, chats.length ? chats.map(rowOf) : [{ key: 'none', make: none }]);
  }

  makeRow(id, { name, preview, time, unread, isOpen }) {
    const properties = {
      type: 'button',
      className: 'row',
      onclick: () => this.show(id),
      'data-focus': id,
      'aria-current': isOpen ? 'true' : null,
      'aria-label': unread ? words.unread(name, unread) : null,
    };
    return make(
      'button',
      properties,
      picture(id, name, 'group'),
      text('span', name, { className: 'name' }),
      text('span', time, { className: 'time' }),
      text('span', preview, { className: 'preview' }),
      unread > 0 && text('span', String(unread), { className: 'count' }),
    );
  }

  makeVoice(group) {
    return make(
      'button',
      {
        type: 'button',
        className: 'voice',
        onclick: () => this.pressVoice(group),
        'data-focus': `voice ${group}`,
      },
      icon('volume'),
      nameSpan(),
      make('span', { className: 'detail' }),
    );
  }

  makeBin(group, name) {
    return iconButton('bin', words.deleteRoomOf(name), () => this.askToDelete(group), {
      className: 'bin',
      'data-focus': `bin ${group}`,
    });
  }

  // As on a voice channel of Discord: the first press joins and leaves what is open as it is, and the
  // next one opens the room.
  pressVoice(group) {
    return this.session.state.room.group === group ? this.show(group) : this.join(group);
  }

  // The voice room this browser is in, under the list whatever stands beside it. In a narrow window
  // it is under whatever is shown, but for the room's own chat, which has the same buttons.
  drawCall({ room, chats }) {
    const chat = chats.find((one) => one.id === room.group);
    fill(this.call, [
      chat && {
        key: chat.id,
        value: [words.title(chat), room.connection, room.camera],
        make: () => this.makeCall(chat.id),
        update: (node, [name, connection, camera]) => {
          change(node.querySelector('.call-name'), {}, name);
          drawState(node.querySelector('.call-state'), connection);
          fill(node.querySelector('.call-camera'), [this.cameraButton(camera, 'own-camera')]);
        },
      },
    ]);
  }

  // The buttons for the microphone and the sound, which the corner and the open room have.
  toggles({ isMuted, isDeafened }, [mute, deafen]) {
    const { choices } = this.session;
    const isClosed = isMuted || isDeafened;
    const toggle = (key, [shown, label, hint, keys], isOff, press) => ({
      key,
      value: isOff,
      make: () =>
        iconButton(shown, label, press, {
          className: isOff ? 'is-closed' : '',
          title: words.withKeys(hint, keys),
          'data-focus': key,
        }),
    });
    return [
      toggle(
        mute,
        isClosed
          ? ['microphoneOff', TEXTS.unmute, TEXTS.unmute, 'Ctrl+Shift+M']
          : ['microphone', TEXTS.mute, TEXTS.mute, 'Ctrl+Shift+M'],
        isClosed,
        () => choices.switchMute(),
      ),
      toggle(
        deafen,
        isDeafened
          ? ['headphonesOff', TEXTS.undeafen, TEXTS.undeafenHint, 'Ctrl+Shift+D']
          : ['headphones', TEXTS.deafen, TEXTS.deafenHint, 'Ctrl+Shift+D'],
        isDeafened,
        () => choices.switchDeafen(),
      ),
    ];
  }

  cameraButton(camera, key) {
    const isOff = camera !== 'on';
    const [shown, label] = isOff ? ['cameraOff', TEXTS.cameraOn] : ['camera', TEXTS.cameraOff];
    const className = isOff ? '' : 'is-on';
    return {
      key,
      value: isOff,
      make: () => iconButton(shown, label, () => this.pressCamera(), { className, 'data-focus': key }),
    };
  }

  async pressCamera() {
    const { session } = this;
    if (session.state.room.camera !== 'off') return session.closeCamera();
    await session.openCamera();
    return this.findDevices();
  }

  // The person in the corner: their picture, which opens a card on the account, and beside it the
  // microphone, the sound and the settings.
  drawMe({ account, choices, room, isConnected }) {
    const { isMuted, isDeafened } = choices;
    const { id, name } = account;
    this.me.classList.toggle('is-speaking', room.isSpeaking && !isMuted && !isDeafened);
    fill(this.me, [
      {
        key: 'account',
        value: [id, name, isConnected],
        make: () => this.makeWho(account, isConnected),
      },
      ...this.toggles(choices, ['own-mute', 'own-deafen']),
      {
        key: 'settings',
        make: () =>
          iconButton('settings', TEXTS.settings, () => this.show('settings'), {
            'data-focus': 'settings',
          }),
      },
    ]);
    fill(this.card, [{ key: 'card', value: account, make: () => this.makeCard(account) }]);
  }

  makeWho({ id, name }, isConnected) {
    return make(
      'button',
      {
        type: 'button',
        className: 'who',
        title: TEXTS.account,
        popoverTargetElement: this.card,
        'data-focus': 'account',
      },
      make('span', { className: `seen ${isConnected ? 'is-online' : ''}` }, picture(id, name)),
      text('span', name, { className: 'name' }),
      text('span', isConnected ? TEXTS.online : TEXTS.offline, { className: 'detail' }),
    );
  }

  makeCard({ id, npub, name }) {
    const rename = () => {
      this.card.hidePopover();
      this.show('settings');
      this.content.querySelector('.name-form').querySelector('input').focus();
    };
    const leave = () => {
      this.card.hidePopover();
      this.askForOtherAccount();
    };
    return make(
      'div',
      {},
      make('div', { className: `banner ${hue(id)}` }),
      picture(id, name, 'large'),
      text('p', name, { className: 'name' }),
      text('p', shortKey(id), { className: 'detail' }),
      make(
        'div',
        { className: 'menu' },
        make('button', { type: 'button', onclick: rename }, icon('edit'), TEXTS.changeName),
        this.makeCopy(TEXTS.copyKannuId, npub, {}, icon('copy')),
        make('button', { type: 'button', onclick: leave }, icon('switch'), TEXTS.switchAccount),
      ),
    );
  }

  makeCall(group) {
    return make(
      'section',
      { className: 'call-box', 'aria-label': TEXTS.voiceRoom },
      make('p', { className: 'call-state', role: 'status' }),
      button('', () => this.show(group), { className: 'plain call-name', title: TEXTS.showVoiceRoom }),
      make('span', { className: 'call-camera' }),
      iconButton('hangUp', TEXTS.leave, () => {
        this.session.room.leave();
        // This button goes with the room, and its focus stays in the corner.
        this.me.querySelector('button').focus();
      }),
    );
  }

  // One chat, its voice room above the messages when those are shown

  makeChat({ id }) {
    const { chats } = this.session;
    this.heading = make('h1');
    this.inviteButton = make(
      'button',
      { type: 'button', className: 'second invite', onclick: () => this.askToInvite(id) },
      icon('invite'),
      TEXTS.invite,
    );
    this.renameButton = iconButton('edit', TEXTS.rename, () => this.askToRename(id), { className: 'rename' });
    this.deleteButton = iconButton('bin', TEXTS.deleteRoom, () => this.askToDelete(id), { className: 'delete' });
    this.roomBar = make('section', { className: 'room', 'aria-label': TEXTS.voiceRoom });
    this.faces.clear();
    const head = make(
      'header',
      {},
      button(TEXTS.back, () => this.show(null), { className: 'second back' }),
      this.heading,
      this.renameButton,
      this.deleteButton,
      this.inviteButton,
    );
    if (!this.showsMessages) {
      this.input = null;
      return make('div', { className: 'chat' }, head, this.roomBar);
    }
    this.messages = make('ol', {
      className: 'messages',
      tabIndex: 0,
      'aria-label': TEXTS.messages,
      onscroll: () => this.scrolled(),
    });
    // A browser writes the fields of a page to its disk as they are, to fill them again, unless this
    // is off.
    this.input = make('textarea', {
      autocomplete: 'off',
      rows: 1,
      'aria-label': TEXTS.message,
      value: chats.draft(id),
      oninput: () => {
        chats.setDraft(id, this.input.value);
        this.fitInput();
      },
      onkeydown: (event) => {
        if (event.key !== 'Enter' || event.shiftKey || event.isComposing) return;
        event.preventDefault();
        this.send(id);
      },
    });
    this.sendButton = button(TEXTS.send, () => this.send(id));
    this.fitInput();
    this.isAtEnd = true;
    return make(
      'div',
      { className: 'chat' },
      head,
      this.roomBar,
      this.messages,
      make('div', { className: 'composer' }, this.input, this.sendButton),
    );
  }

  drawChat(chat, { chats, room, choices }) {
    change(this.heading, {}, words.title(chat));
    change(this.inviteButton, { hidden: !chat.isAdmin });
    change(this.renameButton, { hidden: !chat.isAdmin });
    change(this.deleteButton, { hidden: !chat.isAdmin });
    this.drawRoom(chat, room, choices);
    if (!this.showsMessages) return;
    change(this.input, {
      disabled: !chat.isIn,
      placeholder: chat.isIn ? TEXTS.message : TEXTS.notIn,
    });
    this.sendButton.disabled = !chat.isIn;
    if (this.drawn?.chats === chats && this.drawn.shown === this.shown) return;
    this.drawn = { chats, shown: this.shown };
    this.drawMessages(chat.id);
  }

  drawMessages(group) {
    const all = this.session.messages(group);
    const messages = all.slice(-this.shown);
    this.hasOlder = all.length > messages.length;
    const starts = dayStarts(messages);
    const now = new Date();
    const rows = messages.flatMap((message, at) => {
      const before = messages[at - 1];
      const isNext =
        !starts[at] &&
        before?.sender === message.sender &&
        message.sentAt - before.sentAt < TOGETHER;
      const day = starts[at] ? words.day(message.sentAt, now) : null;
      return [
        day && {
          key: `day ${message.id}`,
          value: day,
          make: () => make('li', { className: 'day' }, day),
        },
        {
          key: message.id,
          value: [message, isNext],
          make: () => this.makeMessage(group, message, isNext),
        },
      ];
    });
    const none = () => make('li', { className: 'quiet' }, TEXTS.noMessages);
    const list = this.messages;
    // What stands at the top stays where it is, also when older messages come above it.
    const top = [...list.children].find((one) => one.offsetTop + one.offsetHeight > list.scrollTop);
    const offset = top ? top.offsetTop - list.scrollTop : 0;
    fill(list, messages.length ? rows : [{ key: 'none', make: none }]);
    if (this.isAtEnd) list.scrollTop = list.scrollHeight;
    else if (top?.isConnected) list.scrollTop = top.offsetTop - offset;
    this.read();
  }

  makeMessage(group, { id, sender, name, text: written, isOwn, isDeleted, delivery, sentAt }, isNext) {
    const parts = () =>
      messageParts(written).map((part) =>
        part.address ? make('a', { link: part.address }, part.text) : part.text,
      );
    const by = () =>
      make(
        'p',
        { className: 'by' },
        text('span', isOwn ? TEXTS.you : name, { className: 'name' }),
        text('span', words.clock(sentAt), { className: 'time' }),
      );
    return make(
      'li',
      { className: 'message' },
      !isNext && picture(sender, name),
      !isNext && by(),
      isDeleted
        ? text('p', TEXTS.deleted, { className: 'text gone' })
        : make('p', { className: 'text' }, ...parts()),
      delivery === 'sending' && text('p', TEXTS.sending, { className: 'delivery' }),
      delivery === 'failed' && this.makeNotSent(group, id, written),
    );
  }

  makeNotSent(group, id, written) {
    const { session } = this;
    const act = (words, run) =>
      button(words, () => run().catch((error) => session.fail(error)), { className: 'plain' });
    // One that fails again says so in the chat.
    const again = () => session.chats.sendAgain(group, id).catch((error) => session.log(error.message));
    return make(
      'p',
      { className: 'delivery failed' },
      text('span', TEXTS.notSent),
      act(TEXTS.sendAgain, again),
      act(TEXTS.copy, () => navigator.clipboard.writeText(written)),
      act(TEXTS.remove, () => session.chats.discard(group, id)),
    );
  }

  async send(group) {
    const { input, session } = this;
    const written = input.value;
    if (!written.trim()) return;
    input.value = '';
    this.isAtEnd = true;
    session.chats.setDraft(group, '');
    this.fitInput();
    if (await session.send(group, written)) return;
    // In front of what was written since.
    const back = [written, session.chats.draft(group)].filter(Boolean).join('\n');
    session.chats.setDraft(group, back);
    if (this.input === input) input.value = back;
  }

  // The page's policy allows an element no style of its own, so the field's height goes by rows.
  fitInput() {
    this.input.rows = Math.min(6, this.input.value.split('\n').length);
  }

  scrolled() {
    const { messages: list } = this;
    this.isAtEnd = list.scrollHeight - list.scrollTop - list.clientHeight < NEAR_END;
    if (list.scrollTop < NEAR_START && this.hasOlder) {
      this.shown += SHOWN;
      this.draw(this.session.state);
    }
    this.read();
  }

  // The open chat is read while its end is on the screen and the page is in front.
  read() {
    const { session, open } = this;
    const isInFront = document.visibilityState === 'visible' && document.hasFocus();
    if (!this.input || !this.isAtEnd || !isInFront) return;
    if (session.state.chats.find((one) => one.id === open)?.unread)
      session.chats.markRead(open).catch((error) => session.log(`not read: ${error.message}`));
  }

  // The voice room of the open chat

  drawRoom(chat, room, choices) {
    const isAway = room.group !== chat.id;
    this.roomBar.classList.toggle('is-away', isAway);
    if (isAway) {
      this.faces.clear();
      const { isMuted, isDeafened } = choices;
      const isJoining = this.joining === chat.id;
      const value = [room.seen[chat.id] ?? [], isJoining, chat.isIn, { isMuted, isDeafened }];
      fill(this.roomBar, [{ key: 'away', value, make: () => this.makeAway(chat, ...value) }]);
      return;
    }
    const people = this.peopleOf(room);
    const tiles = () => [
      ...people.map((one) => this.rowOf(one, () => this.makeTile(one))),
      people.length === 1 && {
        key: 'nobody',
        value: [chat.isAdmin, room.isLooking],
        make: () =>
          make(
            'li',
            { className: 'nobody' },
            !room.isLooking && text('p', TEXTS.nobodyElse),
            !room.isLooking && chat.isAdmin && button(TEXTS.inviteFriends, () => this.askToInvite(chat.id)),
          ),
      },
    ];
    const isOn = room.camera === 'on';
    const unseen = isOn ? room.participants.filter((one) => one.showsCameras === false).map(words.person) : [];
    fill(this.roomBar, [
      {
        key: 'state',
        value: room.connection,
        make: () => make('p', { className: 'call-state', role: 'status' }),
        update: drawState,
      },
      {
        key: 'tiles',
        value: [people, chat.isAdmin, room.isLooking],
        make: () => make('ul', { className: 'tiles' }),
        update: (node) => fill(node, tiles()),
      },
      {
        key: 'controls',
        value: [room.isMuted, room.isDeafened, room.camera, this.isSoundOpen],
        make: () => make('div', { className: 'controls' }),
        update: (node) => fill(node, this.controls(room)),
      },
      room.isSoundHeld && {
        key: 'held',
        make: () => button(TEXTS.turnOnSound, () => this.session.engine.wake(), { className: 'held' }),
      },
      unseen.length > 0 && {
        key: 'unseen',
        value: unseen,
        make: () => text('p', words.withoutCameras(unseen), { className: 'unseen', role: 'status' }),
      },
      this.isSoundOpen && {
        key: 'sound',
        value: [choices, this.microphones, this.cameras],
        make: () => this.makeSound(),
        update: (node) => this.drawSound(node, choices),
      },
    ]);
    this.showFaces(people);
  }

  // A stream is no value that a row could be compared by, so each look sets the ones that changed.
  showFaces(people) {
    for (const [key, video] of this.faces) {
      const one = people.find((person) => person.key === key);
      if (!one) this.faces.delete(key);
      const isShown = one?.hasCamera && !one.isFaceHidden;
      const face = isShown ? this.session.room.faceOf(key === 'you' ? null : key) : null;
      change(video, { srcObject: face, hidden: !face });
    }
  }

  // Join gives its focus to Mute, the first of these, and Leave gives it back to Join, or in a wide
  // window to the room's row in the list.
  controls(room) {
    const leave = () => {
      this.session.room.leave();
      if (isWide()) this.focusOn(`voice ${room.group}`);
    };
    const switchSound = () => {
      this.isSoundOpen = !this.isSoundOpen;
      this.draw(this.session.state);
    };
    const [mute, deafen] = this.toggles(room, ['room', 'deafen']);
    return [
      mute,
      this.cameraButton(room.camera, 'camera'),
      deafen,
      {
        key: 'sound',
        value: this.isSoundOpen,
        make: () =>
          iconButton('sliders', TEXTS.sound, switchSound, {
            'aria-expanded': this.isSoundOpen,
            'data-focus': 'sound',
          }),
      },
      {
        key: 'leave',
        make: () =>
          iconButton('hangUp', TEXTS.leave, leave, {
            className: 'leave',
            'data-focus': 'room',
          }),
      },
    ];
  }

  // The way into the open room. Beside messages it is for a narrow window alone, where the list is out
  // of sight.
  makeAway({ id }, seen, isJoining, isIn, closed) {
    const [mute] = this.toggles(closed, ['away-mute', 'away-deafen']);
    return make(
      'div',
      { className: 'room-head' },
      text('p', seen.length ? words.peopleInRoom(seen) : TEXTS.nobodyIn),
      buttons(
        mute.make(),
        // A disabled button would lose the focus.
        button(isJoining ? TEXTS.joining : TEXTS.join, () => isJoining || this.join(id), {
          className: 'join',
          disabled: !isIn,
          'aria-disabled': isJoining ? 'true' : null,
          'data-focus': 'room',
        }),
      ),
    );
  }

  // Someone who is in another voice room is asked first, unless they want no question.
  join(group) {
    const { room, choices, chats } = this.session.state;
    if (this.joining === group) return null;
    if (room.group === null || !choices.asksBeforeSwitch) return this.enterRoom(group);
    const titleOf = (id) => words.title(chats.find((one) => one.id === id) ?? {});
    return this.askToSwitch(group, titleOf(room.group), titleOf(group));
  }

  async enterRoom(group) {
    this.joining = group;
    this.isSoundOpen = false;
    // Messages that are open stay, as in Discord. Without them there is nothing to stay with.
    if (this.open === null || !this.showsMessages) this.show(group);
    else this.draw(this.session.state);
    // The row that was pressed is out of sight there.
    if (!isWide()) this.focusOn('room');
    await this.session.join(group);
    if (this.joining === group) this.joining = null;
    await this.findDevices();
  }

  async findDevices() {
    const { session } = this;
    [this.microphones, this.cameras] = await Promise.all([session.microphones(), session.cameras()]);
    this.draw(session.state);
  }

  // Who is in the room this browser is in, this person first.
  peopleOf({ participants, camera, isSpeaking, isMuted, isDeafened }) {
    const { account, choices } = this.session.state;
    const { id, name } = account;
    const isHeard = isSpeaking && !isMuted && !isDeafened;
    return [
      {
        key: 'you',
        account: id,
        initial: words.initial(name),
        name: TEXTS.you,
        state: isHeard ? TEXTS.speaking : isDeafened ? TEXTS.deafened : isMuted ? TEXTS.muted : '',
        mark: markOf({ isMuted, isDeafened }),
        isSpeaking: isHeard,
        hasCamera: camera === 'on',
      },
      ...participants.map((one) => {
        const isWaiting = one.link !== 'connected';
        return {
          ...seenOf(one),
          state: one.isSpeaking ? TEXTS.speaking : words.link(one),
          mark: isWaiting ? null : markOf(one),
          isSpeaking: one.isSpeaking,
          isWaiting,
          hasCamera: one.face !== null,
          isFaceHidden: choices.hiddenFaces.includes(one.account),
          volume: one.volume,
        };
      }),
    ];
  }

  rowOf(one, build) {
    return { key: one.key, value: one, make: () => build(one), update: drawPerson };
  }

  makeTile(one) {
    const { key, account, volume } = one;
    const face = make('video', {
      className: key === 'you' ? 'face own' : 'face',
      autoplay: true,
      muted: true,
      playsInline: true,
      hidden: true,
      // Until its first picture the round one shows through.
      onloadeddata: () => face.classList.toggle('has-picture', true),
      onemptied: () => face.classList.toggle('has-picture', false),
    });
    this.faces.set(key, face);
    const marks = ['mark', 'film'].map((className) => make('span', { className }));
    return make(
      'li',
      {},
      picture(account, one.initial),
      face,
      make('span', { className: 'tag' }, ...marks, nameSpan()),
      make('span', { className: 'detail' }),
      volume !== undefined && this.makeVolume(account),
    );
  }

  makeVolume(account) {
    const set = (value) => this.session.choices.setVolume(account, value);
    return make(
      'details',
      { className: 'volume' },
      make('summary', {}, icon('volume'), make('span', { className: 'set' })),
      make(
        'div',
        {},
        make('input', {
          type: 'range',
          min: '0',
          max: String(MAX_VOLUME),
          step: '5',
          title: TEXTS.onlyYou,
          oninput: ({ target }) => set(Number(target.value)),
        }),
        button('', () => set(NORMAL_VOLUME), {
          className: 'plain percent',
          title: TEXTS.backToNormal,
        }),
        make(
          'label',
          { className: 'tick', title: TEXTS.onlyYou },
          make('input', {
            type: 'checkbox',
            className: 'their-camera',
            onchange: ({ target }) => this.session.choices.setFaceHidden(account, !target.checked),
          }),
          TEXTS.showTheirCamera,
        ),
      ),
    );
  }

  // The picker of a microphone or a camera: `kind` is the name of the choice too.
  makePicker(kind) {
    const pick = make('select', {
      className: kind,
      onchange: ({ target }) => this.session.choices.change({ [kind]: target.value || null }),
    });
    return make('label', { className: 'picker' }, TEXTS[kind], pick);
  }

  drawPicker(node, kind, choices) {
    const pick = node.querySelector(`.${kind}`);
    const found = kind === 'camera' ? this.cameras : this.microphones;
    const all = [{ id: '', name: TEXTS.systemDefault }, ...found];
    fill(
      pick,
      all.map(({ id, name, isMissing }) => {
        const shown = isMissing ? TEXTS.notConnected : name;
        return { key: id, value: shown, make: () => make('option', { value: id }, shown) };
      }),
    );
    pick.value = choices[kind] ?? '';
  }

  makeSound() {
    const { choices } = this.session;
    const tick = (name, label) =>
      make(
        'label',
        { className: 'tick' },
        make('input', {
          type: 'checkbox',
          className: name,
          onchange: ({ target }) => choices.change({ [name]: target.checked }),
        }),
        label,
      );
    return make(
      'div',
      { className: 'sound', role: 'group', 'aria-label': TEXTS.sound },
      this.makePicker('microphone'),
      this.makePicker('camera'),
      tick('suppressesNoise', TEXTS.noiseSuppression),
      tick('hasChimes', TEXTS.chimes),
    );
  }

  drawSound(node, choices) {
    for (const name of ['suppressesNoise', 'hasChimes'])
      node.querySelector(`.${name}`).checked = choices[name];
    for (const kind of ['microphone', 'camera']) this.drawPicker(node, kind, choices);
  }

  keyDown(event) {
    const { ctrlKey, shiftKey, altKey, metaKey, code } = event;
    if (this.screen !== 'chats' || !ctrlKey || !shiftKey || altKey || metaKey) return;
    if (code !== 'KeyM' && code !== 'KeyD') return;
    event.preventDefault();
    if (event.repeat) return;
    if (code === 'KeyM') this.session.choices.switchMute();
    else this.session.choices.switchDeafen();
  }

  // The settings, and signing out

  makeSettings() {
    return make(
      'div',
      { className: 'settings' },
      make(
        'header',
        {},
        button(TEXTS.back, () => this.show(null), { className: 'second back' }),
        text('h1', TEXTS.settings),
      ),
      make('div', { className: 'scrolled' }),
    );
  }

  drawSettings({ account, choices, room, microphoneTest, isKept, isKeepRefused }) {
    const { session, isSecretShown } = this;
    const isInCall = room.participants.some((one) => one.link === 'connected');
    const { id, npub, name, isNamed } = account;
    const hint = (said) => text('p', said, { className: 'detail' });
    const part = (key, value, heading, content) => ({
      key,
      value,
      make: () => make('section', { className: 'part' }, text('h2', heading), ...content()),
    });
    fill(this.content.querySelector('.scrolled'), [
      {
        key: 'person',
        value: [name, isNamed],
        make: () => this.makeProfile(id, name),
        update: (node) => this.drawProfile(node, account),
      },
      part('call-quality', [room.group, isInCall, room.figures], TEXTS.callQuality, () =>
        this.makeCallQuality(room, isInCall, hint),
      ),
      {
        key: 'microphone-test',
        value: microphoneTest,
        make: () => this.makeMicrophoneTest(hint),
        update: (node) => this.drawMicrophoneTest(node, microphoneTest),
      },
      part('kannu-id', npub, TEXTS.kannuId, () => [
        hint(TEXTS.kannuIdHint),
        this.makeKannuId(npub),
      ]),
      part('recovery-key', isSecretShown, TEXTS.recoveryKey, () => [
        hint(TEXTS.recoveryKeyHint),
        ...this.makeRecoveryKey(),
      ]),
      !isKept &&
        part('keep', isKeepRefused, TEXTS.staySigned, () => [
          hint(isKeepRefused ? TEXTS.keepRefused : TEXTS.mayNotLast),
          !isKeepRefused &&
            button(TEXTS.askToKeep, () => session.askToKeep(), { className: 'second' }),
        ]),
      !choices.asksBeforeSwitch &&
        part('switching', null, TEXTS.voiceRoom, () => [
          hint(TEXTS.switchesAtOnce),
          button(TEXTS.askAgain, () => session.choices.change({ asksBeforeSwitch: true }), {
            className: 'second',
          }),
        ]),
      part('leaving', null, TEXTS.leaving, () => [
        hint(TEXTS.leavingHint),
        buttons(
          button(TEXTS.switchAccount, () => this.askForOtherAccount(), { className: 'second' }),
          button(TEXTS.signOut, () => this.askToSignOut(), { className: 'danger' }),
        ),
      ]),
    ]);
  }

  makeCallQuality({ group, figures }, isInCall, hint) {
    if (group === null) return [hint(TEXTS.callQualityNowhere)];
    if (!figures.length) return [hint(isInCall ? TEXTS.measuring : TEXTS.callQualityAlone)];
    const all = (half) =>
      figures
        .flatMap(({ sound, camera }) => [sound?.[half], camera?.[half]])
        .reduce((sum, one) => sum + (one?.bitrate ?? 0), 0);
    return [
      hint(TEXTS.callQualityHint),
      figures.length > 1 && hint(words.allUse(all('sent'), all('got'))),
      ...figures.map((one) => this.makeFigures(one)),
    ];
  }

  makeFigures({ name, sound, camera }) {
    const cell = (figure, linesOf, isSent) => {
      const lines = figure ? linesOf(figure, isSent) : [TEXTS.nothingNow];
      return make('td', {}, ...lines.map((line) => text('div', line)));
    };
    const row = (label, both, linesOf) =>
      make(
        'tr',
        {},
        text('th', label, { scope: 'row' }),
        cell(both.sent, linesOf, true),
        cell(both.got, linesOf, false),
      );
    const heads = [TEXTS.youSend, TEXTS.youGet].map((head) => text('th', head, { scope: 'col' }));
    if (!sound) return text('p', `${name}: ${TEXTS.measuring}`, { className: 'detail' });
    return make(
      'table',
      { className: 'figures' },
      text('caption', name),
      make('thead', {}, make('tr', {}, make('td'), ...heads)),
      make(
        'tbody',
        {},
        row(TEXTS.soundUse, sound, words.soundUse),
        row(TEXTS.camera, camera, words.cameraUse),
      ),
    );
  }

  makeMicrophoneTest(hint) {
    const { session } = this;
    const heading = text('h2', TEXTS.microphoneTest);
    if (!session.engine.canRecord())
      return make('section', { className: 'part' }, heading, hint(TEXTS.cannotTest));
    const isOff = () => session.state.microphoneTest.step === 'off';
    const press = () => (isOff() ? session.microphoneTest.start() : session.microphoneTest.end());
    const turn = button('', press, { className: 'switch' });
    const recordAgain = () => {
      // The button that was pressed goes, and would take the focus with it.
      turn.focus();
      session.microphoneTest.start();
    };
    return make(
      'section',
      { className: 'part microphone-test' },
      heading,
      hint(words.testHint(BITRATES, VOICE_BITRATE)),
      hint(TEXTS.testRoomHint),
      make('p', { className: 'said', role: 'status' }),
      make('meter', { min: 0, max: 10, value: 0, 'aria-label': TEXTS.microphoneLevel }),
      make(
        'div',
        { className: 'buttons bitrates', role: 'group', 'aria-label': TEXTS.hearAt },
        ...BITRATES.map((bitrate) =>
          button(words.testBitrate(bitrate, VOICE_BITRATE), () => session.microphoneTest.play(bitrate), {
            className: 'second',
          }),
        ),
      ),
      buttons(
        turn,
        button(TEXTS.testAgain, recordAgain, { className: 'second again' }),
      ),
    );
  }

  drawMicrophoneTest(node, { step, level, isSilent, bitrate }) {
    // A browser that cannot do the test has none of it.
    if (!node.querySelector('.switch')) return;
    const said = {
      off: '',
      opening: TEXTS.testOpening,
      listening: TEXTS.testListening,
      packing: TEXTS.testPacking,
      ready: words.testReady(VOICE_BITRATE, BITRATES.at(-1)),
    }[step];
    change(node.querySelector('.said'), {}, isSilent ? TEXTS.testSilent : said);
    change(node.querySelector('meter'), { hidden: step !== 'listening', value: level });
    change(node.querySelector('.bitrates'), { hidden: step !== 'ready' });
    const { childNodes } = node.querySelector('.bitrates');
    BITRATES.forEach((one, i) => change(childNodes[i], { 'aria-pressed': one === bitrate }));
    const isOff = step === 'off';
    change(
      node.querySelector('.switch'),
      { className: isOff ? 'switch' : 'second switch' },
      isOff ? TEXTS.testMicrophone : TEXTS.stopTest,
    );
    change(node.querySelector('.again'), { hidden: step !== 'ready' });
  }

  makeProfile(id, name) {
    this.nameDrawn = '';
    return make(
      'section',
      { className: 'part person' },
      picture(id, name, 'large'),
      text('h2', name),
      text('p', TEXTS.madeUpName, { className: 'detail' }),
      this.makeNameForm(),
    );
  }

  makeNameForm() {
    const input = make('input', { type: 'text', autocomplete: 'off', spellcheck: false });
    const submit = make('button', { type: 'submit' }, TEXTS.save);
    const wrong = make('p', { className: 'wrong', role: 'alert', hidden: true });
    const saved = make('p', { className: 'detail', role: 'status', hidden: true });
    const say = (isSaving, problem = null, isSaved = false) => {
      // Disabled, the button would lose its focus.
      const isDisabled = isSaving ? 'true' : null;
      change(submit, { 'aria-disabled': isDisabled }, isSaving ? TEXTS.saving : TEXTS.save);
      change(wrong, { hidden: !problem }, problem ? words.nameProblem(problem) : '');
      change(saved, { hidden: !isSaved }, isSaved ? TEXTS.nameSaved : '');
    };
    let isSaving = false;
    const onsubmit = async (event) => {
      event.preventDefault();
      if (isSaving) return;
      isSaving = true;
      say(true);
      const typed = input.value;
      const problem = await this.session.rename(typed);
      isSaving = false;
      say(false, problem, !problem);
      if (!problem && input.value === typed) change(input, { value: this.nameDrawn });
    };
    return make(
      'form',
      { className: 'name-form', onsubmit },
      make('label', {}, TEXTS.name, input),
      submit,
      text('p', TEXTS.nameHint, { className: 'detail' }),
      wrong,
      saved,
    );
  }

  drawProfile(node, { name, isNamed }) {
    change(node.querySelector('.picture'), {}, words.initial(name));
    change(node.querySelector('h2'), {}, name);
    change(node.querySelector('.detail'), { hidden: isNamed });
    const input = node.querySelector('input');
    const chosen = isNamed ? name : '';
    // What was typed and not saved yet stays.
    if (input.value === this.nameDrawn) change(input, { value: chosen });
    change(input, { placeholder: isNamed ? '' : name });
    this.nameDrawn = chosen;
  }

  makeRecoveryKey() {
    const { session, isSecretShown } = this;
    const said = make('p', { className: 'detail', role: 'status', hidden: true });
    const copy = async () => {
      try {
        await navigator.clipboard.writeText(session.secretKey());
        change(said, { hidden: false }, TEXTS.recoveryCopied);
      } catch (error) {
        session.fail(error);
      }
    };
    const showSecret = (isShown) => {
      this.isSecretShown = isShown;
      this.draw(session.state);
    };
    return [
      isSecretShown && field(session.secretKey(), TEXTS.recoveryKey),
      buttons(
        button(TEXTS.copyRecoveryKey, copy),
        button(
          isSecretShown ? TEXTS.hide : TEXTS.showRecoveryKey,
          () => showSecret(!isSecretShown),
          { className: 'second', 'data-focus': 'recovery-key' },
        ),
      ),
      said,
    ];
  }

  // The groups that a sign-out would leave without an admin.
  groupsLeftAlone() {
    const alone = this.session.onlyAdminOf();
    if (!alone.length) return [];
    const names = alone.map((name) => text('li', words.title({ name })));
    return [text('p', TEXTS.onlyAdmin), make('ul', {}, ...names)];
  }

  askToSignOut() {
    const yes = button(TEXTS.signOut, () => this.session.signOut(null), { className: 'danger' });
    const content = [text('p', TEXTS.signOutBody), ...this.groupsLeftAlone()];
    this.ask(TEXTS.signOutQuestion, content, yes);
  }

  askForOtherAccount() {
    const { session } = this;
    const take = (typed) => {
      const { secretKey, problem } = session.otherKey(typed);
      if (problem) return TEXTS[problem];
      session.askToKeep();
      session.signOut(secretKey);
      return null;
    };
    const back = () => this.closeDialog();
    const form = this.makeKeyForm(TEXTS.otherRecoveryKey, TEXTS.switchAccount, take, back);
    this.ask(TEXTS.switchAccount, [text('p', TEXTS.switchBody), ...this.groupsLeftAlone(), form]);
  }

  // A question with one field and two lines for what came of it. `take` gets what was typed and gives
  // { problem } or { done }, in words, or null when the question is over. With `isCleared` the field is
  // emptied, unless something else was typed since. A second press meanwhile does nothing.
  makeAsking({ label, action, doing, value = '', take }, ...others) {
    const input = make('input', { type: 'text', autocomplete: 'off', spellcheck: false, value });
    const submit = make('button', { type: 'submit' }, action);
    const wrong = make('p', { className: 'wrong', role: 'alert', hidden: true });
    const done = make('p', { className: 'detail', role: 'status', hidden: true });
    const say = (isBusy, said = {}) => {
      // Disabled, the button would lose its focus.
      change(submit, { 'aria-disabled': isBusy ? 'true' : null }, isBusy ? doing : action);
      change(wrong, { hidden: !said.problem }, said.problem ?? '');
      change(done, { hidden: !said.done }, said.done ?? '');
    };
    let isBusy = false;
    const onsubmit = async (event) => {
      event.preventDefault();
      if (isBusy) return;
      isBusy = true;
      say(true);
      const typed = input.value;
      const said = await take(typed);
      isBusy = false;
      say(false, said ?? {});
      if (said?.isCleared && input.value === typed) input.value = '';
    };
    return make(
      'form',
      { className: 'asking', onsubmit },
      make('label', {}, label, input),
      wrong,
      done,
      buttons(submit, ...others),
    );
  }

  makeClose(label) {
    return button(label, () => this.closeDialog(), { className: 'second' });
  }

  askToRename(group) {
    const chat = this.session.state.chats.find(({ id }) => id === group);
    const take = async (typed) => {
      const { dialog } = this;
      const problem = await this.session.renameGroup(group, typed);
      if (problem) return { problem: words.roomProblem(problem) };
      if (this.dialog === dialog) this.closeDialog();
      return null;
    };
    const { roomName: label, save: action, saving: doing } = TEXTS;
    const asked = { label, action, doing, value: chat.name, take };
    const form = this.makeAsking(asked, this.makeClose(TEXTS.cancel));
    this.ask(TEXTS.renameRoom, [form]);
    form.querySelector('input').select();
  }

  askToDelete(group) {
    const chat = this.session.state.chats.find(({ id }) => id === group);
    const wrong = make('p', { className: 'wrong', role: 'alert', hidden: true });
    let isBusy = false;
    const say = (isNowBusy, problem = '') => {
      isBusy = isNowBusy;
      // Disabled, the button would lose its focus.
      change(yes, { 'aria-disabled': isBusy ? 'true' : null }, isBusy ? TEXTS.deleting : TEXTS.deleteIt);
      change(wrong, { hidden: !problem }, problem);
    };
    const press = async () => {
      if (isBusy) return;
      const { dialog } = this;
      say(true);
      const isDeleted = await this.session.deleteGroup(group);
      say(false, isDeleted ? '' : TEXTS.notDeleted);
      if (!isDeleted || this.dialog !== dialog) return;
      this.closeDialog();
      // What asked for it went with the room.
      this.list.querySelector('.new-group').focus();
    };
    const yes = button(TEXTS.deleteIt, press, { className: 'danger' });
    this.ask(words.deleteQuestion(words.title(chat)), [text('p', TEXTS.deleteBody), wrong], yes);
  }

  // The link first, which asks for no account at the other end, and a friend's Kannu ID under it.
  askToInvite(group) {
    const take = async (typed) => {
      const outcome = await this.session.invite(group, typed);
      const said = words.invited(outcome);
      // A recovery key does not stay on the screen.
      const isCleared = outcome === 'added' || outcome === 'isRecoveryKey';
      return { [outcome === 'added' ? 'done' : 'problem']: said, isCleared };
    };
    const { friendsKannuId: label, invite: action, inviting: doing } = TEXTS;
    const chat = this.session.state.chats.find(({ id }) => id === group);
    const link = make('div', { className: 'link' }, text('p', TEXTS.makingLink, { role: 'status' }));
    this.ask(words.inviteTo(words.title(chat)), [
      link,
      make(
        'details',
        { className: 'by-id' },
        text('summary', TEXTS.orKannuId),
        text('p', TEXTS.inviteHint),
        this.makeAsking({ label, action, doing, take }),
      ),
      buttons(this.makeClose(TEXTS.close)),
    ]);
    return this.showLink(group, link);
  }

  async showLink(group, place) {
    const address = await this.session.inviteLink(group);
    if (!place.isConnected) return;
    if (!address) {
      place.replaceChildren(text('p', TEXTS.linkNotMade, { className: 'wrong', role: 'alert' }));
      return;
    }
    const copy = this.makeCopy(TEXTS.copyLink, address);
    const until = words.linkWorksUntil(readLink(address).until);
    place.replaceChildren(
      make('div', { className: 'copied' }, field(address, TEXTS.inviteLink), copy),
      text('p', `${TEXTS.linkHint} ${until}`, { className: 'detail' }),
    );
    copy.focus();
  }

  askToSwitch(group, from, to) {
    const { choices } = this.session;
    const yes = button(TEXTS.switchRoom, () => {
      this.closeDialog();
      this.enterRoom(group);
    });
    const notAgain = make(
      'label',
      { className: 'tick' },
      make('input', {
        type: 'checkbox',
        onchange: ({ target }) => choices.change({ asksBeforeSwitch: !target.checked }),
      }),
      TEXTS.notAgain,
    );
    this.ask(TEXTS.switchQuestion, [text('p', words.switchBody(from, to)), notAgain], yes);
  }

  askToStartOver() {
    const yes = button(
      TEXTS.startOver,
      () => {
        this.closeDialog();
        this.session.startOver();
      },
      { className: 'danger' },
    );
    this.ask(TEXTS.startOverQuestion, [text('p', TEXTS.startOverBody)], yes);
  }

  // A question of the page's own over the page, with a way out of it.
  ask(heading, content, yes = null) {
    this.closeDialog();
    const cancel = button(TEXTS.cancel, () => this.closeDialog(), { className: 'second' });
    const dialog = make(
      'dialog',
      { onclose: () => this.dialog === dialog && this.closeDialog() },
      text('h1', heading),
      ...content,
      yes && buttons(yes, cancel),
    );
    this.dialog = dialog;
    this.dialogs.append(dialog);
    dialog.showModal();
    (yes ? cancel : dialog.querySelector('input')).focus();
  }

  closeDialog() {
    const { dialog } = this;
    this.dialog = null;
    dialog?.close();
    dialog?.remove();
  }

  // One error after the other: closing one shows the next.
  drawError({ errors: [error = null] }) {
    if (this.error === error) return;
    this.error = error;
    this.errorDialog?.remove();
    this.errorDialog = null;
    if (!error) return;
    const dialog = make(
      'dialog',
      { role: 'alertdialog', onclose: () => this.session.closeError() },
      text('p', words.problem(error)),
      button(TEXTS.ok, () => dialog.close()),
    );
    this.errorDialog = dialog;
    this.dialogs.append(dialog);
    dialog.showModal();
  }
}
