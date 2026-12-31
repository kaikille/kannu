// What MDK does by itself with an account's devices, seen by the page's core: it activates 0x800d in
// an older group, and links and unlinks a second device of a member who is no admin. Then an admin
// who invites a second device. It runs only with KANNU_TEST_RELAY.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';
import { Scene, inScene, requires } from './crafter.mjs';
import { AppMember, WebMember, bringIn, relay, until, wait } from './peers.mjs';

describe('MDK\'s own changes to devices', { concurrency: true, skip: !relay }, () => {
  test('an older group is activated once its last member has the support', inScene({ isFounder: true, flaws: { advertises: false } }, async (scene, crafter) => {
    const { host, web, group } = scene;
    assert.equal(await host.do('activation', { group }), 'members need update');
    await assert.rejects(host.do('enable-devices', { group }));
    assert.ok(!requires(await web.leaves(group)));
    await scene.taken('a new leaf with the support', [], {
      leafNodePatch: { extensions: await crafter.supportingLeaf() },
    });
    // MDK may have done it by itself in the meantime.
    if ((await host.do('activation', { group })) === 'eligible') await host.do('enable-devices', { group });
    assert.equal(await host.do('activation', { group }), 'already enabled');
    await scene.agree();
    assert.ok(requires(await web.leaves(group)));
    await scene.speak();
  }));

  test('a member links a second device and takes it out again', async (t) => {
    const scene = await Scene.open();
    t.after(() => scene.close());
    const { host, web, group } = scene;
    const first = await AppMember.start('first');
    t.after(() => first.stop());
    assert.equal(await host.do('invite', { group, member: first.npub }), 'added');
    await until('the invitation is there', async () => (await first.do('invitations')).includes(group));
    await first.do('accept', { group });
    const before = await scene.agree();
    assert.equal(before.devices[first.id], 1);

    const second = await AppMember.start('second', { key: first.key });
    t.after(() => second.stop());
    await first.do('link-open');
    await second.do('link-open');
    await second.do('link-start');
    const steps = new Set();
    await until('the devices are linked', async () => {
      const states = [await second.do('link-step'), await first.do('link-step')];
      steps.add(states.join(' / '));
      return states[0] === 'linked';
    }, 60).catch((error) => {
      throw new Error(`${error.message}: ${[...steps].join(', ')}`);
    });
    await until('both sides see two devices', async () => (await scene.agree()).devices[first.id] === 2);
    const added = await scene.agree();
    await scene.speak();

    await first.do('link-remove');
    await until('both sides see one device', async () => (await scene.agree()).devices[first.id] === 1);
    const { epoch } = await scene.agree();
    assert.ok(added.epoch > before.epoch && epoch > added.epoch);
    await scene.speak();
    await first.do('link-close');
    await first.do('send', { group, text: 'still here with one device' });
    await until('the page reads it', () => web.events.some((e) => e.content === 'still here with one device'));
    t.diagnostic(`the link went through: ${[...steps].join(', ')}`);
  });

  test('an admin in an app invites the browser of a member who has an app already', async (t) => {
    const scene = await Scene.open();
    t.after(() => scene.close());
    const { host, group } = scene;
    const first = await AppMember.start('first');
    t.after(() => first.stop());
    assert.equal(await host.do('invite', { group, member: first.npub }), 'added');
    await until('the invitation is there', async () => (await first.do('invitations')).includes(group));
    await first.do('accept', { group });

    const browser = await WebMember.start('browser', { key: Uint8Array.from(Buffer.from(first.key, 'hex')) });
    t.after(() => browser.stop());
    assert.equal(browser.id, first.id);
    assert.deepEqual(browser.member.groups(), []);
    await bringIn(host, browser, group);
    await until('both sides see two devices', async () => (await scene.agree()).devices[first.id] === 2);
    await scene.speak();

    await browser.member.sendText(group, 'from the browser');
    await first.do('send', { group, text: 'from the app' });
    for (const text of ['from the browser', 'from the app']) {
      await until(`the host reads "${text}"`, async () =>
        (await host.do('events', { group })).some((e) => e.content === text && e.sender === first.id),
      );
    }
    await until('the browser reads the app', () => browser.events.some((e) => e.content === 'from the app'));
    await until('the app reads the browser', async () =>
      (await first.do('events', { group })).some((e) => e.content === 'from the browser'),
    );
  });
});
