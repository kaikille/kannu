// A door in front of the tests' relay, on this computer, that a test can shut: every connection
// through it breaks and none is let in until it is opened again.
import net from 'node:net';

export async function openGate(relay) {
  const { hostname, port } = new URL(relay);
  const open = new Set();
  let isShut = false;
  const server = net.createServer((from) => {
    if (isShut) {
      from.destroy();
      return;
    }
    const to = net.connect(Number(port), hostname);
    for (const [one, other] of [[from, to], [to, from]]) {
      open.add(one);
      one.pipe(other);
      one.on('error', () => {});
      one.on('close', () => {
        open.delete(one);
        other.destroy();
      });
    }
  });
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  return {
    url: `ws://127.0.0.1:${server.address().port}`,
    shut() {
      isShut = true;
      for (const one of open) one.destroy();
    },
    open() {
      isShut = false;
    },
    close() {
      this.shut();
      server.close();
    },
  };
}
