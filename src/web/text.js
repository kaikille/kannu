// What is a link in a message, and above which messages a date stands. Both are rules of "The chat"
// in src/docs/design.md, which message_text.cpp has for Linux and Windows.
const MOST_LINKS = 100;

// These embed, override or isolate the direction of the text after them, addresses too.
const TURNS = /[\u202a-\u202e\u2066-\u2069]/u;
const SCHEME = /https?:\/\//gi;
const LATIN_OR_DIGIT = /[\p{Script=Latin}\p{Nd}]$/u;
const ENDS = /[\p{White_Space}<>"\u3001\u3002\u300c\u300d]/gu;
const LEFT_OUT = /[.,;:!?'[\p{P}--[\0-\x7f]]]/v;
const HOST = /^(?:\[[0-9a-f:.]{2,}\]|[a-z0-9._-]+)(?::(\d+))?$/i;
// What turns the direction of the text beside it, or shows nothing.
const HIDES =
  /[\p{Cc}\p{Cf}\p{Default_Ignorable_Code_Point}\u0590-\u08ff\ufb1d-\ufdff\ufe70-\ufeff\u{10800}-\u{10fff}\u{1e800}-\u{1efff}\u2800\ufffc]/u;
// Asks for the coloured picture of the emoji before it.
const EMOJI_FORM = /([^\0-\x7f])\ufe0f/gu;

// A message's text as it was written, in parts { text, address }. The text is another person's, so
// only an http or https address that is written out in full and opens as it reads has an `address`.
export function messageParts(text) {
  const parts = [];
  // Where the part begins that is not in the list yet, and where the last address ended.
  let rest = 0;
  let last = 0;
  const addPlain = (end) => {
    if (end > rest) parts.push({ text: text.slice(rest, end), address: null });
    rest = end;
  };
  let found = TURNS.test(text) ? MOST_LINKS : 0;
  SCHEME.lastIndex = 0;
  for (let match; found < MOST_LINKS && (match = SCHEME.exec(text)); ) {
    const at = match.index;
    const before = at > last ? text.slice(Math.max(last, at - 2), at) : '';
    if (LATIN_OR_DIGIT.test(before)) {
      SCHEME.lastIndex = at + 1;
      continue;
    }
    found += 1;
    const shown = addressAt(text, at, before.endsWith('_'));
    const address = opened(shown, match[0].length);
    if (address !== null) {
      addPlain(at);
      parts.push({ text: shown, address });
      rest = at + shown.length;
    }
    last = SCHEME.lastIndex = at + shown.length;
  }
  addPlain(text.length);
  return parts;
}

// The address that begins there, without the sentence around it: it ends at a closing bracket that
// was not opened in it, and before the punctuation at its end. One between underscores, which other
// chat apps draw slanted, ends before those.
function addressAt(text, start, isSlanted) {
  ENDS.lastIndex = start;
  const stop = ENDS.exec(text)?.index ?? text.length;
  const open = { ')': 0, ']': 0, '}': 0 };
  let end = start;
  for (let at = start; at < stop; ) {
    const character = String.fromCodePoint(text.codePointAt(at));
    if (character === '(') open[')'] += 1;
    if (character === '[') open[']'] += 1;
    if (character === '{') open['}'] += 1;
    if (character in open && --open[character] < 0) break;
    at += character.length;
    if (!LEFT_OUT.test(character) && !(isSlanted && character === '_')) end = at;
  }
  return text.slice(start, end);
}

// What opens at an address written like this, or null when it would not open as it reads. A letter
// outside ASCII in the host can look like another one, and a user name before an @ like the
// address of another site.
function opened(text, schemeLength) {
  const host = text.slice(schemeLength).split(/[/?#]/, 1)[0];
  const [isHost, port = 0] = HOST.exec(host) ?? [];
  if (!isHost || port > 65535) return null;
  if (HIDES.test(text.replace(EMOJI_FORM, (all, one) => (/\p{Emoji}/u.test(one) ? one : all))))
    return null;
  const hostEnd = schemeLength + host.length;
  const path = text.slice(hostEnd);
  if (/%(?![0-9a-f]{2})/i.test(path)) return null;
  const fragment = path.indexOf('#');
  try {
    const written = path.replace(/[^a-z0-9!$&'()*+,\-./:;=?@_~%]/giu, (one, at) =>
      one === '#' && at === fragment ? one : escaped(one),
    );
    // Escapes that are no UTF-8 stay as they were written, and only where nothing else changed.
    if (written !== path) decodeURIComponent(written);
    return text.slice(0, hostEnd) + written;
  } catch {
    return null;
  }
}

function escaped(character) {
  const code = character.charCodeAt(0);
  if (code >= 0x80) return encodeURIComponent(character);
  return `%${code.toString(16).toUpperCase().padStart(2, '0')}`;
}

// Whether a date stands above each of these messages, in their order: above the first of a day
// later than every day before it, by the reader's own calendar. The group's own events begin none.
export function dayStarts(messages) {
  let latest = -Infinity;
  return messages.map(({ sentAt, isSystem }) => {
    if (isSystem) return false;
    const at = new Date(sentAt * 1000);
    const day = at.getFullYear() * 400 + at.getMonth() * 32 + at.getDate();
    const isLater = day > latest;
    if (isLater) latest = day;
    return isLater;
  });
}
