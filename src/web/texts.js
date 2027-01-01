// Every word a person reads on the page, the Linux app's where it has them. session.js gives
// values, and only here do they become words.
export const TEXTS = {
  opening: 'Opening',
  elsewhereTitle: 'Kannu is open in another tab',
  elsewhere:
    'One tab at a time can have your chats. This one goes on by itself once the other is closed.',
  brokenTitle: 'Kannu could not open its storage',
  unavailable:
    'This browser does not let Kannu keep your key. A private window, or a setting that blocks site data, can do that.',
  damaged:
    'What this browser kept for Kannu does not open: something in it was changed or is missing. Your chats are still on the devices of the others in them. To go on here, delete it and sign in again with your key.',
  failedTitle: 'Kannu stopped',
  failed: 'Something went wrong in Kannu itself. Load the page again. Your key and your chats stay in this browser.',
  lost: 'The browser deleted what it kept for Kannu while this page was open, or closed it. Load the page again.',
  startOver: 'Delete it and start over',
  startOverQuestion: 'Delete what this browser kept?',
  startOverBody:
    'It holds your secret key, which may be the only copy. Without a copy nobody can sign in with that key again.',
  reload: 'Load the page again',

  welcome:
    'Everything with your friends, in one app. Your identity is a Nostr key that stays on this device.',
  createKey: 'Create a new key',
  useExistingKey: 'Sign in with an existing key',
  secretKeyField: 'Secret key (nsec1...)',
  signIn: 'Sign in',
  back: 'Back',
  notAKey: 'That is not a secret key. It starts with nsec1.',
  isOwn: 'This key is already on this device.',

  chats: 'Chats',
  pickAChat: 'Pick a chat',
  noChats: 'No chats yet',
  noChatsHint:
    'Give someone your public key so they can invite you. With a key you use in an app too, this browser is a new device of yours: in each group, an admin other than you has to invite it from an app.',
  invitations: 'Invitations',
  accept: 'Accept',
  decline: 'Decline',
  noConnection: 'No connection to a relay. Messages do not go out or come in.',
  publishing:
    'Publishing your account to the relays. Others can invite you once this is done.',
  askToPublish:
    'The relays hold no list of relays for this key, and without one nobody can invite you here. Kannu publishes nothing for this key before you approve it.',
  publishList: 'Publish this list',
  saveKeyTitle: 'Save your key',
  saveKey:
    "This browser may have the only copy of your key. It keeps it encrypted, but clearing the browser's data deletes it. Save a copy, such as in a password manager.",
  haveACopy: 'I have a copy',
  mayNotLast:
    'The browser may delete your sign-in by itself, such as after a week without a visit.',
  askToKeep: 'Ask the browser to keep it',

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
  notIn: 'You are not in this chat any more.',
  noMessages: 'No messages yet',

  voiceRoom: 'Voice room',
  join: 'Join',
  joining: 'Joining',
  leave: 'Leave',
  showChat: 'Show the chat',
  leavesOther: 'Joining here leaves the voice room you are in.',
  nobodyElse: 'Nobody else is here yet.',
  mute: 'Mute',
  unmute: 'Unmute',
  deafen: 'Deafen',
  undeafen: 'Undeafen',
  deafenHint: 'Hear nobody, and nobody hears you (Ctrl+Shift+D)',
  undeafenHint: 'Hear the others again (Ctrl+Shift+D)',
  you: 'You',
  speaking: 'Speaking',
  muted: 'Muted',
  deafened: 'Deafened',
  sound: 'Microphone and sounds',
  microphone: 'Microphone',
  systemDefault: 'System default',
  notConnected: 'The one you picked (not connected)',
  noiseSuppression: 'Noise suppression',
  chimes: 'Sounds when people come and go',
  onlyYou: 'Only you hear the difference.',
  backToNormal: 'Back to 100 %',

  yourKey: 'Your key',
  name: 'Name',
  publicKey: 'Public key',
  publicKeyHint:
    'Give this key to the people who should be able to invite you. It is safe to share.',
  copyPublicKey: 'Copy public key',
  secretKey: 'Secret key',
  secretKeyHint:
    'Whoever has this key can read your chats and write in your name. Kannu keeps the only copy unless you save one, such as in a password manager.',
  showSecretKey: 'Show secret key',
  copySecretKey: 'Copy secret key',
  hide: 'Hide',
  secretCopied:
    'Copied. Paste it somewhere safe before you close Kannu, then copy something else.',
  useAnotherKey: 'Use another key',
  signOut: 'Sign out',

  cancel: 'Cancel',
  ok: 'OK',
  signOutQuestion: 'Sign out of this browser?',
  signOutBody:
    'This browser leaves your chats and loses your messages and your secret key, which may be the only copy. Then Kannu makes a new key. To come back you need a saved copy of the key it has now and a new invitation to each chat. The others may still see you in a chat afterwards.',
  otherKeyBody:
    'Kannu has one key at a time. This browser leaves your chats and loses your messages and the key it has now, which may be the only copy. Then it signs in with the other key. To come back to these chats you need a saved copy of the key it has now and a new invitation to each chat. The others may still see you in a chat afterwards.',
  onlyAdmin:
    'You are the only admin of these chats, so this browser cannot leave them. Their members still see you there, and nobody can invite or remove people in them any more, unless another device of yours is there too:',
  otherSecretKey: 'The other secret key (nsec1...)',
  useThisKey: 'Use this key',
  signingOut: 'Signing out',
  signingOutBody: 'This can take a few minutes. Keep this page open until it is done.',
  signedOut: 'Signed out',
  unfinishedTitle: 'Signing out did not finish',
  unfinished:
    'It stopped before your key and your messages were deleted from this browser. You may have left some of your chats already. Do you want to finish signing out?',
  staySignedIn: 'Stay signed in',

  refusedMicrophone:
    'The browser does not let Kannu use the microphone. Allow it for this page, then join again. Muted, you can join without one.',
  noMicrophone:
    'Kannu found no microphone. Connect one, then join again. Muted, you can join without one.',
};

export const title = ({ name, memberCount }) =>
  name || (memberCount > 0 ? `Group of ${memberCount}` : 'Unnamed group');
export const invitedBy = (from) => `From ${from}`;
export const unread = (name, count) => `${name}, ${count} unread`;
export const volumeOf = (name) => `Volume of ${name}`;
export const percent = (value) => `${value} %`;
export const withKeys = (text, keys) => `${text} (${keys})`;
export const inState = (state) => `${TEXTS.voiceRoom}: ${state}`;

// What the list of chats shows of one.
export function preview({ draft, last }) {
  if (draft) return `Draft: ${draft}`;
  if (!last) return '';
  if (last.isDeleted) return TEXTS.deleted;
  return `${last.isOwn ? TEXTS.you : last.sender}: ${last.text}`;
}

const listed = (names) =>
  names.length < 2 ? names.join('') : `${names.slice(0, -1).join(', ')} and ${names.at(-1)}`;

export const person = ({ name, isOwnAccount }) =>
  isOwnAccount ? 'You, on another device' : name || 'A member';

// Who is in a room, this person first while they are in it.
export function peopleInRoom(people, isThere) {
  const names = people.map(person);
  return `In the room: ${listed(isThere ? [TEXTS.you, ...names] : names)}`;
}

export const connection = (value) =>
  ({
    alone: 'nobody else is here yet',
    connecting: 'connecting',
    connected: 'connected',
    connectingAgain: 'connecting again',
    incomplete: 'not connected to everyone',
  })[value];

// How the link to one person is.
export function link({ link: state, isConnectingAgain, isMuted, isDeafened }) {
  if (isConnectingAgain) return 'Connecting again';
  if (state === 'connecting') return 'Connecting';
  if (state === 'failed') return 'Could not connect';
  if (isDeafened) return TEXTS.deafened;
  return isMuted ? TEXTS.muted : 'Connected';
}

export function problem({ doing, detail, name }) {
  if (doing === 'join' || doing === 'microphone') {
    if (name === 'NotAllowedError') return TEXTS.refusedMicrophone;
    if (name === 'NotFoundError') return TEXTS.noMicrophone;
  }
  return `Something went wrong: ${detail}`;
}

// What signing out could not do and what the person can do about it, a few sentences for each.
export function leftBehind({ groups = 0, isInterrupted, isKeyPackageLeft, isDataLeft }) {
  const left = [];
  if (groups === 1)
    left.push(
      '1 chat still lists you as a member. You are its only admin, or Kannu could not reach it in time. Without an admin nobody can invite or remove people there.',
    );
  if (groups > 1)
    left.push(
      `${groups} chats still list you as a member. You are their only admin, or Kannu could not reach them in time. Without an admin nobody can invite or remove people there.`,
    );
  if (isInterrupted)
    left.push(
      'Signing out was cut short, so Kannu does not know whether you left every chat. Some may still list you as a member.',
    );
  if (isKeyPackageLeft)
    left.push(
      'A relay may still offer your key for invitations to this browser. People can go on inviting you, but this browser no longer receives it.',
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
