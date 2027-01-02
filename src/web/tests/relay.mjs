// A relay in the memory of a test: it keeps events, replaces those that replace each other, and
// answers what the page asks one, over sockets of its own making.
const isReplaced = (kind) => kind === 0 || kind === 3 || (kind >= 10000 && kind < 20000);

function fits(filter, event) {
  for (const [name, wanted] of Object.entries(filter)) {
    if (name === 'ids' && !wanted.includes(event.id)) return false;
    if (name === 'authors' && !wanted.includes(event.pubkey)) return false;
    if (name === 'kinds' && !wanted.includes(event.kind)) return false;
    if (name === 'since' && event.created_at < wanted) return false;
    if (name === 'until' && event.created_at > wanted) return false;
    if (name[0] === '#' && !event.tags.some(([tag, value]) => tag === name[1] && wanted.includes(value))) return false;
  }
  return true;
}

export class MemoryRelay {
  constructor() {
    this.events = [];
    this.sockets = new Set();
    // What a test sets: whether anyone reaches it, whether it answers, and the kinds it refuses.
    this.isUp = true;
    this.answers = true;
    this.refused = new Set();
  }

  makeSocket = () => {
    const socket = { asked: new Map(), send: (text) => this.take(socket, JSON.parse(text)), close: () => this.sockets.delete(socket) };
    setTimeout(() => {
      if (!this.isUp) return socket.onerror?.();
      this.sockets.add(socket);
      socket.onopen?.();
    }, 1);
    return socket;
  };

  say(socket, ...message) {
    if (this.answers) setTimeout(() => this.sockets.has(socket) && socket.onmessage?.({ data: JSON.stringify(message) }), 1);
  }

  take(socket, [type, id, ...filters]) {
    if (!this.sockets.has(socket)) throw new Error('the socket is closed');
    if (type === 'CLOSE') socket.asked.delete(id);
    if (type === 'REQ') {
      socket.asked.set(id, filters);
      const found = new Set();
      for (const filter of filters) {
        const fitting = this.events.filter((event) => fits(filter, event)).sort((a, b) => b.created_at - a.created_at);
        for (const event of fitting.slice(0, filter.limit ?? 500)) found.add(event);
      }
      for (const event of found) this.say(socket, 'EVENT', id, event);
      this.say(socket, 'EOSE', id);
    }
    if (type === 'EVENT') this.store(socket, id);
  }

  store(socket, event) {
    if (this.refused.has(event.kind)) return this.say(socket, 'OK', event.id, false, 'blocked: refused');
    this.say(socket, 'OK', event.id, true, '');
    if (!this.answers || this.events.some((one) => one.id === event.id)) return;
    const dOf = ({ tags }) => tags.find(([name]) => name === 'd')?.[1];
    const goes = (one) =>
      one.pubkey === event.pubkey &&
      ((one.kind === event.kind && (isReplaced(event.kind) || (event.kind >= 30000 && dOf(one) === dOf(event)))) ||
        (event.kind === 5 && event.tags.some(([name, value]) => name === 'e' && value === one.id)));
    this.events = [...this.events.filter((one) => !goes(one)), event];
    for (const other of this.sockets)
      for (const [id, filters] of other.asked)
        if (filters.some((filter) => fits(filter, event))) this.say(other, 'EVENT', id, event);
  }

  // Cuts every connection, and lets nobody in until `up`.
  down() {
    this.isUp = false;
    for (const socket of [...this.sockets]) {
      this.sockets.delete(socket);
      socket.onclose?.();
    }
  }

  up() {
    this.isUp = true;
  }
}
