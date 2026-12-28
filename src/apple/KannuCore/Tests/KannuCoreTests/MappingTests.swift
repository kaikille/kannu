import Foundation
import MarmotKit
import Testing

@testable import KannuCore

private let noMarkdown = MarkdownDocumentFfi(blocks: [], truncated: false, blankLinesBefore: Data())

private func record(
    id: String = "m1", kind: UInt64 = 9, direction: String = "received", text: String = "hi",
    source: String? = nil, system: GroupSystemEventFfi? = nil, deleted: Bool = false,
    invalidation: String? = nil, confirmed: Bool = false, replyTo: String? = nil
) -> TimelineMessageRecordFfi {
    TimelineMessageRecordFfi(
        clientToken: nil, hasReports: false, poll: nil, messageIdHex: id, sourceMessageIdHex: source,
        sourceEpoch: nil, retentionSeconds: nil, retentionExpiresAt: nil, direction: direction,
        groupIdHex: "g1", sender: "alice", plaintext: text, contentTokens: noMarkdown, kind: kind, tags: [],
        sticker: nil, timelineAt: 1_800_000_000, receivedAt: 1_800_000_001, replyToMessageIdHex: replyTo,
        replyPreview: nil, thread: nil, mediaJson: nil, media: [], groupSystem: system, agentItem: nil,
        agentItemFirstEventMissing: false, reactions: TimelineReactionSummaryFfi(byEmoji: [], userReactions: []),
        edit: nil, deleted: deleted, deletionSource: .unknown, deletedByMessageIdHex: nil,
        invalidationStatus: invalidation, recipientConfirmed: confirmed, importedFrom: nil,
        historyImportProvenance: nil)
}

private func system(
    _ type: String, provenance: GroupSystemEventProvenanceFfi = .authenticatedGroupState
) -> GroupSystemEventFfi {
    GroupSystemEventFfi(
        provenance: provenance, actorDisplayName: "Alice", subjectDisplayName: "Bob",
        systemType: type, text: "ignored", actorAccountIdHex: nil, subjectAccountIdHex: nil, name: "Sauna",
        oldName: nil, oldRetentionSeconds: nil, newRetentionSeconds: nil)
}

private func roster(
    _ membership: SelfMembershipFfi = .member, state: GroupLifecycleStateFfi = .stable
) -> GroupRosterFfi {
    let member = { (id: String, devices: UInt32) in
        GroupMemberDetailsFfi(
            memberIdHex: id, account: nil, local: false, isAdmin: false, isSelf: false, npub: id, displayName: nil,
            deviceCount: devices)
    }
    return GroupRosterFfi(
        groupIdHex: "g1", members: [member("alice", 1), member("bob", 3)], epoch: 7, rosterRevision: 1,
        selfMembership: membership, memberCount: 2, lifecycleState: state)
}

private func stored(
    _ id: String, from sender: String, kind: UInt64, text: String = "{}", tags: [[String]] = [],
    direction: String = "received", epoch: UInt64? = nil, isInvalidated: Bool = false
) -> AppMessageRecordFfi {
    AppMessageRecordFfi(
        messageIdHex: id, direction: direction, groupIdHex: "g1", sender: sender, plaintext: text,
        contentTokens: noMarkdown, kind: kind, tags: tags.map { MessageTagFfi(values: $0) }, sticker: nil,
        sourceEpoch: epoch, retentionSeconds: nil, retentionExpiresAt: nil, recordedAt: 1_800_000_300,
        receivedAt: 1_800_000_301, invalidated: isInvalidated)
}

private func row(
    _ preview: SelectedChatPreviewFfi, last: String?, system: GroupSystemEventFfi? = nil
) -> PresentedChatRowFfi {
    PresentedChatRowFfi(
        draftVersion: nil, preview: preview,
        actions: ChatListRowActionsFfi(
            canMarkRead: false, canMarkUnread: false, canPin: false, canUnpin: false, canMute: false,
            canUnmute: false, canArchive: false, canRestore: false, canStartLeave: false, canDeleteLocal: false),
        row: ChatListRowFfi(
            groupIdHex: "g1", pinned: false, pinnedPosition: nil, archived: false, pendingConfirmation: false,
            lifecycleState: .stable, disbanding: false, disbandRequest: nil, title: "", groupName: "",
            avatarUrl: nil, avatar: nil,
            lastMessage: last.map {
                ChatListMessagePreviewFfi(
                    groupSystem: system, messageIdHex: "m1", sender: "alice", senderDisplayName: "Alice",
                    plaintext: $0, contentTokens: noMarkdown, kind: system == nil ? 9 : 1210, sticker: nil,
                    timelineAt: 1_800_000_000,
                    retentionSeconds: nil, retentionExpiresAt: nil, deleted: false, deletionSource: .unknown,
                    attachmentKind: nil, attachmentCount: 0, deliveryState: .notApplicable)
            },
            unreadCount: 2, hasUnread: true, manuallyMarkedUnread: false, unreadMentionCount: 0,
            unreadMention: false, firstUnreadMessageIdHex: nil, lastReadMessageIdHex: nil, lastReadTimelineAt: nil,
            conversationCreatedAt: 1, activitySortAt: 1_800_000_000, updatedAt: 1, selfMembership: .member,
            conversationKind: .group, muted: false, mutedUntilMs: nil, leaveRequestPending: false,
            leaveRequestedAtMs: nil, leaveBlocked: false),
        presentation: ConversationPresentationFfi(
            title: .literal(text: "Sauna"), avatar: .placeholder(stableSeed: "", source: .group), titleSource: .group,
            avatarSource: .group, peerId: nil, resolution: .cached),
        avatarAsset: nil)
}

private func step(
    _ step: OnboardingStepFfi, _ status: OnboardingStatusFfi, actions: [OnboardingActionFfi] = [],
    issues: [OnboardingIssueFfi] = []
) -> OnboardingStepStateFfi {
    OnboardingStepStateFfi(
        step: step, status: status,
        findings: issues.map {
            OnboardingFindingFfi(
                issue: $0, endpoint: nil, context: .unknown, purpose: .unknown, outcome: .unknown,
                declaredCapability: .none, actions: [], observedRevision: nil)
        },
        actions: actions, checkedAt: nil)
}

@Suite struct MappingTests {
    @Test func aReceivedTextMessageKeepsItsSenderNameAndHasNoDeliveryState() throws {
        let message = try #require(Mapping.message(record(), names: ["alice": "Alice"]))
        #expect(message.content == .text("hi"))
        #expect(message.senderName == "Alice")
        #expect(!message.isOwn)
        #expect(message.delivery == nil)
        #expect(message.sentAt == Date(timeIntervalSince1970: 1_800_000_000))
    }

    @Test func anOwnMessageIsPendingUntilARelayStoredIt() throws {
        let pending = try #require(Mapping.message(record(direction: "sent"), names: [:]))
        #expect(pending.isOwn)
        #expect(pending.delivery == .pending)
        let stored = try #require(Mapping.message(record(direction: "sent", source: "e1"), names: [:]))
        #expect(stored.delivery == .sent)
    }

    @Test func aFailedSendAPeerReactedToCountsAsSent() {
        #expect(Mapping.delivery(record(invalidation: "local_publish_failed")) == .failed)
        #expect(Mapping.delivery(record(invalidation: "local_publish_failed", confirmed: true)) == .sent)
    }

    @Test func aMessageTheGroupWentOnWithoutIsLostThoughARelayTookIt() {
        for status in ["LosingBranch", "BeyondAnchor", "SupersededByBranchSelection"] {
            #expect(Mapping.delivery(record(source: "e1", invalidation: status)) == .lost)
            #expect(Mapping.delivery(record(invalidation: status)) == .lost)
            #expect(Mapping.delivery(record(source: "e1", invalidation: status, confirmed: true)) == .sent)
        }
        // MarmotKit discards a failed message only while no relay is known to hold it.
        #expect(Mapping.delivery(record(source: "e1", invalidation: "local_publish_failed")) == .lost)
    }

    @Test func aDraftKeepsTheLastMessageOfItsChat() {
        let draft = SelectedChatPreviewFfi.draft(
            draft: ChatListDraftPreviewFfi(text: "half a", textTruncated: false, attachmentCount: 0, attachmentKind: nil))
        let written = Mapping.chat(row(draft, last: "hi"), ownID: "me")
        #expect(written.draft == "half a")
        #expect(written.preview?.content == .text("hi"))
        #expect(written.preview?.sentAt == Date(timeIntervalSince1970: 1_800_000_000))
        let first = Mapping.chat(row(draft, last: nil), ownID: "me")
        #expect(first.draft == "half a")
        #expect(first.preview == nil)
        let sent = Mapping.chat(row(.message, last: "hi"), ownID: "me")
        #expect(sent.draft == nil)
        #expect(sent.preview?.content == .text("hi"))
    }

    @Test func anAppDefinedEventIsNotAChatRow() {
        #expect(Mapping.message(record(kind: 30_555, text: "call key"), names: [:]) == nil)
    }

    /// MarmotKit takes no marker on a new name, a call's event or a comment on no message.
    @Test func theRowsMarmotKitCountsAreMarkedFromTheNewestTextOn() {
        let records = [
            record(id: "first"), record(id: "text"), record(id: "own", direction: "sent"),
            record(id: "added", kind: 1210, direction: "system", system: system("member_added")),
            record(id: "renamed", kind: 1210, direction: "system", system: system("group_renamed")),
            record(id: "poll", kind: 1068), record(id: "answer", kind: 1111, replyTo: "text"),
            record(id: "comment", kind: 1111), record(id: "call", kind: 30_555),
            record(id: "admin", kind: 1210, direction: "system", system: system("admin_removed")),
        ].map { Mapping.row($0, names: [:]) }
        #expect(Mapping.counted(records) == ["text", "added", "poll", "answer", "admin"])
        #expect(Mapping.counted(Array(records[2...])) == ["added", "poll", "answer", "admin"])
        #expect(Mapping.counted([]).isEmpty)
    }

    @Test func aDeletedMessageShowsNoText() throws {
        let message = try #require(Mapping.message(record(text: "secret", deleted: true), names: [:]))
        #expect(message.content == .deleted)
    }

    @Test func systemRowsCarryTypedEventsNotMarmotKitsEnglishText() throws {
        let added = try #require(Mapping.message(record(kind: 1210, system: system("member_added")), names: [:]))
        #expect(
            added.content
                == .system(.init(kind: .memberAdded, actorName: "Alice", subjectName: "Bob", groupName: "Sauna")))
        #expect(Mapping.systemEvent(system("something_new")).kind == .other)
    }

    @Test func whatAMemberClaimsAboutTheGroupIsNotShownAsTheGroupsOwn() {
        let claim = system("group_renamed", provenance: .memberAuthored)
        #expect(Mapping.message(record(kind: 1210, text: "renamed", system: claim), names: [:]) == nil)
        #expect(Mapping.chat(row(.message, last: "renamed", system: claim), ownID: "me").preview?.content == nil)
        let real = Mapping.chat(row(.message, last: "renamed", system: system("group_renamed")), ownID: "me")
        #expect(
            real.preview?.content
                == .system(.init(kind: .groupRenamed, actorName: "Alice", subjectName: "Bob", groupName: "Sauna")))
    }

    @Test(arguments: ["LosingBranch", "SupersededByBranchSelection", "BeyondAnchor"])
    func theLineOfAChangeTheGroupDidNotSettleOnIsNotShown(status: String) {
        func line(_ status: String?) -> ChatMessage? {
            Mapping.message(
                record(kind: 1210, direction: "system", system: system("member_added"), invalidation: status), names: [:])
        }
        #expect(line(status) == nil)
        #expect(line(nil) != nil)
    }

    @Test func memberOutcomesFoldMarmotKitsReasons() {
        func status(_ status: MemberResolutionStatusFfi) -> MemberOutcome.Status {
            Mapping.outcome(MemberResolutionOutcomeFfi(accountIdHex: "a", status: status, selectedDeviceCount: 0)).status
        }
        #expect(status(.selected) == .added)
        #expect(status(.missingKeyPackage) == .notReachable)
        #expect(status(.obsoleteKeyPackage) == .needsAppUpdate)
        #expect(status(.incompatibleKeyPackage) == .needsAppUpdate)
        #expect(status(.missingInboxRoute) == .noInboxRelay)
        #expect(status(.incomplete) == .lookupIncomplete)
    }

    @Test func incomingEventsOfAnyKindReachTheGroupEventStream() throws {
        let received = ReceivedMessageFfi(
            messageIdHex: "m9", groupIdHex: "g1", sender: "bob", senderDisplayName: nil, plaintext: "{\"k\":1}",
            contentTokens: noMarkdown, kind: 30_555, tags: [MessageTagFfi(values: ["call", "c1"])], sticker: nil,
            sourceEpoch: 3, retentionSeconds: nil, retentionExpiresAt: nil, recordedAt: 1_800_000_000,
            receivedAt: 1_800_000_002)
        let event = try #require(
            Mapping.groupEvent(
                .messageReceived(
                    received: RuntimeMessageReceivedFfi(accountIdHex: "me", accountLabel: "me", message: received))))
        #expect(event.accountID == "me")
        #expect(event.groupID == "g1")
        guard case .message(let message) = event.payload else {
            Issue.record("not a message")
            return
        }
        #expect(message.kind == 30_555)
        #expect(message.content == "{\"k\":1}")
        #expect(message.tags == [["call", "c1"]])
        #expect(Mapping.groupEvent(.relayHealthChanged(accountIdHex: "me", accountLabel: "me")) == nil)
    }

    @Test func whatAnotherMemberDoesToAGroupIsAChangeOfIt() {
        let payload = { (event: GroupEventKindFfi) in
            Mapping.groupEvent(.groupEvent(accountIdHex: "me", accountLabel: "me", groupIdHex: "g1", event: event))
        }
        let changed = GroupEvent(accountID: "me", groupID: "g1", payload: .stateChanged)
        #expect(
            payload(.groupStateChanged(epoch: 2, actorIdHex: "peer", change: "member_removed", originCommitIdHex: nil))
                == changed)
        #expect(payload(.epochChanged(from: 1, to: 2)) == changed)
        #expect(payload(.commitRolledBack(invalidatedCommitIdHex: "c1")) == changed)
        #expect(payload(.localGroupCopyRestored) == changed)
        // A stored event the group went on without, such as a location share's.
        #expect(
            payload(.appMessageInvalidated(messageIdHex: "m1", epoch: 2, reason: "r", decryptedPayloadRef: "p"))
                == changed)
        for voluntary in [true, false] {
            #expect(
                payload(.localGroupCopyTerminated(voluntary: voluntary))
                    == GroupEvent(accountID: "me", groupID: "g1", payload: .ended))
        }
        #expect(
            payload(.groupStateChanged(epoch: 2, actorIdHex: "peer", change: "group_disbanded", originCommitIdHex: nil))
                == GroupEvent(accountID: "me", groupID: "g1", payload: .ended))
        // A message arrives as an event of its own.
        #expect(payload(.messageReceived(senderIdHex: "peer", epoch: 1)) == nil)
    }

    @Test func theLogNamesNothingOfAnEventTheGroupWentOnWithout() throws {
        let line = try #require(
            Mapping.logLine(
                .groupEvent(
                    accountIdHex: "me", accountLabel: "me", groupIdHex: "g1",
                    event: .appMessageInvalidated(
                        messageIdHex: "m1", epoch: 2, reason: "superseded", decryptedPayloadRef: "payload"))))
        #expect(!line.contains("payload"))
    }

    @Test func theRosterCountsTheDevicesOfEachAccount() {
        #expect(
            Mapping.roster(roster(), isInvitation: false)
                == GroupRoster(isThisDeviceIn: true, epoch: 7, devices: ["alice": 1, "bob": 3]))
        // Invited, perhaps after a removal, and not accepted yet.
        #expect(!Mapping.roster(roster(), isInvitation: true).isThisDeviceIn)
        for membership in [SelfMembershipFfi.left, .removed, .deviceRemoved] {
            #expect(!Mapping.roster(roster(membership), isInvitation: false).isThisDeviceIn)
        }
        // MarmotKit goes on counting the account as a member of a group that was disbanded.
        let disbanded = Mapping.roster(roster(state: .disbanded), isInvitation: false)
        #expect(disbanded.isDisbanded)
        #expect(!disbanded.isThisDeviceIn)
    }

    @Test func storedGroupEventsKeepTheirOrderWithoutInvalidatedOnes() {
        let tags = [["t", "kannu-test"]]
        let records = [
            stored("e1", from: "alice", kind: 4840, text: "{\"v\":1}", tags: tags),
            stored("e2", from: "bob", kind: 4840, direction: "sent", epoch: 3, isInvalidated: true),
            stored("e3", from: "bob", kind: 4841, direction: "sent", epoch: 3),
            // MarmotKit still holds it back.
            stored("e4", from: "bob", kind: 4841, direction: "sent"),
        ]
        let event = { (id: String, sender: String, kind: UInt64, text: String, tags: [[String]], isPublished: Bool) in
            StoredGroupEvent(
                message: GroupMessage(
                    id: id, senderID: sender, kind: kind, content: text, tags: tags,
                    sentAt: Date(timeIntervalSince1970: 1_800_000_300)),
                isPublished: isPublished)
        }
        #expect(
            Mapping.storedGroupEvents(records) == [
                event("e1", "alice", 4840, "{\"v\":1}", tags, true), event("e3", "bob", 4841, "{}", [], true),
                event("e4", "bob", 4841, "{}", [], false),
            ])
    }

    @Test func signInOffersOnlyTheActionsKannuBuilt() {
        let snapshot = OnboardingSnapshotFfi(
            accountIdHex: "a", recoveryEpoch: nil, revision: 7, ready: false,
            steps: [
                step(.profile, .passed),
                step(
                    .relays, .needsInput, actions: [.useRecommendedRelays, .editRelays, .retry],
                    issues: [.missing, .missing, .inspectionCompleted]),
                step(.singleDevice, .needsInput, actions: [.continueAnyway, .cancelOnboarding]),
                step(.keyPackage, .retryableFailure, actions: [.retry], issues: [.timedOut, .rateLimited]),
            ],
            proposal: nil, singleDeviceNotice: nil, cancellationPending: false, createdInboxList: nil)
        let progress = Mapping.signIn(snapshot)
        #expect(progress.revision == 7)
        #expect(progress.needsUser)
        #expect(progress.steps.map(\.kind) == [.profile, .relays, .deviceNotice, .keyPackage])
        #expect(progress.steps[1].actions == [.useRecommendedRelays, .retry])
        #expect(progress.steps[1].problems == [.missing])
        #expect(progress.steps[2].actions == [.continueAnyway])
        #expect(progress.steps[3].status == .failed)
        #expect(progress.steps[3].problems == [.unreachable, .refused])
    }

    @Test func aSignInBeingCancelledIsNotReady() {
        let snapshot = OnboardingSnapshotFfi(
            accountIdHex: "a", recoveryEpoch: nil, revision: 1, ready: true, steps: [], proposal: nil,
            singleDeviceNotice: nil, cancellationPending: true, createdInboxList: nil)
        #expect(!Mapping.signIn(snapshot).isReady)
    }

    @Test func aRelayProposalListsEachRelayOnce() {
        let proposal = OnboardingRepairProposalFfi(
            step: .relays, revision: 2, previousEventId: nil, readRelays: ["wss://a", "wss://b"],
            writeRelays: ["wss://b", "wss://c"], profile: nil, follows: nil, relayRepair: nil, inconclusive: true)
        let snapshot = OnboardingSnapshotFfi(
            accountIdHex: "a", recoveryEpoch: nil, revision: 2, ready: false, steps: [], proposal: proposal,
            singleDeviceNotice: nil, cancellationPending: false, createdInboxList: nil)
        let mapped = Mapping.signIn(snapshot).proposal
        #expect(mapped?.relays == ["wss://a", "wss://b", "wss://c"])
        #expect(mapped?.isInconclusive == true)
    }

    @Test func marmotKitErrorsBecomeErrorsTheAppHasWordsFor() {
        #expect(Mapping.error(MarmotKitError.RuntimeBusy) as? KannuError == .storageBusy)
        for error in [
            MarmotKitError.ChatPresentationNotReady, .ConversationWindowNotReady, .ChatWindowClosed,
            .ConversationWindowClosed,
        ] {
            #expect(Mapping.error(error) as? KannuError == .notReady)
        }
        #expect(Mapping.error(MarmotKitError.DuplicateIdentity(account: "a")) as? KannuError == .accountAlreadyOnDevice)
        #expect(Mapping.error(KannuError.invalidSecretKey) as? KannuError == .invalidSecretKey)
    }
}
