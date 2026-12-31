/** @module @category Core - App Components */
import { bytesToHex } from "@noble/hashes/utils.js";
import {
  defaultExtensionTypes,
  defaultProposalTypes,
  nodeTypes,
  protocolVersions,
  selfRemoveProposalType,
  type ClientState,
  type CustomExtension,
  type KeyPackage,
  type LeafNode,
  type ProposalWithSender,
} from "ts-mls";

import { decodeVarint } from "../binary.js";
import { LAST_RESORT_EXTENSION_TYPE } from "../protocol.js";
import { bytesEqual } from "./bytes.js";
import { diffChangedLeaves } from "./tree-diff.js";

/**
 * What OpenMLS asks of the leaves, KeyPackages, keys and group extensions a
 * commit brings where ts-mls asks less. MDK refuses a commit that breaks one of
 * these rules, so a client that applied it would be alone on its branch.
 *
 * @see openmls/src/group/public_group/validation.rs `validate_key_uniqueness`, `validate_leaf_node_capabilities`
 * @see openmls/src/extensions/mod.rs `validate_extension_type`
 */

interface TypedExtension {
  extensionType: number;
  extensionData: unknown;
}

/** Extensions of a GroupContext, a GroupInfo or a KeyPackage, never of a leaf. */
const NEVER_IN_A_LEAF: ReadonlySet<number> = new Set([
  defaultExtensionTypes.ratchet_tree,
  defaultExtensionTypes.required_capabilities,
  defaultExtensionTypes.external_pub,
  defaultExtensionTypes.external_senders,
  LAST_RESORT_EXTENSION_TYPE,
]);

/** Extensions of a leaf, a GroupInfo or a KeyPackage, never of a GroupContext. */
const NEVER_IN_A_GROUP_CONTEXT: ReadonlySet<number> = new Set([
  defaultExtensionTypes.application_id,
  defaultExtensionTypes.ratchet_tree,
  defaultExtensionTypes.external_pub,
  LAST_RESORT_EXTENSION_TYPE,
]);

/** Extensions of a leaf, a GroupContext or a GroupInfo, never of a KeyPackage. */
const NEVER_IN_A_KEY_PACKAGE: ReadonlySet<number> = new Set([
  defaultExtensionTypes.application_id,
  defaultExtensionTypes.ratchet_tree,
  defaultExtensionTypes.required_capabilities,
  defaultExtensionTypes.external_pub,
  defaultExtensionTypes.external_senders,
]);

function hasRepeatedType(extensions: readonly TypedExtension[]): boolean {
  return (
    new Set(extensions.map((extension) => extension.extensionType)).size !==
    extensions.length
  );
}

/** Whether `data` is one byte string and nothing after it. */
function isOneByteString(data: unknown): boolean {
  if (!(data instanceof Uint8Array)) return false;
  try {
    const { value, length } = decodeVarint(data);
    return BigInt(data.length - length) === value;
  } catch {
    return false;
  }
}

/** Why no commit may bring `leaf` to a group of `ciphersuite`, or `undefined`. */
export function newLeafViolation(
  leaf: LeafNode,
  ciphersuite: number,
): string | undefined {
  const extensions = leaf.extensions as readonly TypedExtension[];
  if (!leaf.capabilities.versions.includes(protocolVersions.mls10))
    return "a new leaf does not list the group's protocol version";
  if (!leaf.capabilities.ciphersuites.includes(ciphersuite))
    return "a new leaf does not list the group's ciphersuite";
  if (hasRepeatedType(extensions))
    return "a new leaf has two extensions of one type";
  for (const { extensionType, extensionData } of extensions) {
    if (NEVER_IN_A_LEAF.has(extensionType))
      return `a new leaf has an extension of type ${extensionType}`;
    if (
      extensionType === defaultExtensionTypes.application_id &&
      !isOneByteString(extensionData)
    )
      return "a new leaf's application_id does not decode";
  }
  return undefined;
}

/** Why no commit may add `keyPackage` on account of its own extensions, or `undefined`. */
export function keyPackageExtensionsViolation(
  keyPackage: KeyPackage,
): string | undefined {
  const extensions: readonly CustomExtension[] = keyPackage.extensions;
  if (hasRepeatedType(extensions))
    return "a KeyPackage has two extensions of one type";
  for (const { extensionType, extensionData } of extensions) {
    if (NEVER_IN_A_KEY_PACKAGE.has(extensionType))
      return `a KeyPackage has an extension of type ${extensionType}`;
    if (!keyPackage.leafNode.capabilities.extensions.includes(extensionType))
      return `a KeyPackage's leaf does not list extension type ${extensionType}`;
    if (
      extensionType === LAST_RESORT_EXTENSION_TYPE &&
      extensionData.length !== 0
    )
      return "a KeyPackage's last_resort extension has data";
  }
  return undefined;
}

/** The public keys on the direct path of the leaf at `leafIndex`, the root's included. */
function pathKeys(
  tree: ClientState["ratchetTree"],
  leafIndex: number,
): Uint8Array[] {
  const root = 2 ** Math.floor(Math.log2(tree.length)) - 1;
  const keys: Uint8Array[] = [];
  let index = leafIndex * 2;
  for (let level = 1; index !== root; level *= 2) {
    index = (index | level) & ~(level * 2);
    const node = tree[index];
    if (node?.nodeType === nodeTypes.parent)
      keys.push(node.parent.hpkePublicKey);
  }
  return keys;
}

/**
 * Why a commit's new leaves, KeyPackages, keys or group extensions are not
 * allowed, or `undefined`. Besides {@link newLeafViolation} and
 * {@link keyPackageExtensionsViolation}:
 *
 * - a GroupContextExtensions proposal has only types a GroupContext may have;
 * - the encryption key of a new leaf or path node is no other new one's, and no
 *   member's who is not removed, the key that an Update or the path replaces
 *   included;
 * - the init key of an added KeyPackage is no other's, and none of those
 *   encryption keys;
 * - the signature key of an added leaf is no member's who is not removed,
 *   except the committer's own where the path replaces that leaf.
 *
 * `proposals` is the commit's complete list.
 */
export function openMlsRulesViolation(args: {
  parentState: ClientState;
  resultingState: ClientState;
  proposals: readonly ProposalWithSender[];
  committerLeafIndex: number | undefined;
}): string | undefined {
  const { parentState, resultingState, proposals, committerLeafIndex } = args;
  const ciphersuite = parentState.groupContext.cipherSuite;
  const added: KeyPackage[] = [];
  const removed = new Set<number>();
  for (const { proposal, senderLeafIndex } of proposals) {
    if (proposal.proposalType === defaultProposalTypes.add && "add" in proposal)
      added.push(proposal.add.keyPackage);
    else if (
      proposal.proposalType === defaultProposalTypes.remove &&
      "remove" in proposal
    )
      removed.add(Number(proposal.remove.removed));
    else if (
      proposal.proposalType === selfRemoveProposalType &&
      senderLeafIndex !== undefined
    )
      removed.add(Number(senderLeafIndex));
    else if (
      proposal.proposalType === defaultProposalTypes.group_context_extensions &&
      "groupContextExtensions" in proposal
    )
      for (const { extensionType } of proposal.groupContextExtensions
        .extensions)
        if (NEVER_IN_A_GROUP_CONTEXT.has(extensionType))
          return `a GroupContext has an extension of type ${extensionType}`;
  }

  const replaced = diffChangedLeaves(
    parentState.ratchetTree,
    resultingState.ratchetTree,
  ).filter(
    ({ leaf }) =>
      !added.some((keyPackage) =>
        bytesEqual(keyPackage.leafNode.signature, leaf.signature),
      ),
  );
  const hasPath =
    committerLeafIndex !== undefined &&
    replaced.some(({ leafIndex }) => leafIndex === committerLeafIndex);
  const newLeaves = [
    ...added.map((keyPackage) => keyPackage.leafNode),
    ...replaced.map(({ leaf }) => leaf),
  ];

  if (newLeaves.length === 0) return undefined;

  for (const keyPackage of added) {
    const violation = keyPackageExtensionsViolation(keyPackage);
    if (violation) return violation;
  }
  for (const leaf of newLeaves) {
    const violation = newLeafViolation(leaf, ciphersuite);
    if (violation) return violation;
  }

  const encryptionKeys = new Set<string>();
  const signatureKeys = new Set<string>();
  for (const [index, node] of parentState.ratchetTree.entries()) {
    if (node?.nodeType !== nodeTypes.leaf || removed.has(index / 2)) continue;
    encryptionKeys.add(bytesToHex(node.leaf.hpkePublicKey));
    if (!hasPath || index / 2 !== committerLeafIndex)
      signatureKeys.add(bytesToHex(node.leaf.signaturePublicKey));
  }
  for (const key of [
    ...newLeaves.map((leaf) => leaf.hpkePublicKey),
    ...(hasPath
      ? pathKeys(resultingState.ratchetTree, committerLeafIndex)
      : []),
  ]) {
    if (encryptionKeys.has(bytesToHex(key)))
      return "a new encryption key is already in use";
    encryptionKeys.add(bytesToHex(key));
  }
  const initKeys = new Set<string>();
  for (const keyPackage of added) {
    const initKey = bytesToHex(keyPackage.initKey);
    if (initKeys.has(initKey) || encryptionKeys.has(initKey))
      return "an added KeyPackage's init key is already in use";
    initKeys.add(initKey);
    if (signatureKeys.has(bytesToHex(keyPackage.leafNode.signaturePublicKey)))
      return "an added leaf has the signature key of a member";
  }
  return undefined;
}
