/**
 * What a commit may hold where OpenMLS and ts-mls differ, each rule with a
 * commit that must be taken beside those that must be refused.
 */
import { bytesToHex } from "@noble/hashes/utils.js";
import {
  type ClientState,
  type CustomExtension,
  type Proposal,
  selfRemoveProposalType,
  wireformats,
} from "ts-mls";
import { beforeAll, describe, expect, it } from "vitest";

import {
  accountDevicesGroup,
  add,
  craft,
  engineOf,
  extensionOf,
  ingest,
  join,
  keyPackageOf,
  type KeyPackageOptions,
  leafDictionaryOf,
  leafOf,
  pathKeys,
  propose,
  remove,
  requireAccountDevices,
  requiredListExtensions,
  suite,
  update,
  withEntry,
  wrap,
} from "../../__tests__/helpers/account-devices-fixtures.js";
import { testAccount } from "../../__tests__/helpers/test-accounts.js";
import { encodeGroupProfileV1 } from "../../core/components/group-profile.js";
import { GROUP_PROFILE_COMPONENT_ID } from "../../core/components/ids.js";
import { openMlsRulesViolation } from "../../core/components/openmls-rules.js";
import { defaultCapabilities } from "../../core/default-capabilities.js";
import { createSimpleGroup } from "../../core/group.js";
import { resolveCandidateParent } from "../fork-recovery.js";
import { framedCommitProposalsWithSender } from "../wire-format.js";

const APPLICATION_ID = 1;
const RATCHET_TREE = 2;
const REQUIRED_CAPABILITIES = 3;
const EXTERNAL_PUB = 4;
const EXTERNAL_SENDERS = 5;
const LAST_RESORT = 0x0a;
const UNKNOWN = 0xf123;
const LAST_RESORT_MARK = 4;

type Options = Parameters<typeof craft>[2];
type Crafted = [proposals: Proposal[], options?: Options, sender?: ClientState];

const PATH: Options = { leafNodePatch: {} };
const bytes = (...data: number[]) => Uint8Array.of(...data);
const listing = (...types: number[]): KeyPackageOptions => ({
  capabilities: { extensions: [...defaultCapabilities().extensions, ...types] },
});

let group: Awaited<ReturnType<typeof accountDevicesGroup>>;
beforeAll(async () => {
  group = await accountDevicesGroup({ required: true });
  // A path, so that the tree has parent nodes with keys.
  const sender = group.memberState;
  const made = await craft(sender, [], PATH);
  const [admin, other] = [group.adminState, group.otherState].map(engineOf);
  const envelope = await wrap(made.commit, sender);
  await ingest(admin, envelope);
  await ingest(other, envelope);
  group = {
    ...group,
    memberState: made.newState,
    adminState: admin.state,
    otherState: other.state,
  };
});

const own = async (options?: KeyPackageOptions) =>
  add(await keyPackageOf(group.member, options));
const freshKey = async () =>
  (await keyPackageOf(group.member)).publicPackage.initKey;
const leafAt = (state: ClientState, index: number) => {
  const node = state.ratchetTree[index * 2];
  if (node?.nodeType !== 1) throw new Error(`no leaf ${index}`);
  return node.leaf;
};
const ownLeaf = () => leafAt(group.memberState, leafOf(group.memberState));
const adminKey = () => leafAt(group.adminState, 0).hpkePublicKey;
const rootKey = () => {
  const node = group.memberState.ratchetTree[3];
  if (node?.nodeType !== 2) throw new Error("no root");
  return node.parent.hpkePublicKey;
};
/** The member's state, or another, with a key in its own leaf that nobody has. */
function hiding(
  key: "hpkePublicKey" | "signaturePublicKey",
  state = group.memberState,
): ClientState {
  const ratchetTree = state.ratchetTree.slice();
  const own = leafAt(state, leafOf(state));
  const leaf = { ...own, [key]: new Uint8Array(32).fill(9) };
  ratchetTree[leafOf(state) * 2] = { nodeType: 1, leaf };
  return { ...state, ratchetTree };
}
async function newSignatureKey(account = group.member) {
  const { publicPackage, privatePackage } = await keyPackageOf(account);
  const signatureKeyPair = {
    signKey: privatePackage.signaturePrivateKey,
    publicKey: publicPackage.leafNode.signaturePublicKey,
  };
  const extensions = [
    await leafDictionaryOf(account, signatureKeyPair.publicKey),
  ];
  return { leafNodePatch: { signatureKeyPair, extensions } };
}

/** The rule that refuses a commit, or `undefined` once another member took it. */
async function judged(
  [proposals, options, sender = group.memberState]: Crafted,
  receiver = group.otherState,
) {
  const made = await craft(sender, proposals, options);
  const engine = engineOf(receiver);
  await ingest(engine, await wrap(made.commit, sender));
  const framed = framedCommitProposalsWithSender(made.commit, receiver)!;
  const violation = openMlsRulesViolation({
    parentState: receiver,
    resultingState: made.newState,
    proposals: framed.proposals,
    committerLeafIndex: framed.senderLeafIndex,
  });
  expect(engine.state.confirmationTag).toEqual(
    violation ? receiver.confirmationTag : made.newState.confirmationTag,
  );
  return violation;
}

const inLeaf = (...more: CustomExtension[]): KeyPackageOptions => ({
  ...listing(UNKNOWN, LAST_RESORT),
  leafExtensions: (extensions) => [...extensions, ...more],
});
const inPackage = (...packageExtensions: CustomExtension[]) => ({
  ...listing(UNKNOWN, LAST_RESORT),
  packageExtensions,
});
const structured = (extensionType: number, extensionData: unknown) =>
  ({ extensionType, extensionData }) as CustomExtension;
const noCapabilities = {
  extensionTypes: [],
  proposalTypes: [],
  credentialTypes: [],
};

describe("the keys a commit brings", () => {
  const INIT = "an added KeyPackage's init key is already in use";
  const ENCRYPTION = "a new encryption key is already in use";
  const SIGNATURE = "an added leaf has the signature key of a member";

  it.each<[string, string | undefined, () => Promise<Crafted>]>([
    [
      "one init key in two adds",
      INIT,
      async () => {
        const initKey = await freshKey();
        return [[await own({ initKey }), await own({ initKey })]];
      },
    ],
    [
      "an init key that is another add's leaf key",
      INIT,
      async () => {
        const key = await freshKey();
        return [[await own({ initKey: key }), await own({ leafKey: key })]];
      },
    ],
    [
      "a member's key as init key",
      INIT,
      async () => [[await own({ initKey: adminKey() })]],
    ],
    [
      "the key the path replaces as init key",
      INIT,
      async () => [[await own({ initKey: ownLeaf().hpkePublicKey })], PATH],
    ],
    [
      "a path node's key as init key",
      INIT,
      async () => {
        const key = await freshKey();
        return [[await own({ initKey: key })], pathKeys(undefined, key)];
      },
    ],
    [
      "the key the path replaces in an add",
      ENCRYPTION,
      async () => [
        [await own({ leafKey: ownLeaf().hpkePublicKey })],
        PATH,
        hiding("hpkePublicKey"),
      ],
    ],
    [
      "a member's key in a path node",
      ENCRYPTION,
      async () => [[], pathKeys(undefined, adminKey())],
    ],
    [
      "the key the path replaces in a path node",
      ENCRYPTION,
      async () => [[], pathKeys(undefined, ownLeaf().hpkePublicKey)],
    ],
    [
      "an add's key in a path node",
      ENCRYPTION,
      async () => {
        const key = await freshKey();
        return [
          [await own({ leafKey: key })],
          pathKeys(undefined, undefined, key),
        ];
      },
    ],
    [
      "the root's old key in an add",
      undefined,
      async () => [[await own({ leafKey: rootKey() })]],
    ],
    [
      "the root's old key in an add beside a path",
      undefined,
      async () => [[await own({ leafKey: rootKey() })], PATH],
    ],
    [
      "the root's old key as init key",
      undefined,
      async () => [[await own({ initKey: rootKey() })]],
    ],
    [
      "the root's old key in a path leaf",
      undefined,
      async () => [[], pathKeys(rootKey())],
    ],
    [
      "the root's old key in a path node",
      undefined,
      async () => [[], pathKeys(undefined, rootKey())],
    ],
    [
      "the signature key the path replaces",
      undefined,
      async () => [
        [
          await own({
            signatureKeyPair: {
              signKey: group.memberState.signaturePrivateKey,
              publicKey: ownLeaf().signaturePublicKey,
            },
          }),
        ],
        await newSignatureKey(),
        hiding("signaturePublicKey"),
      ],
    ],
    [
      "the signature key of a leaf that stays",
      SIGNATURE,
      async () => [
        [
          await own({
            signatureKeyPair: {
              signKey: group.memberState.signaturePrivateKey,
              publicKey: ownLeaf().signaturePublicKey,
            },
          }),
        ],
        undefined,
        hiding("signaturePublicKey"),
      ],
    ],
  ])("%s: %s", async (_, violation, make) => {
    expect(await judged(await make())).toBe(violation);
  });

  it("takes the key of a device that the commit removes", async () => {
    const first = await craft(group.memberState, [await own()]);
    const receiver = engineOf(group.otherState);
    await ingest(receiver, await wrap(first.commit, group.memberState));
    const sibling = 3;
    const { hpkePublicKey } = leafAt(first.newState, sibling);
    const again = await own({ leafKey: hpkePublicKey });
    const both: Crafted = [[remove(sibling), again], undefined, first.newState];
    expect(await judged(both, receiver.state)).toBeUndefined();
  });

  it("takes the key of a member who leaves in the same commit", async () => {
    const { adminState, memberState, otherState } = group;
    const leaving = await propose(memberState, {
      proposalType: selfRemoveProposalType,
    });
    const envelope = await wrap(leaving.message, memberState);
    const [admin, other] = [adminState, otherState].map(engineOf);
    await ingest(admin, envelope);
    await ingest(other, envelope);
    const again = await own({ leafKey: ownLeaf().hpkePublicKey });
    const both: Crafted = [[again], PATH, admin.state];
    expect(await judged(both, other.state)).toBeUndefined();
  });
});

describe("the leaves a commit brings", () => {
  const leafOfType = (type: number) =>
    `a new leaf has an extension of type ${type}`;
  const TWICE = "a new leaf has two extensions of one type";

  it.each<[string, string | undefined, () => Promise<Crafted>]>([
    [
      "no ciphersuite",
      "a new leaf does not list the group's ciphersuite",
      async () => [[await own({ capabilities: { ciphersuites: [3] } })]],
    ],
    [
      "no version",
      "a new leaf does not list the group's protocol version",
      async () => [[await own({ capabilities: { versions: [] } })]],
    ],
    [
      "no ciphersuite in the path's leaf",
      "a new leaf does not list the group's ciphersuite",
      async () => [
        [],
        {
          leafNodePatch: {
            capabilities: { ...defaultCapabilities(), ciphersuites: [3] },
          },
        },
      ],
    ],
    [
      "an unknown type twice",
      TWICE,
      async () => [
        [await own(inLeaf(extensionOf(UNKNOWN), extensionOf(UNKNOWN)))],
      ],
    ],
    [
      "a last_resort",
      leafOfType(LAST_RESORT),
      async () => [[await own(inLeaf(extensionOf(LAST_RESORT)))]],
    ],
    [
      "a ratchet_tree",
      leafOfType(RATCHET_TREE),
      async () => [[await own(inLeaf(extensionOf(RATCHET_TREE, bytes(0))))]],
    ],
    [
      "an external_pub in the path's leaf",
      leafOfType(EXTERNAL_PUB),
      async () => [
        [],
        {
          leafNodePatch: {
            extensions: [
              ...ownLeaf().extensions,
              extensionOf(EXTERNAL_PUB, bytes(1, 7)),
            ],
          },
        } as Options,
      ],
    ],
    [
      "required_capabilities",
      leafOfType(REQUIRED_CAPABILITIES),
      async () => [
        [await own(inLeaf(structured(REQUIRED_CAPABILITIES, noCapabilities)))],
      ],
    ],
    [
      "external_senders",
      leafOfType(EXTERNAL_SENDERS),
      async () => [[await own(inLeaf(structured(EXTERNAL_SENDERS, [])))]],
    ],
    [
      "an application_id with a byte after it",
      "a new leaf's application_id does not decode",
      async () => [
        [await own(inLeaf(extensionOf(APPLICATION_ID, bytes(1, 7, 7))))],
      ],
    ],
    [
      "an application_id that ends early",
      "a new leaf's application_id does not decode",
      async () => [
        [await own(inLeaf(extensionOf(APPLICATION_ID, bytes(2, 7))))],
      ],
    ],
    [
      "an application_id and an unknown type",
      undefined,
      async () => [
        [
          await own(
            inLeaf(
              extensionOf(APPLICATION_ID, bytes(1, 7)),
              extensionOf(UNKNOWN),
            ),
          ),
        ],
      ],
    ],
  ])("%s: %s", async (_, violation, make) => {
    expect(await judged(await make())).toBe(violation);
  });
});

describe("the KeyPackages a commit brings", () => {
  const packageOfType = (type: number) =>
    `a KeyPackage has an extension of type ${type}`;

  it.each<[string, string | undefined, () => KeyPackageOptions]>([
    [
      "an unknown type its leaf does not list",
      `a KeyPackage's leaf does not list extension type ${UNKNOWN}`,
      () => ({ packageExtensions: [extensionOf(UNKNOWN)] }),
    ],
    [
      "an unknown type twice",
      "a KeyPackage has two extensions of one type",
      () => inPackage(extensionOf(UNKNOWN), extensionOf(UNKNOWN)),
    ],
    [
      "an application_id",
      packageOfType(APPLICATION_ID),
      () => inPackage(extensionOf(APPLICATION_ID, bytes(1, 7))),
    ],
    [
      "a ratchet_tree",
      packageOfType(RATCHET_TREE),
      () => inPackage(extensionOf(RATCHET_TREE, bytes(0))),
    ],
    [
      "required_capabilities",
      packageOfType(REQUIRED_CAPABILITIES),
      () => inPackage(structured(REQUIRED_CAPABILITIES, noCapabilities)),
    ],
    [
      "an external_pub",
      packageOfType(EXTERNAL_PUB),
      () => inPackage(extensionOf(EXTERNAL_PUB, bytes(1, 7))),
    ],
    [
      "external_senders",
      packageOfType(EXTERNAL_SENDERS),
      () => inPackage(structured(EXTERNAL_SENDERS, [])),
    ],
    [
      "a last_resort with data",
      "a KeyPackage's last_resort extension has data",
      () => inPackage(extensionOf(LAST_RESORT, bytes(0))),
    ],
    ["an unknown type", undefined, () => inPackage(extensionOf(UNKNOWN))],
    [
      "the older last_resort mark alone",
      undefined,
      () => inPackage(extensionOf(LAST_RESORT)),
    ],
    [
      "the mark in the leaf's dictionary",
      undefined,
      () => ({
        leafExtensions: (e) => withEntry(e, LAST_RESORT_MARK, bytes()),
      }),
    ],
    [
      "a life without end",
      undefined,
      () => ({ lifetime: { notBefore: 0n, notAfter: 2n ** 64n - 1n } }),
    ],
  ])("%s: %s", async (_, violation, make) => {
    expect(await judged([[await own(make())]])).toBe(violation);
  });
});

it("refuses a dictionary or a mark with a byte after it", async () => {
  const { memberState, otherState } = group;
  const longer = (extension: CustomExtension) =>
    extensionOf(extension.extensionType, bytes(...extension.extensionData, 0));
  const mark = (...data: number[]) =>
    withEntry<CustomExtension>([], LAST_RESORT_MARK, bytes(...data));
  const cases: [taken: boolean, options: KeyPackageOptions][] = [
    [true, { packageExtensions: mark() }],
    [false, { packageExtensions: mark(0) }],
    [false, { packageExtensions: mark().map(longer) }],
    [false, { leafExtensions: (extensions) => extensions.map(longer) }],
  ];
  for (const [taken, options] of cases) {
    const made = await craft(memberState, [await own(options)]);
    const engine = engineOf(otherState);
    await ingest(engine, await wrap(made.commit, memberState));
    expect(engine.state.confirmationTag).toEqual(
      (taken ? made.newState : otherState).confirmationTag,
    );
  }
});

it("reads on in a batch that holds such a commit", async () => {
  const odd = await own(
    inPackage(structured(REQUIRED_CAPABILITIES, noCapabilities)),
  );
  const { memberState, otherState } = group;
  const refused = await craft(memberState, [odd]);
  const taken = await craft(memberState, [await own()]);
  const engine = engineOf(otherState);
  const envelopes = await Promise.all(
    [refused, taken].map((made) => wrap(made.commit, memberState)),
  );
  for await (const _ of engine.ingest(envelopes));
  expect(engine.state.confirmationTag).toEqual(taken.newState.confirmationTag);
});

describe("proposals that repeat", () => {
  const rename = (name: string) =>
    update(
      GROUP_PROFILE_COMPONENT_ID,
      encodeGroupProfileV1({ name, description: "" }),
    );

  it("counts an add, a removal and the group's extensions once", async () => {
    const device = await own();
    expect(await judged([[device, device]])).toBeUndefined();
    const { adminState, memberState } = group;
    const gone = remove(leafOf(memberState));
    expect(await judged([[gone, gone], PATH, adminState])).toBeUndefined();
    const same = requiredListExtensions(adminState);
    expect(await judged([[same, same], PATH, adminState])).toBeUndefined();
  });

  it("counts an add once in an own commit that is read back", async () => {
    const { memberState: parent } = group;
    const device = await own();
    const made = await craft(parent, [device, device]);
    if (made.commit.wireformat !== wireformats.mls_public_message)
      throw new Error("no public commit");
    const resolution = await resolveCandidateParent({
      ciphersuite: suite,
      parent,
      message: made.commit,
      callback: () => "reject",
      known: {
        parentTag: bytesToHex(parent.confirmationTag),
        state: made.newState,
      },
    });
    expect(resolution.kind).toBe("resolved");
  });

  it("refuses two changes of one component, also when they are the same", async () => {
    const { adminState, otherState } = group;
    for (const name of ["One", "Two"]) {
      const made = await craft(adminState, [rename("One"), rename(name)]);
      const engine = engineOf(otherState);
      const results = await ingest(engine, await wrap(made.commit, adminState));
      expect(results.map((result) => result.kind)).toContain("rejected");
      expect(engine.state.confirmationTag).toEqual(otherState.confirmationTag);
    }
  });
});

it.each([
  ["an application_id", APPLICATION_ID, bytes(1, 7)],
  ["a ratchet_tree", RATCHET_TREE, bytes(0)],
  ["an external_pub", EXTERNAL_PUB, bytes(1, 7)],
])("refuses %s in the GroupContext", async (_, type, data) => {
  const { adminState } = group;
  const proposal = requiredListExtensions(adminState);
  if (!("groupContextExtensions" in proposal)) throw new Error("no extensions");
  const { extensions } = proposal.groupContextExtensions;
  const extension = extensionOf(type, data);
  const odd = {
    ...proposal,
    groupContextExtensions: {
      extensions: [
        ...extensions,
        extension as unknown as (typeof extensions)[number],
      ],
    },
  };
  expect(await judged([[proposal], PATH, adminState])).toBeUndefined();
  expect(await judged([[odd], PATH, adminState])).toBe(
    `a GroupContext has an extension of type ${type}`,
  );
});

describe("a member whom the commit removes judges it as one who stays", () => {
  /** Whether each of the two took an admin's commit that removes one of them. */
  async function takenBy(
    proposals: Proposal[],
    options?: Options,
    sender = group.adminState,
  ) {
    const gone = remove(leafOf(group.otherState));
    const made = await craft(sender, [gone, ...proposals], options);
    const envelope = await wrap(made.commit, sender);
    const [stays, goes] = [group.memberState, group.otherState].map(engineOf);
    await ingest(stays, envelope);
    await ingest(goes, envelope);
    const { epoch } = stays.state.groupContext;
    return {
      stays: epoch === made.newState.groupContext.epoch,
      goes: goes.state.groupActiveState.kind === "removedFromGroup",
    };
  }
  const device = async (options?: KeyPackageOptions) =>
    add(await keyPackageOf(group.admin, options));
  const TAKEN = { stays: true, goes: true };
  const REFUSED = { stays: false, goes: false };

  it("when the committer's account goes over the leaf limit", async () => {
    const devices = await Promise.all(
      Array.from({ length: 20 }, () => device()),
    );
    expect(await takenBy(devices)).toEqual(REFUSED);
    expect(await takenBy(devices.slice(1))).toEqual(TAKEN);
  });

  it("when the path's leaf has the init key of an add", async () => {
    const initKey = await freshKey();
    const added = [await device({ initKey })];
    expect(await takenBy(added, pathKeys(initKey))).toEqual(REFUSED);
    expect(await takenBy(added)).toEqual(TAKEN);
  });

  it("when an add has the signature key that the path gives up", async () => {
    const { adminState } = group;
    const { signaturePublicKey } = leafAt(adminState, 0);
    const added = await device({
      signatureKeyPair: {
        signKey: adminState.signaturePrivateKey,
        publicKey: signaturePublicKey,
      },
    });
    const options = await newSignatureKey(group.admin);
    const sender = hiding("signaturePublicKey", adminState);
    expect(await takenBy([added], options, sender)).toEqual(TAKEN);
    expect(await takenBy([added], undefined, sender)).toEqual(REFUSED);
  });
});

it("lets a member go whom the commit removes as the committer's leaf gains a support", async () => {
  const [admin, member, other] = [6, 9, 1].map(testAccount);
  const old = { advertises: false };
  const creator = await keyPackageOf(admin, old);
  const { clientState } = await createSimpleGroup(creator, suite, "Devices", {
    relays: ["wss://relay.test"],
  });
  const packages = [await keyPackageOf(member), await keyPackageOf(other)];
  const founding = await craft(clientState, packages.map(add));
  const [stays, goes] = await Promise.all(
    packages.map(
      async (one) => (await join(founding.welcome!.welcome!, one)).state,
    ),
  );
  const sender = founding.newState;
  const { signaturePublicKey } = leafAt(sender, 0);
  const made = await craft(
    sender,
    [remove(leafOf(goes)), requireAccountDevices(sender)],
    {
      leafNodePatch: {
        extensions: [await leafDictionaryOf(admin, signaturePublicKey)],
      },
    },
  );
  const envelope = await wrap(made.commit, sender);
  const [staying, going] = [engineOf(stays), engineOf(goes)];
  await ingest(staying, envelope);
  await ingest(going, envelope);
  expect(staying.state.confirmationTag).toEqual(made.newState.confirmationTag);
  expect(going.state.groupActiveState.kind).toBe("removedFromGroup");
});
