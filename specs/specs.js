// Opens the level behind a link under the text that links it, and closes it again. Each step is an
// entry in the browser's history with the address of the level opened last, so Back goes a level
// up and the address can be shared. Without this script every link leads to the level's own page.

const SITE = new URL('.', document.currentScript.src);
const BLOCKS = 'p, ul, ol, pre, table, figure, blockquote, div';

const saved = history.state;
const elsewhere = Boolean(saved?.open) && saved.start !== location.pathname;
if (elsewhere) document.documentElement.classList.add('restoring');

const pages = new Map();
let start = saved?.start ?? location.pathname;
let open = [];

// One step at a time, so that a slow page cannot land in what a later step has already changed.
let steps = Promise.resolve();
function next(step) {
  steps = steps.then(step).catch(console.error);
}

function read(address) {
  if (!pages.has(address)) {
    pages.set(address, fetch(address).then(async (response) => {
      if (!response.ok) throw new Error(`${response.status} for ${address}`);
      const page = new DOMParser().parseFromString(await response.text(), 'text/html');
      for (const link of page.querySelectorAll('main a')) {
        link.href = new URL(link.getAttribute('href'), address).href;
      }
      return page.querySelector('main');
    }));
    pages.get(address).catch(() => pages.delete(address));
  }
  return pages.get(address);
}

// Marks the levels that cross the top of the window, whose bars stick there on top of each other.
const atTop = new IntersectionObserver((entries) => {
  for (const { target, isIntersecting } of entries) target.classList.toggle('stuck', isIntersecting);
}, { rootMargin: '0px 0px -100% 0px' });

function levelOf(element) {
  return element.closest('.level.open') ?? document.querySelector('main');
}

function linkWithKey(key) {
  return document.querySelector(`a[data-key="${key}"]`);
}

function levelWithKey(key) {
  return document.querySelector(`.level.open[data-level="${key}"]`);
}

function prepare(text, key, depth) {
  const above = new Set([new URL(start, location.href).href]);
  for (let level = levelOf(text); level.matches('.level'); level = levelOf(level.parentElement)) {
    above.add(level.querySelector('.bar a').href);
  }
  text.querySelectorAll('a.spec').forEach((link, index) => {
    if (above.has(link.href)) {
      link.classList.add('above');
      return;
    }
    link.dataset.key = key ? `${key}.${index}` : `${index}`;
    link.setAttribute('aria-expanded', 'false');
  });
  for (const bar of text.querySelectorAll('.bar')) bar.ariaLevel = depth + 2;
  drawDiagrams(text);
}

// The place under the block of text that holds the link: in a table a row of its own, in a list
// item before the item's own list.
function seat(level, link) {
  const cell = link.closest('td, th');
  if (cell && levelOf(link).contains(cell)) {
    const row = document.createElement('tr');
    row.className = 'under';
    row.setAttribute('role', 'row');
    const wide = row.insertCell();
    wide.setAttribute('role', 'cell');
    wide.colSpan = cell.parentElement.cells.length;
    wide.append(level);
    cell.parentElement.parentElement.insertBefore(row, after(cell.parentElement, link));
    return;
  }
  let block = link;
  while (!block.parentElement.matches('.text, li, blockquote')) block = block.parentElement;
  if (!block.matches(BLOCKS)) {
    while (block.nextSibling && !block.nextSibling.matches?.(BLOCKS)) block = block.nextSibling;
  }
  block.parentElement.insertBefore(level, after(block, link));
}

// What follows the block, past the levels opened from links that stand before this one in it.
function after(block, link) {
  let next = block.nextSibling;
  for (;;) {
    let level = next;
    while (level && level.nodeType !== Node.ELEMENT_NODE) level = level.nextSibling;
    const linked = level?.matches('.under') ? level.querySelector('.linked') : level;
    if (!linked?.matches('.linked')) return next;
    const opener = linkWithKey(linked.dataset.level);
    if (link.compareDocumentPosition(opener) & Node.DOCUMENT_POSITION_FOLLOWING) return next;
    next = level.nextSibling;
  }
}

async function openLevel(link) {
  link.setAttribute('aria-busy', 'true');
  let page;
  try {
    page = await read(link.href);
  } finally {
    link.removeAttribute('aria-busy');
  }
  const { key } = link.dataset;
  if (!link.isConnected || open.includes(key)) return;
  const depth = key.split('.').length;
  const text = page.querySelector('.text').cloneNode(true);
  let level = link.parentElement.matches('.bar') && link.closest('.level');
  if (!level) {
    level = document.createElement('div');
    level.className = 'level linked';
    const bar = document.createElement(`h${Math.min(depth + 1, 6)}`);
    bar.className = 'bar';
    bar.ariaLevel = depth + 1;
    const title = document.createElement('a');
    title.href = link.href;
    title.setAttribute('aria-expanded', 'true');
    const name = document.createElement('span');
    name.append(...page.querySelector('h1').cloneNode(true).childNodes);
    title.append(name);
    bar.append(title);
    level.append(bar);
    seat(level, link);
  }
  level.classList.add('open');
  level.dataset.level = key;
  level.append(text);
  atTop.observe(level);
  link.setAttribute('aria-expanded', 'true');
  prepare(text, key, depth);
  open.push(key);
}

function closeLevel(key) {
  const level = levelWithKey(key);
  const link = linkWithKey(key);
  const hadFocus = level.contains(document.activeElement);
  if (level.matches('.linked')) {
    (level.closest('.under')?.querySelector('.level') === level ? level.closest('.under') : level).remove();
  } else {
    level.querySelector('.text').remove();
    atTop.unobserve(level);
    level.classList.remove('open', 'stuck');
    delete level.dataset.level;
  }
  link.setAttribute('aria-expanded', 'false');
  open = open.filter((other) => other !== key && !other.startsWith(`${key}.`));
  if (hadFocus) link.focus({ preventScroll: true });
  return link;
}

function without(key) {
  return open.filter((other) => other !== key && !other.startsWith(`${key}.`));
}

function same(one, other) {
  return one.length === other.length && one.every((key, index) => key === other[index]);
}

function shown() {
  const { site, title } = document.querySelector('main').dataset;
  if (open.length === 0) {
    document.title = title;
    return start;
  }
  const bar = levelWithKey(open.at(-1)).querySelector('.bar a');
  document.title = `${bar.textContent} | ${site}`;
  return bar.href;
}

function reveal(level) {
  const { top } = level.getBoundingClientRect();
  if (top > innerHeight * 0.6) {
    const calm = matchMedia('(prefers-reduced-motion: reduce)').matches;
    scrollBy({ top: top - innerHeight * 0.4, behavior: calm ? 'auto' : 'smooth' });
  }
}

function bringIntoView(link) {
  const { top, bottom } = link.getBoundingClientRect();
  if (top < 0 || bottom > innerHeight) link.scrollIntoView({ block: 'center' });
}

async function press(link) {
  if (link.matches('.above')) {
    const level = [...document.querySelectorAll('.level.open')]
      .find((other) => other.contains(link) && other.querySelector('.bar a').href === link.href);
    const target = level ? level.querySelector('.bar a') : document.querySelector('h1');
    (level ?? target).scrollIntoView();
    if (!level) target.tabIndex = -1;
    target.focus({ preventScroll: true });
    return;
  }
  const { past, open: before } = history.state;
  const key = link.dataset.key ?? levelOf(link).dataset.level;
  if (!open.includes(key)) {
    try {
      await openLevel(link);
    } catch {
      location.assign(link.href);
      return;
    }
    history.pushState({ start, open, past: [...past, before] }, '', shown());
    reveal(levelWithKey(key));
    return;
  }
  const left = without(key);
  const entry = past.findLastIndex((earlier) => same(earlier, left));
  if (entry >= 0) {
    history.go(entry - past.length);
    return;
  }
  const opener = closeLevel(key);
  opener.focus({ preventScroll: true });
  history.replaceState({ start, open, past }, '', shown());
  bringIntoView(opener);
}

async function show(keys) {
  let opener;
  for (const key of [...open].reverse()) {
    if (open.includes(key) && !keys.includes(key)) opener = closeLevel(key);
  }
  for (const key of keys) {
    const link = !open.includes(key) && linkWithKey(key);
    if (link) await openLevel(link);
  }
  shown();
  return opener;
}

let diagrams;
function drawDiagrams(text) {
  const figures = text.querySelectorAll('.diagram:not(.drawn)');
  if (figures.length === 0) return;
  diagrams ??= new Promise((resolve, reject) => {
    const script = document.createElement('script');
    script.src = new URL('mermaid.js', SITE);
    script.onload = resolve;
    script.onerror = reject;
    document.head.append(script);
  }).then(() => {
    const dark = matchMedia('(prefers-color-scheme: dark)').matches;
    mermaid.initialize({
      startOnLoad: false,
      theme: dark ? 'dark' : 'default',
      flowchart: { useMaxWidth: false },
      sequence: { useMaxWidth: false },
    });
  });
  figures.forEach(async (figure, index) => {
    await diagrams;
    const id = `diagram-${Date.now()}-${index}`;
    const { svg } = await mermaid.render(id, figure.textContent);
    figure.innerHTML = svg;
    figure.classList.add('drawn');
  });
}

document.addEventListener('click', (event) => {
  const link = event.target.closest('a.spec, .bar a');
  const plain = !(event.button || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey);
  if (!link || !plain) return;
  event.preventDefault();
  if (link.getAttribute('aria-busy') !== 'true') next(() => press(link));
});

addEventListener('popstate', () => next(async () => {
  if (!history.state?.open) return;
  const opener = await show(history.state.open);
  if (opener) {
    opener.focus({ preventScroll: true });
    requestAnimationFrame(() => bringIntoView(opener));
  }
}));

document.addEventListener('DOMContentLoaded', () => next(async () => {
  if (elsewhere) {
    try {
      const page = await read(new URL(start, location.href).href);
      document.querySelector('main').replaceWith(page.cloneNode(true));
    } catch {
      start = location.pathname;
      history.replaceState(null, '');
    }
    document.documentElement.classList.remove('restoring');
  }
  for (const link of document.querySelectorAll('a')) link.href = link.href;
  prepare(document.querySelector('main > .text'), '', 0);
  if (!history.state?.open) {
    history.replaceState({ start, open: [], past: [] }, '');
    return;
  }
  const keys = history.state.open;
  await show(keys);
  if (keys.length > 0) levelWithKey(open.at(-1))?.scrollIntoView();
}));
