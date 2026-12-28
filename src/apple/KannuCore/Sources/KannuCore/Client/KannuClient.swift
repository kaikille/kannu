import Foundation
import MarmotKit

/// The one object that talks to MarmotKit: accounts, groups, sending, and the single stream of
/// incoming group events. An actor, so MarmotKit's synchronous database reads never run on
/// the main thread.
public actor KannuClient: ChatService {
    public nonisolated let drafts = ChatDrafts()
    /// Not private, so that a test can do in a group what Kannu does not offer yet.
    let marmot: Marmot
    private let configuration: KannuConfiguration
    private var eventLoop: Task<Void, Never>?
    private var eventListeners: [UUID: AsyncStream<GroupEvent>.Continuation] = [:]
    private var openChats: [UUID: OpenChat] = [:]

    /// An open chat: MarmotKit's window on its newest rows, and the older ones read since.
    private struct OpenChat {
        let account: Account
        let groupID: String
        let continuation: AsyncThrowingStream<Conversation, Error>.Continuation
        var window: ConversationWindowSnapshotFfi?
        var history = MessageHistory()
        /// The window ended by itself. The next one of the same chat takes the older rows over.
        var hasEnded = false

        func shows(_ groupID: String, of accountID: String) -> Bool {
            self.groupID == groupID && account.id == accountID
        }

        func show() {
            if let window { continuation.yield(Mapping.conversation(window, history: history)) }
        }
    }

    /// `secretStore` replaces the platform keychain. Only tests pass one.
    public init(configuration: KannuConfiguration, secretStore: SecretStore? = nil) throws {
        self.configuration = configuration
        var deployment = marmotDeploymentNeutral()
        deployment.keychainService = configuration.keychainService
        // Kannu draws no avatars or attachments yet, so MarmotKit fetches none: each fetch
        // would show the device's address to a server a group member chose.
        let options = MarmotOptions(
            relayPolicy: configuration.allowsLoopbackRelays ? .allowLoopback : nil,
            secretStore: secretStore, attachmentAcquisitionMode: .hostManaged,
            disablePublicAvatarAcquisition: true, deployment: deployment)
        do {
            marmot = try Marmot.newWithConfiguration(
                rootPath: configuration.rootPath, relayUrls: configuration.relays, options: options)
        } catch {
            throw Mapping.error(error)
        }
    }

    public func start() async throws {
        try await mapped { try await marmot.start() }
        guard eventLoop == nil else { return }
        let subscription = marmot.subscribeEvents()
        eventLoop = Task { [weak self] in
            while let event = try? await subscription.nextCancellable() {
                if let line = Mapping.logLine(event) { CallLog.note(line) }
                if case .projectionUpdated(let update) = event { await self?.follow(update) }
                guard let groupEvent = Mapping.groupEvent(event) else { continue }
                await self?.deliver(groupEvent)
            }
        }
    }

    public func close() async throws {
        eventLoop?.cancel()
        eventLoop = nil
        for listener in eventListeners.values { listener.finish() }
        eventListeners = [:]
        guard !marmot.storageIsClosed() else { return }
        try await mapped { try await marmot.shutdownAndClose() }
    }

    public func connectivityRestored() async {
        try? await marmot.notifyConnectivityRestored()
    }

    public func isConnected() async -> Bool {
        let health = await marmot.relayHealth()
        return health.connected > 0
    }

    // MARK: Whether a group's relays answer

    /// How often a group's relays are looked at while they answer.
    private static let answerPoll = Duration.milliseconds(100)
    /// How often a listing is looked for, which can be over within a few milliseconds.
    private static let listingPoll = Duration.milliseconds(5)
    /// How soon a worker that waits for no relay answers.
    private static let workerDelay = Duration.milliseconds(500)

    public func catchUp(_ groupIDs: [String], account: Account) async throws -> Set<String> {
        // MarmotKit calls a connection that went silent connected, and its catchUpAccounts asks no
        // relay. On a new connection, once it is made, it asks for what it missed, and lists a
        // group as catching up until the group's relays answered.
        var relaysOf: [String: Set<String>] = [:]
        for groupID in groupIDs {
            do {
                let details = try await marmot.groupDetails(accountRef: account.reference, groupIdHex: groupID)
                relaysOf[groupID] = Set(details.group.relays)
            } catch {
                CallLog.note("group \(groupID.prefix(8)): could not be read, \(error)")
            }
        }
        relaysOf = relaysOf.filter { !$0.value.isEmpty }
        let begun = ContinuousClock.now
        let uptime = { ContinuousClock.now - begun }

        try await waitToConnect()
        let listedBefore = try await catchingUp(account)
        var urlOf: [String: String] = [:]
        for relay in Set(relaysOf.values.joined()) { urlOf[relay] = await connect(relay, of: account) }
        // Under the addresses MarmotKit calls them by. A group with a relay it makes no new
        // connection to is out.
        relaysOf = relaysOf.compactMapValues { relays in
            let urls = relays.compactMap { urlOf[$0] }
            return urls.count == relays.count ? Set(urls) : nil
        }
        guard !relaysOf.isEmpty else { return [] }

        var proof = RelayProof(groupIDs: Set(relaysOf.keys), listedBefore: listedBefore, now: uptime())
        var isSentAgain = false
        while true {
            proof.add(try await look(at: relaysOf, of: account, uptime: uptime))
            if proof.isOver { return proof.proven }
            // Between two tries at a change of this device's own MarmotKit waits up to an hour.
            if proof.isHeldBack, !isSentAgain {
                isSentAgain = true
                try? await marmot.notifyConnectivityRestored()
                proof.startAgain(at: uptime())
            }
            let unlisted = proof.unlisted
            if !unlisted.isEmpty {
                try await waitToConnect()
                for relay in Set(unlisted.flatMap { relaysOf[$0] ?? [] }) { _ = await connect(relay, of: account) }
                proof.connectedAgain(at: uptime())
            }
            let next = ContinuousClock.now + Self.answerPoll
            while proof.isWaitingForListing, ContinuousClock.now < next {
                try await Task.sleep(for: Self.listingPoll)
                proof.list(try await catchingUp(account))
            }
            try await Task.sleep(until: next, clock: .continuous)
        }
    }

    private func waitToConnect() async throws {
        let wallClock = Int(Date().timeIntervalSince1970 * 1000)
        try await Task.sleep(for: RelayProof.untilConnecting(at: wallClock))
    }

    /// The address MarmotKit calls the relay by, or nil when it makes no new connection to it.
    private func connect(_ relay: String, of account: Account) async -> String? {
        do {
            return try await marmot.reconnectRelay(accountRef: account.reference, url: relay).url
        } catch {
            CallLog.note("a group's relay was not connected again: \(error)")
            return nil
        }
    }

    /// The groups MarmotKit lists as catching up: a relay of theirs has not answered yet.
    private func catchingUp(_ account: Account) async throws -> Set<String> {
        try await mapped {
            Set(try await marmot.accountRecoveryStatus(accountRef: account.reference).catchingUpGroupIdsHex)
        }
    }

    /// Whether the account's worker answered at once. What MarmotKit says of the groups is a copy
    /// that the worker renews before it answers, and never while it waits for a relay with a
    /// message.
    private func answersAtOnce(_ account: Account) async -> Bool {
        let asked = ContinuousClock.now
        guard (try? await marmot.linkedDevices(accountRef: account.reference)) != nil else { return false }
        return ContinuousClock.now - asked < Self.workerDelay
    }

    /// What MarmotKit says now of groups and the relays each has.
    private func look(
        at relaysOf: [String: Set<String>], of account: Account, uptime: () -> Duration
    ) async throws -> RelayProof.Look {
        let from = uptime()
        let isRenewed = await answersAtOnce(account)
        let listed = try await catchingUp(account)
        let relays = try await mapped { try await marmot.accountRelayLiveness(accountRef: account.reference) }
        let connected = Set(relays.filter { $0.status == .connected }.map(\.url))
        var groups: [String: RelayProof.Group] = [:]
        for (groupID, relays) in relaysOf {
            var group = RelayProof.Group()
            group.isListed = listed.contains(groupID)
            group.isConnected = relays.isSubset(of: connected)
            let state = try? await marmot.groupMlsState(accountRef: account.reference, groupIdHex: groupID)
            if let state {
                // It keeps back what others change while a change of this device's own waits for a
                // relay, and the roster stays the one from before.
                group.takesChangesIn = !state.convergenceParked && state.lifecycleState == .stable
                group.epoch = state.epoch
            }
            groups[groupID] = group
        }
        return RelayProof.Look(from: from, to: uptime(), isRenewed: isRenewed, groups: groups)
    }

    // MARK: Accounts

    public func accounts() throws -> [Account] {
        try mapped {
            try marmot.listAccounts().filter { !$0.signedOut && !$0.unlinked }.map(account)
        }
    }

    public func createAccount() async throws -> Account {
        let existing = try Set(mapped { try marmot.listAccounts() }.map(\.accountIdHex))
        let created = try await mapped {
            try await marmot.createIdentityWithProfile(
                defaultRelays: configuration.relays, bootstrapRelays: configuration.relays,
                inboxRelays: configuration.inboxRelays)
        }
        // MarmotKit joins a second call to one still publishing and answers with that account.
        guard !existing.contains(created.account.accountIdHex) else { throw KannuError.accountAlreadyOnDevice }
        return account(created.account)
    }

    public func setupState(of account: Account) throws -> AccountSetupState {
        try mapped { Mapping.setupState(try marmot.accountSetupReadiness(accountRef: account.reference)) }
    }

    // MARK: Signing in with an existing key

    public func beginSignIn(secretKey: String) async throws -> SignInProgress {
        let key = secretKey.trimmingCharacters(in: .whitespacesAndNewlines)
        // MarmotKit would take an npub too and open a read-only account.
        guard key.hasPrefix("nsec1") else { throw KannuError.invalidSecretKey }
        let options = OnboardingOptionsFfi(
            defaultRelays: configuration.relays, discoveryRelays: configuration.discoveryRelays,
            inboxRelays: configuration.inboxRelays, createMissingInboxList: false,
            passDeviceNoticeWhenNoneFound: false)
        do {
            return Mapping.signIn(try await marmot.beginOnboarding(nsec: key, options: options))
        } catch MarmotKitError.InvalidIdentity {
            throw KannuError.invalidSecretKey
        } catch {
            throw Mapping.error(error)
        }
    }

    public func pendingSignIn(accountID: String) throws -> SignInProgress? {
        let snapshot = try mapped { try marmot.onboardingSnapshot(accountRef: accountID) }
        guard let snapshot, !snapshot.ready else { return nil }
        return Mapping.signIn(snapshot)
    }

    public func signInUpdates(accountID: String) throws -> AsyncStream<SignInProgress> {
        let subscription = try mapped { try marmot.subscribeOnboarding(accountRef: accountID) }
        return AsyncStream { continuation in
            let task = Task {
                continuation.yield(Mapping.signIn(subscription.snapshot()))
                while let snapshot = try? await subscription.nextCancellable() {
                    continuation.yield(Mapping.signIn(snapshot))
                }
                continuation.finish()
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    public func continueSignIn(accountID: String) async throws -> SignInProgress {
        try await mapped { Mapping.signIn(try await marmot.runOnboarding(accountRef: accountID)) }
    }

    public func performSignIn(
        _ command: SignInCommand, on progress: SignInProgress
    ) async throws -> SignInProgress {
        let account = progress.accountID
        let snapshot = try await mapped {
            switch command {
            case .retry(let step):
                try await marmot.retryOnboardingStep(accountRef: account, step: Mapping.ffiStep(step))
            case .continueWithout(let step):
                try await marmot.continueOnboardingWithout(accountRef: account, step: Mapping.ffiStep(step))
            case .useRecommendedRelays(let step):
                try await marmot.proposeOnboardingRecommendedRelays(
                    accountRef: account, step: Mapping.ffiStep(step))
            case .discardProposal:
                try await marmot.cancelOnboardingRepair(accountRef: account)
            case .approveProposal:
                // An attempt MarmotKit recovered accepts approvals only with its epoch.
                if let epoch = progress.recoveryEpoch {
                    try await marmot.approveOnboardingRepairInEpoch(
                        accountRef: account, revision: progress.revision, recoveryEpoch: epoch)
                } else {
                    try await marmot.approveOnboardingRepair(accountRef: account, revision: progress.revision)
                }
            case .acknowledgeDeviceNotice:
                if let epoch = progress.recoveryEpoch {
                    try await marmot.acknowledgeOnboardingSingleDeviceInEpoch(
                        accountRef: account, revision: progress.revision, recoveryEpoch: epoch)
                } else {
                    try await marmot.acknowledgeOnboardingSingleDevice(
                        accountRef: account, revision: progress.revision)
                }
            }
        }
        return Mapping.signIn(snapshot)
    }

    public func cancelSignIn(accountID: String) async throws {
        try await mapped {
            try await marmot.cancelOnboarding(accountRef: accountID)
            // Cancelling only signs the key out. Nothing of a key the user backed out of
            // should stay on the device.
            try await marmot.removeAccount(accountRef: accountID)
        }
    }

    // MARK: Groups

    public func resolveMember(_ reference: String) throws -> Member {
        let trimmed = reference.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, let member = try? marmot.normalizeMemberRef(memberRef: trimmed) else {
            throw KannuError.invalidMemberReference
        }
        return Member(id: member.accountIdHex, npub: member.npub)
    }

    public func createGroup(named name: String, members: [Member], account: Account) async throws -> GroupCreation {
        let result = try await mapped {
            try await marmot.createGroup(
                accountRef: account.reference, name: name, memberRefs: members.map(\.id), description: nil)
        }
        if let groupID = result.groupIdHex { countUnread(inGroup: groupID, account: account) }
        return GroupCreation(groupID: result.groupIdHex, outcomes: result.memberOutcomes.map(Mapping.outcome))
    }

    public func invite(_ members: [Member], toGroup groupID: String, account: Account) async throws -> [MemberOutcome] {
        let result = try await mapped {
            try await marmot.inviteMembers(
                accountRef: account.reference, groupIdHex: groupID, memberRefs: members.map(\.id))
        }
        return result.memberOutcomes.map(Mapping.outcome)
    }

    public func acceptInvitation(toGroup groupID: String, account: Account) async throws {
        _ = try await mapped {
            try await marmot.acceptGroupInvite(accountRef: account.reference, groupIdHex: groupID)
        }
        countUnread(inGroup: groupID, account: account)
    }

    /// MarmotKit counts nothing as unread in a chat before it knows where to begin.
    private func countUnread(inGroup groupID: String, account: Account) {
        do {
            _ = try marmot.initializeChatReadState(accountRef: account.reference, groupIdHex: groupID)
        } catch {
            CallLog.note("group \(groupID.prefix(8)): no unread count, \(error)")
        }
    }

    public func declineInvitation(toGroup groupID: String, account: Account) async throws {
        _ = try await mapped {
            try await marmot.declineGroupInvite(accountRef: account.reference, groupIdHex: groupID)
        }
    }

    public func members(ofGroup groupID: String, account: Account) async throws -> [GroupMember] {
        let records = try await mapped {
            try await marmot.groupMembers(accountRef: account.reference, groupIdHex: groupID)
        }
        return records.map {
            GroupMember(id: $0.memberIdHex, displayName: displayName(of: $0.memberIdHex))
        }
    }

    public func roster(ofGroup groupID: String, account: Account) async throws -> GroupRoster {
        try await mapped {
            let roster = try await marmot.groupRoster(accountRef: account.reference, groupIdHex: groupID)
            let details = try await marmot.groupDetails(accountRef: account.reference, groupIdHex: groupID)
            return Mapping.roster(roster, isInvitation: details.group.pendingConfirmation)
        }
    }

    // MARK: Chat list and chat

    public func chats(of account: Account) async throws -> AsyncThrowingStream<[Chat], Error> {
        let window = try await mapped {
            try await marmot.openChatListWindow(
                accountRef: account.reference, view: .chats, initialRows: Self.chatListRows)
        }
        return AsyncThrowingStream { continuation in
            let task = Task {
                do {
                    if let first = window.snapshot() {
                        continuation.yield(Mapping.chats(first, ownID: account.id))
                    }
                    while let next = try await window.nextCancellable() {
                        continuation.yield(Mapping.chats(next, ownID: account.id))
                    }
                    continuation.finish()
                } catch is CancellationError {
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: Mapping.error(error))
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    public func conversation(
        inGroup groupID: String, account: Account
    ) async throws -> AsyncThrowingStream<Conversation, Error> {
        let window = try await mapped {
            try await marmot.openConversationWindow(
                accountRef: account.reference, groupIdHex: groupID, mode: .latest, messageIdHex: nil,
                initialRows: Self.conversationRows, timeoutMs: 0)
        }
        return AsyncThrowingStream { continuation in
            let id = UUID()
            var chat = OpenChat(account: account, groupID: groupID, continuation: continuation)
            if let ended = openChats.first(where: { $0.value.hasEnded && $0.value.shows(groupID, of: account.id) }) {
                chat.history = ended.value.history
                openChats[ended.key] = nil
            }
            openChats[id] = chat
            let task = Task {
                var failure: Error?
                do {
                    if let first = window.snapshot() { show(first, in: id) }
                    while let next = try await window.nextCancellable() { show(next, in: id) }
                } catch is CancellationError {
                } catch {
                    failure = Mapping.error(error)
                }
                // Before the stream ends, since its end cancels this task and lets the reader open the next one.
                if Task.isCancelled { openChats[id] = nil } else { openChats[id]?.hasEnded = true }
                continuation.finish(throwing: failure)
                await window.cancel()
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    private func show(_ window: ConversationWindowSnapshotFfi, in id: UUID) {
        guard var chat = openChats[id] else { return }
        let (groupID, account) = (chat.groupID, chat.account)
        chat.window = window
        let names = Mapping.names(window)
        chat.history.windowMoved(
            to: window.messages.map { Mapping.row($0.timeline, names: names) }, hasOlder: window.hasMoreBefore
        ) { try rows($0, inGroup: groupID, account: account) }
        openChats[id] = chat
        chat.show()
    }

    public func leaveConversation(inGroup groupID: String, account: Account) {
        openChats = openChats.filter { !$0.value.hasEnded || !$0.value.shows(groupID, of: account.id) }
    }

    /// Brings the older rows of the open chats up to date. MarmotKit has stored the change by now.
    private func follow(_ projection: RuntimeProjectionUpdateFfi) {
        let (groupID, accountID) = (projection.update.groupIdHex, projection.accountIdHex)
        for (id, var chat) in openChats where chat.shows(groupID, of: accountID) {
            let account = chat.account
            var hasChanged = false
            defer { openChats[id] = chat }
            for change in projection.update.changes {
                switch change {
                case .upsert(_, let record):
                    let names = [record.sender: displayName(of: record.sender)]
                    let isOlder = chat.history.update(Mapping.row(record, names: names)) {
                        try rows($0, inGroup: groupID, account: account)
                    }
                    hasChanged = isOlder || hasChanged
                case .remove(let messageID, _):
                    let wasOlder = chat.history.remove(messageID) {
                        try rows($0, inGroup: groupID, account: account)
                    }
                    hasChanged = wasOlder || hasChanged
                }
            }
            if hasChanged { chat.show() }
        }
    }

    public func loadOlder(inGroup groupID: String, account: Account) throws -> Int? {
        var found: Int?
        for (id, var chat) in openChats where chat.shows(groupID, of: account.id) {
            found = try mapped {
                try chat.history.loadOlder { try rows($0, inGroup: groupID, account: account) }
            }
            openChats[id] = chat
            chat.show()
        }
        return found
    }

    /// A page of the chat's stored rows. MarmotKit's window cannot give them: it holds 200 rows at
    /// most, so paging it back takes the newest ones away.
    private func rows(
        _ span: MessageHistory.Span, inGroup groupID: String, account: Account
    ) throws -> MessageHistory.Page {
        var query = TimelineMessageQueryFfi(
            groupIdHex: groupID, search: nil, sender: nil, since: nil, until: nil, attachmentType: 0,
            searchWallClock: false, cursorGroupId: nil, before: nil, beforeMessageId: nil, after: nil,
            afterMessageId: nil, limit: Self.conversationRows)
        switch span {
        case .before(let position, let nearest):
            query.before = position.timelineAt
            query.beforeMessageId = position.id
            if nearest { query.limit = 1 }
        case .after(let position, let nearest):
            query.after = position.timelineAt
            query.afterMessageId = position.id
            if nearest { query.limit = 1 }
        case .last:
            query.limit = 1
        }
        let page = try marmot.timelineMessages(accountRef: account.reference, query: query)
        var names: [String: String] = [:]
        for sender in Set(page.messages.map(\.sender)) { names[sender] = displayName(of: sender) }
        return MessageHistory.Page(
            rows: page.messages.map { Mapping.row($0, names: names) }, hasOlder: page.hasMoreBefore)
    }

    public func sendText(_ text: String, toGroup groupID: String, account: Account) async throws {
        // MarmotKit records the message before any relay answers and shows it in the open
        // conversation as pending, so the chat view needs no copy of its own.
        _ = try await mapped {
            try await marmot.sendTextWithClientToken(
                accountRef: account.reference, groupIdHex: groupID, text: text, clientToken: UUID().uuidString)
        }
    }

    public func discardFailedSend(messageID: String, inGroup groupID: String, account: Account) async throws -> Bool {
        let result = try await mapped {
            try await marmot.discardFailedSend(
                accountRef: account.reference, groupIdHex: groupID, messageIdHex: messageID)
        }
        switch result.outcome {
        case .stillSending: throw KannuError.notReady
        case .notFailedSend: return false
        case .discarded: return true
        }
    }

    public func draft(inGroup groupID: String, account: Account) throws -> String {
        try mapped {
            try marmot.selectedMessageDraft(accountRef: account.reference, groupIdHex: groupID).draft?.content ?? ""
        }
    }

    public func saveDraft(_ text: String, inGroup groupID: String, account: Account) throws {
        try mapped {
            let stored = try marmot.selectedMessageDraft(accountRef: account.reference, groupIdHex: groupID)
            if text.allSatisfy(\.isWhitespace) {
                guard stored.draft != nil else { return }
                _ = try marmot.clearMessageDraftIfRevision(accountRef: account.reference, revision: stored.revision)
            } else if stored.draft?.content != text {
                _ = try marmot.saveMessageDraftIfRevision(
                    accountRef: account.reference, revision: stored.revision, content: text,
                    replyToMessageIdHex: nil, mediaAttachments: [])
            }
        }
    }

    public func markRead(messageID: String, inGroup groupID: String, account: Account) throws {
        _ = try mapped {
            try marmot.markTimelineMessageRead(
                accountRef: account.reference, groupIdHex: groupID, messageIdHex: messageID)
        }
    }

    // MARK: Group events

    @discardableResult
    public func sendGroupEvent(
        kind: UInt64, content: String, tags: [[String]], toGroup groupID: String, account: Account
    ) async throws -> Bool {
        let summary = try await mapped {
            try await marmot.sendCustomEvent(
                accountRef: account.reference, groupIdHex: groupID, kind: kind, tags: tags, content: content)
        }
        CallLog.note("MarmotKit took \(kind): \(summary.acceptDisposition), published \(summary.published)")
        return summary.acceptDisposition == .published
    }

    public func groupEvents() -> AsyncStream<GroupEvent> {
        let id = UUID()
        return AsyncStream { continuation in
            eventListeners[id] = continuation
            continuation.onTermination = { [weak self] _ in
                Task { await self?.removeListener(id) }
            }
        }
    }

    public func storedGroupEvents(
        inGroup groupID: String, kinds: [UInt64], account: Account
    ) throws -> [StoredGroupEvent] {
        try mapped {
            Mapping.storedGroupEvents(
                try marmot.messages(accountRef: account.reference, groupIdHex: groupID, limit: nil, kinds: kinds))
        }
    }

    private func deliver(_ event: GroupEvent) {
        for listener in eventListeners.values { listener.yield(event) }
    }

    private func removeListener(_ id: UUID) {
        eventListeners[id] = nil
    }

    // MARK: Helpers

    /// MarmotKit's limits: a chat list window opens with at most 100 rows, a conversation
    /// window with at most 200.
    private static let chatListRows: UInt32 = 100
    private static let conversationRows: UInt32 = 200

    private func account(_ summary: AccountSummaryFfi) -> Account {
        let id = summary.accountIdHex
        return Account(
            id: id, reference: summary.label, npub: marmot.npub(accountIdHex: id) ?? id,
            displayName: displayName(of: id))
    }

    private func displayName(of accountID: String) -> String {
        marmot.displayName(accountIdHex: accountID) ?? marmot.defaultProfilePseudonym(accountIdHex: accountID)
    }

    private func mapped<T>(_ body: () throws -> T) throws -> T {
        do { return try body() } catch { throw Mapping.error(error) }
    }

    private func mapped<T: Sendable>(_ body: () async throws -> T) async throws -> T {
        do { return try await body() } catch { throw Mapping.error(error) }
    }
}
