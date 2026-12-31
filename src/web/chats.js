// The chats of an account in this browser: each group's messages, what is written and not sent,
// what has not been read, and what became of each message sent. The messages themselves are
// marmot-ts's to keep. "The chat" in src/docs/design.md has the rules.
import { KIND } from './member.js';

const DRAFT_AFTER = 500;
const LAST_DATE = 8.64e12;

const inOrder = (one, other) =>
  one.sentAt - other.sentAt || (one.id < other.id ? -1 : Number(one.id > other.id));
const isAfter = (one, mark) => !mark || inOrder(one, mark) > 0;
const isRead = (one, mark) => !isAfter(one, mark) || Boolean(mark?.ahead?.includes(one.id));

export class Chats {
  // `store` keeps the page's own values, `onChange` gets the id of each group whose chat changed.
  constructor({ member, store, onChange = () => {}, log = () => {}, after = setTimeout, stop = clearTimeout }) {
    Object.assign(this, { member, store, onChange, log, after, stop });
    // By group, its messages by id.
    this.messages = new Map();
    // By group and sender, the ids that sender deleted, also of messages that come later.
    this.deleted = new Map();
    this.unsent = {};
    this.drafts = {};
    this.marks = {};
    this.saving = null;
  }

  async start() {
    for (const name of ['unsent', 'drafts', 'marks']) this[name] = this.store.value(name) ?? {};
    for (const { id } of this.member.groups()) await this.read(id);
  }

  async read(group) {
    if (this.messages.has(group)) return;
    this.messages.set(group, new Map());
    const events = await this.member.kept(group, [KIND.chat, KIND.deletion]);
    for (const { id, pubkey: sender, kind, content, tags, created_at: sentAt } of events)
      this.place({ group, id, sender, kind, content, tags, sentAt });
    this.onChange(group);
  }

  // Takes an event of a group. Whether it was one of a chat.
  receive(event) {
    if (event.kind !== KIND.chat && event.kind !== KIND.deletion) return false;
    if (!this.messages.has(event.group)) this.read(event.group).catch((error) => this.log(`a chat was not read: ${error.message}`));
    this.place(event);
    this.onChange(event.group);
    return true;
  }

  place({ group, id, sender, kind, content, tags, sentAt }) {
    if (kind === KIND.deletion) {
      for (const [name, target] of tags) if (name === 'e') this.deletedIn(group).add(`${sender} ${target}`);
      return;
    }
    const isOwn = sender === this.member.id;
    const at = Number.isFinite(sentAt) ? Math.min(Math.max(sentAt, 0), LAST_DATE) : 0;
    this.messages.get(group).set(id, { id, sender, isOwn, text: content, sentAt: at });
  }

  deletedIn(group) {
    if (!this.deleted.has(group)) this.deleted.set(group, new Set());
    return this.deleted.get(group);
  }

  // A chat's messages, oldest first. `delivery` is null for those of others, and else sending, sent
  // or failed.
  of(group) {
    const deleted = this.deletedIn(group);
    return [...(this.messages.get(group)?.values() ?? [])].sort(inOrder).map((message) => {
      const isDeleted = deleted.has(`${message.sender} ${message.id}`);
      const unsent = this.unsent[message.id];
      const delivery = !message.isOwn ? null : !unsent ? 'sent' : unsent.isGoingOut ? 'sending' : 'failed';
      return { ...message, text: isDeleted ? '' : message.text, isDeleted, delivery };
    });
  }

  // What the list of chats shows of one.
  summary(group) {
    const messages = this.of(group);
    const mark = this.marks[group];
    return {
      last: messages.at(-1) ?? null,
      unread: messages.filter((one) => !one.isOwn && !one.isDeleted && !isRead(one, mark)).length,
      draft: this.draft(group),
    };
  }

  // Counts from here on: everything there is has been read. A sender's clock that runs ahead dates
  // a message after now, and a mark there would pass over what others write until then. So the mark
  // stays at or before now, and names the read ones after it.
  async markRead(group) {
    const now = Math.floor(this.member.now() / 1000);
    const messages = this.of(group).filter((one) => one.delivery !== 'failed');
    const { id = '', sentAt = now } = messages.filter((one) => one.sentAt <= now).at(-1) ?? {};
    const ahead = messages.filter((one) => one.sentAt > now).map((one) => one.id);
    const mark = this.marks[group];
    const place = isAfter({ id, sentAt }, mark) ? { id, sentAt } : { id: mark.id, sentAt: mark.sentAt };
    if (mark && place.id === mark.id && place.sentAt === mark.sentAt && ahead.every((one) => mark.ahead?.includes(one)))
      return;
    await this.save('marks', { ...this.marks, [group]: ahead.length ? { ...place, ahead } : place });
    this.onChange(group);
  }

  draft(group) {
    return this.drafts[group] ?? '';
  }

  // Kept half a second after the last change, and at once with `flush`.
  setDraft(group, text) {
    const { [group]: _, ...others } = this.drafts;
    this.drafts = text ? { ...others, [group]: text } : others;
    this.stop(this.saving);
    this.saving = this.after(() => this.flush().catch((error) => this.log(`a draft was not kept: ${error.message}`)), DRAFT_AFTER);
  }

  async flush() {
    if (this.saving === null) return;
    this.stop(this.saving);
    this.saving = null;
    await this.save('drafts', this.drafts);
    for (const { id } of this.member.groups()) this.onChange(id);
  }

  // Sends a text. What fails stays in the chat as not sent, and this fails with why. Only one that
  // the store did not take is in no chat, and then the error's `isKept` is false.
  async send(group, text) {
    let event = this.member.write(KIND.chat, text);
    // The same text twice in one second would be one event.
    while (this.messages.get(group)?.has(event.id))
      event = this.member.write(KIND.chat, text, [], event.created_at + 1);
    try {
      // In this order, so that a page that ends in between never takes the message for a sent one.
      await this.save('unsent', { ...this.unsent, [event.id]: { group, isGoingOut: true } });
      await this.member.keep(group, event);
    } catch (error) {
      const { [event.id]: _, ...others } = this.unsent;
      this.unsent = others;
      throw Object.assign(error, { isKept: false });
    }
    this.place({ ...event, group, sender: event.pubkey, sentAt: event.created_at });
    await this.goOut(group, event);
  }

  // Sends a message that failed again, as the same event: who has it already sees it once.
  async sendAgain(group, id) {
    const message = this.messages.get(group)?.get(id);
    if (!message || !this.unsent[id] || this.unsent[id].isGoingOut) return;
    await this.goOut(group, this.member.write(KIND.chat, message.text, [], message.sentAt));
  }

  async goOut(group, event) {
    this.unsent = { ...this.unsent, [event.id]: { group, isGoingOut: true } };
    this.onChange(group);
    try {
      await this.member.send(group, event);
    } catch (error) {
      this.unsent = { ...this.unsent, [event.id]: { group } };
      this.onChange(group);
      throw error;
    }
    const { [event.id]: _, ...others } = this.unsent;
    await this.save('unsent', others);
    this.onChange(group);
  }

  // Takes a message that did not go out off this browser.
  async discard(group, id) {
    if (!this.unsent[id] || this.unsent[id].isGoingOut) return;
    await this.member.forget(group, { ids: [id] });
    this.messages.get(group)?.delete(id);
    const { [id]: _, ...others } = this.unsent;
    await this.save('unsent', others);
    this.onChange(group);
  }

  async save(name, value) {
    this[name] = value;
    const isKept = name !== 'unsent';
    // What goes out while the page ends is not known to have arrived: the next start says so.
    const plain = isKept ? value : Object.fromEntries(Object.entries(value).map(([id, { group }]) => [id, { group }]));
    await this.store.setValue(name, plain);
  }

  // Forgets a group that this browser left.
  async drop(group) {
    this.messages.delete(group);
    this.deleted.delete(group);
    for (const name of ['drafts', 'marks']) {
      const { [group]: gone, ...others } = this[name];
      if (gone !== undefined) await this.save(name, others);
    }
    const waiting = Object.entries(this.unsent).filter(([, one]) => one.group !== group);
    if (waiting.length !== Object.keys(this.unsent).length) await this.save('unsent', Object.fromEntries(waiting));
  }
}
