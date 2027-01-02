// The relays, as marmot-ts asks for them: one WebSocket for each address, opened when something
// needs it and opened again for as long as a subscription does. Nothing here checks an event's
// signature but `newest`: marmot-ts checks those it takes itself.
import { verifyEvent } from './build/marmot.js';

const ANSWER_TIMEOUT = 10000;
const RETRY_DELAYS = [1000, 2000, 5000, 10000, 30000];
const QUIET_LIMIT = 45000;
// How far behind the last word from a relay a subscription begins again, as marmot-ts's own slack:
// an event can reach a relay late.
const OVERLAP = 600;
const INBOX_RELAY_LIST = 10050;

// A relay's address in one spelling, or null for one the page does not connect to: anything but
// wss, and ws to this machine where a test allows it.
export function relayAddress(text, allowsLoopback = false) {
  let url;
  try {
    url = new URL(text);
  } catch {
    return null;
  }
  const isLoopback = ['127.0.0.1', 'localhost', '[::1]'].includes(url.hostname);
  if (url.protocol !== 'wss:' && !(allowsLoopback && isLoopback && url.protocol === 'ws:'))
    return null;
  if (url.username || url.password) return null;
  url.hash = '';
  return url.href.replace(/\/$/, '');
}

class Connection {
  constructor(relays, address) {
    this.relays = relays;
    this.address = address;
    this.isOpen = false;
    this.tries = 0;
    this.heardAt = 0;
    // Subscriptions by id: { filters, onEvent, lasts, onEnd }.
    this.subscriptions = new Map();
    this.publishes = new Map();
    this.waiters = new Set();
  }

  // Resolves true once the socket is open, false when it did not open in time.
  whenOpen() {
    if (this.isOpen) return Promise.resolve(true);
    if (!this.socket) this.connect();
    return new Promise((resolve) => {
      const waiter = (isOpen) => {
        clearTimeout(timer);
        this.waiters.delete(waiter);
        resolve(isOpen);
      };
      const timer = setTimeout(() => waiter(false), this.relays.answerTimeout);
      this.waiters.add(waiter);
    });
  }

  connect() {
    clearTimeout(this.retry);
    let socket;
    try {
      socket = this.relays.makeSocket(this.address);
    } catch (error) {
      this.relays.log(`${this.address} could not be opened: ${error.message}`);
      this.retryLater();
      return;
    }
    this.socket = socket;
    this.opening = setTimeout(() => this.drop(socket, 'did not open'), this.relays.answerTimeout);
    socket.onopen = () => {
      if (this.socket !== socket) return;
      clearTimeout(this.opening);
      this.isOpen = true;
      const since = Math.floor(this.heardAt / 1000) - OVERLAP;
      this.heard();
      for (const [id, subscription] of this.subscriptions)
        this.ask(id, subscription.lasts ? later(subscription.filters, since) : subscription.filters);
      for (const waiter of [...this.waiters]) waiter(true);
    };
    socket.onmessage = ({ data }) => this.socket === socket && this.take(data);
    socket.onclose = () => this.drop(socket, 'closed');
    socket.onerror = () => this.drop(socket, 'failed');
  }

  heard() {
    this.heardAt = this.relays.now();
    this.tries = 0;
  }

  send(message) {
    this.socket.send(JSON.stringify(message));
  }

  ask(id, filters) {
    this.send(['REQ', id, ...filters]);
  }

  take(text) {
    let message;
    try {
      message = JSON.parse(text);
    } catch {
      return;
    }
    if (!Array.isArray(message)) return;
    this.heard();
    const [type, id] = message;
    const subscription = this.subscriptions.get(id);
    if (type === 'EVENT') {
      const event = message[2];
      if (event && typeof event === 'object') subscription?.onEvent(event);
    } else if (type === 'EOSE') {
      if (subscription && !subscription.lasts) this.end(id, null);
    } else if (type === 'CLOSED') {
      this.relays.log(`${this.address} closed a subscription: ${String(message[2])}`);
      if (!subscription) return;
      if (!subscription.lasts) this.end(id, `closed: ${String(message[2])}`);
      else
        setTimeout(() => {
          if (this.isOpen && this.subscriptions.get(id) === subscription)
            this.ask(id, subscription.filters);
        }, this.relays.refusedDelay);
    } else if (type === 'OK') {
      this.publishes.get(id)?.({ ok: message[2] === true, message: String(message[3] ?? '') });
    }
  }

  subscribe(subscription) {
    const id = `k${this.relays.nextId++}`;
    this.subscriptions.set(id, subscription);
    if (this.isOpen) this.ask(id, subscription.filters);
    else if (!this.socket) this.connect();
    return id;
  }

  // Ends a subscription, with the reason where it is not over the way it was meant to.
  end(id, reason) {
    const subscription = this.subscriptions.get(id);
    if (!subscription) return;
    this.subscriptions.delete(id);
    if (this.isOpen) this.send(['CLOSE', id]);
    subscription.onEnd?.(reason);
  }

  publish(event) {
    return new Promise((resolve) => {
      const settle = (answer) => {
        clearTimeout(timer);
        this.publishes.delete(event.id);
        resolve(answer);
      };
      const timer = setTimeout(
        () => settle({ ok: false, uncertain: true, message: 'no answer' }),
        this.relays.answerTimeout,
      );
      this.publishes.set(event.id, settle);
      this.send(['EVENT', event]);
    });
  }

  // Asks a relay that has been quiet for something it answers at once. A connection can be dead
  // without a word, such as after a sleep or a change of network.
  probe() {
    if (!this.isOpen || this.relays.now() - this.heardAt < this.relays.quietLimit) return;
    const { socket } = this;
    const asked = this.heardAt;
    this.ask('probe', [{ ids: ['0'.repeat(64)], limit: 1 }]);
    setTimeout(() => {
      if (this.socket === socket && this.heardAt === asked) this.drop(socket, 'was silent');
    }, this.relays.answerTimeout);
  }

  drop(socket, why) {
    if (this.socket !== socket) return;
    clearTimeout(this.opening);
    socket.onopen = socket.onmessage = socket.onclose = socket.onerror = null;
    try {
      socket.close();
    } catch {}
    this.socket = null;
    this.isOpen = false;
    this.relays.log(`${this.address} ${why}`);
    for (const settle of [...this.publishes.values()])
      settle({ ok: false, uncertain: true, message: 'the connection was lost' });
    for (const waiter of [...this.waiters]) waiter(false);
    for (const [id, subscription] of [...this.subscriptions])
      if (!subscription.lasts) this.end(id, 'the connection was lost');
    this.retryLater();
  }

  retryLater() {
    clearTimeout(this.retry);
    if (!this.subscriptions.size || this.relays.isClosed) return;
    const { retryDelays } = this.relays;
    const delay = retryDelays[Math.min(this.tries++, retryDelays.length - 1)];
    this.retry = setTimeout(() => !this.socket && this.connect(), delay);
  }

  close() {
    clearTimeout(this.retry);
    this.subscriptions.clear();
    if (this.socket) this.drop(this.socket, 'is no longer needed');
  }
}

const later = (filters, since) =>
  filters.map((filter) =>
    filter.since === undefined ? filter : { ...filter, since: Math.max(filter.since, since) },
  );

export class Relays {
  // `lookup` names the relays asked for other people's lists beside those given with a call, and `home`
  // the page's own, where an account made here has its lists.
  constructor({
    home = [],
    lookup = [],
    allowsLoopback = false,
    makeSocket = (address) => new WebSocket(address),
    now = Date.now,
    log = () => {},
    answerTimeout = ANSWER_TIMEOUT,
    retryDelays = RETRY_DELAYS,
    refusedDelay = 30000,
    quietLimit = QUIET_LIMIT,
  } = {}) {
    Object.assign(this, { home, lookup, allowsLoopback, makeSocket, now, log });
    Object.assign(this, { answerTimeout, retryDelays, refusedDelay, quietLimit });
    this.connections = new Map();
    this.nextId = 0;
    this.isClosed = false;
    this.watch = setInterval(() => this.check(), Math.max(quietLimit / 3, 1000));
    this.watch.unref?.();
  }

  // The relays a subscription needs now, and how many of them are connected.
  state() {
    const wanted = [...this.connections.values()].filter((one) => one.subscriptions.size);
    return { wanted: wanted.length, connected: wanted.filter((one) => one.isOpen).length };
  }

  // Looks at every connection now: the page calls it when it wakes or the network is back.
  check() {
    for (const connection of this.connections.values()) {
      connection.probe();
      if (!connection.socket && connection.subscriptions.size && connection.tries > 1) {
        connection.tries = 1;
        connection.connect();
      }
    }
  }

  close() {
    this.isClosed = true;
    clearInterval(this.watch);
    for (const connection of this.connections.values()) connection.close();
    this.connections.clear();
  }

  connectionTo(text) {
    const address = relayAddress(text, this.allowsLoopback);
    if (!address || this.isClosed) return null;
    if (!this.connections.has(address))
      this.connections.set(address, new Connection(this, address));
    return this.connections.get(address);
  }

  // What each relay said of the event, under the address as it was given.
  async publish(relays, event) {
    const answers = await Promise.all(
      [...new Set(relays)].map(async (relay) => {
        const connection = this.connectionTo(relay);
        if (!connection) return [relay, { from: relay, ok: false, message: 'not a relay' }];
        if (!(await connection.whenOpen()))
          return [relay, { from: relay, ok: false, message: 'not connected' }];
        const answer = await connection.publish(event);
        if (!answer.ok) this.log(`${relay} did not take kind ${event.kind}: ${answer.message}`);
        return [relay, { from: relay, ...answer }];
      }),
    );
    return Object.fromEntries(answers);
  }

  // Every stored event that matches, once each relay has answered. It fails only when none has.
  async request(relays, filters) {
    const answers = await Promise.allSettled(
      [...new Set(relays)].map((relay) => this.requestFrom(relay, [filters].flat())),
    );
    const answered = answers.filter((answer) => answer.status === 'fulfilled');
    if (!answered.length) throw answers[0]?.reason ?? new Error('no relay to ask');
    return answered.flatMap((answer) => answer.value);
  }

  async requestFrom(relay, filters) {
    const connection = this.connectionTo(relay);
    if (!connection || !(await connection.whenOpen())) throw new Error(`${relay} is not connected`);
    return new Promise((resolve, reject) => {
      const events = [];
      const timer = setTimeout(() => connection.end(id, 'no answer'), this.answerTimeout);
      const id = connection.subscribe({
        filters,
        onEvent: (event) => events.push(event),
        onEnd: (reason) => {
          clearTimeout(timer);
          if (reason) reject(new Error(`${relay}: ${reason}`));
          else resolve(events);
        },
      });
    });
  }

  // Lasts until it is unsubscribed: a relay that drops is connected again and asked for what it got
  // meanwhile. The same event can come twice, which marmot-ts expects.
  subscription(relays, filters) {
    return {
      subscribe: ({ next }) => {
        const subscription = { filters: [filters].flat(), lasts: true, onEvent: (event) => next?.(event) };
        const open = [...new Set(relays)]
          .map((relay) => this.connectionTo(relay))
          .filter(Boolean)
          .map((connection) => [connection, connection.subscribe(subscription)]);
        return {
          unsubscribe: () => {
            for (const [connection, id] of open.splice(0)) connection.end(id, null);
          },
        };
      },
    };
  }

  // The newest event of a kind that replaces the one before it, by an account, from any relay that
  // answers. Null when none has one.
  async newest(kind, pubkey, relays = []) {
    const asked = [...new Set([...relays, ...this.lookup])];
    const events = await this.request(asked, { kinds: [kind], authors: [pubkey] });
    return (
      events
        .filter((event) => event.kind === kind && event.pubkey === pubkey && isSigned(event))
        .sort((a, b) => b.created_at - a.created_at || (a.id < b.id ? -1 : 1))[0] ?? null
    );
  }

  // The relays that take invitations for an account, none when it names none.
  async getUserInboxRelays(pubkey) {
    const list = await this.newest(INBOX_RELAY_LIST, pubkey, this.home);
    return list ? relaysNamed(list, 'relay', this.allowsLoopback) : [];
  }
}

function isSigned(event) {
  try {
    return verifyEvent(event);
  } catch {
    return false;
  }
}

// The relays a list event names, ten at most, so nobody's list opens any number of connections.
export function relaysNamed(event, tag, allowsLoopback = false) {
  const named = event.tags
    .filter(([name]) => name === tag)
    .map(([, address]) => relayAddress(address, allowsLoopback))
    .filter(Boolean);
  return [...new Set(named)].slice(0, 10);
}
