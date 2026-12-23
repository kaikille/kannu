import Foundation
import Observation

@MainActor
@Observable
public final class ConversationModel {
    public let account: Account
    public let groupID: String
    public private(set) var conversation: Conversation?
    /// The lost messages that were sent again.
    private var sentAgain: Set<ChatMessage.ID> = []
    private let written: ChatDraft

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private let retryInterval: Duration
    @ObservationIgnored private let draftPause: Duration
    /// The messages the person has had on the screen, and the rows marked as read.
    @ObservationIgnored private var seen: Set<ChatMessage.ID> = []
    @ObservationIgnored private var marked: Set<ChatMessage.ID> = []
    @ObservationIgnored private var loading: Task<Void, Never>?
    @ObservationIgnored private var hasFailedToLoad = false

    /// More messages than a screen shows.
    static let screenful = 40

    public init(
        account: Account, groupID: String, service: any ChatService, retryInterval: Duration = .seconds(1),
        draftPause: Duration = .milliseconds(500)
    ) {
        self.account = account
        self.groupID = groupID
        self.service = service
        self.retryInterval = retryInterval
        self.draftPause = draftPause
        written = service.drafts.draft(inGroup: groupID, account: account)
    }

    public var draft: String {
        get { written.text }
        set { written.text = newValue }
    }

    /// What went wrong, one error after the other: nil closes the one that is shown.
    public var error: KannuError? {
        get { written.errors.first }
        set {
            if let newValue { written.tell(newValue) } else { written.closeError() }
        }
    }

    public var canSend: Bool {
        conversation?.canSend == true && !draft.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
    }

    /// Joining the voice room and making a guest room begin with an event in the group, and only
    /// a member's device is a host in a guest room.
    public var canJoinRoom: Bool { conversation?.canSend == true }

    /// Follows the chat until the view goes away, then stores the draft and waits for the sends
    /// under way, so a quit does too.
    public func observe() async {
        await Feed.follow(pause: retryInterval) {
            try? await self.loadDraft()
            return try await self.service.conversation(inGroup: self.groupID, account: self.account)
        } failed: {
            self.error = $0
        } update: {
            if let failure = $0.failure, !self.hasFailedToRead { self.error = failure }
            self.conversation = $0
            self.fillScreen()
        }
        loading?.cancel()
        await service.leaveConversation(inGroup: groupID, account: account)
        try? await loadDraft()
        await saveDraft()
        while let send = written.sends.values.first { await send.value }
    }

    // MARK: Older messages

    /// Whether the person has been told already that messages could not be read.
    private var hasFailedToRead: Bool { hasFailedToLoad || conversation?.failure != nil }

    /// Voice room events are rows too, and can fill the whole window the chat opens with.
    private func fillScreen() {
        guard let conversation, conversation.hasOlder, conversation.messages.count < Self.screenful else { return }
        loadOlder()
    }

    /// Reads on until a screenful more messages are there, or none are left.
    public func loadOlder() {
        guard loading == nil, conversation?.hasOlder == true else { return }
        loading = Task {
            defer { loading = nil }
            var found = 0
            do {
                while found < Self.screenful, !Task.isCancelled,
                    let more = try await service.loadOlder(inGroup: groupID, account: account)
                { found += more }
                hasFailedToLoad = false
            } catch {
                if !hasFailedToRead { self.error = SessionModel.kannuError(error) }
                hasFailedToLoad = true
            }
        }
    }

    // MARK: Sending

    public func send() async {
        guard canSend else { return }
        let text = draft.trimmingCharacters(in: .whitespacesAndNewlines)
        draft = ""
        await sending(text) { try await self.deliver(text, $0) }
    }

    public func canSendAgain(_ message: ChatMessage) -> Bool {
        guard case .text = message.content, conversation?.canSend == true else { return false }
        return (message.delivery == .failed || message.delivery == .lost)
            && !sentAgain.contains(message.id) && !written.sendingAgain.contains(message.id)
    }

    /// Sends the text of a message that did not go out as a new message, in place of the old one
    /// where MarmotKit lets that go.
    public func sendAgain(_ message: ChatMessage) async {
        guard canSendAgain(message), case .text(let text) = message.content else { return }
        written.sendingAgain.insert(message.id)
        if message.delivery == .lost {
            await sending(nil) { _ in
                try await self.service.sendText(text, toGroup: self.groupID, account: self.account)
                self.sentAgain.insert(message.id)
            }
        } else {
            await sending(text) { id in
                // The row holds the only copy of the text, so the stored draft holds it meanwhile.
                try await self.loadDraft()
                try await self.service.saveDraft(self.written.stored, inGroup: self.groupID, account: self.account)
                do {
                    guard try await self.discard(message) else { return }
                } catch KannuError.notReady {
                    throw KannuError.notReady
                } catch {
                    // MarmotKit can answer too late and discard it all the same.
                    self.written.failed(id)
                    throw error
                }
                try await self.deliver(text, id)
            }
        }
        // MarmotKit gives a text sent twice in one second the same id, so the new row may have it.
        written.sendingAgain.remove(message.id)
    }

    /// Takes a message out of the chat, on this device alone. No relay is known to have taken it.
    public func delete(_ message: ChatMessage) async {
        guard message.delivery == .failed, !written.sendingAgain.contains(message.id) else { return }
        do {
            _ = try await discard(message)
        } catch {
            self.error = SessionModel.kannuError(error)
        }
    }

    private func discard(_ message: ChatMessage) async throws -> Bool {
        try await service.discardFailedSend(messageID: message.id, inGroup: groupID, account: account)
    }

    /// Sends a text no row holds.
    private func deliver(_ text: String, _ id: UUID) async throws {
        do {
            try await service.sendText(text, toGroup: groupID, account: account)
        } catch {
            written.failed(id)
            throw error
        }
    }

    /// Runs a send to its end, also when the chat is left meanwhile. The stored draft holds the text until then.
    private func sending(_ text: String?, _ body: @escaping @MainActor (UUID) async throws -> Void) async {
        let id = UUID()
        if let text { written.underWay.append((id, text, false)) }
        let send = Task {
            do {
                try await body(id)
            } catch {
                self.error = SessionModel.kannuError(error)
            }
            written.ended(id)
            await saveDraft()
            written.sends[id] = nil
        }
        written.sends[id] = send
        await send.value
    }

    // MARK: The draft

    private func loadDraft() async throws {
        guard !written.isLoaded else { return }
        let stored = try await service.draft(inGroup: groupID, account: account)
        guard !written.isLoaded else { return }
        written.isLoaded = true
        if !stored.isEmpty { written.putBack(stored) }
    }

    /// Call at each change of the draft, in a task the next change cancels.
    public func draftChanged() async {
        guard (try? await Task.sleep(for: draftPause)) != nil else { return }
        await saveDraft()
    }

    /// Stores what is written so far.
    public func saveDraft() async {
        guard written.isLoaded else { return }
        try? await service.saveDraft(written.stored, inGroup: groupID, account: account)
    }

    // MARK: Reading

    /// Call with the messages on the screen at each change of them or of the chat, and only while
    /// the person can see them. The read marker moves only at the end of the chat, so reading old
    /// history marks nothing.
    public func looked(at shown: Set<ChatMessage.ID>, isAtEnd: Bool) async {
        seen.formUnion(shown)
        guard isAtEnd, let conversation else { return }
        let counted = conversation.counted
        let drawn = Set(conversation.messages.map(\.id))
        var end = (counted.lastIndex(where: seen.contains) ?? -1) + 1
        // A row no view draws is read once the ones before it are.
        while end < counted.count, !drawn.contains(counted[end]) { end += 1 }
        // The marker only moves forward. MarmotKit takes none on some of these rows, such as a new
        // member of a group of two with no name, so the ones before them are marked too.
        for id in counted[..<end] where seen.contains(id) || !drawn.contains(id) {
            guard marked.insert(id).inserted else { continue }
            try? await service.markRead(messageID: id, inGroup: groupID, account: account)
        }
    }
}
