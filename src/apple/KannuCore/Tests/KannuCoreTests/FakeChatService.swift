import Foundation
@testable import KannuCore

/// A chat backend that answers from memory and records what it was asked.
actor FakeChatService: ChatService {
    nonisolated let drafts = ChatDrafts()
    var storedAccounts: [Account] = []
    var setupStates: [AccountSetupState] = [.networkReady]
    var pending: SignInProgress?
    var signInResults: [SignInProgress] = []
    var memberOutcomes: [MemberOutcome.Status] = []
    var failure: KannuError?
    /// Thrown by the first calls that open a chat list or a conversation.
    var notReadyCount = 0

    private(set) var commands: [SignInCommand] = []
    private(set) var cancelledSignIns: [String] = []
    private(set) var sentTexts: [String] = []
    private(set) var readMarks: [String] = []
    private(set) var accepted: [String] = []
    private(set) var declined: [String] = []
    private(set) var createdGroups: [(name: String, members: [Member])] = []
    private(set) var invited: [[Member]] = []
    private(set) var restoredConnectivity = 0

    private var chatFeeds: [AsyncThrowingStream<[Chat], Error>.Continuation] = []
    private var conversationFeeds: [AsyncThrowingStream<Conversation, Error>.Continuation] = []
    private var signInFeeds: [AsyncStream<SignInProgress>.Continuation] = []
    private var eventFeeds: [AsyncStream<GroupEvent>.Continuation] = []
    private(set) var sentEvents: [SentEvent] = []
    var groupMembers: [String: [GroupMember]] = [:]
    /// What each reading of older rows answers. Nil once they are used up.
    private var olderPages: [Int] = []
    private var olderFailure: KannuError?
    private(set) var olderReads = 0
    /// The chats nobody reads any longer.
    private(set) var left: [String] = []
    /// What each look for a relay finds. A look waits until there is an answer for it.
    private var connections: [Bool] = []
    /// What every look finds instead, once it is set.
    private var hasRelay: Bool?
    private(set) var connectionLooks = 0
    private(set) var storedDrafts: [String: String] = [:]
    private(set) var discarded: [String] = []
    /// What discarding a failed message answers.
    private var discards = true
    private var discardFailure: KannuError?
    private var sendFailure: KannuError?
    private var draftFailure: KannuError?
    /// The stored draft at each send and each discard.
    private(set) var draftsAtSend: [String] = []
    private(set) var draftsAtDiscard: [String] = []
    /// Makes a send take until it is false again.
    private var holdsSends = false
    /// Makes a member list, or an event for a group, take until it is false again.
    private var holdsMembers = false
    private var holdsEvents = false
    /// The kinds of the events that wait, in the order they came.
    private(set) var waitingEvents: [UInt64] = []
    private(set) var waitingMembers = 0
    /// Carries what this account sends to the other accounts of a test.
    var hub: FakeGroupHub?

    struct SentEvent: Equatable {
        var kind: UInt64
        var content: String
        var groupID: String
    }

    func set(accounts: [Account]) { storedAccounts = accounts }
    func set(setupStates: [AccountSetupState]) { self.setupStates = setupStates }
    func set(pending: SignInProgress?) { self.pending = pending }
    func set(signInResults: [SignInProgress]) { self.signInResults = signInResults }
    func set(memberOutcomes: [MemberOutcome.Status]) { self.memberOutcomes = memberOutcomes }
    func set(failure: KannuError?) { self.failure = failure }
    func set(notReadyCount: Int) { self.notReadyCount = notReadyCount }
    func set(members: [String], ofGroup groupID: String) {
        groupMembers[groupID] = members.map { GroupMember(id: $0, displayName: $0.capitalized) }
    }
    func set(hub: FakeGroupHub) { self.hub = hub }
    func set(holdsMembers: Bool) { self.holdsMembers = holdsMembers }
    func set(holdsEvents: Bool) { self.holdsEvents = holdsEvents }
    func set(olderPages: [Int]) { self.olderPages = olderPages }
    func set(olderFailure: KannuError?) { self.olderFailure = olderFailure }
    func add(connections: [Bool]) { self.connections += connections }
    func set(hasRelay: Bool) { self.hasRelay = hasRelay }
    func set(draft: String, inGroup groupID: String) { storedDrafts[groupID] = draft }
    func set(discards: Bool) { self.discards = discards }
    func set(discardFailure: KannuError?) { self.discardFailure = discardFailure }
    func set(sendFailure: KannuError?) { self.sendFailure = sendFailure }
    func set(draftFailure: KannuError?) { self.draftFailure = draftFailure }
    func set(holdsSends: Bool) { self.holdsSends = holdsSends }

    func push(chats: [Chat]) { chatFeeds.forEach { $0.yield(chats) } }
    func push(conversation: Conversation) { conversationFeeds.forEach { $0.yield(conversation) } }
    func push(signIn: SignInProgress) { signInFeeds.forEach { $0.yield(signIn) } }
    /// Ends every open chat list and conversation, as MarmotKit does when it restarts an account,
    /// with an error or without.
    func endFeeds(throwing error: KannuError? = nil) {
        for feed in chatFeeds { feed.finish(throwing: error) }
        for feed in conversationFeeds { feed.finish(throwing: error) }
    }
    var openChatFeeds: Int { chatFeeds.count }
    var openConversationFeeds: Int { conversationFeeds.count }
    private(set) var pushedEvents = 0
    func push(event: GroupEvent) {
        pushedEvents += 1
        eventFeeds.forEach { $0.yield(event) }
    }
    var openEventFeeds: Int { eventFeeds.count }

    private func failIfAsked() throws {
        if let failure { throw failure }
    }

    func start() async throws { try failIfAsked() }
    func close() async throws {}
    func connectivityRestored() async { restoredConnectivity += 1 }

    func isConnected() async -> Bool {
        connectionLooks += 1
        if let hasRelay { return hasRelay }
        while connections.isEmpty {
            guard (try? await Task.sleep(for: .milliseconds(5))) != nil else { return true }
        }
        return connections.removeFirst()
    }

    func accounts() async throws -> [Account] { storedAccounts }

    func createAccount() async throws -> Account {
        try failIfAsked()
        let account = Account.test("created")
        storedAccounts.append(account)
        return account
    }

    func setupState(of account: Account) async throws -> AccountSetupState {
        setupStates.count > 1 ? setupStates.removeFirst() : setupStates[0]
    }

    func beginSignIn(secretKey: String) async throws -> SignInProgress {
        try failIfAsked()
        guard secretKey.hasPrefix("nsec1") else { throw KannuError.invalidSecretKey }
        return signInResults.removeFirst()
    }

    func pendingSignIn(accountID: String) async throws -> SignInProgress? { pending }

    func signInUpdates(accountID: String) async throws -> AsyncStream<SignInProgress> {
        AsyncStream { signInFeeds.append($0) }
    }

    func continueSignIn(accountID: String) async throws -> SignInProgress {
        try failIfAsked()
        return signInResults.removeFirst()
    }

    func performSignIn(_ command: SignInCommand, on progress: SignInProgress) async throws -> SignInProgress {
        try failIfAsked()
        commands.append(command)
        return signInResults.removeFirst()
    }

    func cancelSignIn(accountID: String) async throws {
        cancelledSignIns.append(accountID)
        pending = nil
        storedAccounts.removeAll { $0.id == accountID }
    }

    func resolveMember(_ reference: String) async throws -> Member {
        let trimmed = reference.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.hasPrefix("npub1") else { throw KannuError.invalidMemberReference }
        return Member(id: String(trimmed.dropFirst(5)), npub: trimmed)
    }

    func createGroup(named name: String, members: [Member], account: Account) async throws -> GroupCreation {
        try failIfAsked()
        createdGroups.append((name, members))
        let outcomes = outcomes(for: members)
        let created = members.isEmpty || outcomes.contains { $0.status == .added }
        return GroupCreation(groupID: created ? "group-\(createdGroups.count)" : nil, outcomes: outcomes)
    }

    func invite(_ members: [Member], toGroup groupID: String, account: Account) async throws -> [MemberOutcome] {
        try failIfAsked()
        invited.append(members)
        return outcomes(for: members)
    }

    private func outcomes(for members: [Member]) -> [MemberOutcome] {
        members.enumerated().map { index, member in
            MemberOutcome(id: member.id, status: index < memberOutcomes.count ? memberOutcomes[index] : .added)
        }
    }

    func acceptInvitation(toGroup groupID: String, account: Account) async throws {
        try failIfAsked()
        accepted.append(groupID)
    }

    func declineInvitation(toGroup groupID: String, account: Account) async throws {
        try failIfAsked()
        declined.append(groupID)
    }

    func chats(of account: Account) async throws -> AsyncThrowingStream<[Chat], Error> {
        try failIfAsked()
        if notReadyCount > 0 {
            notReadyCount -= 1
            throw KannuError.notReady
        }
        return AsyncThrowingStream { chatFeeds.append($0) }
    }

    func conversation(inGroup groupID: String, account: Account) async throws -> AsyncThrowingStream<Conversation, Error> {
        try failIfAsked()
        if notReadyCount > 0 {
            notReadyCount -= 1
            throw KannuError.notReady
        }
        return AsyncThrowingStream { conversationFeeds.append($0) }
    }

    func leaveConversation(inGroup groupID: String, account: Account) async { left.append(groupID) }

    func loadOlder(inGroup groupID: String, account: Account) async throws -> Int? {
        try failIfAsked()
        olderReads += 1
        if let olderFailure { throw olderFailure }
        return olderPages.isEmpty ? nil : olderPages.removeFirst()
    }

    func sendText(_ text: String, toGroup groupID: String, account: Account) async throws {
        while holdsSends { try await Task.sleep(for: .milliseconds(5)) }
        draftsAtSend.append(storedDrafts[groupID] ?? "")
        try failIfAsked()
        if let sendFailure { throw sendFailure }
        sentTexts.append(text)
    }

    func discardFailedSend(messageID: String, inGroup groupID: String, account: Account) async throws -> Bool {
        draftsAtDiscard.append(storedDrafts[groupID] ?? "")
        if let discardFailure { throw discardFailure }
        if discards { discarded.append(messageID) }
        return discards
    }

    func draft(inGroup groupID: String, account: Account) async throws -> String {
        if let draftFailure { throw draftFailure }
        return storedDrafts[groupID] ?? ""
    }

    func saveDraft(_ text: String, inGroup groupID: String, account: Account) async throws {
        if let draftFailure { throw draftFailure }
        storedDrafts[groupID] = text.allSatisfy(\.isWhitespace) ? nil : text
    }

    func markRead(messageID: String, inGroup groupID: String, account: Account) async throws {
        readMarks.append(messageID)
    }

    func members(ofGroup groupID: String, account: Account) async throws -> [GroupMember] {
        // The list as it was when asked for, however late the answer.
        let list = groupMembers[groupID] ?? []
        if holdsMembers { waitingMembers += 1 }
        while holdsMembers { try await Task.sleep(for: .milliseconds(5)) }
        try failIfAsked()
        return list
    }

    func sendGroupEvent(
        kind: UInt64, content: String, tags: [[String]], toGroup groupID: String, account: Account
    ) async throws {
        // MarmotKit does not even begin to send from a cancelled task.
        try Task.checkCancellation()
        if holdsEvents { waitingEvents.append(kind) }
        while holdsEvents { try await Task.sleep(for: .milliseconds(5)) }
        try failIfAsked()
        sentEvents.append(SentEvent(kind: kind, content: content, groupID: groupID))
        await hub?.carry(kind: kind, content: content, groupID: groupID, from: account.id)
    }

    func groupEvents() async -> AsyncStream<GroupEvent> {
        AsyncStream { eventFeeds.append($0) }
    }
}

/// A group in memory: what one account's service sends reaches every account's event stream,
/// the sender's own too, as a relay would deliver it.
actor FakeGroupHub {
    private var services: [(accountID: String, service: FakeChatService)] = []
    private let now: @Sendable () -> Date

    init(now: @escaping @Sendable () -> Date = { Date() }) { self.now = now }

    func add(_ service: FakeChatService, for accountID: String) {
        services.append((accountID, service))
    }

    func carry(kind: UInt64, content: String, groupID: String, from senderID: String) async {
        let message = GroupMessage(
            id: UUID().uuidString, senderID: senderID, kind: kind, content: content, tags: [], sentAt: now())
        for (accountID, service) in services {
            await service.push(event: GroupEvent(accountID: accountID, groupID: groupID, payload: .message(message)))
        }
    }
}

extension Account {
    static func test(_ name: String) -> Account {
        Account(id: name, reference: name, npub: "npub1\(name)", displayName: name)
    }
}

extension Chat {
    static func test(_ id: String, invitation: Bool = false) -> Chat {
        Chat(
            id: id, title: .named(id), isInvitation: invitation, preview: nil, unreadCount: 0,
            lastActivity: Date(timeIntervalSince1970: 0))
    }
}

extension ChatMessage {
    static func test(_ id: String, content: Content = .text("hello")) -> ChatMessage {
        ChatMessage(
            id: id, senderID: "peer", senderName: "Peer", isOwn: false, content: content,
            sentAt: Date(timeIntervalSince1970: 0), delivery: nil)
    }
}

extension Conversation {
    static func test(
        messages: [ChatMessage] = [], counted: [ChatMessage.ID] = [], failure: KannuError? = nil, canSend: Bool = true
    ) -> Conversation {
        Conversation(
            title: .named("Group"), memberCount: 2, messages: messages, counted: counted, failure: failure,
            isInvitation: false, canSend: canSend, canInvite: true)
    }
}

extension SignInProgress {
    static func test(
        revision: UInt64 = 1, ready: Bool = false, steps: [Step] = [], proposal: Proposal? = nil
    ) -> SignInProgress {
        SignInProgress(
            accountID: "imported", revision: revision, recoveryEpoch: nil, isReady: ready, steps: steps,
            proposal: proposal, otherDevices: nil)
    }
}

/// A clock a test moves by hand.
final class TestClock: @unchecked Sendable {
    private let lock = NSLock()
    private var date: Date
    private var elapsed = Duration.zero
    private let start = ContinuousClock.now
    private var waits: [UUID: Duration] = [:]
    private var reads = 0

    init(_ date: Date) { self.date = date }

    var now: Date {
        lock.withLock {
            reads += 1
            return date
        }
    }

    /// The time that has passed, whatever the clock was set to.
    var uptime: ContinuousClock.Instant { lock.withLock { start + elapsed } }

    func advance(by seconds: TimeInterval) {
        lock.withLock {
            date += seconds
            elapsed += .seconds(seconds)
        }
    }

    /// Moves the clock once something waits that long.
    func advance(by seconds: TimeInterval, inWaitOf duration: Duration) async {
        _ = await eventually { waits(for: duration) }
        advance(by: seconds)
    }

    /// Sets the time by hand, as a person may: no time passes.
    func set(by seconds: TimeInterval) { lock.withLock { date += seconds } }

    /// Waits until the test has let that much time pass.
    func wait(_ duration: Duration) async throws {
        let id = UUID()
        let end = lock.withLock {
            waits[id] = duration
            return elapsed + duration
        }
        defer { lock.withLock { waits[id] = nil } }
        while lock.withLock({ elapsed < end }) { try await Task.sleep(for: .milliseconds(5)) }
    }

    func waits(for duration: Duration) -> Bool { lock.withLock { waits.values.contains(duration) } }

    /// Moves the clock and waits until the room that watches for pauses has seen it. Two moves it
    /// does not see between are one pause to it.
    func pass(_ seconds: TimeInterval) async {
        advance(by: seconds)
        let before = lock.withLock { reads }
        _ = await eventually { lock.withLock { reads } > before + 1 }
    }
}

/// Waits for something another task does, without a fixed sleep.
@MainActor
func eventually(_ condition: () async -> Bool) async -> Bool {
    for _ in 0..<400 {
        if await condition() { return true }
        try? await Task.sleep(for: .milliseconds(5))
    }
    return false
}
