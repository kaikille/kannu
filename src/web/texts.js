// Every word a person reads on the page, the Linux app's where it has them, but for the account's
// two keys, which the page calls the Kannu ID and the recovery key. session.js gives values, and only
// here do they become words.
import { LONGEST } from './names.js';

export const TEXTS = {
  opening: 'Opening',
  elsewhereTitle: 'Kannu is open in another tab',
  elsewhere:
    'One tab at a time can have your account. This one goes on by itself once the other is closed.',
  elsewhereLink: 'The invite link opened there. Go to that tab.',
  brokenTitle: 'Kannu could not open its storage',
  unavailable:
    'This browser does not let Kannu keep you signed in. A private window, or a setting that blocks site data, can do that.',
  damaged:
    'What this browser kept for Kannu does not open: something in it was changed or is missing. Your voice rooms still exist for the others in them. To go on here, delete it and sign in again with your recovery key. Then someone has to invite you again.',
  failedTitle: 'Kannu stopped',
  failed: 'Something went wrong in Kannu itself. Load the page again. Your account stays in this browser.',
  lost: 'The browser deleted what it kept for Kannu while this page was open, or closed it. Load the page again.',
  startOver: 'Delete it and start over',
  startOverQuestion: 'Delete what this browser kept?',
  startOverBody:
    'It may hold the only copy of your recovery key. Without a copy nobody can sign in to that account again.',
  reload: 'Load the page again',

  welcome: 'Everything with your friends, in one app.',
  createAccount: 'Create a new account',
  useRecoveryKey: 'Sign in with a recovery key',
  recoveryKeyField: 'Recovery key (nsec1...)',
  signIn: 'Sign in',
  back: 'Back',
  notAKey: 'That is not a recovery key. It starts with nsec1.',
  isOwn: 'This is the account you are signed in to.',

  chats: 'Voice rooms',
  pickAChat: 'Pick a voice room',
  noChats: 'No voice rooms yet',
  startTitle: 'Talk with your friends',
  startHint:
    'Make a voice room and send your friends its link. They need no account before they open it.',
  secondDevice:
    'If you use this account in an app too, this browser counts as a new device of yours. In each group, an admin other than you has to invite it from an app.',
  newRoom: 'New voice room',
  rename: 'Rename',
  renameRoom: 'Rename the voice room',
  roomName: 'Name of the voice room',
  deleteRoom: 'Delete the voice room',
  deleteIt: 'Delete',
  deleting: 'Deleting',
  deleteBody: 'It goes away for everyone in it, and a call in it ends. This cannot be undone.',
  notDeleted: 'The voice room was not deleted. Check your connection and try again.',
  invite: 'Invite',
  inviting: 'Inviting',
  inviteFriends: 'Invite friends',
  linkHint:
    'Whoever opens this link joins the voice room, and can rename it, delete it and invite others. Someone of the room has to have Kannu open to let them in.',
  inviteLink: 'Invite link',
  makingLink: 'Making the link',
  linkNotMade: 'The link was not made. Check your connection and try again.',
  copyLink: 'Copy link',
  orKannuId: 'Or invite an account',
  inviteHint:
    "Paste your friend's Kannu ID. They copy it from their own picture in the corner of Kannu. In the Kannu app it is called a public key.",
  friendsKannuId: "Friend's Kannu ID (npub1...)",
  arrivalTitle: 'You are invited to a voice room',
  arrivalAsking: 'Letting you in',
  arrivalLong:
    'Nobody in the voice room has Kannu open right now. You get in by yourself once someone does. Keep this page open.',
  arrivalSettingUp: 'Getting your account ready',
  arrivalExpired: 'This invite link has run out. Ask your friend for a new one.',
  arrivalUnreadable: 'This invite link is not whole. Ask your friend to copy it again.',
  notNow: 'Not now',
  invitations: 'Invitations',
  accept: 'Accept',
  decline: 'Decline',
  noConnection: 'No connection. Until it is back, nobody can join or leave a voice room here.',
  publishing:
    'Getting your account ready. Others can invite you once this is done.',
  askToPublish:
    'Nobody can invite you here yet: this account has no public list of its relays, the servers that carry its messages. Kannu publishes one only if you agree.',
  publishList: 'Publish the list',
  mayNotLast: 'This browser may sign you out by itself, such as after a week without a visit.',
  askToKeep: 'Keep me signed in',
  keepRefused:
    'The browser did not agree to keep you signed in. With your recovery key saved, you can always sign in again.',

  message: 'Message',
  messages: 'Messages',
  send: 'Send',
  sendAgain: 'Send again',
  copy: 'Copy',
  copied: 'Copied',
  remove: 'Delete',
  sending: 'Sending',
  notSent: 'Not sent',
  deleted: 'This message was deleted.',
  notIn: 'You are not in this voice room any more.',
  noMessages: 'No messages yet',

  voiceRoom: 'Voice room',
  inVoiceRoom: 'In the voice room',
  join: 'Join',
  joining: 'Joining',
  leave: 'Leave',
  joinVoiceRoom: 'Join the voice room',
  showVoiceRoom: 'Show the voice room',
  camera: 'Camera',
  cameraOn: 'Turn on camera',
  cameraOff: 'Turn off camera',
  showTheirCamera: 'Show their camera',
  hasCameraOn: 'Camera on',
  switchQuestion: 'Switch voice rooms?',
  switchRoom: 'Switch',
  notAgain: "Don't ask again",
  switchesAtOnce: 'You switch from one voice room to another without a question.',
  askAgain: 'Ask me again',
  nobodyElse: 'Nobody else is here yet',
  nobodyIn: 'Nobody is in this voice room',
  turnOnSound: 'Turn on sound',
  mute: 'Mute',
  unmute: 'Unmute',
  deafen: 'Deafen',
  undeafen: 'Undeafen',
  deafenHint: 'Hear nobody, and nobody hears you',
  undeafenHint: 'Hear the others again',
  you: 'You',
  speaking: 'Speaking',
  muted: 'Muted',
  deafened: 'Deafened',
  sound: 'Microphone, camera and sounds',
  microphone: 'Microphone',
  systemDefault: 'System default',
  notConnected: 'The one you picked (not connected)',
  noiseSuppression: 'Noise suppression',
  chimes: 'Sounds when you or others come and go',
  onlyYou: 'Only you hear the difference.',
  backToNormal: 'Back to 100 %',

  account: 'Your account',
  online: 'Online',
  offline: 'Offline',
  settings: 'Settings',
  madeUpName: 'Kannu picked this name for you.',
  changeName: 'Change name',
  name: 'Name',
  nameHint:
    'Anyone can look this name up, not only your friends, so a nickname will do. Leave it empty and Kannu picks one for you.',
  save: 'Save',
  saving: 'Saving',
  nameSaved: 'Saved',
  callQuality: 'Call quality',
  callQualityHint:
    'What your sound and camera use right now. More kbps or Mbps means better quality, and more data.',
  callQualityNowhere: 'Join a voice room, then come back here to see what your sound and camera use.',
  callQualityAlone: 'Nobody else is connected to you yet, so nothing is sent.',
  measuring: 'Measuring',
  youSend: 'You send',
  youGet: 'You get',
  soundUse: 'Sound',
  nothingNow: 'Nothing right now',
  microphoneTest: 'Microphone test',
  cannotTest: 'This browser cannot do the microphone test.',
  testRoomHint: 'In a voice room, nobody hears you meanwhile, and you hear nobody.',
  testMicrophone: 'Test the microphone',
  stopTest: 'Stop the test',
  testAgain: 'Record again',
  testOpening: 'Opening the microphone',
  testListening: 'Say a few words, then pause to hear them.',
  testPacking: 'One moment',
  testSilent:
    'Your microphone gives no sound at all. It may be switched off, or it is another one that you want. You pick it in a voice room, with the button for microphone, camera and sounds.',
  microphoneLevel: 'How loud your microphone is',
  hearAt: 'Hear your words at',
  kannuId: 'Kannu ID',
  kannuIdHint:
    'Friends invite you with it, and it is safe to share. The Kannu app calls it a public key.',
  copyKannuId: 'Copy Kannu ID',
  recoveryKey: 'Recovery key',
  recoveryKeyHint:
    "The only way back into your account if this browser's data is cleared. Save it, such as in a password manager, and show it to nobody: whoever has it can join your voice rooms in your name. The Kannu app calls it a secret key.",
  showRecoveryKey: 'Show recovery key',
  copyRecoveryKey: 'Copy recovery key',
  hide: 'Hide',
  recoveryCopied:
    'Copied. Paste it somewhere safe before you close Kannu, then copy something else.',
  staySigned: 'Staying signed in',
  leaving: 'Another account',
  leavingHint: 'This browser has one account at a time. Before you leave this one, save its recovery key.',
  switchAccount: 'Switch account',
  signOut: 'Sign out',

  cancel: 'Cancel',
  close: 'Close',
  ok: 'OK',
  signOutQuestion: 'Sign out of this browser?',
  signOutBody:
    'This browser leaves your voice rooms and loses your recovery key, which may be the only copy. Then Kannu makes a new account. To come back you need a saved copy of the recovery key and a new invitation to each voice room. The others may still see you as a member afterwards.',
  switchBody:
    'This browser leaves your voice rooms and loses the recovery key of the account it has now, which may be the only copy. Then it signs in with the other account. To come back to these voice rooms you need a saved copy of that recovery key and a new invitation to each. The others may still see you as a member afterwards.',
  onlyAdmin:
    'You are the only one who can invite people to these voice rooms, so this browser cannot leave them. Their members still see you there, and nobody can invite anyone to them any more, unless another device of yours is there too:',
  otherRecoveryKey: "The other account's recovery key (nsec1...)",
  signingOut: 'Signing out',
  signingOutBody: 'This can take a few minutes. Keep this page open until it is done.',
  signedOut: 'Signed out',
  unfinishedTitle: 'Signing out did not finish',
  unfinished:
    'It stopped before your account was deleted from this browser. You may have left some of your voice rooms already. Do you want to finish signing out?',
  staySignedIn: 'Stay signed in',

  refusedMicrophone:
    'The browser does not let Kannu use the microphone. Allow it for this page, then join again. Muted, you can join without one.',
  noMicrophone:
    'Kannu found no microphone. Connect one, then join again. Muted, you can join without one.',
  refusedTest:
    'The browser does not let Kannu use the microphone. Allow it for this page, then try again.',
  noMicrophoneToTest: 'Kannu found no microphone. Connect one, then try again.',
  refusedCamera: 'The browser does not let Kannu use the camera. Allow it for this page, then try again.',
  noCamera: 'Kannu found no camera. Connect one, then try again.',
  busyCamera: 'The camera could not be opened. Another program may be using it.',
  lostCamera: 'Your camera is off, since it was disconnected.',
};

export const title = ({ name, memberCount }) =>
  name || (memberCount > 0 ? `Voice room of ${memberCount}` : 'Unnamed voice room');
// What stands in a picture: the first letter or digit of a name.
export const initial = (name) =>
  (name.match(/[\p{L}\p{N}]/u)?.[0] ?? Array.from(name)[0] ?? '').toUpperCase();
export const invitedBy = (from) => `From ${from}`;
export const unread = (name, count) => `${name}, ${count} unread`;
export const volumeOf = (name) => `Volume of ${name}`;
export const changeVolumeOf = (name) => `Change the volume of ${name}`;
export const percent = (value) => `${value} %`;
export const withKeys = (text, keys) => `${text} (${keys})`;
export const voiceRoomOf = (name) => `${TEXTS.voiceRoom}, ${name}`;
export const switchBody = (from, to) =>
  `You are in the voice room of ${from}. Do you want to switch to the one of ${to}?`;

// What the list of chats shows of one.
export function preview({ draft, last }) {
  if (draft) return `Draft: ${draft}`;
  if (!last) return '';
  if (last.isDeleted) return TEXTS.deleted;
  return `${last.isOwn ? TEXTS.you : last.sender}: ${last.text}`;
}

const listed = (names) =>
  names.length < 2 ? names.join('') : `${names.slice(0, -1).join(', ')} and ${names.at(-1)}`;

// Why a name was not saved.
export const nameProblem = (why) =>
  why === 'tooLong'
    ? `A name can have ${LONGEST} characters at most.`
    : 'Your name was not saved. Check your connection and try again.';

// Why a voice room was not made or did not get its new name.
export const roomProblem = (why) =>
  ({
    noName: 'Give the voice room a name.',
    tooLong: `A name can have ${LONGEST} characters at most.`,
    notRenamed: 'The name was not changed. Check your connection and try again.',
  })[why] ?? 'The voice room was not made. Try again.';

export const deleteRoomOf = (name) => `Delete ${name}`;
export const deleteQuestion = (name) => `Delete ${name}?`;
export const inviteTo = (name) => `Invite to ${name}`;
export const linkWorksUntil = (until, now = new Date()) => `It works until ${day(until, now)}, ${clock(until)}.`;
// What came of an invitation.
export const invited = (outcome) =>
  ({
    added: 'Invited. Your friend is in once they press Accept.',
    alreadyIn: 'They are in this voice room already, or have not answered their invitation yet.',
    noKannuId: 'That is not a Kannu ID, or a part of it is missing. It starts with npub1.',
    isRecoveryKey:
      'That is a recovery key, not a Kannu ID. Whoever has it can read its chats, so it should not be sent to anyone. Ask for the one that starts with npub1.',
    isYou: 'That is your own Kannu ID.',
    notReachable: 'They cannot be invited yet. Ask them to open Kannu, then try again.',
    noInboxRelay: 'They cannot be invited yet. Ask them to open Kannu, then try again.',
    needsAppUpdate: 'Their Kannu is too old for this voice room. Ask them to update it, then try again.',
  })[outcome] ?? 'The invitation did not go out. Check your connection and try again.';

export const person = ({ name, isOwnAccount }) =>
  isOwnAccount ? 'You, on another device' : name || 'A member';

// Who is in a room that this browser is not in.
export const peopleInRoom = (people) => `In the room: ${listed(people.map(person))}`;

// How the call is, in the few words that fit on one line of the corner. Alone in a room a person is
// connected to it, as in Discord, and the room itself says that nobody else is there.
export const connection = (value) =>
  ({
    alone: 'Voice connected',
    connecting: 'Connecting',
    connected: 'Voice connected',
    connectingAgain: 'Connecting again',
    incomplete: 'Some not connected',
  })[value];

// Whose Kannu shows no camera while this person's is on.
export const withoutCameras = (names) =>
  `${listed(names)} cannot see cameras: their Kannu is too old for it.`;

// How the link to one person is.
export function link({ link: state, isConnectingAgain, isMuted, isDeafened }) {
  if (isConnectingAgain) return 'Connecting again';
  if (state === 'connecting') return 'Connecting';
  if (state === 'failed') return 'Could not connect';
  if (isDeafened) return TEXTS.deafened;
  return isMuted ? TEXTS.muted : 'Connected';
}

export function problem({ doing, detail, name }) {
  if (doing === 'microphoneTest') {
    if (name === 'NotAllowedError') return TEXTS.refusedTest;
    if (name === 'NotFoundError') return TEXTS.noMicrophoneToTest;
  }
  if (doing === 'join' || doing === 'microphone') {
    if (name === 'NotAllowedError') return TEXTS.refusedMicrophone;
    if (name === 'NotFoundError') return TEXTS.noMicrophone;
  }
  if (doing === 'room') return roomProblem();
  if (doing === 'cameraGone') return TEXTS.lostCamera;
  if (doing === 'camera') {
    if (name === 'NotAllowedError') return TEXTS.refusedCamera;
    return name === 'NotFoundError' ? TEXTS.noCamera : TEXTS.busyCamera;
  }
  return `Something went wrong: ${detail}`;
}

// What signing out could not do and what the person can do about it, a few sentences for each.
export function leftBehind({ groups = 0, isInterrupted, isKeyPackageLeft, isDataLeft }) {
  const left = [];
  if (groups === 1)
    left.push(
      '1 voice room still lists you as a member. Only you could invite people to it, or Kannu could not reach it in time.',
    );
  if (groups > 1)
    left.push(
      `${groups} voice rooms still list you as a member. Only you could invite people to them, or Kannu could not reach them in time.`,
    );
  if (isInterrupted)
    left.push(
      'Signing out was cut short, so Kannu does not know whether you left every voice room. Some may still list you as a member.',
    );
  if (isKeyPackageLeft)
    left.push(
      'A relay may still offer this browser for invitations. People can go on inviting you, but this browser no longer receives it.',
    );
  if (isDataLeft)
    left.push(
      'Some of your data may still be in this browser. To delete it, clear what the browser keeps for this page.',
    );
  return left;
}

const isSameDay = (one, other) => one.toDateString() === other.toDateString();

export const clock = (sentAt) => new Date(sentAt * 1000).toLocaleTimeString([], { timeStyle: 'short' });

// The date above the first message of a day.
export function day(sentAt, now = new Date()) {
  const at = new Date(sentAt * 1000);
  if (isSameDay(at, now)) return 'Today';
  if (isSameDay(at, new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)))
    return 'Yesterday';
  const year = at.getFullYear() === now.getFullYear() ? {} : { year: 'numeric' };
  return at.toLocaleDateString([], { weekday: 'long', day: 'numeric', month: 'long', ...year });
}

// When the newest message of a chat was sent, in the list of chats.
export function when(sentAt, now = new Date()) {
  const named = day(sentAt, now);
  if (named === 'Today') return clock(sentAt);
  if (named === 'Yesterday') return named;
  return new Date(sentAt * 1000).toLocaleDateString();
}

// Bits a second, as 97 kbps or 4.1 Mbps.
export function rate(bits) {
  const kilobits = Math.round(bits / 1000);
  return kilobits < 1000 ? `${kilobits} kbps` : `${(bits / 1e6).toFixed(1)} Mbps`;
}

// What a sound or a camera uses, a line for each part of it. `isSent` tells how much of a sound that
// goes out is the voice itself.
export function soundUse(figure, isSent) {
  const { bitrate, payload, codec, isTwice, sampleRate, isStereo } = figure;
  const format = [
    codec,
    sampleRate && `${sampleRate / 1000} kHz`,
    sampleRate && (isStereo ? 'stereo' : 'mono'),
  ];
  const voice = rate(isTwice ? payload / 2 : payload);
  const twice = `${voice} of sound, sent twice in case some is lost`;
  return [
    rate(bitrate),
    format.filter(Boolean).join(', '),
    isTwice ? twice : isSent && `${voice} of sound`,
  ].filter(Boolean);
}

export function cameraUse({ bitrate, width, height, pictures, codec }) {
  const size = [width && height && `${width} x ${height}`, pictures && `${pictures} fps`];
  return [rate(bitrate), size.filter(Boolean).join(', '), codec].filter(Boolean);
}

export const allUse = (sent, got) => `In all, you send ${rate(sent)} and get ${rate(got)}.`;

// The bitrates of the microphone test. `used` is the one that calls have.
export const testHint = (bitrates, used) =>
  `Kannu sends your voice at ${rate(used)}. Say a few words, then hear them at ${listOf(bitrates.map((one) => `${one / 1000}`))} kbps, to find out if more would do anything for your microphone.`;

export const testReady = (used, most) =>
  `Press each to compare. If ${used / 1000} and ${most / 1000} kbps sound the same to you, a higher number would not help your microphone.`;

export const testBitrate = (bitrate, used) => (bitrate === used ? `${rate(bitrate)}, as in calls` : rate(bitrate));

const listOf = (all) => `${all.slice(0, -1).join(', ')} and ${all.at(-1)}`;
