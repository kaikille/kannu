import {
  appDataUpdateProposalType,
  defaultCredentialTypes,
  defaultProposalTypes,
  type LeafNode,
  nodeTypes,
  type Proposal,
  selfRemoveProposalType,
} from "ts-mls";
import { beforeAll, describe, expect, it } from "vitest";

import {
  keyPackageOf,
  withEntry,
} from "../../../__tests__/helpers/account-devices-fixtures.js";
import { testAccount } from "../../../__tests__/helpers/test-accounts.js";
import {
  accountDevicesStateViolation,
  accountDevicesTransitionViolation,
  advertisesAccountDevices,
  classifyCommit,
  MAX_LEAVES_PER_ACCOUNT,
} from "../account-devices.js";
import { ACCOUNT_DEVICES_COMPONENT_ID } from "../ids.js";

const ON = [0x8003, ACCOUNT_DEVICES_COMPONENT_ID];
const OFF = [0x8003];

let mine: LeafNode;
let sibling: LeafNode;
let theirs: LeafNode;
let ratchetTree: any;
const tree = (...leaves: (LeafNode | undefined)[]): any =>
  leaves.flatMap((leaf) => [
    leaf && { nodeType: nodeTypes.leaf, leaf },
    undefined,
  ]);

beforeAll(async () => {
  const leaf = async (slot: number) =>
    (await keyPackageOf(testAccount(slot))).publicPackage.leafNode;
  [mine, sibling, theirs] = [await leaf(0), await leaf(0), await leaf(1)];
  ratchetTree = tree(mine, sibling, theirs);
});

const byValue = (proposal: Proposal) =>
  ({ proposal, senderLeafIndex: 0, authenticated: false }) as any;
const add = (leafNode: LeafNode): Proposal =>
  ({
    proposalType: defaultProposalTypes.add,
    add: { keyPackage: { leafNode, extensions: [] } },
  }) as any;
const remove = (removed: number): Proposal =>
  ({ proposalType: defaultProposalTypes.remove, remove: { removed } }) as any;

describe("classifyCommit", () => {
  const classify = (proposals: any[], requiredIds = ON, committer = 0) =>
    classifyCommit(proposals, {
      ratchetTree,
      requiredIds,
      committerLeafIndex: committer,
    });

  it("names the class MDK gives each commit", () => {
    expect(classify([])).toBe("self-update");
    const leave = byValue({ proposalType: selfRemoveProposalType });
    expect(classify([leave, leave])).toBe("self-remove-only");
    expect(classify([byValue(add(sibling))])).toBe("same-account");
    expect(classify([byValue(remove(1))])).toBe("same-account");
    expect(classify([byValue(add(sibling)), byValue(remove(1))])).toBe(
      "same-account",
    );
    for (const proposals of [
      [byValue(add(theirs))],
      [byValue(remove(2))],
      // The committer's own leaf, and a leaf that is not there.
      [byValue(remove(0))],
      [byValue(remove(9))],
      [byValue(add(sibling)), byValue(add(theirs))],
      [byValue(add(sibling)), leave],
    ])
      expect(classify(proposals)).toBe("admin-required");
    expect(classify([byValue(add(sibling))], OFF)).toBe("admin-required");
    expect(classify([byValue(add(sibling))], ON, 2)).toBe("admin-required");
  });

  it("counts a proposal as by value only when ts-mls marks it so", () => {
    const proposal = add(sibling);
    for (const committed of [
      { proposal, senderLeafIndex: 0, authenticated: true },
      { proposal, senderLeafIndex: 0 },
    ])
      expect(classify([committed])).toBe("admin-required");
  });
});

describe("the state and transition rules", () => {
  it("counts leaves per account identity, whatever its bytes", () => {
    const malformed = {
      ...mine,
      credential: {
        credentialType: defaultCredentialTypes.basic,
        identity: Uint8Array.of(1, 2),
      },
    } as LeafNode;
    const full = Array<LeafNode>(MAX_LEAVES_PER_ACCOUNT).fill(malformed);
    expect(accountDevicesStateViolation([], tree(...full, mine))).toBe(
      undefined,
    );
    expect(accountDevicesStateViolation([], tree(...full, malformed))).toMatch(
      /more than 20 leaves/,
    );
  });

  it("refuses a leaf without a basic credential", () => {
    const x509 = {
      ...mine,
      credential: {
        credentialType: defaultCredentialTypes.x509,
        certificates: [],
      },
    } as unknown as LeafNode;
    expect(accountDevicesStateViolation([], tree(x509))).toMatch(
      /basic credential/,
    );
  });

  it("allows an AppDataUpdate for 0x800d only while it is not required", () => {
    const erase = {
      proposalType: appDataUpdateProposalType,
      appDataUpdate: {
        componentId: ACCOUNT_DEVICES_COMPONENT_ID,
        operation: "remove",
      },
    } as Proposal;
    const violation = (parentRequiredIds: number[]) =>
      accountDevicesTransitionViolation({
        parentRequiredIds,
        resultingRequiredIds: ON,
        proposals: [erase],
      });
    expect(violation(ON)).toMatch(/targets/);
    expect(violation(OFF)).toBe(undefined);
  });

  it("reads support from a leaf's app_components alone", async () => {
    expect(advertisesAccountDevices(mine)).toBe(true);
    const old = await keyPackageOf(testAccount(0), { advertises: false });
    const { leafNode } = old.publicPackage;
    expect(advertisesAccountDevices(leafNode)).toBe(false);
    expect(
      advertisesAccountDevices({
        ...leafNode,
        extensions: withEntry(leafNode.extensions),
      }),
    ).toBe(false);
  });
});
