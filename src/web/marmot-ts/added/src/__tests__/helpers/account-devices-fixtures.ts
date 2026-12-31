import { bytesToHex, hexToBytes } from "@noble/hashes/utils.js";
import type { NostrEvent } from "applesauce-core/helpers/event";
import {
  appDataUpdateProposalType,
  type Capabilities,
  type CiphersuiteImpl,
  type ClientState,
  createCommit,
  createProposal,
  type CustomExtension,
  defaultCryptoProvider,
  defaultProposalTypes,
  generateKeyPackageWithKey,
  generateSignatureKeyPair,
  getAppDataDictionary,
  getCiphersuiteImpl,
  type GroupContextExtension,
  joinGroupWithExtensions,
  type Lifetime,
  makeAppDataDictionaryExtension,
  type MlsMessage,
  type Proposal,
  type SignatureKeyPair,
  unsafeTestingAuthenticationService,
  type Welcome,
} from "ts-mls";

import { defaultMarmotClientConfig } from "../../core/client-config.js";
import { encodeComponentsList } from "../../core/components/app-components-list.js";
import { produceAccountIdentityProof } from "../../core/components/account-identity-proof.js";
import {
  getAppComponents,
  makeLeafAppComponentsExtension,
} from "../../core/components/dictionary.js";
import {
  ACCOUNT_DEVICES_COMPONENT_ID,
  APP_COMPONENTS_COMPONENT_ID,
  SUPPORTED_APP_COMPONENT_IDS,
} from "../../core/components/ids.js";
import { createCredential } from "../../core/credential.js";
import { defaultCapabilities } from "../../core/default-capabilities.js";
import { createSimpleGroup } from "../../core/group.js";
import type { CompleteKeyPackage } from "../../core/key-package.js";
import { MarmotGroupEngine } from "../../engine/group-engine.js";
import { createDefaultKeyPackageLifetime } from "../../utils/timestamp.js";
import { testPeeler } from "./engine-seam-fixtures.js";
import { testAccount } from "./test-accounts.js";

type Account = ReturnType<typeof testAccount>;
type CraftOptions = Partial<Parameters<typeof createCommit>[0]>;

export const suite: CiphersuiteImpl = await getCiphersuiteImpl(
  "MLS_128_DHKEMX25519_AES128GCM_SHA256_Ed25519",
  defaultCryptoProvider,
);

/** ts-mls with none of Marmot's checks, so a test can craft any commit. */
export const context = {
  cipherSuite: suite,
  authService: unsafeTestingAuthenticationService,
  clientConfig: defaultMarmotClientConfig,
};

/** `extensions` with an entry in their dictionary, by default one for `0x800d`. */
export function withEntry<T>(
  extensions: readonly T[],
  componentId: number = ACCOUNT_DEVICES_COMPONENT_ID,
  data = Uint8Array.of(1),
): T[] {
  const entry = { componentId, data };
  const dictionary =
    getAppDataDictionary(extensions as unknown as GroupContextExtension[]) ??
    [];
  const extension = makeAppDataDictionaryExtension(
    [
      ...dictionary.filter((e) => e.componentId !== entry.componentId),
      entry,
    ].sort((a, b) => a.componentId - b.componentId),
  );
  return [
    ...extensions.filter(
      (e) => (e as CustomExtension).extensionType !== extension.extensionType,
    ),
    extension as T,
  ];
}

/** Flaws and choices for {@link keyPackageOf}. Keys are raw public keys. */
export interface KeyPackageOptions {
  advertises?: boolean;
  leafData?: boolean;
  packageData?: boolean;
  signatureKeyPair?: SignatureKeyPair;
  initKey?: Uint8Array;
  leafKey?: Uint8Array;
  lifetime?: Lifetime;
  capabilities?: Partial<Capabilities>;
  /** Changes the extensions of the leaf, which are its dictionary alone. */
  leafExtensions?: (own: CustomExtension[]) => CustomExtension[];
  /** All extensions of the KeyPackage itself. */
  packageExtensions?: CustomExtension[];
}

/** An extension of any type, a default one included, which ts-mls refuses to make. */
export const extensionOf = (
  extensionType: number,
  extensionData = new Uint8Array(),
) => ({ extensionType, extensionData }) as CustomExtension;

/** The dictionary a leaf of `account` has under the signature key of `publicKey`. */
export async function leafDictionaryOf(
  account: Account,
  publicKey: Uint8Array,
  advertises = true,
): Promise<CustomExtension> {
  const proof = await produceAccountIdentityProof({
    signer: account.signer,
    accountIdentity: hexToBytes(account.pubkey),
    mlsSignatureKey: publicKey,
    ciphersuite: suite.id,
  });
  return makeLeafAppComponentsExtension(
    proof,
    SUPPORTED_APP_COMPONENT_IDS.filter(
      (id) => advertises || id !== ACCOUNT_DEVICES_COMPONENT_ID,
    ),
  );
}

/** The suite, whose next key pairs show the public keys given. */
function suiteWithKeys(keys: (Uint8Array | undefined)[]): CiphersuiteImpl {
  const { hpke } = suite;
  const generateKeyPair = async () => {
    const pair = await hpke.generateKeyPair();
    const key = keys.shift();
    return key ? { ...pair, publicKey: await hpke.importPublicKey(key) } : pair;
  };
  return { ...suite, hpke: { ...hpke, generateKeyPair } };
}

/**
 * Options for {@link craft} whose update path shows the public keys given: its
 * leaf's first, then its nodes' from the lowest up.
 */
export function pathKeys(...keys: (Uint8Array | undefined)[]): CraftOptions {
  const { hpke } = suite;
  // ts-mls derives a node's pair again when it keeps the path's private keys.
  const shown = new Map<string, Uint8Array | undefined>();
  const deriveKeyPair = async (secret: Uint8Array) => {
    const name = bytesToHex(secret);
    if (!shown.has(name)) shown.set(name, keys.shift());
    const pair = await hpke.deriveKeyPair(secret);
    const key = shown.get(name);
    return key ? { ...pair, publicKey: await hpke.importPublicKey(key) } : pair;
  };
  const cipherSuite = { ...suite, hpke: { ...hpke, deriveKeyPair } };
  return { leafNodePatch: {}, context: { ...context, cipherSuite } };
}

/** A KeyPackage of `account`, with the flaws a test asks for. */
export async function keyPackageOf(
  account: Account,
  options: KeyPackageOptions = {},
): Promise<CompleteKeyPackage> {
  const signatureKeyPair =
    options.signatureKeyPair ?? (await generateSignatureKeyPair(suite));
  const own = [
    await leafDictionaryOf(
      account,
      signatureKeyPair.publicKey,
      options.advertises,
    ),
  ];
  const leaf = options.leafExtensions?.(own) ?? own;
  return generateKeyPackageWithKey({
    credential: createCredential(account.pubkey),
    capabilities: { ...defaultCapabilities(), ...options.capabilities },
    lifetime: options.lifetime ?? createDefaultKeyPackageLifetime(),
    signatureKeyPair,
    // ts-mls makes the init key first, then the leaf's.
    cipherSuite: suiteWithKeys([options.initKey, options.leafKey]),
    extensions:
      options.packageExtensions ?? (options.packageData ? withEntry([]) : []),
    leafNodeExtensions: options.leafData ? withEntry(leaf) : leaf,
  });
}

export const add = (keyPackage: CompleteKeyPackage): Proposal => ({
  proposalType: defaultProposalTypes.add,
  add: { keyPackage: keyPackage.publicPackage },
});

export const remove = (leafIndex: number): Proposal => ({
  proposalType: defaultProposalTypes.remove,
  remove: { removed: leafIndex },
});

export const update = (componentId: number, data: Uint8Array): Proposal => ({
  proposalType: appDataUpdateProposalType,
  appDataUpdate: { componentId, operation: "update", update: data },
});

export const removeData = (componentId: number): Proposal => ({
  proposalType: appDataUpdateProposalType,
  appDataUpdate: { componentId, operation: "remove" },
});

/** The parent's required list with `0x800d` in it, or without. */
export function requireAccountDevices(
  state: ClientState,
  required = true,
): Proposal {
  const ids = (getAppComponents(state.groupContext.extensions) ?? []).filter(
    (id) => id !== ACCOUNT_DEVICES_COMPONENT_ID,
  );
  return update(
    APP_COMPONENTS_COMPONENT_ID,
    encodeComponentsList(
      required ? [...ids, ACCOUNT_DEVICES_COMPONENT_ID] : ids,
    ),
  );
}

/** The same change of the required list, as a whole new set of extensions. */
export function requiredListExtensions(
  state: ClientState,
  required = true,
): Proposal {
  const { extensions } = state.groupContext;
  const proposal = requireAccountDevices(state, required);
  if (!("appDataUpdate" in proposal)) throw new Error("no list");
  const { componentId, ...change } = proposal.appDataUpdate;
  if (change.operation !== "update") throw new Error("no list");
  const dictionary = makeAppDataDictionaryExtension(
    getAppDataDictionary(extensions)!.map((e) =>
      e.componentId === componentId ? { componentId, data: change.update } : e,
    ),
  );
  return {
    proposalType: defaultProposalTypes.group_context_extensions,
    groupContextExtensions: {
      extensions: extensions.map((e) =>
        e.extensionType === dictionary.extensionType ? dictionary : e,
      ),
    },
  };
}

export const leafOf = (state: ClientState) =>
  Number(state.privatePath.leafIndex);

/** Commits `proposals` as `state` without any of Marmot's checks. */
export function craft(
  state: ClientState,
  extraProposals: Proposal[],
  options: CraftOptions = {},
) {
  return createCommit({
    context,
    state,
    wireAsPublicMessage: true,
    ratchetTreeExtension: true,
    extraProposals,
    ...options,
  });
}

export function propose(state: ClientState, proposal: Proposal) {
  return createProposal({
    context,
    state,
    wireAsPublicMessage: true,
    proposal,
  });
}

export function join(welcome: Welcome, keyPackage: CompleteKeyPackage) {
  return joinGroupWithExtensions({
    context,
    welcome,
    keyPackage: keyPackage.publicPackage,
    privateKeys: keyPackage.privatePackage,
  });
}

export function engineOf(state: ClientState) {
  return new MarmotGroupEngine({
    state,
    ciphersuite: suite,
    peeler: testPeeler(suite),
  });
}

export function wrap(message: MlsMessage, sender: ClientState) {
  return testPeeler(suite).wrapGroupMessage(message, sender);
}

/** Feeds envelopes to an engine one at a time and returns what it made of them. */
export async function ingest(
  engine: MarmotGroupEngine<NostrEvent>,
  ...envelopes: NostrEvent[]
) {
  const results = [];
  for (const envelope of envelopes)
    for await (const result of engine.ingest([envelope])) results.push(result);
  return results;
}

/**
 * A group with an admin (`testAccount(6)`), a member (`testAccount(9)`) and
 * another member (`testAccount(1)`), as each of them sees it at epoch 1.
 */
export async function accountDevicesGroup(options: { required: boolean }) {
  const admin = testAccount(6);
  const member = testAccount(9);
  const other = testAccount(1);
  const creator = await keyPackageOf(admin);
  const memberPackage = await keyPackageOf(member);
  const otherPackage = await keyPackageOf(other);
  const { clientState } = await createSimpleGroup(creator, suite, "Devices", {
    relays: ["wss://relay.test"],
    // An unsupporting founder is the one way to found a group without 0x800d.
    foundingKeyPackages: options.required
      ? []
      : [(await keyPackageOf(other, { advertises: false })).publicPackage],
  });
  const founding = await craft(clientState, [
    add(memberPackage),
    add(otherPackage),
  ]);
  const welcome = founding.welcome!.welcome!;
  return {
    admin,
    member,
    other,
    adminState: founding.newState,
    memberState: (await join(welcome, memberPackage)).state,
    otherState: (await join(welcome, otherPackage)).state,
  };
}
