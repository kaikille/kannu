// As much of a browser's document as dom.js and view.js use, for their tests in Node. It draws
// nothing, and has no reader of HTML: a text stays one.
class Part {
  parentNode = null;

  get isConnected() {
    return this === document.body || Boolean(this.parentNode?.isConnected);
  }

  remove() {
    const { parentNode } = this;
    if (!parentNode) return;
    // As in a browser, what leaves the page loses the focus.
    if (this.contains(document.activeElement)) document.activeElement = document.body;
    parentNode.childNodes.splice(parentNode.childNodes.indexOf(this), 1);
    this.parentNode = null;
  }

  contains(other) {
    for (let one = other; one; one = one.parentNode) if (one === this) return true;
    return false;
  }

  get nextSibling() {
    const all = this.parentNode.childNodes;
    return all[all.indexOf(this) + 1] ?? null;
  }
}

class Text extends Part {
  constructor(data) {
    super();
    this.data = data;
  }

  get textContent() {
    return this.data;
  }
}

export class Element extends Part {
  childNodes = [];
  attributes = new Map();
  handlers = {};
  className = '';
  hidden = false;
  disabled = false;
  value = '';
  scrollTop = 0;
  scrollHeight = 0;
  clientHeight = 0;
  offsetTop = 0;
  offsetHeight = 0;

  constructor(tag) {
    super();
    this.tag = tag;
  }

  get children() {
    return this.childNodes.filter((one) => one instanceof Element);
  }

  get firstChild() {
    return this.childNodes[0] ?? null;
  }

  get textContent() {
    return this.childNodes.map((one) => one.textContent).join('');
  }

  set textContent(text) {
    this.replaceChildren(...(text ? [text] : []));
  }

  get dataset() {
    return { focus: this.attributes.get('data-focus') };
  }

  get classList() {
    const names = this.className.split(' ').filter(Boolean);
    const toggle = (name, isOn) =>
      (this.className = [...names.filter((one) => one !== name), ...(isOn ? [name] : [])].join(' '));
    return { toggle, contains: (name) => names.includes(name) };
  }

  setAttribute(name, value) {
    this.attributes.set(name, value);
  }

  removeAttribute(name) {
    this.attributes.delete(name);
  }

  addEventListener(name, run) {
    (this.handlers[name] ??= []).push(run);
  }

  insertBefore(one, next) {
    const part = one instanceof Part ? one : new Text(String(one));
    part.remove();
    const at = next ? this.childNodes.indexOf(next) : this.childNodes.length;
    this.childNodes.splice(at, 0, part);
    part.parentNode = this;
  }

  append(...parts) {
    for (const part of parts) this.insertBefore(part, null);
  }

  replaceChildren(...parts) {
    for (const one of [...this.childNodes]) one.remove();
    this.append(...parts);
  }

  // Everything in it, from the top.
  get all() {
    return this.children.flatMap((one) => [one, ...one.all]);
  }

  querySelectorAll(selector) {
    const fits = (one) => {
      if (selector[0] === '.') return one.classList.contains(selector.slice(1));
      if (selector[0] === '[') return one.attributes.has(selector.slice(1, -1));
      return one.tag === selector;
    };
    return this.all.filter(fits);
  }

  querySelector(selector) {
    return this.querySelectorAll(selector)[0] ?? null;
  }

  focus() {
    if (!this.disabled && this.isConnected) document.activeElement = this;
  }

  select() {}

  showModal() {
    this.isOpen = true;
  }

  showPopover() {
    this.isOpen = true;
  }

  hidePopover() {
    this.isOpen = false;
  }

  close() {
    if (!this.isOpen) return;
    this.isOpen = false;
    queueMicrotask(() => this.fire('close'));
  }

  fire(name, event = {}) {
    const whole = { target: this, currentTarget: this, preventDefault() {}, ...event };
    return Promise.all((this.handlers[name] ?? []).map((run) => run(whole)));
  }

  // For a test: presses a button as a person or a keyboard does.
  press() {
    if (this.disabled) return undefined;
    this.focus();
    const { popoverTargetElement: opened } = this;
    if (opened?.isOpen) opened.hidePopover();
    else opened?.showPopover();
    return this.fire('click');
  }

  // For a test: the button with this text, or with an icon that this names, if one is shown.
  button(text) {
    if (this.hidden || (this.popover && !this.isOpen)) return undefined;
    for (const one of this.children) {
      const name = one.textContent || one.attributes.get('aria-label');
      if (one.tag === 'button' && name === text && !one.hidden) return one;
      const inside = one.button(text);
      if (inside) return inside;
    }
    return undefined;
  }

  // For a test: all that stands in it, the values of its fields and its hidden parts included.
  get everything() {
    return [this, ...this.all].flatMap((one) => [
      one.value,
      ...one.attributes.values(),
      ...one.childNodes.filter((part) => part instanceof Text).map((part) => part.data),
    ]).join('\n');
  }
}

// Its value is its text until one is set, an empty one too.
class Option extends Element {
  constructor(tag) {
    super(tag);
    delete this.value;
  }

  get value() {
    return this.attributes.get('value') ?? this.textContent;
  }

  set value(value) {
    this.attributes.set('value', value);
  }
}

// Shows nothing where it is given a value that none of its options has.
class Select extends Element {
  constructor(tag) {
    super(tag);
    delete this.value;
  }

  get value() {
    return this.picked?.value ?? '';
  }

  set value(value) {
    this.picked = this.querySelectorAll('option').find((one) => one.value === value);
  }
}

const KINDS = { option: Option, select: Select };

export const listeners = {};
const listen = (name, run) => (listeners[name] ??= []).push(run);
globalThis.document = {
  visibilityState: 'visible',
  hasFocus: () => true,
  createElement: (tag) => new (KINDS[tag] ?? Element)(tag),
  createElementNS: (_, tag) => new Element(tag),
  addEventListener: listen,
};
document.body = new Element('body');
document.activeElement = document.body;
globalThis.addEventListener = listen;
globalThis.matchMedia = () => ({ matches: true });

export function pressKeys(code) {
  let isTaken = false;
  const event = { ctrlKey: true, shiftKey: true, code, preventDefault: () => (isTaken = true) };
  for (const run of listeners.keydown) run(event);
  return isTaken;
}
