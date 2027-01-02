// Runs the page in headless Chrome or Firefox: Chrome over the DevTools protocol on a pipe, Firefox
// over WebDriver BiDi on a port of this computer. Both get a fresh profile, a microphone and a camera
// they make up themselves and no sound, and closed-off.sh leaves them no screen, no network, no camera
// and a sound server of their own that plays nowhere.
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { until, wait } from './peers.mjs';

export const program = process.env.KANNU_TEST_BROWSER;
export const isFirefox = /firefox/i.test(program ?? '');

const CHROME = [
  '--headless=new',
  '--password-store=basic',
  '--use-fake-device-for-media-stream',
  '--use-fake-ui-for-media-stream',
  '--mute-audio',
  '--allow-loopback-in-peer-connection',
  '--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1, EXCLUDE localhost',
  '--remote-debugging-pipe',
  '--no-first-run',
  '--no-default-browser-check',
  '--disable-background-networking',
  '--disable-component-update',
  '--disable-sync',
  '--window-size=1440,730',
];
const FIREFOX = {
  'media.navigator.streams.fake': true,
  'media.navigator.permission.disabled': true,
  'media.volume_scale': '0.0',
  'media.peerconnection.ice.loopback': true,
  // Answers the question that a person gets when a page asks to keep its data.
  'dom.storageManager.prompt.testing': true,
  'dom.storageManager.prompt.testing.allow': true,
  // Everything but this computer goes to a proxy that is not there.
  'network.proxy.type': 1,
  'network.proxy.http': '127.0.0.1',
  'network.proxy.http_port': 9,
  'network.proxy.ssl': '127.0.0.1',
  'network.proxy.ssl_port': 9,
  'app.update.enabled': false,
  'browser.shell.checkDefaultBrowser': false,
  'datareporting.policy.dataSubmissionEnabled': false,
  'toolkit.telemetry.reportingpolicy.firstRun': false,
};

// Runs in every page before its own scripts: keeps what a test reads that the page does not show.
function watch() {
  const seen = { connections: [], asked: [], streams: [], cameras: [], players: [], gains: [], violations: [] };
  Object.defineProperty(window, 'seenByTest', { value: seen });
  const Connection = window.RTCPeerConnection;
  window.RTCPeerConnection = class extends Connection {
    constructor(...settings) {
      super(...settings);
      seen.connections.push(this);
    }
  };
  const Player = window.Audio;
  window.Audio = function () {
    const player = new Player();
    seen.players.push(player);
    return player;
  };
  const makeGain = AudioContext.prototype.createGain;
  AudioContext.prototype.createGain = function () {
    const gain = makeGain.call(this);
    seen.gains.push(gain);
    return gain;
  };
  if (navigator.mediaDevices) {
    const open = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
    navigator.mediaDevices.getUserMedia = async (wanted) => {
      const stream = await open(wanted);
      if (wanted.video) seen.cameras.push(stream);
      else {
        seen.asked.push(wanted.audio);
        seen.streams.push(stream);
      }
      return stream;
    };
  }
  addEventListener('securitypolicyviolation', ({ violatedDirective, blockedURI, sample }) =>
    seen.violations.push(`${violatedDirective} ${blockedURI} ${sample}`),
  );
}

// The two protocols answer a numbered request with its number, and tell of events without one.
class Requests {
  constructor(send, onEvent) {
    Object.assign(this, { send, onEvent, last: 0, waiting: new Map() });
  }

  ask(method, params = {}, more = {}) {
    const id = ++this.last;
    this.send(JSON.stringify({ id, method, params, ...more }));
    return new Promise((resolve, reject) => this.waiting.set(id, { resolve, reject, method }));
  }

  take(line) {
    const message = JSON.parse(line);
    const asked = this.waiting.get(message.id);
    if (!asked) return this.onEvent(message);
    this.waiting.delete(message.id);
    const { error } = message;
    if (!error) return asked.resolve(message.result);
    return asked.reject(new Error(`${asked.method}: ${error.message ?? `${error} ${message.message}`}`));
  }
}

function start(options, profile, stdio) {
  const sound = process.env.KANNU_TEST_SOUND ?? 'unix:/nowhere';
  const env = { ...process.env, PULSE_SERVER: sound, PIPEWIRE_REMOTE: 'nowhere' };
  for (const name of ['DISPLAY', 'WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS']) delete env[name];
  // A home of its own too, so that nothing of the person's browser is read or written.
  return spawn(program, options, { stdio, env: { ...env, HOME: profile } });
}

export class Browser {
  // `profile` is an earlier browser's, to open it again.
  static async open({ profile = fs.mkdtempSync(path.join(os.tmpdir(), 'kannu-web-')) } = {}) {
    const browser = new Browser();
    browser.profile = profile;
    browser.pages = new Map();
    await (isFirefox ? browser.startFirefox() : browser.startChrome());
    return browser;
  }

  async startChrome() {
    this.process = start([...CHROME, `--user-data-dir=${this.profile}`, 'about:blank'], this.profile, [
      'ignore', 'ignore', 'ignore', 'pipe', 'pipe',
    ]);
    const [, , , out, back] = this.process.stdio;
    this.requests = new Requests(
      (text) => out.write(`${text}\0`),
      (event) => this.pages.get(event.sessionId)?.chromeEvent(event),
    );
    let rest = '';
    back.setEncoding('utf8');
    back.on('data', (chunk) => {
      const lines = (rest + chunk).split('\0');
      rest = lines.pop();
      for (const line of lines) this.requests.take(line);
    });
    const { product } = await this.requests.ask('Browser.getVersion');
    this.version = product;
  }

  async startFirefox() {
    const lines = Object.entries(FIREFOX).map(
      ([name, value]) => `user_pref(${JSON.stringify(name)}, ${JSON.stringify(value)});`,
    );
    fs.writeFileSync(path.join(this.profile, 'user.js'), `${lines.join('\n')}\n`);
    this.process = start(
      ['--headless', '--no-remote', '--profile', this.profile, '--remote-debugging-port', '0'],
      this.profile,
      ['ignore', 'ignore', 'pipe'],
    );
    const address = await new Promise((resolve, reject) => {
      readline.createInterface({ input: this.process.stderr }).on('line', (line) => {
        const found = /WebDriver BiDi listening on (ws:\S+)/.exec(line);
        if (found) resolve(found[1]);
      });
      this.process.once('exit', (code) => reject(new Error(`Firefox ended with ${code}`)));
    });
    const socket = new WebSocket(`${address}/session`);
    await new Promise((resolve, reject) => Object.assign(socket, { onopen: resolve, onerror: reject }));
    this.requests = new Requests(
      (text) => socket.send(text),
      (event) => this.pages.get(event.params?.source?.context)?.firefoxEvent(event),
    );
    socket.onmessage = ({ data }) => this.requests.take(data);
    const { capabilities } = await this.requests.ask('session.new', { capabilities: {} });
    this.version = `${capabilities.browserName} ${capabilities.browserVersion}`;
    await this.requests.ask('session.subscribe', { events: ['log.entryAdded'] });
    await this.requests.ask('script.addPreloadScript', { functionDeclaration: watch.toString() });
  }

  // A page with a storage of its own, unless it is the browser's own one, which its profile keeps.
  async page(address, { isApart = false } = {}) {
    const page = new Page(this, address);
    await (isFirefox ? page.openInFirefox(isApart) : page.openInChrome(isApart));
    await page.go(address);
    return page;
  }

  // Ends the browser as a person does, so that its profile is written out.
  async close() {
    const over = new Promise((resolve) => this.process.once('exit', resolve));
    this.requests.ask(isFirefox ? 'browser.close' : 'Browser.close').catch(() => {});
    const late = setTimeout(() => this.process.kill('SIGKILL'), 15000);
    await over;
    clearTimeout(late);
  }

  async remove() {
    if (this.process.exitCode === null) await this.close();
    fs.rmSync(this.profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
  }
}

class Page {
  constructor(browser, address) {
    Object.assign(this, { browser, address, problems: [] });
  }

  ask(method, params) {
    const more = this.session ? { sessionId: this.session } : {};
    return this.browser.requests.ask(method, params, more);
  }

  async openInChrome(isApart) {
    const { requests, pages } = this.browser;
    const { browserContextId } = isApart ? await requests.ask('Target.createBrowserContext') : {};
    const { targetId } = await requests.ask('Target.createTarget', { url: 'about:blank', browserContextId });
    const { sessionId } = await requests.ask('Target.attachToTarget', { targetId, flatten: true });
    Object.assign(this, { target: targetId, session: sessionId, browserContextId });
    pages.set(sessionId, this);
    for (const domain of ['Page', 'Runtime', 'Log']) await this.ask(`${domain}.enable`);
    await this.ask('Page.addScriptToEvaluateOnNewDocument', { source: `(${watch})()` });
  }

  async openInFirefox(isApart) {
    const { requests, pages } = this.browser;
    const { userContext } = isApart ? await requests.ask('browser.createUserContext') : {};
    const { context } = await requests.ask('browsingContext.create', {
      type: 'tab',
      ...(isApart ? { userContext } : {}),
    });
    Object.assign(this, { target: context, userContext });
    pages.set(context, this);
    await this.resize(1440, 730);
  }

  chromeEvent({ method, params }) {
    if (method === 'Runtime.exceptionThrown') {
      const { exception, text } = params.exceptionDetails;
      this.problems.push(exception?.description ?? text);
    }
    if (method === 'Log.entryAdded' && params.entry.level === 'error') this.problems.push(params.entry.text);
  }

  firefoxEvent({ method, params }) {
    if (method === 'log.entryAdded' && params.level === 'error') this.problems.push(params.text);
  }

  async go(address) {
    if (isFirefox)
      await this.ask('browsingContext.navigate', { context: this.target, url: address, wait: 'complete' });
    else {
      const left = await this.run(() => performance.timeOrigin);
      const { loaderId } = await this.ask('Page.navigate', { url: address });
      // Nothing loads where only the part after the # is new.
      if (!loaderId) return;
      await until('the page has loaded', () =>
        this.run((was) => document.readyState === 'complete' && performance.timeOrigin !== was, left).catch(() => false),
      );
    }
  }

  async reload() {
    if (isFirefox) return this.ask('browsingContext.reload', { context: this.target, wait: 'complete' });
    await this.run(() => void (window.isOld = true));
    await this.ask('Page.reload');
    return until('the page has loaded again', () =>
      this.run(() => !window.isOld && document.readyState === 'complete').catch(() => false),
    );
  }

  // Runs a function in the page. What it takes and gives is JSON.
  async run(work, ...args) {
    const expression = `(async () => JSON.stringify(await (${work})(...${JSON.stringify(args)})))()`;
    let text;
    if (isFirefox) {
      const { type, result, exceptionDetails } = await this.ask('script.evaluate', {
        expression,
        target: { context: this.target },
        awaitPromise: true,
        userActivation: true,
      });
      if (type === 'exception') throw new Error(exceptionDetails.text);
      text = result.value;
    } else {
      const { result, exceptionDetails } = await this.ask('Runtime.evaluate', {
        expression,
        awaitPromise: true,
        returnByValue: true,
        userGesture: true,
      });
      if (exceptionDetails) throw new Error(exceptionDetails.exception?.description ?? exceptionDetails.text);
      text = result.value;
    }
    return text === undefined ? undefined : JSON.parse(text);
  }

  // Waits for the text to be on the page, as a person sees it.
  sees(text, seconds) {
    return until(
      `the page shows "${text}"`,
      () => this.run((wanted) => document.body.innerText.includes(wanted), text),
      seconds,
    );
  }

  text() {
    return this.run(() => document.body.innerText);
  }

  // Presses what has the text, or that name for a screen reader, or the row of the chat of that name,
  // with a click of the mouse where it is: something that is covered, switched off or out of sight
  // cannot be pressed.
  async press(text, seconds) {
    const place = await until(
      `"${text}" can be pressed`,
      () =>
        this.run((wanted) => {
          for (const one of document.querySelectorAll('button, summary, label, a, [aria-label]')) {
            const names = [one.innerText?.trim(), one.ariaLabel, one.matches('.row') && one.querySelector('.name').innerText];
            if (!names.includes(wanted)) continue;
            if (one.disabled) continue;
            one.scrollIntoView({ block: 'nearest' });
            const { x, y, width, height } = one.getBoundingClientRect();
            const middle = { x: x + width / 2, y: y + height / 2 };
            if (width && one.contains(document.elementFromPoint(middle.x, middle.y))) return middle;
          }
          return null;
        }, text),
      seconds,
    );
    await this.click(place);
  }

  async click({ x, y }) {
    if (isFirefox) {
      const actions = [
        { type: 'pointerMove', x: Math.round(x), y: Math.round(y) },
        { type: 'pointerDown', button: 0 },
        { type: 'pointerUp', button: 0 },
      ];
      await this.ask('input.performActions', {
        context: this.target,
        actions: [{ type: 'pointer', id: 'mouse', actions }],
      });
      return;
    }
    for (const type of ['mousePressed', 'mouseReleased'])
      await this.ask('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: 1 });
  }

  // Types into what has the focus. A line break is a press of Enter.
  async type(text) {
    for (const [at, line] of text.split('\n').entries()) {
      if (at > 0) await this.key('Enter');
      if (!line) continue;
      if (isFirefox) await this.keys([...line].flatMap((value) => [{ type: 'keyDown', value }, { type: 'keyUp', value }]));
      else await this.ask('Input.insertText', { text: line });
    }
  }

  async key(name) {
    const code = { Enter: ['\r', 13, '\uE006'], Escape: ['', 27, '\uE00C'] }[name];
    if (isFirefox) return this.keys([{ type: 'keyDown', value: code[2] }, { type: 'keyUp', value: code[2] }]);
    const key = { key: name, code: name, windowsVirtualKeyCode: code[1] };
    await this.ask('Input.dispatchKeyEvent', { type: 'keyDown', text: code[0], ...key });
    return this.ask('Input.dispatchKeyEvent', { type: 'keyUp', ...key });
  }

  keys(actions) {
    return this.ask('input.performActions', {
      context: this.target,
      actions: [{ type: 'key', id: 'keyboard', actions }],
    });
  }

  resize(width, height) {
    if (isFirefox)
      return this.ask('browsingContext.setViewport', { context: this.target, viewport: { width, height } });
    return this.ask('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
  }

  async picture(file, width = 1440, height = 730) {
    await this.resize(width, height);
    await wait(300);
    const { data } = isFirefox
      ? await this.ask('browsingContext.captureScreenshot', { context: this.target })
      : await this.ask('Page.captureScreenshot', { format: 'png' });
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, Buffer.from(data, 'base64'));
    await this.resize(1440, 730);
  }

  // Puts an empty tab in front of the page in its window, as a person who goes on to another one does.
  async hide() {
    const { requests } = this.browser;
    if (isFirefox) {
      const { context } = await requests.ask('browsingContext.create', {
        type: 'tab',
        referenceContext: this.target,
      });
      this.cover = context;
    } else {
      const { browserContextId } = this;
      const { targetId } = await requests.ask('Target.createTarget', { url: 'about:blank', browserContextId });
      this.cover = targetId;
      await requests.ask('Target.activateTarget', { targetId });
    }
    await until('the page is hidden', () => this.run(() => document.visibilityState === 'hidden'));
  }

  async show() {
    const { requests } = this.browser;
    if (isFirefox) await requests.ask('browsingContext.close', { context: this.cover });
    else await requests.ask('Target.closeTarget', { targetId: this.cover });
    await this.comeForward();
  }

  // Brings the page in front of the browser's others.
  async comeForward() {
    const { requests } = this.browser;
    if (isFirefox) await requests.ask('browsingContext.activate', { context: this.target });
    else await requests.ask('Target.activateTarget', { targetId: this.target });
    await until('the page is shown', () => this.run(() => document.visibilityState === 'visible'));
  }
}
