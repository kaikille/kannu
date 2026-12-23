import Foundation
import Observation

/// What is written in one chat, what of it is on its way out, and what went wrong there. Every view
/// of the chat has the same one, since a chat can be left and opened again before a send has ended.
@MainActor
@Observable
public final class ChatDraft {
    var text = ""
    /// What the person has still to be told, oldest first. An alert that is open takes no newer error.
    private(set) var errors: [KannuError] = []
    /// The messages being sent again.
    var sendingAgain: Set<ChatMessage.ID> = []
    @ObservationIgnored var isLoaded = false
    /// The texts being sent, oldest first, unless the chat shows them in a row that stays. One that
    /// did not go out waits here for the ones after it, so they come back in the order they were written.
    @ObservationIgnored var underWay: [(id: UUID, text: String, hasFailed: Bool)] = []
    @ObservationIgnored var sends: [UUID: Task<Void, Never>] = [:]

    /// What the store is to hold. A text on its way out may come back, so it is in there too.
    var stored: String { underWay.reversed().reduce(text) { Self.joined($1.text, $0) } }

    /// Call when no row holds the text of a send any longer and it did not go out.
    func failed(_ id: UUID) {
        if let index = underWay.firstIndex(where: { $0.id == id }) { underWay[index].hasFailed = true }
    }

    func ended(_ id: UUID) {
        underWay.removeAll { $0.id == id && !$0.hasFailed }
        while let last = underWay.last, last.hasFailed {
            underWay.removeLast()
            putBack(last.text)
        }
    }

    func tell(_ error: KannuError) {
        if !errors.contains(error) { errors.append(error) }
    }

    func closeError() {
        if !errors.isEmpty { errors.removeFirst() }
    }

    /// Puts a text into the message field, before what was written there meanwhile.
    func putBack(_ text: String) {
        self.text = Self.joined(text, self.text)
    }

    private static func joined(_ text: String, _ rest: String) -> String {
        rest.isEmpty ? text : text + "\n" + rest
    }
}

/// The drafts of every chat opened since the app started.
@MainActor
public final class ChatDrafts {
    private var drafts: [[String]: ChatDraft] = [:]

    public nonisolated init() {}

    func draft(inGroup groupID: String, account: Account) -> ChatDraft {
        let key = [account.id, groupID]
        if let draft = drafts[key] { return draft }
        let draft = ChatDraft()
        drafts[key] = draft
        return draft
    }
}
