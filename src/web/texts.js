// Every word a person reads on the page, the Linux app's where it has them, but for the account's
// two keys, which the page calls the Kannu ID and the recovery key. session.js gives values, and only
// here do they become words.
import { LONGEST } from './names.js';

export const TEXTS = {
  opening: 'Opening',
  elsewhereTitle: 'Kannu is open in another tab',
  elsewhere:
    'One tab at a time can have your chats. This one goes on by itself once the other is closed.',
  brokenTitle: 'Kannu could not open its storage',
  unavailable:
    'This browser does not let Kannu keep you signed in. A private window, or a setting that blocks site data, can do that.',
  damaged:
    'What this browser kept for Kannu does not open: something in it was changed or is missing. Your chats are still on the devices of the others in them. To go on here, delete it and sign in again with your recovery key.',
  failedTitle: 'Kannu stopped',
  failed: 'Something went wrong in Kannu itself. Load the page again. Your account and your chats stay in this browser.',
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

  chats: 'Chats',
  pickAChat: 'Pick a chat',
  noChats: 'No chats yet',
  startTitle: 'Your chats show up here',
  startHint: 'Make a group and invite your friends, or send a friend your Kannu ID so that they can invite you.',
  secondDevice:
    'If you use this account in an app too, this browser counts as a new device of yours. In each group, an admin other than you has to invite it from an app.',
  newGroup: 'New group',
  newGroupHint: 'A group has a chat and a voice room. You can invite your friends once it is made.',
  groupName: 'Name of the group',
  create: 'Create',
  creating: 'Creating',
  invite: 'Invite',
  inviting: 'Inviting',
  inviteHint:
    "Paste your friend's Kannu ID. They get it by opening kannu.taitoakaikille.fi and pressing Copy Kannu ID. In the Kannu app it is called a public key.",
  friendsKannuId: "Friend's Kannu ID (npub1...)",
  invitations: 'Invitations',
  accept: 'Accept',
  decline: 'Decline',
  noConnection: 'No connection to a relay. Messages do not go out or come in.',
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
  notIn: 'You are not in this chat any more.',
  noMessages: 'No messages yet',

  voiceRoom: 'Voice room',
  inVoiceRoom: 'In the voice room',
  join: 'Join',
  joining: 'Joining',
  leave: 'Leave',
  showChat: 'Show the chat',
  joinVoiceRoom: 'Join the voice room',
  showVoiceRoom: 'Show the voice room',
  switchQuestion: 'Switch voice rooms?',
  switchRoom: 'Switch',
  notAgain: "Don't ask again",
  switchesAtOnce: 'You switch from one voice room to another without a question.',
  askAgain: 'Ask me again',
  nobodyElse: 'Nobody else is here yet.',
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
  sound: 'Microphone and sounds',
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
  nameSaved: 'Saved. It can take a few hours before everyone sees it.',
  kannuId: 'Kannu ID',
  kannuIdHint:
    'Friends invite you with it, and it is safe to share. The Kannu app calls it a public key.',
  copyKannuId: 'Copy Kannu ID',
  recoveryKey: 'Recovery key',
  recoveryKeyHint:
    "The only way back into your account if this browser's data is cleared. Save it, such as in a password manager, and show it to nobody: whoever has it can read your chats and write in your name. The Kannu app calls it a secret key.",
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
    'This browser leaves your chats and loses your messages and your recovery key, which may be the only copy. Then Kannu makes a new account. To come back you need a saved copy of the recovery key and a new invitation to each chat. The others may still see you in a chat afterwards.',
  switchBody:
    'This browser leaves your chats and loses your messages and the recovery key of the account it has now, which may be the only copy. Then it signs in with the other account. To come back to these chats you need a saved copy of that recovery key and a new invitation to each chat. The others may still see you in a chat afterwards.',
  onlyAdmin:
    'You are the only admin of these chats, so this browser cannot leave them. Their members still see you there, and nobody can invite or remove people in them any more, unless another device of yours is there too:',
  otherRecoveryKey: "The other account's recovery key (nsec1...)",
  signingOut: 'Signing out',
  signingOutBody: 'This can take a few minutes. Keep this page open until it is done.',
  signedOut: 'Signed out',
  unfinishedTitle: 'Signing out did not finish',
  unfinished:
    'It stopped before your account and your messages were deleted from this browser. You may have left some of your chats already. Do you want to finish signing out?',
  staySignedIn: 'Stay signed in',

  refusedMicrophone:
    'The browser does not let Kannu use the microphone. Allow it for this page, then join again. Muted, you can join without one.',
  noMicrophone:
    'Kannu found no microphone. Connect one, then join again. Muted, you can join without one.',
};

export const title = ({ name, memberCount }) =>
  name || (memberCount > 0 ? `Group of ${memberCount}` : 'Unnamed group');
// What stands in a picture: the first letter or digit of a name.
export const initial = (name) =>
  (name.match(/[\p{L}\p{N}]/u)?.[0] ?? Array.from(name)[0] ?? '').toUpperCase();
export const invitedBy = (from) => `From ${from}`;
export const unread = (name, count) => `${name}, ${count} unread`;
export const volumeOf = (name) => `Volume of ${name}`;
export const changeVolumeOf = (name) => `Change the volume of ${name}`;
export const percent = (value) => `${value} %`;
export const withKeys = (text, keys) => `${text} (${keys})`;
export const inState = (state) => `${TEXTS.voiceRoom}: ${state}`;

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

// Why a group was not made.
export const groupProblem = (why) =>
  ({
    noName: 'Give the group a name.',
    tooLong: `A name can have ${LONGEST} characters at most.`,
  })[why] ?? 'The group was not made. Try again.';

export const inviteTo = (name) => `Invite to ${name}`;
// What came of an invitation.
export const invited = (outcome) =>
  ({
    added: 'Invited. Your friend is in once they press Accept.',
    alreadyIn: 'They are in this group already, or have not answered their invitation yet.',
    noKannuId: 'That is not a Kannu ID, or a part of it is missing. It starts with npub1.',
    isRecoveryKey:
      'That is a recovery key, not a Kannu ID. Whoever has it can read its chats, so it should not be sent to anyone. Ask for the one that starts with npub1.',
    isYou: 'That is your own Kannu ID.',
    notReachable: 'They cannot be invited yet. Ask them to open Kannu, then try again.',
    noInboxRelay: 'They cannot be invited yet. Ask them to open Kannu, then try again.',
    needsAppUpdate: 'Their Kannu is too old for this group. Ask them to update it, then try again.',
  })[outcome] ?? 'The invitation did not go out. Check your connection and try again.';

export const person = ({ name, isOwnAccount }) =>
  isOwnAccount ? 'You, on another device' : name || 'A member';

// Who is in a room that this browser is not in.
export const peopleInRoom = (people) => `In the room: ${listed(people.map(person))}`;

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
