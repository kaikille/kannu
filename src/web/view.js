// Draws the page from the session's state and hands on what the person does. It holds no rule of a
// chat or a call: those are in session.js and in what it uses.
import { MAX_VOLUME, NORMAL_VOLUME } from './choices.js';
import { change, fill, make } from './dom.js';
import { icon } from './icons.js';
import { shortKey } from './names.js';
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
const field = (value, label) =>
  make('input', { type: 'text', readOnly: true, autocomplete: 'off', value, 'aria-label': label });

export class View {
  constructor({ session, root, dialogs }) {
    Object.assign(this, { session, root, dialogs });
    this.screen = null;
    // What stands beside the list: a chat's id, 'settings' or null for nothing.
    this.open = null;
    this.isSecretShown = false;
    this.shown = SHOWN;
    // What the messages were drawn from last.
    this.drawn = null;
    this.microphones = [];
  }

  start() {
    this.cover = make('main', { className: 'cover' });
    this.home = make('div', { className: 'home', hidden: true });
    this.root.append(this.cover, this.home);
    this.makeHome();
    addEventListener('keydown', (event) => this.keyDown(event));
    addEventListener('focus', () => this.read());
    document.addEventListener('visibilitychange', () => this.read());
  }

  draw(state) {
    const { screen, why, notice } = state;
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
      this.open = this.input = this.drawn = null;
      this.isSecretShown = false;
      // Hidden is not gone: the key and the chats would still stand in the page's elements.
      const { content, notices, invitations, chats, call, me, card } = this;
      for (const part of [content, notices, invitations, chats, call, me, card]) fill(part, []);
      fill(this.cover, [
        { key: screen, value: { why, notice }, make: () => this.makeCover(state) },
      ]);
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
        return box(TEXTS.elsewhereTitle, text('p', TEXTS.elsewhere));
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
      make('header', {}, text('h1', TEXTS.chats)),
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

  // Opens a chat, the settings or nothing beside the list.
  show(open) {
    const before = this.open;
    this.session.chats?.flush().catch((error) => this.session.log(`a draft: ${error.message}`));
    this.open = open;
    this.shown = SHOWN;
    this.isSecretShown = false;
    this.drawn = null;
    this.draw(this.session.state);
    if (open === null)
      [...this.home.querySelectorAll('[data-focus]')]
        .find((one) => one.dataset.focus === before)
        ?.focus();
    else if (open === 'settings') this.content.querySelector('.back').focus();
    // On a phone a field with the focus would bring its keyboard up over the messages.
    else if (matchMedia('(min-width: 45rem)').matches) this.input?.focus();
  }

  drawHome(state) {
    const chat = state.chats.find((one) => one.id === this.open);
    if (this.open !== 'settings' && !chat) this.open = null;
    const { classList } = this.home;
    classList.toggle('is-open', this.open !== null);
    classList.toggle('is-empty', !state.chats.length);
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
    if (chats.length)
      return { key: 'none', make: () => text('p', TEXTS.pickAChat, { className: 'quiet' }) };
    return { key: 'start', value: account, make: () => this.makeStart(account) };
  }

  // What someone without a chat sees in the place of one.
  makeStart({ npub, isMade }) {
    return make(
      'section',
      { className: 'start' },
      text('h1', TEXTS.startTitle),
      text('p', TEXTS.startHint),
      this.makeKannuId(npub),
      !isMade && text('p', TEXTS.secondDevice, { className: 'detail' }),
    );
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

  noticeOf({ isConnected, setup, account, isKept, isKeepRefused, chats }) {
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
    // Whoever has no chat has nothing to lose yet, and the settings say both themselves.
    if (!chats.length || this.open === 'settings') return null;
    const save = () => {
      this.show('settings');
      this.content.querySelector('.save').focus();
    };
    if (!account.isSaved) return note('save', TEXTS.notSaved, save, TEXTS.saveNow);
    if (!isKept && !isKeepRefused)
      return note('keep', TEXTS.mayNotLast, () => session.askToKeep(), TEXTS.askToKeep);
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
      const isHere = room.group === chat.id;
      const people = isHere ? room.participants : (room.seen[chat.id] ?? []);
      const value = {
        name: words.title(chat),
        preview: words.preview(chat),
        time: chat.last ? words.when(chat.last.sentAt, now) : '',
        unread: chat.unread,
        people: isHere || people.length ? words.peopleInRoom(people, isHere) : '',
        isOpen: this.open === chat.id,
      };
      return { key: chat.id, value, make: () => this.makeRow(chat.id, value) };
    };
    const none = () => make('li', { className: 'none' }, TEXTS.noChats);
    fill(this.chats, chats.length ? chats.map(rowOf) : [{ key: 'none', make: none }]);
  }

  makeRow(id, { name, preview, time, unread, people, isOpen }) {
    const properties = {
      type: 'button',
      className: 'row',
      onclick: () => this.show(id),
      'data-focus': id,
      'aria-current': isOpen ? 'true' : null,
      'aria-label': unread ? words.unread(name, unread) : null,
    };
    return make(
      'li',
      {},
      make(
        'button',
        properties,
        picture(id, name, 'group'),
        text('span', name, { className: 'name' }),
        text('span', time, { className: 'time' }),
        text('span', preview, { className: 'preview' }),
        unread > 0 && text('span', String(unread), { className: 'count' }),
        people && text('span', people, { className: 'people' }),
      ),
    );
  }

  // The voice room this browser is in, under the list whatever stands beside it. In a narrow window
  // it is under whatever is shown, but for the room's own chat, which has the same buttons.
  drawCall({ room, chats }) {
    const chat = chats.find((one) => one.id === room.group);
    const make = () => this.makeCall(chat.id);
    const update = (node, value) => this.drawCallParts(node, value);
    fill(this.call, [
      chat && { key: chat.id, value: this.callOf(room, words.title(chat)), make, update },
    ]);
  }

  // The person in the corner: their picture, which opens a card on the account, and beside it the
  // microphone, the sound and the settings.
  drawMe({ account, choices, room, isConnected }) {
    const { session } = this;
    const { isMuted, isDeafened } = choices;
    const isClosed = isMuted || isDeafened;
    const { id, name } = account;
    const row = (key, value, make) => ({ key, value, make });
    const toggle = (key, [shown, label, keys], isOff, press) =>
      row(key, isOff, () =>
        iconButton(shown, label, press, {
          className: isOff ? 'is-closed' : '',
          title: words.withKeys(label, keys),
          'data-focus': key,
        }),
      );
    this.me.classList.toggle('is-speaking', room.isSpeaking && !isClosed);
    fill(this.me, [
      row('account', [id, name, isConnected], () => this.makeWho(account, isConnected)),
      toggle(
        'own-mute',
        isClosed
          ? ['microphoneOff', TEXTS.unmute, 'Ctrl+Shift+M']
          : ['microphone', TEXTS.mute, 'Ctrl+Shift+M'],
        isClosed,
        () => session.choices.switchMute(),
      ),
      toggle(
        'own-deafen',
        isDeafened
          ? ['headphonesOff', TEXTS.undeafen, 'Ctrl+Shift+D']
          : ['headphones', TEXTS.deafen, 'Ctrl+Shift+D'],
        isDeafened,
        () => session.choices.switchDeafen(),
      ),
      row('settings', null, () =>
        iconButton('settings', TEXTS.settings, () => this.show('settings'), {
          'data-focus': 'settings',
        }),
      ),
    ]);
    fill(this.card, [row('card', account, () => this.makeCard(account))]);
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

  callOf({ connection, isSpeaking, isMuted, isDeafened }, name) {
    return { name, connection, isSpeaking, isMuted, isDeafened };
  }

  makeCall(group) {
    return make(
      'section',
      { className: 'call-box', 'aria-label': TEXTS.voiceRoom },
      make('p', { className: 'call-state', role: 'status' }),
      button('', () => this.show(group), { className: 'plain call-name', title: TEXTS.showChat }),
      iconButton('leave', TEXTS.leave, () => {
        this.session.room.leave();
        // This button goes with the room, and its focus stays in the corner.
        this.me.querySelector('button').focus();
      }),
    );
  }

  makeControls() {
    const { session } = this;
    return buttons(
      // Join gives its focus to Mute, the first of these, and Leave gives it back to Join.
      button('', () => session.choices.switchMute(), { className: 'mute', 'data-focus': 'room' }),
      button('', () => session.choices.switchDeafen(), { className: 'second deafen' }),
      button(TEXTS.leave, () => session.room.leave(), {
        className: 'second leave',
        'data-focus': 'room',
      }),
    );
  }

  drawCallParts(node, { name, connection, isSpeaking, isMuted, isDeafened }) {
    const part = (className, properties, value) => {
      const found = node.querySelector(`.${className}`);
      return found && change(found, properties, value);
    };
    const isClosed = isMuted || isDeafened;
    part('call-name', {}, name);
    part('call-state', {}, words.inState(words.connection(connection)));
    node.querySelector('.call-state').classList.toggle('is-connected', connection === 'connected');
    const mute = isClosed ? TEXTS.unmute : TEXTS.mute;
    const button = part('mute', { title: words.withKeys(mute, 'Ctrl+Shift+M') }, mute);
    button?.classList.toggle('is-closed', isClosed);
    button?.classList.toggle('is-speaking', isSpeaking && !isClosed);
    part(
      'deafen',
      { title: isDeafened ? TEXTS.undeafenHint : TEXTS.deafenHint },
      isDeafened ? TEXTS.undeafen : TEXTS.deafen,
    );
  }

  // One chat, its voice room above the messages

  makeChat({ id }) {
    const { chats } = this.session;
    this.heading = make('h1');
    this.roomBar = make('section', { className: 'room', 'aria-label': TEXTS.voiceRoom });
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
      make(
        'header',
        {},
        button(TEXTS.back, () => this.show(null), { className: 'second back' }),
        this.heading,
      ),
      this.roomBar,
      this.messages,
      make('div', { className: 'composer' }, this.input, this.sendButton),
    );
  }

  drawChat(chat, { chats, room, choices }) {
    change(this.heading, {}, words.title(chat));
    this.drawRoom(chat, room, choices);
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
    if (room.group !== chat.id) {
      const isJoining = this.joining === chat.id;
      const value = [room.seen[chat.id] ?? [], room.group !== null, isJoining, chat.isIn];
      fill(this.roomBar, [{ key: 'away', value, make: () => this.makeAway(chat, ...value) }]);
      return;
    }
    const head = () =>
      make(
        'div',
        { className: 'room-head' },
        make('p', { className: 'call-state', role: 'status' }),
        this.makeControls(),
      );
    fill(this.roomBar, [
      {
        key: 'here',
        value: this.callOf(room),
        make: head,
        update: (node, value) => this.drawCallParts(node, value),
      },
      {
        key: 'people',
        value: [room.participants, room.isSpeaking, room.isMuted, room.isDeafened],
        make: () => make('ul', { className: 'people' }),
        update: (node) => this.drawPeople(node, room),
      },
      !room.participants.length && {
        key: 'nobody',
        make: () => text('p', TEXTS.nobodyElse, { className: 'detail' }),
      },
      {
        key: 'sound',
        value: [choices, this.microphones],
        make: () => this.makeSound(),
        update: (node) => this.drawSound(node, choices),
      },
    ]);
  }

  makeAway({ id }, seen, isElsewhere, isJoining, isIn) {
    return make(
      'div',
      { className: 'room-head' },
      make(
        'div',
        {},
        text('p', seen.length ? words.peopleInRoom(seen, false) : TEXTS.voiceRoom),
        isElsewhere && isIn && text('p', TEXTS.leavesOther, { className: 'detail' }),
      ),
      // A disabled button would lose the focus.
      button(isJoining ? TEXTS.joining : TEXTS.join, () => isJoining || this.join(id), {
        className: 'join',
        disabled: !isIn,
        'aria-disabled': isJoining ? 'true' : null,
        'data-focus': 'room',
      }),
    );
  }

  async join(group) {
    this.joining = group;
    this.draw(this.session.state);
    await this.session.join(group);
    if (this.joining === group) this.joining = null;
    await this.findMicrophones();
  }

  async findMicrophones() {
    this.microphones = await this.session.microphones();
    this.draw(this.session.state);
  }

  drawPeople(list, { participants, isSpeaking, isMuted, isDeafened }) {
    const { account } = this.session.state;
    const you = {
      name: TEXTS.you,
      state: isDeafened ? TEXTS.deafened : isMuted ? TEXTS.muted : '',
      isSpeaking: isSpeaking && !isDeafened && !isMuted,
    };
    const row = (id, name) =>
      make(
        'li',
        {},
        picture(id, name),
        make('span', { className: 'name' }),
        make('span', { className: 'detail' }),
      );
    fill(list, [
      {
        key: 'you',
        value: you,
        make: () => row(account.id, account.name),
        update: (node) => this.drawPerson(node, you),
      },
      ...participants.map((one) => {
        const { key, volume, isSpeaking } = one;
        const value = { name: words.person(one), state: words.link(one), isSpeaking, volume };
        const build = () => this.withVolume(row(one.account, one.name), one.account);
        return { key, value, make: build, update: (node) => this.drawPerson(node, value) };
      }),
    ]);
  }

  withVolume(row, account) {
    const set = (value) => this.session.choices.setVolume(account, value);
    const slider = make('input', {
      type: 'range',
      min: '0',
      max: String(MAX_VOLUME),
      step: '5',
      title: TEXTS.onlyYou,
      oninput: ({ target }) => set(Number(target.value)),
    });
    const normal = button('', () => set(NORMAL_VOLUME), {
      className: 'plain percent',
      title: TEXTS.backToNormal,
    });
    row.append(slider, normal);
    return row;
  }

  drawPerson(node, { name, state, isSpeaking, volume }) {
    node.classList.toggle('is-speaking', isSpeaking);
    change(node.querySelector('.name'), {}, name);
    change(node.querySelector('.detail'), {}, isSpeaking ? TEXTS.speaking : state);
    if (volume === undefined) return;
    const said = words.percent(volume);
    change(node.querySelector('input'), {
      value: String(volume),
      'aria-label': words.volumeOf(name),
      'aria-valuetext': said,
    });
    change(node.querySelector('.percent'), { disabled: volume === NORMAL_VOLUME }, said);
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
    const pick = make('select', {
      onchange: ({ target }) => choices.change({ microphone: target.value || null }),
    });
    return make(
      'details',
      { className: 'sound' },
      text('summary', TEXTS.sound),
      make('label', {}, TEXTS.microphone, pick),
      tick('suppressesNoise', TEXTS.noiseSuppression),
      tick('hasChimes', TEXTS.chimes),
    );
  }

  drawSound(node, choices) {
    for (const name of ['suppressesNoise', 'hasChimes'])
      node.querySelector(`.${name}`).checked = choices[name];
    const pick = node.querySelector('select');
    const all = [{ id: '', name: TEXTS.systemDefault }, ...this.microphones];
    fill(
      pick,
      all.map(({ id, name, isMissing }) => {
        const shown = isMissing ? TEXTS.notConnected : name;
        return { key: id, value: shown, make: () => make('option', { value: id }, shown) };
      }),
    );
    pick.value = choices.microphone ?? '';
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

  drawSettings({ account, isKept, isKeepRefused }) {
    const { session, isSecretShown } = this;
    const { id, npub, name, isNamed, isSaved } = account;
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
      part('kannu-id', npub, TEXTS.kannuId, () => [
        hint(TEXTS.kannuIdHint),
        this.makeKannuId(npub),
      ]),
      part('recovery-key', [isSaved, isSecretShown], TEXTS.recoveryKey, () => [
        hint(TEXTS.recoveryKeyHint),
        ...this.makeRecoveryKey(isSaved),
      ]),
      !isKept &&
        part('keep', isKeepRefused, TEXTS.staySigned, () => [
          hint(isKeepRefused ? TEXTS.keepRefused : TEXTS.mayNotLast),
          !isKeepRefused &&
            button(TEXTS.askToKeep, () => session.askToKeep(), { className: 'second' }),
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

  makeRecoveryKey(isSaved) {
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
        button(TEXTS.copyRecoveryKey, copy, { className: 'save' }),
        button(
          isSecretShown ? TEXTS.hide : TEXTS.showRecoveryKey,
          () => showSecret(!isSecretShown),
          { className: 'second', 'data-focus': 'recovery-key' },
        ),
        !isSaved && button(TEXTS.savedIt, () => session.hasSavedKey(), { className: 'second' }),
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
