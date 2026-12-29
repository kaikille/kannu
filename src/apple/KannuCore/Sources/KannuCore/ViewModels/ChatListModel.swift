import Foundation
import Observation

@MainActor
@Observable
public final class ChatListModel {
    public let account: Account
    public private(set) var chats: [Chat] = []
    public private(set) var invitations: [Chat] = []
    public private(set) var isLoaded = false
    /// The invitation being accepted or declined.
    public private(set) var answering: String?
    public var error: KannuError?

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private let retryInterval: Duration
    @ObservationIgnored private let willAccept: (_ groupID: String) async -> Void

    /// `willAccept` is seen to its end before MarmotKit learns that the person accepted.
    public init(
        account: Account, service: any ChatService, retryInterval: Duration = .seconds(1),
        willAccept: @escaping (_ groupID: String) async -> Void = { _ in }
    ) {
        self.account = account
        self.service = service
        self.retryInterval = retryInterval
        self.willAccept = willAccept
    }

    /// Follows the account's chat list until the view goes away.
    public func observe() async {
        await Feed.follow(pause: retryInterval) {
            try await self.service.chats(of: self.account)
        } failed: {
            self.error = $0
        } update: { rows in
            self.invitations = rows.filter(\.isInvitation)
            self.chats = rows.filter { !$0.isInvitation }
            self.isLoaded = true
        }
    }

    public func accept(_ invitation: Chat) async {
        await answer(invitation) {
            await self.willAccept(invitation.id)
            try await self.service.acceptInvitation(toGroup: invitation.id, account: self.account)
        }
    }

    public func decline(_ invitation: Chat) async {
        await answer(invitation) { try await self.service.declineInvitation(toGroup: invitation.id, account: self.account) }
    }

    private func answer(_ invitation: Chat, _ body: () async throws -> Void) async {
        guard answering == nil else { return }
        answering = invitation.id
        defer { answering = nil }
        do {
            try await body()
        } catch {
            self.error = SessionModel.kannuError(error)
        }
    }
}
