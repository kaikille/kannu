// How good the sound and the camera's picture go out, and whether this computer has power to spare for
// the largest picture. A browser tells no page that a game runs or how busy the graphics card is. So
// the largest goes out only while the page is in front and the processor is calm. Chrome says so on a
// computer, and in every browser a busy one shows in how long a picture takes to encode.

// What Opus gives the microphone, in bits a second.
export const VOICE_BITRATE = 96000;

// What one link gets of the camera: pixels at most, and bits a second at most. The largest is just
// under 1920 by 1080. From that size on both browsers encode with many more threads on a computer
// that has them, and two links measured 7.5 cores in place of 2.5.
export const PICTURES = {
  spare: { pixels: 1888 * 1062, maxBitrate: 4000000 },
  usual: { pixels: 1280 * 720, maxBitrate: 1200000 },
  many: { pixels: 640 * 360, maxBitrate: 500000 },
};

const LOOK_INTERVAL = 3000;
// How long the page has to be in front again, and how long a busy computer has to stay calm. The
// second doubles each time a computer became busy with the largest picture, so that one that cannot
// bear it is not asked again and again.
const FRONT_REST = 5000;
const BUSY_REST = 30000;
const LONGEST_REST = 600000;
// What a picture may take to encode on a calm computer, in milliseconds: some for each picture and
// some for each million pixels. Measured on one desktop for the largest: 8 to 13 calm, and 43 to 60
// with every core busy. This allows 17.
const SLOW_PICTURE = 5;
const SLOW_MEGAPIXEL = 6;

export class Spare {
  constructor({ view = globalThis, now = () => performance.now() } = {}) {
    Object.assign(this, { view, now });
    this.isFree = false;
    this.busyRest = BUSY_REST;
    this.restUntil = 0;
    this.onChange = () => {};
    // What the browser encoded since the last look: the seconds it took, the pictures and the pixels.
    this.encoded = async () => ({ time: 0, pictures: 0, pixels: 0 });
    this.judge = this.judge.bind(this);
  }

  // A phone runs on its battery and says nothing of its processor, so it never has power to spare.
  isPhone() {
    const { navigator } = this.view;
    return navigator.maxTouchPoints > 0 && !this.view.matchMedia('(any-pointer: fine)').matches;
  }

  start() {
    if (this.timer || this.isPhone()) return;
    const { view } = this;
    Object.assign(this, { pressure: 'nominal', isSlow: false });
    for (const change of ['focus', 'blur']) view.addEventListener(change, this.judge);
    view.document.addEventListener('visibilitychange', this.judge);
    if (view.PressureObserver) {
      this.observer = new view.PressureObserver((records) => {
        this.pressure = records.at(-1).state;
        this.judge();
      });
      this.observer.observe('cpu', { sampleInterval: LOOK_INTERVAL }).catch(() => {});
    }
    this.timer = view.setInterval(() => this.look(), LOOK_INTERVAL);
    this.judge();
  }

  stop() {
    const { view } = this;
    view.clearInterval(this.timer);
    for (const change of ['focus', 'blur']) view.removeEventListener(change, this.judge);
    view.document?.removeEventListener('visibilitychange', this.judge);
    this.observer?.disconnect();
    this.timer = this.observer = null;
    this.isFree = false;
  }

  async look() {
    const { time, pictures, pixels } = await this.encoded();
    if (!this.timer) return;
    this.isSlow = time * 1000 > pictures * SLOW_PICTURE + (pixels / 1e6) * SLOW_MEGAPIXEL;
    this.judge();
  }

  judge() {
    const { document } = this.view;
    const at = this.now();
    if (this.isSlow || this.pressure === 'serious' || this.pressure === 'critical') {
      if (this.isFree) this.busyRest = Math.min(this.busyRest * 2, LONGEST_REST);
      this.restUntil = at + this.busyRest;
    } else if (document.visibilityState !== 'visible' || !document.hasFocus())
      this.restUntil = Math.max(this.restUntil, at + FRONT_REST);
    // A computer that is a little busy keeps the picture it has.
    const isFree = at >= this.restUntil && (this.isFree || this.pressure === 'nominal');
    if (isFree === this.isFree) return;
    this.isFree = isFree;
    this.onChange();
  }
}
