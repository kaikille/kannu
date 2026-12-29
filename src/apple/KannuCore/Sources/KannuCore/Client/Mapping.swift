import Foundation
import MarmotKit

/// MarmotKit's records turned into Kannu's models. No call here touches MarmotKit's runtime.
enum Mapping {
    static func date(_ unixSeconds: UInt64) -> Date {
        Date(timeIntervalSince1970: TimeInterval(unixSeconds))
    }

    static func title(_ text: PresentationTextFfi) -> ChatTitle {
        switch text {
        case .literal(let text): .named(text)
        case .unnamedGroup(let memberCount): .unnamedGroup(memberCount: memberCount.map(Int.init))
        case .unavailableConversation: .unavailable
        }
    }

    static func setupState(_ readiness: AccountSetupReadinessFfi) -> AccountSetupState {
        switch readiness {
        case .initializing: .initializing
        case .localReady: .localReady
        case .publishing: .publishing
        case .networkReady: .networkReady
        case .recoveryRequired: .recoveryRequired
        }
    }

    static func outcome(_ outcome: MemberResolutionOutcomeFfi) -> MemberOutcome {
        let status: MemberOutcome.Status =
            switch outcome.status {
            case .selected: .added
            case .missingKeyPackage, .invalidKeyPackage: .notReachable
            case .obsoleteKeyPackage, .incompatibleKeyPackage: .needsAppUpdate
            case .missingInboxRoute: .noInboxRelay
            case .incomplete: .lookupIncomplete
            }
        return MemberOutcome(id: outcome.accountIdHex, status: status)
    }

    static func chats(_ snapshot: ChatListWindowSnapshotFfi, ownID: String) -> [Chat] {
        snapshot.rows.map { chat($0, ownID: ownID) }
    }

    static func chat(_ presented: PresentedChatRowFfi, ownID: String) -> Chat {
        let row = presented.row
        var preview: Chat.Preview?
        var draft: String?
        var hasMessage = false
        switch presented.preview {
        case .message: hasMessage = true
        case .draft(let written):
            // MarmotKit shows a draft in place of the last message, which it still hands over.
            draft = written.text
            hasMessage = true
        case .invitation, .empty: break
        }
        if hasMessage, let last = row.lastMessage,
            let content = content(
                kind: last.kind, plaintext: last.plaintext, deleted: last.deleted, system: last.groupSystem)
        {
            preview = Chat.Preview(
                senderName: last.senderDisplayName, isOwn: last.sender == ownID, content: content,
                sentAt: date(last.timelineAt))
        }
        return Chat(
            id: row.groupIdHex, title: title(presented.presentation.title),
            isInvitation: row.pendingConfirmation, preview: preview, draft: draft, unreadCount: Int(row.unreadCount),
            lastActivity: date(row.activitySortAt))
    }

    static func conversation(_ snapshot: ConversationWindowSnapshotFfi, history: MessageHistory) -> Conversation {
        let capabilities = snapshot.header.capabilities
        let rows = history.all
        return Conversation(
            title: title(snapshot.header.selected.title),
            memberCount: snapshot.header.memberCount.map(Int.init),
            messages: rows.compactMap(\.message),
            counted: counted(rows),
            hasOlder: history.hasOlder,
            failure: history.failure.map { error($0) as? KannuError ?? .other(String(describing: $0)) },
            isInvitation: snapshot.pendingConfirmation,
            canSend: capabilities.canSend, canInvite: capabilities.canInvite)
    }

    static func names(_ snapshot: ConversationWindowSnapshotFfi) -> [String: String] {
        Dictionary(
            snapshot.identities.map { ($0.accountIdHex, $0.displayName) }, uniquingKeysWith: { first, _ in first })
    }

    /// Nil for a row the chat view does not draw: an app-defined event such as a voice room's join.
    static func message(_ record: TimelineMessageRecordFfi, names: [String: String]) -> ChatMessage? {
        // MarmotKit keeps the line of a change the group did not settle on, and marks it.
        if record.groupSystem != nil, record.invalidationStatus != nil { return nil }
        guard
            let content = content(
                kind: record.kind, plaintext: record.plaintext, deleted: record.deleted, system: record.groupSystem)
        else { return nil }
        let isOwn = record.direction == "sent"
        return ChatMessage(
            id: record.messageIdHex, senderID: record.sender, senderName: names[record.sender] ?? "",
            isOwn: isOwn, content: content, sentAt: date(record.timelineAt),
            delivery: isOwn ? delivery(record) : nil)
    }

    static func row(_ record: TimelineMessageRecordFfi, names: [String: String]) -> MessageHistory.Row {
        MessageHistory.Row(
            position: .init(id: record.messageIdHex, timelineAt: record.timelineAt),
            message: message(record, names: names), isCounted: isCounted(record))
    }

    /// The rows that can hold MarmotKit's read marker, from the newest text on.
    static func counted(_ rows: [MessageHistory.Row]) -> [ChatMessage.ID] {
        let newestText = rows.lastIndex { $0.isCounted && $0.message?.isSystem == false }
        return rows[(newestText ?? 0)...].filter(\.isCounted).map(\.position.id)
    }

    /// Whether MarmotKit's read marker can stand on another member's row. Asked for one on a line of
    /// an unnamed group of two, it leaves the marker where it is.
    private static func isCounted(_ record: TimelineMessageRecordFfi) -> Bool {
        guard record.direction != "sent" else { return false }
        if let system = record.groupSystem {
            return ["member_added", "member_removed", "member_left", "admin_added", "admin_removed"]
                .contains(system.systemType)
        }
        return switch record.kind {
        case GroupMessage.chatKind, 1068: true
        // An answer in a thread. MarmotKit counts no other event of the kind.
        case 1111: record.replyToMessageIdHex != nil
        default: false
        }
    }

    static func delivery(_ record: TimelineMessageRecordFfi) -> ChatMessage.Delivery {
        if record.recipientConfirmed { return .sent }
        let reachedARelay = record.sourceMessageIdHex != nil
        guard let status = record.invalidationStatus else { return reachedARelay ? .sent : .pending }
        // The one kind of lost message MarmotKit's discardFailedSend takes away.
        return status == "local_publish_failed" && !reachedARelay ? .failed : .lost
    }

    static func content(
        kind: UInt64, plaintext: String, deleted: Bool, system: GroupSystemEventFfi?
    ) -> ChatMessage.Content? {
        // A member can write such an event too, with a claim about the group in it.
        if let system { return system.provenance == .authenticatedGroupState ? .system(systemEvent(system)) : nil }
        guard kind == GroupMessage.chatKind else { return nil }
        return deleted ? .deleted : .text(plaintext)
    }

    static func systemEvent(_ event: GroupSystemEventFfi) -> ChatMessage.SystemEvent {
        let kind: ChatMessage.SystemEvent.Kind =
            switch event.systemType {
            case "member_added": .memberAdded
            case "member_removed": .memberRemoved
            case "member_left": .memberLeft
            case "group_renamed": .groupRenamed
            default: .other
            }
        return ChatMessage.SystemEvent(
            kind: kind, actorName: event.actorDisplayName, subjectName: event.subjectDisplayName,
            groupName: event.name)
    }

    static func groupEvent(_ event: MarmotEventFfi) -> GroupEvent? {
        switch event {
        case .messageReceived(let received):
            let message = received.message
            return GroupEvent(
                accountID: received.accountIdHex, groupID: message.groupIdHex,
                payload: .message(
                    GroupMessage(
                        id: message.messageIdHex, senderID: message.sender, kind: message.kind,
                        content: message.plaintext, tags: message.tags.map(\.values),
                        sentAt: date(message.recordedAt))))
        case .groupJoined(let accountID, _, let groupID):
            return GroupEvent(accountID: accountID, groupID: groupID, payload: .joined)
        case .groupStateUpdated(let accountID, _, let groupID):
            return GroupEvent(accountID: accountID, groupID: groupID, payload: .stateChanged)
        case .groupEvent(let accountID, _, let groupID, let event):
            return payload(event).map { GroupEvent(accountID: accountID, groupID: groupID, payload: $0) }
        default:
            return nil
        }
    }

    /// What another member does to the group arrives as one of these alone, with no
    /// `groupStateUpdated`.
    private static func payload(_ event: GroupEventKindFfi) -> GroupEvent.Payload? {
        switch event {
        // It names no member as removed, and the member list goes on naming all of them.
        case .groupStateChanged(_, _, change: "group_disbanded", _): .ended
        case .epochChanged, .groupStateChanged, .commitRolledBack, .localGroupCopyRestored,
            // A stored event the group went on without, such as a location share's.
            .appMessageInvalidated:
            .stateChanged
        case .localGroupCopyTerminated: .ended
        default: nil
        }
    }

    static func roster(_ roster: GroupRosterFfi, isInvitation: Bool) -> GroupRoster {
        // MarmotKit goes on counting the account as a member of a group that was disbanded, and
        // counts it as one from the invitation on.
        let isDisbanded = roster.lifecycleState == .disbanded
        return GroupRoster(
            isThisDeviceIn: roster.selfMembership == .member && !isInvitation && !isDisbanded, epoch: roster.epoch,
            devices: Dictionary(
                roster.members.map { ($0.memberIdHex, Int($0.deviceCount)) }, uniquingKeysWith: { _, last in last }),
            isDisbanded: isDisbanded)
    }

    static func storedGroupEvents(_ records: [AppMessageRecordFfi]) -> [StoredGroupEvent] {
        records.filter { !$0.invalidated }.map {
            StoredGroupEvent(
                message: GroupMessage(
                    id: $0.messageIdHex, senderID: $0.sender, kind: $0.kind, content: $0.plaintext,
                    tags: $0.tags.map(\.values), sentAt: date($0.recordedAt)),
                // MarmotKit gives an own event its epoch once it is published.
                isPublished: $0.direction != "sent" || $0.sourceEpoch != nil)
        }
    }

    /// What the debug log keeps of an event: the group's state and MarmotKit's own faults, never
    /// a message.
    static func logLine(_ event: MarmotEventFfi) -> String? {
        switch event {
        case .groupJoined(_, _, let groupID):
            "group \(groupID.prefix(8)): joined"
        case .groupStateUpdated(_, _, let groupID):
            "group \(groupID.prefix(8)): state updated"
        case .groupEvent(_, _, let groupID, .appMessageInvalidated(_, let epoch, let reason, _)):
            "group \(groupID.prefix(8)): went on without an event of epoch \(epoch), \(reason)"
        case .groupEvent(_, _, let groupID, let event):
            "group \(groupID.prefix(8)): \(event)"
        case .accountError(_, _, let message):
            "account error: \(message)"
        case .epochStallEscalated(_, _, let groupID, let epoch, let arms):
            "group \(groupID.prefix(8)): stuck at epoch \(epoch) after \(arms) backfills"
        case .groupChangeSuperseded(_, _, let groupID, _, let kind, let outcome, let reason):
            "group \(groupID.prefix(8)): its \(kind) lost a race, \(outcome), \(reason)"
        default:
            nil
        }
    }

    static func signIn(_ snapshot: OnboardingSnapshotFfi) -> SignInProgress {
        SignInProgress(
            accountID: snapshot.accountIdHex, revision: snapshot.revision,
            recoveryEpoch: snapshot.recoveryEpoch, isReady: snapshot.ready && !snapshot.cancellationPending,
            steps: snapshot.steps.map(step),
            proposal: snapshot.proposal.map {
                var relays = $0.readRelays
                for relay in $0.writeRelays where !relays.contains(relay) { relays.append(relay) }
                return SignInProgress.Proposal(
                    step: stepKind($0.step), relays: relays, isInconclusive: $0.inconclusive)
            },
            otherDevices: snapshot.singleDeviceNotice.map {
                switch $0.discovery {
                case .noneFound: .noneFound
                case .otherInstallationPossible: .possible
                case .unknown: .unknown
                }
            })
    }

    static func step(_ state: OnboardingStepStateFfi) -> SignInProgress.Step {
        let status: SignInProgress.Status =
            switch state.status {
            case .pending: .pending
            case .checking, .waitingForSigner: .checking
            case .passed: .passed
            case .needsInput: .needsInput
            case .retryableFailure: .failed
            case .skipped: .skipped
            }
        let actions: [SignInProgress.Action] = state.actions.compactMap {
            switch $0 {
            case .retry: .retry
            case .continueWithout: .continueWithout
            case .useRecommendedRelays: .useRecommendedRelays
            case .continueAnyway: .continueAnyway
            default: nil
            }
        }
        var problems: [SignInProgress.Problem] = []
        for finding in state.findings {
            guard let problem = problem(finding.issue), !problems.contains(problem) else { continue }
            problems.append(problem)
        }
        return SignInProgress.Step(kind: stepKind(state.step), status: status, actions: actions, problems: problems)
    }

    static func stepKind(_ step: OnboardingStepFfi) -> SignInProgress.StepKind {
        switch step {
        case .profile: .profile
        case .follows: .follows
        case .relays: .relays
        case .inboxRelays: .inboxRelays
        case .singleDevice: .deviceNotice
        case .keyPackage: .keyPackage
        }
    }

    static func ffiStep(_ kind: SignInProgress.StepKind) -> OnboardingStepFfi {
        switch kind {
        case .profile: .profile
        case .follows: .follows
        case .relays: .relays
        case .inboxRelays: .inboxRelays
        case .deviceNotice: .singleDevice
        case .keyPackage: .keyPackage
        }
    }

    /// Nil for a finding that reports no problem.
    static func problem(_ issue: OnboardingIssueFfi) -> SignInProgress.Problem? {
        switch issue {
        case .inspectionCompleted, .otherInstallationPossible, .multiDeviceUnsupported: nil
        case .missing: .missing
        case .unreachable, .timedOut, .noUsableRoute, .discoveryIncomplete, .interrupted: .unreachable
        case .authenticationRequired, .paymentRequired, .accessRestricted, .rateLimited, .publicationFailed:
            .refused
        case .malformed, .futureDated, .invalidRelay, .retiredRelay, .unsafeRelay, .tooManyRelays: .invalid
        case .signerUnavailable, .signerRejected, .recordChanged: .other
        }
    }

    static func error(_ error: Error) -> Error {
        guard let error = error as? MarmotKitError else { return error }
        switch error {
        case .RuntimeBusy: return KannuError.storageBusy
        case .InvalidIdentity, .InvalidHex: return KannuError.invalidMemberReference
        case .DuplicateIdentity: return KannuError.accountAlreadyOnDevice
        // A window MarmotKit closed, as when it restarts an account, is opened again like one it still prepares.
        case .ChatPresentationNotReady, .ConversationWindowNotReady, .ChatWindowClosed, .ConversationWindowClosed:
            return KannuError.notReady
        default: return KannuError.other(String(describing: error))
        }
    }
}
