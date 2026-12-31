/**
 * The rules of `marmot.group.account-devices.v1` (`0x800d`) at the seams that
 * decide a group's state, each with a commit that must be taken beside one
 * that must be refused. The cases follow MDK's
 * `crates/cgka-engine/tests/engine/account_devices.rs`.
 */
import { bytesToHex } from "@noble/hashes/utils.js";
import type { NostrEvent } from "applesauce-core/helpers/event";
import {
  type ClientState,
  type CreateCommitOptions,
  encode,
  type LeafNode,
  mlsMessageEncoder,
  nodeTypes,
  type Proposal,
} from "ts-mls";
import { beforeAll, describe, expect, it } from "vitest";

import {
  accountDevicesGroup,
  add,
  craft,
  engineOf,
  ingest,
  join,
  keyPackageOf,
  leafOf,
  propose,
  remove,
  removeData,
  requireAccountDevices,
  requiredListExtensions,
  update,
  withEntry,
  wrap,
} from "../../__tests__/helpers/account-devices-fixtures.js";
import { testAccount } from "../../__tests__/helpers/test-accounts.js";
import {
  MAX_LEAVES_PER_ACCOUNT,
  requiresAccountDevices,
} from "../../core/components/account-devices.js";
import { encodeAdminPolicyV1 } from "../../core/components/admin-policy.js";
import { getAppComponents } from "../../core/components/dictionary.js";
import { commitDigest } from "../../core/convergence.js";
import {
  ACCOUNT_DEVICES_COMPONENT_ID,
  GROUP_ADMIN_POLICY_COMPONENT_ID,
  GROUP_MESSAGE_RETENTION_COMPONENT_ID,
} from "../../core/components/ids.js";
import { encodeMessageRetentionV1 } from "../../core/components/message-retention.js";
import { getPubkeyLeafNodeIndexes } from "../../core/group-members.js";
import { validateWelcomeGroup } from "../../core/welcome-join.js";

const DATA = ACCOUNT_DEVICES_COMPONENT_ID;
type Group = Awaited<ReturnType<typeof accountDevicesGroup>>;

const requires = (state: ClientState) =>
  requiresAccountDevices(getAppComponents(state.groupContext.extensions) ?? []);

const retention = () =>
  update(GROUP_MESSAGE_RETENTION_COMPONENT_ID, encodeMessageRetentionV1(60));

/** What a member at `receiver` makes of a commit crafted by `sender`. */
async function verdict(
  receiver: ClientState,
  sender: ClientState,
  proposals: Proposal[],
  options?: Partial<CreateCommitOptions>,
) {
  return verdictOf(receiver, await craft(sender, proposals, options), sender);
}

async function verdictOf(
  receiver: ClientState,
  commit: Awaited<ReturnType<typeof craft>>,
  sender: ClientState,
) {
  const engine = engineOf(receiver);
  const results = await ingest(engine, await wrap(commit.commit, sender));
  const taken =
    bytesToHex(engine.state.confirmationTag) ===
    bytesToHex(commit.newState.confirmationTag);
  // A refusal is the engine's own verdict, never a commit it could not read.
  const refusal = results.find((result) => result.kind === "rejected");
  expect(refusal === undefined).toBe(taken);
  return { taken, reason: refusal?.reason, commit, state: engine.state };
}

const leaf = (state: ClientState): LeafNode => {
  const node = state.ratchetTree[leafOf(state) * 2];
  if (node?.nodeType !== nodeTypes.leaf) throw new Error("no own leaf");
  return node.leaf;
};

let on: Group;
let off: Group;
beforeAll(async () => {
  on = await accountDevicesGroup({ required: true });
  off = await accountDevicesGroup({ required: false });
});

describe("who may commit what", () => {
  it("founds a group that requires 0x800d exactly when every founder supports it", () => {
    expect(requires(on.adminState)).toBe(true);
    expect(requires(off.adminState)).toBe(false);
  });

  it("takes a member's add of its own account's device, then its removal", async () => {
    const second = await verdict(on.otherState, on.memberState, [
      add(await keyPackageOf(on.member)),
    ]);
    expect(second.taken).toBe(true);
    const leaves = getPubkeyLeafNodeIndexes(second.state, on.member.pubkey);
    expect(leaves).toHaveLength(2);
    const sibling = leaves.find((index) => index !== leafOf(on.memberState))!;
    const removed = await verdict(second.state, second.commit.newState, [
      remove(sibling),
    ]);
    expect(removed.taken).toBe(true);
    expect(getPubkeyLeafNodeIndexes(removed.state, on.member.pubkey)).toEqual([
      leafOf(on.memberState),
    ]);
  });

  it("takes several of them in one commit", async () => {
    const { taken } = await verdict(on.otherState, on.memberState, [
      add(await keyPackageOf(on.member)),
      add(await keyPackageOf(on.member)),
    ]);
    expect(taken).toBe(true);
  });

  it("refuses the same add in a group that does not require 0x800d", async () => {
    const own = [add(await keyPackageOf(off.member))];
    expect((await verdict(off.otherState, off.memberState, own)).taken).toBe(
      false,
    );
    // An admin may add any account's second device in either group.
    expect((await verdict(off.otherState, off.adminState, own)).taken).toBe(
      true,
    );
  });

  it("refuses a member's add or removal of another account's device", async () => {
    for (const proposals of [
      [add(await keyPackageOf(on.other))],
      [add(await keyPackageOf(testAccount(3)))],
      [remove(leafOf(on.otherState))],
    ])
      expect(
        (await verdict(on.adminState, on.memberState, proposals)).taken,
      ).toBe(false);
  });

  it("refuses anything beside a member's own devices", async () => {
    const own = add(await keyPackageOf(on.member));
    for (const beside of [
      add(await keyPackageOf(testAccount(3))),
      remove(leafOf(on.otherState)),
      retention(),
    ]) {
      expect(
        (await verdict(on.adminState, on.memberState, [own, beside])).taken,
      ).toBe(false);
    }
  });

  it("refuses a member's own device named by reference", async () => {
    const { newState } = await propose(
      on.memberState,
      add(await keyPackageOf(on.member)),
    );
    expect(Object.keys(newState.unappliedProposals)).toHaveLength(1);
    // The receiver holds the same proposal, so the reference resolves.
    const receiver = {
      ...on.otherState,
      unappliedProposals: newState.unappliedProposals,
    };
    expect((await verdict(receiver, newState, [])).taken).toBe(false);
  });

  it("takes an admin's commit that mixes its own devices with anything", async () => {
    const { taken } = await verdict(on.otherState, on.adminState, [
      add(await keyPackageOf(on.admin)),
      add(await keyPackageOf(testAccount(3))),
    ]);
    expect(taken).toBe(true);
  });

  it("gives no authority in the commit that activates 0x800d", async () => {
    const { taken } = await verdict(off.otherState, off.memberState, [
      requireAccountDevices(off.memberState),
      add(await keyPackageOf(off.member)),
    ]);
    expect(taken).toBe(false);
  });
});

describe("data, support and the leaf limit", () => {
  it("treats data under 0x800d as unknown data before activation", async () => {
    const write = await verdict(off.otherState, off.adminState, [
      update(DATA, Uint8Array.of(1)),
    ]);
    expect(write.taken).toBe(true);
    const flawed = await keyPackageOf(testAccount(3), {
      leafData: true,
      packageData: true,
    });
    expect(
      (await verdict(off.otherState, off.adminState, [add(flawed)])).taken,
    ).toBe(true);
  });

  it("refuses data under 0x800d in the GroupContext once required", async () => {
    expect(
      (
        await verdict(on.otherState, on.adminState, [
          update(DATA, Uint8Array.of(1)),
        ])
      ).taken,
    ).toBe(false);
    // The same list written again, which changes nothing, is taken.
    expect(
      (
        await verdict(on.otherState, on.adminState, [
          requireAccountDevices(on.adminState),
        ])
      ).taken,
    ).toBe(true);
  });

  it("refuses an added KeyPackage with data under 0x800d once required", async () => {
    const joiner = testAccount(3);
    for (const [flaws, taken] of [
      [{}, true],
      [{ leafData: true }, false],
      [{ packageData: true }, false],
    ] as const) {
      const invited = add(await keyPackageOf(joiner, flaws));
      expect(
        (await verdict(on.otherState, on.adminState, [invited])).taken,
      ).toBe(taken);
      const own = add(await keyPackageOf(on.member, flaws));
      expect((await verdict(on.otherState, on.memberState, [own])).taken).toBe(
        taken,
      );
    }
  });

  it("refuses data under 0x800d in a leaf from an update path once required", async () => {
    for (const [group, taken] of [
      [on, false],
      [off, true],
    ] as const) {
      const sender = group.memberState;
      const { extensions } = leaf(sender);
      const plain = await verdict(group.otherState, sender, [], {
        leafNodePatch: { extensions },
      });
      expect(plain.taken).toBe(true);
      const flawed = await verdict(group.otherState, sender, [], {
        leafNodePatch: { extensions: withEntry(extensions) },
      });
      expect(flawed.taken).toBe(taken);
    }
  });

  it("activates only by an admin and only with every leaf's support", async () => {
    const activation = requireAccountDevices(off.adminState);
    expect(
      (await verdict(off.otherState, off.memberState, [activation])).taken,
    ).toBe(false);
    const activated = await verdict(off.otherState, off.adminState, [
      activation,
    ]);
    expect(activated.taken).toBe(true);
    expect(requires(activated.state)).toBe(true);

    const unsupporting = await keyPackageOf(testAccount(3), {
      advertises: false,
    });
    const invited = await verdict(off.otherState, off.adminState, [
      add(unsupporting),
    ]);
    expect(invited.taken).toBe(true);
    expect(
      (await verdict(invited.state, invited.commit.newState, [activation]))
        .taken,
    ).toBe(false);
    expect(
      (await verdict(on.otherState, on.adminState, [add(unsupporting)])).taken,
    ).toBe(false);
  });

  it("activates over old data only when the commit removes it", async () => {
    const written = await verdict(off.otherState, off.adminState, [
      update(DATA, Uint8Array.of(1)),
    ]);
    const activation = requireAccountDevices(off.adminState);
    const attempt = (...proposals: Proposal[]) =>
      verdict(written.state, written.commit.newState, proposals);
    expect((await attempt(activation)).taken).toBe(false);
    const removed = await attempt(activation, removeData(DATA));
    expect(removed.taken).toBe(true);
    expect(requires(removed.state)).toBe(true);
  });

  it("never lets a group stop requiring 0x800d", async () => {
    expect(
      (
        await verdict(on.otherState, on.adminState, [
          requireAccountDevices(on.adminState, false),
        ])
      ).taken,
    ).toBe(false);
  });

  it("holds each account to the leaf limit once required", async () => {
    const own = (group: Group, count: number) =>
      Promise.all(
        Array.from({ length: count }, async () =>
          add(await keyPackageOf(group.member)),
        ),
      );
    const full = await own(on, MAX_LEAVES_PER_ACCOUNT - 1);
    const atLimit = await verdict(on.otherState, on.memberState, full);
    expect(atLimit.taken).toBe(true);
    const oneMore = await own(on, 1);
    // The member's own commit and an admin's are held to the same limit.
    expect(
      (await verdict(atLimit.state, atLimit.commit.newState, oneMore)).taken,
    ).toBe(false);
    const admin = await verdict(on.otherState, on.adminState, full);
    expect(admin.taken).toBe(true);
    expect(
      (await verdict(admin.state, admin.commit.newState, oneMore)).taken,
    ).toBe(false);
    expect(
      (
        await verdict(on.otherState, on.adminState, [
          ...(await own(on, MAX_LEAVES_PER_ACCOUNT)),
        ])
      ).taken,
    ).toBe(false);

    const over = await verdict(
      off.otherState,
      off.adminState,
      await own(off, MAX_LEAVES_PER_ACCOUNT),
    );
    expect(over.taken).toBe(true);
    expect(
      (
        await verdict(over.state, over.commit.newState, [
          requireAccountDevices(off.adminState),
        ])
      ).taken,
    ).toBe(false);
  });
});

describe("standalone proposals", () => {
  /** Whether `receiver` stages a standalone proposal of the group's admin. */
  async function stages(group: Group, proposal: Proposal) {
    const { message } = await propose(group.adminState, proposal);
    const engine = engineOf(group.otherState);
    await ingest(engine, await wrap(message, group.adminState));
    return Object.keys(engine.state.unappliedProposals).length === 1;
  }

  it("refuses those that touch 0x800d or drop it, once required", async () => {
    for (const [proposal, group] of [
      [update(DATA, Uint8Array.of(1)), on],
      [removeData(DATA), on],
      [requireAccountDevices(on.adminState, false), on],
      [requiredListExtensions(on.adminState, false), on],
    ] as const)
      expect(await stages(group, proposal)).toBe(false);
    expect(await stages(on, requireAccountDevices(on.adminState))).toBe(true);
    expect(await stages(on, requiredListExtensions(on.adminState))).toBe(true);
    expect(await stages(on, retention())).toBe(true);
  });

  it("takes them before activation, as any unknown component", async () => {
    expect(await stages(off, update(DATA, Uint8Array.of(1)))).toBe(true);
  });

  it("gives a member no standalone authority over its own devices", async () => {
    const { message } = await propose(
      on.memberState,
      add(await keyPackageOf(on.member)),
    );
    const engine = engineOf(on.otherState);
    await ingest(engine, await wrap(message, on.memberState));
    expect(Object.keys(engine.state.unappliedProposals)).toHaveLength(0);
  });
});

describe("a Welcome", () => {
  const joinedBy = async (
    sender: ClientState,
    account: ReturnType<typeof testAccount>,
    options: Partial<CreateCommitOptions> = {},
    extra: Proposal[] = [],
  ) => {
    const invited = await keyPackageOf(account);
    const commit = await craft(sender, [...extra, add(invited)], options);
    const { state, groupInfo } = await join(commit.welcome!.welcome!, invited);
    return () => validateWelcomeGroup(state, groupInfo);
  };
  const infoData = {
    groupInfoExtensions: withEntry([]) as never,
  };

  it("is taken from the joiner's own account once 0x800d is required", async () => {
    expect((await joinedBy(on.memberState, on.member))()).toBe(
      on.member.pubkey,
    );
    expect(await joinedBy(off.memberState, off.member)).toThrow();
    expect((await joinedBy(off.adminState, off.member))()).toBe(
      off.admin.pubkey,
    );
  });

  it("is refused from another account that is no admin", async () => {
    expect(await joinedBy(on.otherState, on.member)).toThrow();
    expect(await joinedBy(on.otherState, testAccount(3))).toThrow();
    expect((await joinedBy(on.adminState, testAccount(3)))()).toBe(
      on.admin.pubkey,
    );
  });

  it("is refused with data under 0x800d in its GroupInfo once required", async () => {
    expect(await joinedBy(on.adminState, testAccount(3), infoData)).toThrow();
    expect(await joinedBy(on.memberState, on.member, infoData)).toThrow();
    expect((await joinedBy(off.adminState, testAccount(3), infoData))()).toBe(
      off.admin.pubkey,
    );
  });

  it("is refused when the state it joins breaks a rule", async () => {
    const siblings = await Promise.all(
      Array.from({ length: MAX_LEAVES_PER_ACCOUNT }, async () =>
        add(await keyPackageOf(on.member)),
      ),
    );
    for (const extra of [
      siblings,
      [add(await keyPackageOf(testAccount(2), { advertises: false }))],
      [add(await keyPackageOf(testAccount(2), { leafData: true }))],
      [update(DATA, Uint8Array.of(1))],
    ])
      expect(
        await joinedBy(on.adminState, testAccount(3), {}, extra),
      ).toThrow();
    expect(
      (await joinedBy(on.adminState, testAccount(3), {}, siblings.slice(1)))(),
    ).toBe(on.admin.pubkey);
  });
});

describe("which of two commits from one epoch wins", () => {
  /** The proposals of the commit `receiver` settles on, in either order. */
  async function winner(
    receiver: ClientState,
    commits: { message: NostrEvent; tag: string }[],
  ) {
    const tips = new Set<string>();
    for (const order of [commits, [...commits].reverse()]) {
      const engine = engineOf(receiver);
      await ingest(engine, ...order.map((commit) => commit.message));
      tips.add(bytesToHex(engine.state.confirmationTag));
    }
    expect(tips.size).toBe(1);
    return commits.findIndex((commit) => tips.has(commit.tag));
  }

  const racer = async (sender: ClientState, ...proposals: Proposal[]) => {
    const { commit, newState } = await craft(sender, proposals);
    return {
      message: await wrap(commit, sender),
      tag: bytesToHex(newState.confirmationTag),
      digest: bytesToHex(commitDigest(encode(mlsMessageEncoder, commit))),
      newState,
    };
  };

  it("a commit that needs an admin wins over a same-account one, an admin's own too", async () => {
    // The adder's account sorts first, so only the class can decide against it.
    expect(on.other.pubkey < on.admin.pubkey).toBe(true);
    const invite = await racer(
      on.adminState,
      add(await keyPackageOf(testAccount(3))),
    );
    const own = await racer(on.otherState, add(await keyPackageOf(on.other)));
    expect(await winner(on.memberState, [own, invite])).toBe(1);

    const promoted = await verdict(on.otherState, on.adminState, [
      update(
        GROUP_ADMIN_POLICY_COMPONENT_ID,
        encodeAdminPolicyV1([on.admin.pubkey, on.other.pubkey]),
      ),
    ]);
    const adder = promoted.state;
    const receiver = (
      await verdictOf(on.memberState, promoted.commit, on.adminState)
    ).state;
    const adminsOwn = await racer(adder, add(await keyPackageOf(on.other)));
    const adminsInvite = await racer(
      promoted.commit.newState,
      add(await keyPackageOf(testAccount(3))),
    );
    expect(await winner(receiver, [adminsOwn, adminsInvite])).toBe(1);
  });

  it("two devices that remove each other are settled by digest", async () => {
    const sibling = await keyPackageOf(on.member);
    const added = await verdict(on.otherState, on.memberState, [add(sibling)]);
    const joined = await join(added.commit.welcome!.welcome!, sibling);
    const [first, second] = [added.commit.newState, joined.state];
    const commits = [
      await racer(first, remove(leafOf(second))),
      await racer(second, remove(leafOf(first))),
    ];
    const lower = commits[0].digest < commits[1].digest ? 0 : 1;
    expect(await winner(added.state, commits)).toBe(lower);
  });
});
