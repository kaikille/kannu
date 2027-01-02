// The two sides of the tests over a relay: members of the web version, in this process, and members
// of the apps' own library, each in a kannu-member of its own.
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { IDBFactory } from '../build/marmot-ts/node_modules/fake-indexeddb/build/esm/index.js';
import { generateSecretKey, signerOf } from '../keys.js';
import { Member } from '../member.js';
import { Relays } from '../relays.js';
import { Store } from '../store.js';

export const relay = process.env.KANNU_TEST_RELAY;
const program =
  process.env.KANNU_MEMBER ??
  path.join(import.meta.dirname, '../../linux/build/kannu-member');
const isLoud = process.env.KANNU_TEST_LOG === '1';

export const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// The first true answer of `look`, or a failure that names what was waited for.
export async function until(what, look, seconds = 30) {
  const end = Date.now() + seconds * 1000;
  for (;;) {
    const found = await look();
    if (found) return found;
    if (Date.now() > end) throw new Error(`not within ${seconds} s: ${what}`);
    await wait(100);
  }
}

// A member that runs the apps' library.
export class AppMember {
  static async start(name, { key } = {}) {
    const member = new AppMember(name);
    Object.assign(member, await member.do('start', key ? { key } : {}));
    member.id = member.account;
    return member;
  }

  constructor(name) {
    this.name = name;
    this.folder = fs.mkdtempSync(path.join(os.tmpdir(), 'kannu-member-'));
    this.process = spawn(program, [this.folder, relay], { stdio: ['pipe', 'pipe', 'pipe'] });
    this.waiting = new Map();
    this.nextId = 1;
    this.log = [];
    readline.createInterface({ input: this.process.stdout }).on('line', (line) => {
      const { id, ok, error } = JSON.parse(line);
      const { resolve, reject } = this.waiting.get(id);
      this.waiting.delete(id);
      if (error === undefined) resolve(ok);
      else reject(new Error(`${name}: ${error}`));
    });
    readline.createInterface({ input: this.process.stderr }).on('line', (line) => {
      this.log.push(line);
      if (isLoud) console.log(`  ${name} ${line}`);
    });
    this.process.on('exit', (code) => {
      this.isOver = true;
      for (const { reject } of this.waiting.values()) reject(new Error(`${name} ended with ${code}`));
      this.waiting.clear();
    });
  }

  do(command, fields = {}) {
    if (this.isOver) return Promise.reject(new Error(`${this.name} is not running`));
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      this.waiting.set(id, { resolve, reject });
      this.process.stdin.write(`${JSON.stringify({ id, do: command, ...fields })}\n`);
    });
  }

  roster(group) {
    return this.do('roster', { group });
  }

  async stop() {
    if (!this.isOver) {
      const over = new Promise((resolve) => this.process.once('exit', resolve));
      this.process.stdin.end();
      const late = setTimeout(() => this.process.kill('SIGKILL'), 20000);
      await over;
      clearTimeout(late);
    }
    fs.rmSync(this.folder, { recursive: true, force: true });
  }
}

// A member that runs the page's core over the page's own store, whose disk outlives a stop.
export class WebMember {
  static async start(name, options = {}) {
    const member = new WebMember(name, options);
    await member.open();
    await member.member.publish({ profile: { name } });
    return member;
  }

  constructor(name, { key = generateSecretKey() } = {}) {
    Object.assign(this, { name, first: { key, slot: randomBytes(32).toString('hex') } });
    this.databases = new IDBFactory();
    this.events = [];
    this.log = [];
  }

  async open() {
    this.store = await Store.open({ databases: this.databases });
    if (!this.store.value('account')) await this.store.setValue('account', this.first);
    const { key, slot } = this.store.value('account');
    this.relays = new Relays({ home: [relay], lookup: [relay], allowsLoopback: true, log: (line) => this.note(line) });
    this.member = new Member({
      signer: signerOf(key),
      database: this.store.marmot,
      slot,
      relays: this.relays,
      home: [relay],
      log: (line) => this.note(line),
    });
    this.id = this.member.id;
    this.npub = this.member.signer.npub;
    this.member.onEvent = (event) => this.events.push(event);
    await this.member.start();
  }

  note(line) {
    this.log.push(line);
    if (isLoud) console.log(`  ${this.name} ${line}`);
  }

  roster(group) {
    const found = this.member.group(group);
    return { isIn: Boolean(found?.isIn), epoch: found?.epoch, members: found?.members ?? [] };
  }

  // The group's own ClientState, with the number of leaves each account has.
  async leaves(group) {
    const { state } = await this.member.client.groups.get(group);
    return state;
  }

  stop() {
    this.member?.stop();
    this.relays?.close();
    this.store?.close();
    this.member = this.relays = this.store = null;
  }
}

// Invites a web member from an app and has it accept.
export async function bringIn(app, web, group) {
  const outcome = await app.do('invite', { group, member: web.npub });
  if (outcome !== 'added') throw new Error(`${web.name} was not added: ${JSON.stringify(outcome)}`);
  const invitation = await until(`${web.name} has the invitation`, async () =>
    (await web.member.invitations()).find((one) => one.group === group),
  );
  await web.member.accept(invitation.id);
}
