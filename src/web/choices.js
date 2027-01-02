// What the person chose for their calls in this browser, for every call and between calls, as
// CallChoices has it in the apps. Kept until a sign-out by whoever is given each change.
export const NORMAL_VOLUME = 100;
export const MAX_VOLUME = 200;

const first = () => ({
  // How loud each account is played, in percent, without those at NORMAL_VOLUME.
  volumes: {},
  isMuted: false,
  // Whether they hear nobody and nobody hears them, whatever isMuted says.
  isDeafened: false,
  // Whether a short sound says that someone came or went.
  hasChimes: true,
  suppressesNoise: true,
  // The microphone they picked, by the browser's name for it, or null for the browser's own pick.
  microphone: null,
  camera: null,
  // The accounts whose camera they hid for themselves.
  hiddenFaces: [],
  // Whether the page asks before a join that leaves another voice room.
  asksBeforeSwitch: true,
});

const within = (percent) => Math.round(Math.min(Math.max(percent, 0), MAX_VOLUME));

export class Choices {
  // `kept` is what `onKeep` was last given, or null. What does not fit counts as not chosen.
  constructor(kept = null, onKeep = () => {}) {
    this.chosen = first();
    // Whether a test of the microphone holds the sound back both ways. It is no choice, so it is
    // never kept.
    this.isHeld = false;
    this.onKeep = onKeep;
    this.listeners = new Set();
    for (const [name, value] of Object.entries(this.chosen))
      if (typeof value === 'boolean' && typeof kept?.[name] === 'boolean')
        this.chosen[name] = kept[name];
    for (const device of ['microphone', 'camera'])
      if (typeof kept?.[device] === 'string') this.chosen[device] = kept[device];
    if (Array.isArray(kept?.hiddenFaces))
      this.chosen.hiddenFaces = kept.hiddenFaces.filter((account) => typeof account === 'string');
    for (const [account, percent] of Object.entries(kept?.volumes ?? {}))
      if (Number.isFinite(percent)) this.chosen.volumes = this.withVolume(account, percent);
    this.state = this.chosen;
  }

  listen(listener) {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  change(changes) {
    const next = { ...this.chosen, ...changes };
    const isNew = JSON.stringify(next) !== JSON.stringify(this.chosen);
    // Who presses mute or deafen wants that to count, and not the test.
    const isHeld = this.isHeld && !('isMuted' in changes || 'isDeafened' in changes);
    if (isNew) {
      this.chosen = next;
      this.onKeep(next);
    }
    if (isNew || isHeld !== this.isHeld) this.tell(isHeld);
  }

  hold(isHeld) {
    if (isHeld !== this.isHeld) this.tell(isHeld);
  }

  tell(isHeld) {
    this.isHeld = isHeld;
    this.state = isHeld ? { ...this.chosen, isMuted: true, isDeafened: true } : this.chosen;
    for (const listener of [...this.listeners]) listener(this.state);
  }

  volume(account) {
    return this.state.volumes[account] ?? NORMAL_VOLUME;
  }

  withVolume(account, percent) {
    const { [account]: _, ...others } = this.chosen.volumes;
    return within(percent) === NORMAL_VOLUME ? others : { ...others, [account]: within(percent) };
  }

  setVolume(account, percent) {
    this.change({ volumes: this.withVolume(account, percent) });
  }

  hidesFace(account) {
    return this.state.hiddenFaces.includes(account);
  }

  setFaceHidden(account, isHidden) {
    const others = this.state.hiddenFaces.filter((one) => one !== account);
    this.change({ hiddenFaces: isHidden ? [...others, account] : others });
  }

  // Unmuting ends a deafening too: who wants to be heard wants to hear the answer.
  setMuted(isMuted) {
    this.change(isMuted ? { isMuted } : { isMuted, isDeafened: false });
  }

  setDeafened(isDeafened) {
    this.change({ isDeafened });
  }

  // What the buttons and the keys do, by how it stands at that moment.
  switchMute() {
    this.setMuted(!this.isMicrophoneClosed);
  }

  switchDeafen() {
    this.setDeafened(!this.state.isDeafened);
  }

  get isMicrophoneClosed() {
    return this.state.isMuted || this.state.isDeafened;
  }
}
