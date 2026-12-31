// What is a link and where a day begins, with the texts of message_text_tests.cpp.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import test from 'node:test';
import { dayStarts, messageParts } from '../text.js';

function links(text) {
  const parts = messageParts(text);
  assert.equal(parts.map((part) => part.text).join(''), text);
  return Object.fromEntries(parts.filter((part) => part.address).map((part) => [part.text, part.address]));
}

test('an address written out opens as it reads', () => {
  const texts = [
    ['see https://example.com/a?b=c&d=e#f.', 'https://example.com/a?b=c&d=e#f'],
    ['(http://example.com:8080/x)', 'http://example.com:8080/x'],
    ['Https://example.com', 'Https://example.com'],
    ['https://en.wikipedia.org/wiki/Foo_(bar)', 'https://en.wikipedia.org/wiki/Foo_(bar)'],
    ['👩‍👩‍👧 https://example.com\nmoi', 'https://example.com'],
    ['have you seen (https://example.com/a?b=(c))?!', 'https://example.com/a?b=(c)'],
    ['”https://example.com/a/”, sanoi hän…', 'https://example.com/a/'],
    ['<https://example.com/a>', 'https://example.com/a'],
    ['[x](https://example.com/a).', 'https://example.com/a'],
    ['say "https://example.com/a" now', 'https://example.com/a'],
    ['https://example.com/%E4', 'https://example.com/%E4'],
    ['(https://example.com/a).Moi', 'https://example.com/a'],
    ['(https://a.fi/x_(y))-z', 'https://a.fi/x_(y)'],
    ['https://a.fi/x_(y)_z', 'https://a.fi/x_(y)_z'],
    ['_https://example.com/a_', 'https://example.com/a'],
    ['https://example.com/a_', 'https://example.com/a_'],
    ['見てhttps://example.com', 'https://example.com'],
    ['https://example.com/a、次', 'https://example.com/a'],
    ['https://example.com/a。次', 'https://example.com/a'],
    ['「https://example.com/a」を見て', 'https://example.com/a'],
    ['http://[2001:db8::1]:8080/a', 'http://[2001:db8::1]:8080/a'],
    ['https://my_host.example-1.com?q', 'https://my_host.example-1.com?q'],
  ];
  for (const [text, address] of texts) assert.deepEqual(links(text), { [address]: address });
});

test('an address beside another is a link of its own', () => {
  assert.deepEqual(
    messageParts('[eka](https://a.fi/x),[toka](https://a.fi/y)').map((part) => part.address ?? part.text),
    ['[eka](', 'https://a.fi/x', '),[toka](', 'https://a.fi/y', ')'],
  );
});

test('what an address cannot hold is shown as written', () => {
  const texts = [
    ['https://example.com/pää', 'https://example.com/p%C3%A4%C3%A4'],
    ['https://example.com/s?q=pää%20kipu', 'https://example.com/s?q=p%C3%A4%C3%A4%20kipu'],
    ['https://example.com/list?filter[]=a%20b', 'https://example.com/list?filter%5B%5D=a%20b'],
    ['https://example.com/#a#b', 'https://example.com/#a%23b'],
    ['https://example.com/\u2764\uFE0F', 'https://example.com/%E2%9D%A4%EF%B8%8F'],
    ['https://example.com/a\\b', 'https://example.com/a%5Cb'],
  ];
  for (const [text, address] of texts) assert.deepEqual(links(text), { [text]: address });
});

test('nothing but a web address is a link', () => {
  const texts = [
    '', 'example.com', 'www.example.com', 'a@example.com', 'mailto:a@example.com',
    'ftp://example.com/a', 'javascript:alert(1)', 'file:///etc/hosts', 'kannu://x',
    'tel:+358401234567', 'example.com/%FF', 'www.example.com/%E4', 'https://', 'https:///a',
    'https://...', 'https:example.com', 'xhttps://example.com', 'ähttps://example.com',
    '7https://example.com', '٣https://example.com', 'https://example.com/%zz',
    'https://example.com/100%', 'https://example.com:x', 'https://example.com:65536',
    'https://:80/a', 'https://[]/a', 'https://[::1', 'https://[::1]a',
  ];
  for (const text of texts) assert.deepEqual(links(text), {}, text);
});

// The first one's e is the Cyrillic letter, and those after it lead to evil.example.
test('an address that may read as another is no link', () => {
  const texts = [
    'https://\u0435xample.com', 'https://bank.example@evil.example/x',
    'https://bank.example:x@evil.example', 'https://bank.example\\@evil.example',
    'https://bank.example%2F@evil.example', 'https://bank.example%2Fx.evil.example',
    'https://example.com/a\u202Emoc', 'https://example.com/a\u200Fmoc', 'http://exämple.com',
    'https://\u0435xample.com/%FF', 'http://p\u0430ypal.com/%C3%28', 'https://example.com/ä%FF',
    'https://\u0435xample.com/ä%20',
  ];
  for (const text of texts) assert.deepEqual(links(text), {}, text);
});

// Drawn, one that opens evil.example can read as an address of bank.com.
test('what turns or hides the text leaves no link', () => {
  const texts = [
    'see \u202Ehttps://evil.example/moc.knab//:sptth', '\u2067moi\nhttps://evil.example',
    'https://evil.example \u2069', '\u200Fhttps://evil.example/\u05BE/https://bank.com/login',
    '\u200Fhttps://evil.example/\u07FA/https://bank.com/login',
    '\u200Fhttps://evil.example/\u0627/https://bank.com',
    '\u200Fhttps://evil.example/\uFB1D/https://bank.com',
    '\u200Fhttps://evil.example/\uFE8D/https://bank.com',
    '\u200Fhttps://evil.example/\u{10900}/https://bank.com',
    '\u200Fhttps://evil.example/\u{1E900}/https://bank.com',
    'https://evil.example/\u3164https://bank.com', 'https://evil.example/\uFFF9https://bank.com',
    'https://evil.example/\x01https://bank.com', 'https://evil.example/\u2800https://bank.com',
    'https://evil.example/\uFFFChttps://bank.com', 'https://evil.example/a\uFE0Fhttps://bank.com',
    'https://evil.example/1\uFE0Fhttps://bank.com',
  ];
  for (const text of texts) assert.deepEqual(links(text), {}, text);
});

test('a mark that turns only its line leaves the link', () => {
  for (const mark of ['\u200E', '\u200F', '\u061C'])
    assert.deepEqual(links(`${mark}https://example.com/a`), { 'https://example.com/a': 'https://example.com/a' });
});

test('half a character opens nothing', () => {
  assert.deepEqual(links('\ud800 https://a.fi/x \udc00'), { 'https://a.fi/x': 'https://a.fi/x' });
  assert.deepEqual(links('https://a.fi/\ud800'), {});
  assert.deepEqual(links('https://a\ud800.fi'), {});
});

test('only the first addresses of a long list are links', () => {
  const parts = messageParts('http://a '.repeat(150));
  assert.equal(parts.filter((part) => part.address).length, 100);
});

test('markdown stays as it was written', () => {
  assert.deepEqual(links('**bold** _it_ `code` [bank](https://evil.example/x) # one\n1. two'), {
    'https://evil.example/x': 'https://evil.example/x',
  });
});

// The longest text the default relay lets through is about 750000 bytes.
test('no text holds the page up', () => {
  const start = performance.now();
  const parts = [
    'https://a.bc/(', 'https://a.bc/)', 'https://', 'https://a@', 'https://ä', 'https://a.bc/\u0301',
    'http://a ', 'https://ä.fi ', 'http:/', '%FF)', '_https://a_', '%20', '.', 'https://a.bc/... ',
  ];
  for (const part of parts) links('https://a.bc/' + part.repeat(750000 / part.length));
  assert.ok(performance.now() - start < 20000);
});

// A date's day follows the time zone the program started in.
function startsIn(zone, times) {
  const script = `import { dayStarts } from ${JSON.stringify(new URL('../text.js', import.meta.url))};
    console.log(JSON.stringify(dayStarts(${JSON.stringify(times.map((sentAt) => ({ sentAt })))})));`;
  const { stdout, stderr } = spawnSync(process.execPath, ['--input-type=module', '-e', script], {
    env: { TZ: zone },
    encoding: 'utf8',
  });
  assert.equal(stderr, '');
  return JSON.parse(stdout);
}

test('each day of the reader\'s own time zone begins once', () => {
  const noon = 1798027200; // 2026-12-23T12:00:00Z
  const hour = 3600;
  const times = [noon - 15 * hour, noon - 14 * hour - 60, noon - 14 * hour, noon - hour];
  assert.deepEqual(startsIn('Europe/Helsinki', times), [true, false, true, false]);
  assert.deepEqual(startsIn('UTC', times), [true, false, false, true]);
});

test('a day begins once and never below a later one', () => {
  const day = 86400;
  assert.deepEqual(startsIn('UTC', [day, 2 * day, 0, 2 * day]), [true, true, false, false]);
  const newYear = 1735689600; // 2025-01-01T00:00:00Z, after a leap year
  assert.deepEqual(startsIn('UTC', [newYear - 1, newYear]), [true, true]);
  assert.deepEqual(dayStarts([{ sentAt: day, isSystem: true }, { sentAt: 0 }]), [false, true]);
});
