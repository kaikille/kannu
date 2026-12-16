// Runs the guests' page as a guest for a test whose host is one of the apps, such as the Linux
// relay test aGuestOnThePageTalksWithAHost:
//
//   node src/guest-page/tests/drive.mjs <code> <relay>[,<relay>...]
//
// It reads commands from stdin, one a line: "join <name>", "leave", "shot <name>" and "quit", and
// writes the page's state to stdout as one JSON line each time it changes. Its log goes to stderr.
//
// With KANNU_PAGE_BROWSER naming a Chrome binary, the page runs in that browser, headless, with a
// fresh profile, a fake microphone and the permission question answered, served from 127.0.0.1;
// "shot <name>" saves the page at 1440 by 730 as <name>.png in KANNU_PAGE_SHOTS. The page takes
// only relays on this machine from its address. Without a browser the page's own GuestRoom runs
// in Node over the same relays with an engine that has no WebRTC: what crosses the relays is
// the page's, the link and its sound are not.
import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { extname, join } from 'node:path';
import { createInterface } from 'node:readline';
import { fileURLToPath } from 'node:url';
import { Relays } from '../relays.js';
import { GuestRoom } from '../room.js';
import { openRoom, readCode, showCode } from '../signal.js';

const [code, relayList] = process.argv.slice(2);
if (!readCode(code ?? '') || !relayList) {
  process.stderr.write('usage: node drive.mjs <code> <relay>[,<relay>...]\n');
  process.exit(2);
}
const relays = relayList.split(',');
const log = (line) => process.stderr.write(`page: ${line}\n`);
let written = '';
const report = (state) => {
  const line = JSON.stringify(state);
  if (line === written) return;
  written = line;
  process.stdout.write(`${line}\n`);
};

class SilentLink {
  onState = () => {};
  async offer() {
    return 'v=0 (the page in Node has no WebRTC)';
  }
  async answer() {
    setTimeout(() => this.onState('connected'));
    return 'v=0 (the page in Node has no WebRTC)';
  }
  async accept() {
    setTimeout(() => this.onState('connected'));
  }
  setPlaying() {}
  close() {}
}

class SilentEngine {
  async start() {}
  stop() {}
  setMuted() {}
  makeLink() {
    return new SilentLink();
  }
}

function inNode() {
  const timings = {};
  const room = new GuestRoom({
    makeRelays: () => new Relays(relays, { log }),
    engine: new SilentEngine(),
    log,
    onChange: (state) => report(stateOf(state, timings, null)),
  });
  return {
    async join(name) {
      const started = performance.now();
      const opened = await openRoom(readCode(code));
      timings.openRoomMs = performance.now() - started;
      log(`opened the room in ${Math.round(timings.openRoomMs)} ms in Node`);
      await room.join(opened, name).catch((error) => log(`join failed: ${error.message}`));
    },
    leave: () => room.leave(),
    shot: async () => {},
    async quit() {
      room.leave();
      await new Promise((resolve) => setTimeout(resolve, 500));
    },
  };
}

// What the test reads of the page. The same function runs inside the browser, so it uses
// nothing from this file.
function stateOf(state, timings, counts) {
  return {
    phase: state.phase,
    ending: state.ending,
    deviceKey: state.deviceKey,
    isSilenced: state.isSilenced,
    devices: state.devices.map(({ name, isHost, state: link, isSilenced }) => ({
      name,
      isHost,
      state: link,
      isSilenced,
    })),
    received: counts?.received ?? 0,
    candidates: counts?.candidates ?? [],
    openRoomMs: timings.openRoomMs ?? null,
  };
}

const PAGE_DIR = fileURLToPath(new URL('..', import.meta.url));
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css' };

function servePage() {
  const server = createServer(async (request, response) => {
    const name = new URL(request.url, 'http://page').pathname.slice(1) || 'index.html';
    try {
      if (!/^[a-z-]+\.(html|js|css)$/.test(name)) throw new Error('not a file of the page');
      const body = await readFile(join(PAGE_DIR, name));
      response.writeHead(200, { 'content-type': `${TYPES[extname(name)]}; charset=utf-8` }).end(body);
    } catch {
      response.writeHead(404).end();
    }
  });
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(server)));
}

// The DevTools protocol over the pipe Chrome opens with --remote-debugging-pipe, so no port is
// open for anyone else on this machine.
class Devtools {
  constructor(input, output) {
    this.output = output;
    this.id = 0;
    this.waiting = new Map();
    let buffer = '';
    input.setEncoding('utf8');
    input.on('data', (chunk) => {
      buffer += chunk;
      for (let end = buffer.indexOf('\0'); end >= 0; end = buffer.indexOf('\0')) {
        const message = JSON.parse(buffer.slice(0, end));
        buffer = buffer.slice(end + 1);
        this.take(message);
      }
    });
  }

  take(message) {
    if (message.method === 'Runtime.exceptionThrown')
      log(`an exception in the page: ${message.params.exceptionDetails.exception?.description}`);
    const waiter = this.waiting.get(message.id);
    if (!waiter) return;
    this.waiting.delete(message.id);
    if (message.error) waiter.reject(new Error(`${message.error.message}`));
    else waiter.resolve(message.result);
  }

  send(method, params = {}, sessionId = undefined) {
    const id = ++this.id;
    this.output.write(`${JSON.stringify({ id, method, params, sessionId })}\0`);
    return new Promise((resolve, reject) => this.waiting.set(id, { resolve, reject }));
  }
}

// What the page shows the test: its room's state, the audio packets its links received and the
// kinds of address its candidates carry.
const READ_PAGE = `(async () => {
  const guest = window.kannuGuest;
  const stats = await guest.engine.stats();
  const kinds = new Set();
  for (const link of guest.engine.links)
    for (const line of (link.connection.localDescription?.sdp ?? '').split('\\r\\n')) {
      const address = line.startsWith('a=candidate:') ? line.split(' ')[4] : null;
      if (!address) continue;
      kinds.add(address.endsWith('.local') ? 'mdns' : /^(127\\.|::1$)/.test(address) ? 'loopback' : 'address');
    }
  return (${stateOf})(guest.room.state, guest.timings, { received: stats.received, candidates: [...kinds].sort() });
})()`;

async function inBrowser(binary) {
  const server = await servePage();
  const relayQuery = relays.map((url) => `relay=${encodeURIComponent(url)}`).join('&');
  const address = `http://127.0.0.1:${server.address().port}/index.html?${relayQuery}#${showCode(readCode(code))}`;
  const profile = mkdtempSync(join(tmpdir(), 'kannu-page-'));
  const chrome = spawn(
    binary,
    [
      '--headless=new',
      `--user-data-dir=${profile}`,
      '--password-store=basic',
      '--use-fake-device-for-media-stream',
      '--use-fake-ui-for-media-stream',
      '--allow-loopback-in-peer-connection',
      '--autoplay-policy=no-user-gesture-required',
      '--remote-debugging-pipe',
      '--no-first-run',
      '--no-default-browser-check',
      '--disable-background-networking',
      '--disable-component-update',
      '--disable-sync',
      '--window-size=1440,730',
      'about:blank',
    ],
    { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'] },
  );
  const exited = new Promise((resolve) => chrome.once('exit', resolve));
  const devtools = new Devtools(chrome.stdio[4], chrome.stdio[3]);
  const { targetId } = await devtools.send('Target.createTarget', { url: 'about:blank' });
  const { sessionId } = await devtools.send('Target.attachToTarget', { targetId, flatten: true });
  const page = (method, params) => devtools.send(method, params, sessionId);
  await page('Runtime.enable');
  await page('Emulation.setDeviceMetricsOverride', { width: 1440, height: 730, deviceScaleFactor: 1, mobile: false });
  await page('Page.navigate', { url: address });
  const evaluate = async (expression) => {
    const { result, exceptionDetails } = await page('Runtime.evaluate', {
      expression,
      awaitPromise: true,
      returnByValue: true,
      userGesture: true,
    });
    if (exceptionDetails) throw new Error(exceptionDetails.exception?.description ?? exceptionDetails.text);
    return result.value;
  };
  for (let tries = 0; !(await evaluate('Boolean(window.kannuGuest)')); tries++) {
    if (tries > 100) throw new Error('the page did not load');
    await new Promise((resolve) => setTimeout(resolve, 100));
  }
  log(`the page is up at ${address}`);
  let reading = false;
  const poll = setInterval(async () => {
    if (reading) return;
    reading = true;
    try {
      report(await evaluate(READ_PAGE));
    } catch (error) {
      log(`reading the page failed: ${error.message}`);
    } finally {
      reading = false;
    }
  }, 200);
  const shots = process.env.KANNU_PAGE_SHOTS;
  return {
    async join(name) {
      await evaluate(`document.getElementById('name').value = ${JSON.stringify(name)};
        document.getElementById('join').click(); true`);
    },
    leave: () => evaluate(`document.getElementById('leave').click(); true`),
    async shot(name) {
      if (!shots) return;
      const { data } = await page('Page.captureScreenshot', { format: 'png' });
      await mkdir(shots, { recursive: true });
      await writeFile(join(shots, `${name}.png`), Buffer.from(data, 'base64'));
      log(`saved ${name}.png`);
    },
    async quit() {
      clearInterval(poll);
      const lines = await evaluate('window.kannuGuest.lines').catch(() => []);
      for (const line of lines) log(`the page's log: ${line}`);
      await evaluate(`window.kannuGuest.room.leave(); true`).catch(() => {});
      await new Promise((resolve) => setTimeout(resolve, 500));
      await devtools.send('Browser.close').catch(() => {});
      await Promise.race([exited, new Promise((resolve) => setTimeout(resolve, 5000))]);
      if (chrome.exitCode === null) chrome.kill('SIGKILL');
      server.close();
      rmSync(profile, { recursive: true, force: true });
    },
  };
}

const browser = process.env.KANNU_PAGE_BROWSER;
const guest = browser ? await inBrowser(browser) : inNode();
log(browser ? `the page runs in ${browser}` : 'the page runs in Node, with no WebRTC');
let commands = Promise.resolve();
let quitting = false;
const quit = () => {
  if (quitting) return;
  quitting = true;
  commands = commands.then(() => guest.quit()).finally(() => process.exit(0));
};
const lines = createInterface({ input: process.stdin });
lines.on('line', (line) => {
  const [command, ...rest] = line.trim().split(' ');
  const argument = rest.join(' ');
  if (command === 'quit') return quit();
  const run = { join: () => guest.join(argument), leave: () => guest.leave(), shot: () => guest.shot(argument) }[command];
  if (!run) return log(`no such command: ${line}`);
  commands = commands.then(run).catch((error) => log(`${command} failed: ${error.message}`));
});
lines.on('close', quit);
