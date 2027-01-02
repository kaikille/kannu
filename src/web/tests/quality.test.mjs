// When this computer has power to spare for the camera's largest picture.
import assert from 'node:assert/strict';
import test from 'node:test';
import { Spare } from '../quality.js';

// A browser's window, in front and calm until a test says otherwise. Time passes by `pass` alone.
class View extends EventTarget {
  at = 0;
  isFocused = true;
  navigator = { maxTouchPoints: 0 };
  document = Object.assign(new EventTarget(), {
    visibilityState: 'visible',
    hasFocus: () => this.isFocused,
  });
  hasMouse = true;
  matchMedia = () => ({ matches: this.hasMouse });
  setInterval = (look) => ((this.look = look), 1);
  clearInterval = () => (this.look = null);
  turn(isFocused) {
    this.isFocused = isFocused;
    this.dispatchEvent(new Event(isFocused ? 'focus' : 'blur'));
  }
  async pass(seconds) {
    for (let i = 0; i < seconds / 3; i += 1) {
      this.at += 3000;
      this.look?.();
      await new Promise(setImmediate);
    }
  }
}
const withPressure = (view) => {
  view.PressureObserver = class {
    constructor(tell) {
      view.press = (state) => tell([{ state }]);
    }
    observe = async (source) => (view.observed = source);
    disconnect = () => (view.observed = null);
  };
  return view;
};
const spareIn = (view) => {
  const spare = new Spare({ view, now: () => view.at });
  spare.changes = [];
  spare.onChange = () => spare.changes.push(spare.isFree);
  return spare;
};

test('it is free at once in front, not behind, and free again after five seconds in front', async () => {
  const view = new View();
  const spare = spareIn(view);
  assert.equal(spare.isFree, false);
  spare.start();
  assert.equal(spare.isFree, true);
  view.turn(false);
  assert.equal(spare.isFree, false);
  await view.pass(60);
  assert.equal(spare.isFree, false);
  view.turn(true);
  await view.pass(3);
  assert.equal(spare.isFree, false);
  await view.pass(3);
  assert.deepEqual(spare.changes, [true, false, true]);
});

test('a page that is hidden is not free, also where the browser still calls it focused', () => {
  const view = new View();
  const spare = spareIn(view);
  spare.start();
  view.document.visibilityState = 'hidden';
  view.document.dispatchEvent(new Event('visibilitychange'));
  assert.equal(spare.isFree, false);
});

test('a busy processor takes it at once, and each time it happens the rest is twice as long', async () => {
  const view = withPressure(new View());
  const spare = spareIn(view);
  spare.start();
  assert.equal(view.observed, 'cpu');
  for (const state of ['serious', 'critical']) {
    const rest = state === 'serious' ? 60 : 120;
    view.press(state);
    assert.equal(spare.isFree, false);
    view.press('nominal');
    await view.pass(rest - 3);
    assert.equal(spare.isFree, false);
    await view.pass(3);
    assert.equal(spare.isFree, true);
  }
});

test('a processor that is a little busy keeps what it had', async () => {
  const view = withPressure(new View());
  const spare = spareIn(view);
  spare.start();
  view.press('fair');
  assert.equal(spare.isFree, true);
  view.turn(false);
  view.turn(true);
  await view.pass(30);
  assert.equal(spare.isFree, false);
  view.press('nominal');
  assert.equal(spare.isFree, true);
});

test('pictures that take long to encode tell of a busy computer where the browser does not', async () => {
  const pictures = 90;
  const of = (width, height, ms) => ({ time: (pictures * ms) / 1000, pictures, pixels: pictures * width * height });
  // Calm and busy, as measured in Chrome and Firefox.
  for (const calm of [of(1920, 1080, 11.1), of(1280, 720, 6), of(853, 480, 2.2), of(480, 270, 1.9), of(0, 0, 0)]) {
    for (const busy of [of(1920, 1080, 42.9), of(853, 480, 29.5)]) {
      const view = new View();
      const spare = spareIn(view);
      spare.encoded = async () => calm;
      spare.start();
      await view.pass(30);
      assert.equal(spare.isFree, true);
      spare.encoded = async () => busy;
      await view.pass(3);
      assert.equal(spare.isFree, false);
    }
  }
});

test('a phone never has power to spare, and a computer with a touch screen may', () => {
  const view = withPressure(new View());
  view.navigator.maxTouchPoints = 5;
  view.hasMouse = false;
  const spare = spareIn(view);
  spare.start();
  assert.deepEqual([spare.isFree, view.observed, view.look], [false, undefined, undefined]);
  view.hasMouse = true;
  spare.start();
  assert.equal(spare.isFree, true);
});

test('nothing is watched once the camera is off, and it may start again', () => {
  const view = withPressure(new View());
  const spare = spareIn(view);
  spare.stop();
  spare.start();
  spare.stop();
  assert.deepEqual([spare.isFree, view.observed, view.look], [false, null, null]);
  view.turn(false);
  view.turn(true);
  assert.deepEqual(spare.changes, [true]);
  spare.start();
  assert.equal(spare.isFree, true);
});
