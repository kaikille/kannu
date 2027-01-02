// Makes and changes the page's elements. A text only ever becomes a text: nothing here, or anywhere
// on the page, reads one as HTML.
const PROPERTIES = new Set([
  'autocomplete', 'autoplay', 'checked', 'className', 'disabled', 'hidden', 'max', 'min', 'muted',
  'placeholder', 'playsInline', 'popover', 'popoverTargetElement', 'readOnly', 'rows', 'scope',
  'spellcheck', 'srcObject', 'step', 'tabIndex', 'title', 'type', 'value',
]);

function set(node, name, value, isNew = false) {
  if (name === 'link') {
    // The one address a text can become. text.js gives none but http and https.
    if (!/^https?:\/\//i.test(value)) throw new Error('no web address');
    Object.assign(node, {
      href: value,
      target: '_blank',
      rel: 'noopener noreferrer',
      referrerPolicy: 'no-referrer',
    });
  } else if (name.startsWith('on') && typeof value === 'function') {
    node.addEventListener(name.slice(2), value);
  } else if (name === 'role' || name.startsWith('aria-') || name.startsWith('data-')) {
    if (value === null) node.removeAttribute(name);
    else node.setAttribute(name, String(value));
  } else if (PROPERTIES.has(name)) {
    // What is set to the same again can lose its place, as a field does. In a new element it is set
    // all the same: an option's value is its text until then, which an empty one is not to be.
    if (isNew || node[name] !== value) node[name] = value;
  } else throw new Error(`${name} is not set on elements`);
}

// An element with its properties and what is in it: elements, and texts as texts.
export function make(tag, properties = {}, ...content) {
  const node = document.createElement(tag);
  for (const [name, value] of Object.entries(properties)) set(node, name, value, true);
  node.append(...content.flat().filter((one) => one || one === 0));
  return node;
}

export function change(node, properties, text) {
  for (const [name, value] of Object.entries(properties)) set(node, name, value);
  if (text !== undefined && node.textContent !== text) node.textContent = text;
  return node;
}

// By parent, the rows it was given last.
const filled = new WeakMap();

// Makes what is in `parent` these rows, each { key, value, make, update }. A row whose `value` is as
// it was keeps its element, and one with an `update` keeps it always, so that nothing loses its
// focus, its place or a finger that drags it.
export function fill(parent, rows) {
  const had = filled.get(parent) ?? new Map();
  const has = new Map();
  const active = document.activeElement;
  const focused = parent.contains(active) ? active.dataset.focus : null;
  for (const { key, value = null, make: build, update } of rows.filter(Boolean)) {
    const sign = JSON.stringify(value);
    let { node, sign: last } = had.get(key) ?? {};
    if (!node || (last !== sign && !update)) {
      node = build();
      last = null;
    }
    if (update && last !== sign) update(node, value);
    has.set(key, { node, sign });
  }
  filled.set(parent, has);
  const nodes = [...has.values()].map(({ node }) => node);
  const kept = new Set(nodes);
  for (const child of [...parent.childNodes]) if (!kept.has(child)) child.remove();
  let next = parent.firstChild;
  for (const node of nodes) {
    if (node === next) next = next.nextSibling;
    else parent.insertBefore(node, next);
  }
  if (focused && !parent.contains(document.activeElement))
    [...parent.querySelectorAll('[data-focus]')]
      .find((one) => one.dataset.focus === focused)
      ?.focus();
}
