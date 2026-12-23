// A guest room's relays: one WebSocket each, the room's subscription on every one, each event
// sent to every relay that is connected, as RelayGuestRoomTransport does in the apps.
import { isSound, KIND, readJson } from './signal.js';

export const DEFAULT_RELAYS = [
  'wss://relay.primal.net',
  'wss://nos.lol',
  'wss://nostr.mom',
  'wss://raspi5.tailfe8ffc.ts.net',
];
const TAKE_TIMEOUT = 10000;
const RETRY_DELAY = 2000;
const MAX_EVENT_AGE = 60;

export class Relays {
  constructor(
    urls,
    {
      makeSocket = (url) => new WebSocket(url),
      now = Date.now,
      log = () => {},
      takeTimeout = TAKE_TIMEOUT,
      retryDelay = RETRY_DELAY,
    } = {},
  ) {
    this.urls = urls;
    this.makeSocket = makeSocket;
    this.now = now;
    this.log = log;
    this.takeTimeout = takeTimeout;
    this.retryDelay = retryDelay;
    this.connections = urls.map(() => null);
    this.pending = new Map();
    this.seen = new Map();
    this.forgotAt = 0;
    this.roomId = null;
  }

  // Subscribes every relay to the room and hands each sound event of it on once.
  open(roomId, onEvent) {
    this.roomId = roomId;
    this.onEvent = onEvent;
    this.urls.forEach((_, relay) => this.connect(relay));
  }

  close() {
    this.roomId = null;
    this.connections.forEach((connection, relay) => this.drop(relay, connection?.socket, false));
    for (const id of [...this.pending.keys()]) this.settle(id, false);
  }

  // Resolves true once one relay took the event, false once every relay refused it or after
  // 10 seconds.
  send(event) {
    return new Promise((resolve) => {
      const frame = JSON.stringify(['EVENT', event]);
      const timer = setTimeout(() => this.settle(event.id, false), this.takeTimeout);
      this.pending.set(event.id, { frame, resolve, timer, refused: new Set() });
      for (const connection of this.connections)
        if (connection?.isUsable) connection.socket.send(frame);
    });
  }

  connect(relay) {
    let socket;
    try {
      socket = this.makeSocket(this.urls[relay]);
    } catch (error) {
      this.log(`${this.urls[relay]} could not be opened: ${error.message}`);
      return;
    }
    const connection = { socket, isUsable: false };
    this.connections[relay] = connection;
    socket.onopen = () => {
      if (this.connections[relay] !== connection) return;
      const since = Math.floor(this.now() / 1000) - 60;
      socket.send(JSON.stringify(['REQ', 'kannu', { kinds: [KIND], '#h': [this.roomId], since }]));
      connection.isUsable = true;
      for (const pending of this.pending.values()) socket.send(pending.frame);
    };
    socket.onmessage = (message) => this.take(relay, message.data);
    socket.onclose = () => this.drop(relay, socket, true);
    socket.onerror = () => this.drop(relay, socket, true);
  }

  async take(relay, text) {
    let message;
    try {
      message = readJson(text);
    } catch {
      return;
    }
    if (!Array.isArray(message)) return;
    const [type] = message;
    if (type === 'EVENT' && message[1] === 'kannu') {
      const event = message[2];
      const roomId = this.roomId;
      if (!event || typeof event.id !== 'string' || this.seen.has(event.id)) return;
      if (!(await isSound(event, roomId)) || this.seen.has(event.id) || roomId !== this.roomId)
        return;
      this.remember(event);
      this.onEvent?.(event);
    } else if (type === 'OK') {
      const [, id, took, reason] = message;
      if (took === true) this.settle(id, true);
      else {
        this.log(`${this.urls[relay]} refused ${String(id).slice(0, 8)}: ${reason}`);
        this.refuse(id, relay);
      }
    } else if (type === 'CLOSED') {
      this.drop(relay, this.connections[relay]?.socket, true);
    }
  }

  // Keeps an event's id while the room may take the event, so what a stranger sends to the room's
  // id does not pile up. One outside that time passes each time, and there only a leave counts,
  // which counts the same said twice.
  remember({ id, created_at: createdAt }) {
    const now = Math.floor(this.now() / 1000);
    if (Math.abs(now - this.forgotAt) >= MAX_EVENT_AGE) {
      this.forgotAt = now;
      for (const [seen, at] of this.seen) if (at < now - MAX_EVENT_AGE) this.seen.delete(seen);
    }
    if (Math.abs(now - createdAt) <= MAX_EVENT_AGE) this.seen.set(id, createdAt);
  }

  refuse(id, relay) {
    const pending = this.pending.get(id);
    if (!pending) return;
    pending.refused.add(relay);
    if (pending.refused.size >= this.urls.length) this.settle(id, false);
  }

  settle(id, took) {
    const pending = this.pending.get(id);
    if (!pending) return;
    this.pending.delete(id);
    clearTimeout(pending.timer);
    pending.resolve(took);
  }

  drop(relay, socket, retry) {
    const connection = this.connections[relay];
    if (!socket || connection?.socket !== socket) return;
    this.connections[relay] = null;
    socket.onopen = socket.onmessage = socket.onclose = socket.onerror = null;
    try {
      socket.close();
    } catch {}
    for (const id of [...this.pending.keys()]) this.refuse(id, relay);
    if (!retry || !this.roomId) return;
    this.log(`${this.urls[relay]} dropped`);
    const roomId = this.roomId;
    setTimeout(() => {
      if (this.roomId === roomId && !this.connections[relay]) this.connect(relay);
    }, this.retryDelay);
  }
}
