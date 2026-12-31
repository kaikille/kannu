/** @module @category Core - App Components */
import { bytesToHex } from "@noble/hashes/utils.js";
import {
  appDataUpdateProposalType,
  defaultCredentialTypes,
  defaultProposalTypes,
  getAppDataDictionary,
  leafToNodeIndex,
  nodeTypes,
  selfRemoveProposalType,
  type ClientState,
  type GroupContextExtension,
  type LeafIndex,
  type LeafNode,
  type Proposal,
  type ProposalWithSender,
} from "ts-mls";

import { getCredentialPubkey } from "../credential.js";
import { decodeComponentsList } from "./app-components-list.js";
import { getAppComponents } from "./dictionary.js";
import {
  ACCOUNT_DEVICES_COMPONENT_ID,
  APP_COMPONENTS_COMPONENT_ID,
  type AppComponentId,
} from "./ids.js";

/**
 * `marmot.group.account-devices.v1` (`0x800d`): in a group that requires it, a
 * member may add and remove leaves of its own account without being an admin.
 *
 * The component has no data anywhere. A leaf advertises it and a group
 * requires it, both by listing its id in `app_components`.
 *
 * @see refs/marmot/app-components/account-devices-v1.md
 * @see refs/mdk/crates/cgka-engine/src/commit_class.rs
 * @see refs/mdk/crates/cgka-engine/src/app_components.rs `validate_account_devices_state`, `validate_account_devices_transition`
 */

/** The most leaves one account may hold while a group requires `0x800d`. */
export const MAX_LEAVES_PER_ACCOUNT = 20;

/**
 * A proposal as a commit carries it. ts-mls hands its commit callback
 * `authenticated: false` for a proposal carried by value and `true` for one
 * named by reference, although its {@link ProposalWithSender} type leaves the
 * field out. Without the field a proposal counts as named by reference, which
 * grants no same-account authority.
 */
export type CommittedProposal = ProposalWithSender & {
  authenticated?: boolean;
};

/** What the class of a commit depends on, all read from its parent state. */
export interface CommitParent {
  ratchetTree: ClientState["ratchetTree"];
  /** The parent's required component ids. */
  requiredIds: readonly AppComponentId[];
  committerLeafIndex: number | undefined;
}

/**
 * The one class a commit has against its parent state, as MDK `CommitClass`.
 * Only `admin-required` needs an active admin, and only that class is
 * `privileged` in branch selection, whoever commits it.
 */
export type CommitClass =
  "self-update" | "self-remove-only" | "same-account" | "admin-required";

/**
 * The {@link CommitParent} of a commit by the member at `committerLeafIndex` in
 * `state`. A required list that does not decode requires nothing here;
 * `validateCommitLegality` refuses such a parent on its own.
 */
export function commitParentOf(
  state: ClientState,
  committerLeafIndex: number | undefined,
): CommitParent {
  let requiredIds: readonly AppComponentId[] = [];
  try {
    requiredIds = getAppComponents(state.groupContext.extensions) ?? [];
  } catch {
    requiredIds = [];
  }
  return { ratchetTree: state.ratchetTree, requiredIds, committerLeafIndex };
}

/** Whether a required-component list turns account devices on. */
export function requiresAccountDevices(
  requiredIds: readonly AppComponentId[],
): boolean {
  return requiredIds.includes(ACCOUNT_DEVICES_COMPONENT_ID);
}

/** Whether `leaf` advertises support for account devices. */
export function advertisesAccountDevices(leaf: LeafNode): boolean {
  try {
    const list = getAppComponents(leaf.extensions as GroupContextExtension[]);
    return requiresAccountDevices(list ?? []);
  } catch {
    return false;
  }
}

function accountOf(leaf: LeafNode): string | undefined {
  try {
    return getCredentialPubkey(leaf.credential);
  } catch {
    return undefined;
  }
}

function leafAt(
  ratchetTree: ClientState["ratchetTree"],
  leafIndex: number,
): LeafNode | undefined {
  const node = ratchetTree[leafToNodeIndex(leafIndex as LeafIndex)];
  return node?.nodeType === nodeTypes.leaf ? node.leaf : undefined;
}

/**
 * Whether `committed` is a same-account Add or Remove: carried by value, and
 * either adding a KeyPackage of the committer's account or removing another
 * current leaf of it.
 */
function isSameAccountOperation(
  { proposal, authenticated }: CommittedProposal,
  { ratchetTree, committerLeafIndex }: CommitParent,
): boolean {
  if (authenticated !== false || committerLeafIndex === undefined) return false;
  const committerLeaf = leafAt(ratchetTree, committerLeafIndex);
  const account = committerLeaf && accountOf(committerLeaf);
  if (account === undefined) return false;
  if (proposal.proposalType === defaultProposalTypes.add && "add" in proposal)
    return accountOf(proposal.add.keyPackage.leafNode) === account;
  if (
    proposal.proposalType === defaultProposalTypes.remove &&
    "remove" in proposal
  ) {
    const removed = Number(proposal.remove.removed);
    if (removed === Number(committerLeafIndex)) return false;
    const leaf = leafAt(ratchetTree, removed);
    return leaf !== undefined && accountOf(leaf) === account;
  }
  return false;
}

/** Classifies a commit by its proposals and its parent state. */
export function classifyCommit(
  proposals: readonly CommittedProposal[],
  parent: CommitParent,
): CommitClass {
  if (proposals.length === 0) return "self-update";
  if (
    proposals.every(
      ({ proposal }) => proposal.proposalType === selfRemoveProposalType,
    )
  )
    return "self-remove-only";
  if (
    requiresAccountDevices(parent.requiredIds) &&
    proposals.every((committed) => isSameAccountOperation(committed, parent))
  )
    return "same-account";
  return "admin-required";
}

/**
 * Whether the `app_data_dictionary` in `extensions` has an entry for
 * `0x800d`. A dictionary that does not decode counts as one that has it.
 */
export function carriesAccountDevicesData(
  extensions: readonly unknown[],
): boolean {
  try {
    return (
      getAppDataDictionary(extensions as GroupContextExtension[])?.some(
        (entry) => entry.componentId === ACCOUNT_DEVICES_COMPONENT_ID,
      ) ?? false
    );
  } catch {
    return true;
  }
}

/**
 * Why a complete state that requires `0x800d` breaks the component's rules, or
 * `undefined`: no data under its id in the GroupContext or in a leaf, and at
 * most {@link MAX_LEAVES_PER_ACCOUNT} leaves per account. That every leaf
 * advertises the id is part of the check on required components in general.
 */
export function accountDevicesStateViolation(
  extensions: readonly GroupContextExtension[],
  ratchetTree: ClientState["ratchetTree"],
): string | undefined {
  if (carriesAccountDevicesData(extensions))
    return "GroupContext carries data of component 0x800d";
  const leavesPerAccount = new Map<string, number>();
  for (const node of ratchetTree) {
    if (node?.nodeType !== nodeTypes.leaf) continue;
    if (carriesAccountDevicesData(node.leaf.extensions))
      return "a leaf carries data of component 0x800d";
    const credential = node.leaf.credential;
    if (
      credential.credentialType !== defaultCredentialTypes.basic ||
      !("identity" in credential)
    )
      return "a leaf has no basic credential";
    const account = bytesToHex(credential.identity as Uint8Array);
    const leaves = (leavesPerAccount.get(account) ?? 0) + 1;
    if (leaves > MAX_LEAVES_PER_ACCOUNT)
      return `an account holds more than ${MAX_LEAVES_PER_ACCOUNT} leaves`;
    leavesPerAccount.set(account, leaves);
  }
  return undefined;
}

/**
 * Why a commit may not lead from a parent to a resulting required list, or
 * `undefined`. A parent that requires `0x800d` keeps requiring it and takes no
 * AppDataUpdate for it, and a commit whose result requires it adds no
 * KeyPackage with data under its id outside the leaf.
 */
export function accountDevicesTransitionViolation(args: {
  parentRequiredIds: readonly AppComponentId[];
  resultingRequiredIds: readonly AppComponentId[];
  proposals: readonly Proposal[];
}): string | undefined {
  if (requiresAccountDevices(args.parentRequiredIds)) {
    if (!requiresAccountDevices(args.resultingRequiredIds))
      return "required app component 0x800d cannot be un-required";
    if (args.proposals.some(targetsAccountDevices))
      return "AppDataUpdate targets app component 0x800d, which has no data";
  }
  if (
    requiresAccountDevices(args.resultingRequiredIds) &&
    args.proposals.some(
      (proposal) =>
        proposal.proposalType === defaultProposalTypes.add &&
        "add" in proposal &&
        carriesAccountDevicesData(proposal.add.keyPackage.extensions),
    )
  )
    return "an added KeyPackage carries data of component 0x800d";
  return undefined;
}

function targetsAccountDevices(proposal: Proposal): boolean {
  return (
    proposal.proposalType === appDataUpdateProposalType &&
    "appDataUpdate" in proposal &&
    proposal.appDataUpdate.componentId === ACCOUNT_DEVICES_COMPONENT_ID
  );
}

/**
 * Why a standalone proposal is refused in a group that requires `0x800d`, or
 * `undefined`: it targets the component, or proposes a required list without
 * it. A commit that carried it would be refused as well.
 */
export function standaloneAccountDevicesViolation(
  proposal: Proposal,
  requiredIds: readonly AppComponentId[],
): string | undefined {
  if (!requiresAccountDevices(requiredIds)) return undefined;
  if (targetsAccountDevices(proposal))
    return "AppDataUpdate targets app component 0x800d, which has no data";
  const list = proposedRequiredList(proposal);
  if (list === undefined) return undefined;
  try {
    if (list !== null && requiresAccountDevices(decodeComponentsList(list)))
      return undefined;
  } catch {
    // A list that does not decode requires nothing.
  }
  return "required app component 0x800d cannot be un-required";
}

/**
 * The encoded required list `proposal` would set, `null` when it would leave
 * the group without one, `undefined` when it does not touch the list.
 */
function proposedRequiredList(
  proposal: Proposal,
): Uint8Array | null | undefined {
  if (
    proposal.proposalType === appDataUpdateProposalType &&
    "appDataUpdate" in proposal &&
    proposal.appDataUpdate.componentId === APP_COMPONENTS_COMPONENT_ID
  )
    return proposal.appDataUpdate.operation === "update"
      ? proposal.appDataUpdate.update
      : null;
  if (
    proposal.proposalType === defaultProposalTypes.group_context_extensions &&
    "groupContextExtensions" in proposal
  )
    try {
      return (
        getAppDataDictionary(proposal.groupContextExtensions.extensions)?.find(
          (entry) => entry.componentId === APP_COMPONENTS_COMPONENT_ID,
        )?.data ?? null
      );
    } catch {
      return null;
    }
  return undefined;
}
