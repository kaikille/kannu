// Starts the page: the browser's own store, lock and calls for the session, and the view on it. It
// does not start inside another page's frame, where that page could have a person press what they do
// not see: GitHub Pages sends no header that would forbid the frame.
import { BrowserEngine } from './engine.js';
import { Session } from './session.js';
import { View } from './view.js';

// For a test on one machine: a page served from this machine can be given a relay of it, and asks
// no other server then. It can show the messages too, which are hidden for now. Anywhere else the
// page's address changes nothing.
function settingsFor({ hostname, search }) {
  const query = new URLSearchParams(search);
  const relay = query.get('relay') ?? '';
  const isHere = hostname === 'localhost' || hostname === '127.0.0.1';
  if (!isHere || !/^ws:\/\/127\.0\.0\.1:\d+$/.test(relay)) return {};
  return {
    settings: { home: [relay], lookup: [], allowsLoopback: true, showsMessages: query.has('messages') },
    engine: { iceServers: [] },
  };
}

// Resolves once this tab alone has the account, and holds that until the tab goes.
const lock = (whenBusy) =>
  new Promise((resolve, reject) => {
    const hold = () => {
      resolve();
      return new Promise(() => {});
    };
    navigator.locks
      .request('kannu-web', { ifAvailable: true }, (held) => {
        if (held) return hold();
        whenBusy();
        navigator.locks.request('kannu-web', hold).catch(reject);
        return undefined;
      })
      .catch(reject);
  });

// An invite link is this page's address with the link after its #, which a browser sends to no
// server. A tab that finds the account in another one hands the link over to that tab.
function makeAddress(open) {
  const links = new BroadcastChannel('kannu-web-links');
  const own = () => `${location.origin}${location.pathname}${location.search}`;
  const address = {
    base: own(),
    link: () => location.hash.slice(1),
    clear: () => history.replaceState(null, '', own()),
    hand: (link) => {
      links.postMessage(link);
      address.clear();
    },
  };
  links.onmessage = ({ data }) => open(String(data));
  addEventListener('hashchange', () => open(address.link()));
  return address;
}

// A browser that blocks what sites keep throws at the first look at it. The session says so.
function kept(name) {
  try {
    return window[name];
  } catch {
    return null;
  }
}

function start() {
  const { settings, engine } = settingsFor(location);
  let view = null;
  const session = new Session({
    lock,
    marks: kept('localStorage'),
    address: makeAddress((link) => session.openLink(link)),
    keeping: navigator.storage,
    engine: new BrowserEngine(engine),
    databases: kept('indexedDB'),
    settings,
    log: (line) => console.debug(line),
    onChange: (state) => view.draw(state),
    onEnter: (group) => view.enter(group),
  });
  view = new View({
    session,
    root: document.getElementById('page'),
    dialogs: document.getElementById('dialogs'),
  });
  view.start();

  addEventListener('online', () => session.wake());
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'visible') session.wake();
    else session.hide();
  });
  addEventListener('pagehide', () => session.leavePage());
  navigator.mediaDevices?.addEventListener('devicechange', () => {
    session.microphonesChanged();
    view.findDevices();
  });
  session.start();
}

if (window.top === window) start();
