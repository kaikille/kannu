// The guests' page: reads the code, asks for a name, and joins the room with sound alone.
import { BrowserEngine } from './engine.js';
import { DEFAULT_RELAYS, Relays } from './relays.js';
import { GuestRoom } from './room.js';
import { openRoom, readCode, showCode } from './signal.js';

const TEXTS = {
  badCode: 'That is not a room code. A code has 10 letters and digits, such as k7qm2-xpd9f.',
  noName: 'Type the name the room shows for you.',
  opening: 'Opening the room...',
  joining: 'Joining...',
  noMicrophone: 'The page got no microphone. Allow it in the browser, then join again.',
  noRelay: "No relay took the room's events. Check the connection and try again.",
  ended: 'A member ended the room.',
  removed: 'A member removed you from the room.',
  over: 'No member of the group is in this room, so it is over for now.',
  member: 'A member',
  guest: 'A guest',
  memberMark: 'Member of the group',
  states: { connecting: 'Connecting', connected: 'Connected', failed: 'Could not connect' },
  mutedMark: 'Muted by a member',
  mute: 'Mute',
  unmute: 'Unmute',
};

// A relay on this machine only, for the tests: the page's own address never names another. A test
// run asks no STUN server either, so it tells no one the machine's address.
function testRelays() {
  const asked = new URLSearchParams(location.search).getAll('relay');
  return asked.filter((url) => /^ws:\/\/(127\.0\.0\.1|localhost)(:\d+)?\/?$/.test(url));
}|localhost)(:\d+)?\/?$/.test(url));
  return local.length ? local : DEFAULT_RELAYS;
}

const $ = (id) => document.getElementById(id);
const lines = [];
const log = (line) => {
  lines.push(`${new Date().toISOString()} ${line}`);
  if (lines.length > 500) lines.shift();
};

const tested = testRelays();
const urls = tested.length ? tested : DEFAULT_RELAYS;
const engine = new BrowserEngine(tested.length ? { iceServers: [] } : {});
const room = new GuestRoom({
  makeRelays: () => new Relays(urls, { log }),
  engine,
  log,
  onChange: (state) => show(state),
});
const timings = {};
window.kannuGuest = { room, engine, lines, timings, relays: urls };

function showError(text) {
  $('error').textContent = text;
  $('error').hidden = !text;
}

function show(state) {
  const isIn = state.phase !== 'out';
  $('entry').hidden = isIn;
  $('room').hidden = state.phase !== 'in';
  $('join').disabled = isIn;
  $('mute').textContent = state.isMuted ? TEXTS.unmute : TEXTS.mute;
  $('mute').setAttribute('aria-pressed', String(state.isMuted));
  $('silenced').hidden = !state.isSilenced;
  $('ending').textContent = state.ending ? TEXTS[state.ending] : '';
  $('ending').hidden = !state.ending;
  $('nobody').hidden = state.devices.length > 0;
  const list = $('devices');
  list.replaceChildren(
    ...state.devices.map((device) => {
      const item = document.createElement('li');
      const name = document.createElement('span');
      name.className = 'name';
      name.textContent = device.name || (device.isHost ? TEXTS.member : TEXTS.guest);
      const details = [TEXTS.states[device.state]];
      if (device.isHost) details.unshift(TEXTS.memberMark);
      if (device.isSilenced) details.push(TEXTS.mutedMark);
      const detail = document.createElement('span');
      detail.className = 'detail';
      detail.textContent = details.join(', ');
      item.append(name, detail);
      return item;
    }),
  );
}

async function join(event) {
  event.preventDefault();
  showError('');
  const code = readCode($('code').value);
  const name = $('name').value.trim();
  if (!code) return showError(TEXTS.badCode);
  if (!name) return showError(TEXTS.noName);
  $('join').disabled = true;
  $('status').textContent = TEXTS.opening;
  try {
    const started = performance.now();
    const opened = await openRoom(code);
    timings.openRoomMs = performance.now() - started;
    log(`opened the room in ${Math.round(timings.openRoomMs)} ms`);
    $('status').textContent = TEXTS.joining;
    await room.join(opened, name);
  } catch (error) {
    log(`join failed: ${error.name}: ${error.message}`);
    const microphone = ['NotAllowedError', 'NotFoundError', 'NotReadableError'].includes(error.name);
    showError(microphone ? TEXTS.noMicrophone : TEXTS.noRelay);
    $('join').disabled = false;
  } finally {
    $('status').textContent = '';
  }
}

const fromAddress = readCode(decodeURIComponent(location.hash.slice(1)));
if (fromAddress) {
  $('code').value = showCode(fromAddress);
  $('code-field').hidden = true;
  $('room-code').textContent = showCode(fromAddress);
}
$('entry').addEventListener('submit', join);
$('mute').addEventListener('click', () => room.setMuted(!room.state.isMuted));
$('leave').addEventListener('click', () => room.leave());
addEventListener('pagehide', () => room.leave());
show(room.state);
