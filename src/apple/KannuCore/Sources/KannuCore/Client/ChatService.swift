import Foundation

/// Everything the view models ask of the chat backend. `KannuClient` is the one that talks to
/// MarmotKit; tests use a fake.
public protocol ChatService: Sendable {
    /// What is written in each chat, for as long as the app runs.
    nonisolated var drafts: ChatDrafts { get }

    func start() async throws
    func close() async throws
    /// Tells MarmotKit the network is usable again, so sends waiting on a retry go out now.
    func connectivityRestored() async
    /// Whether any relay is connected now.
    func isConnected() async -> Bool
    /// The groups among these whose relays answered in this call, with everything they had to say
    /// taken in, so that the rosters are as the relays have them. Takes 3 to 11 seconds, and some
    /// 12 more for each message that the account is sending to a silent relay. Throws when
    /// MarmotKit cannot tell.
    func catchUp(_ groupIDs: [String], account: Account) async throws -> Set<String>

    func accounts() async throws -> [Account]
    func createAccount() async throws -> Account
    func setupState(of account: Account) async throws -> AccountSetupState

    func beginSignIn(secretKey: String) async throws -> SignInProgress
    /// The unfinished sign-in of an account, or nil when it has none.
    func pendingSignIn(accountID: String) async throws -> SignInProgress?
    func signInUpdates(accountID: String) async throws -> AsyncStream<SignInProgress>
    /// Runs the checks until they finish or need the user.
    func continueSignIn(accountID: String) async throws -> SignInProgress
    func performSignIn(_ command: SignInCommand, on progress: SignInProgress) async throws -> SignInProgress
    func cancelSignIn(accountID: String) async throws

    /// Reads an npub, a hex key, an nprofile or a `nostr:` link.
    func resolveMember(_ reference: String) async throws -> Member
    func createGroup(named name: String, members: [Member], account: Account) async throws -> GroupCreation
    func invite(_ members: [Member], toGroup groupID: String, account: Account) async throws -> [MemberOutcome]
    func acceptInvitation(toGroup groupID: String, account: Account) async throws
    func declineInvitation(toGroup groupID: String, account: Account) async throws
    /// The accounts in the group now, each once however many devices it has there.
    func members(ofGroup groupID: String, account: Account) async throws -> [GroupMember]
    /// Who is in the group, as this device has it. `catchUp` says whether that is still so.
    func roster(ofGroup groupID: String, account: Account) async throws -> GroupRoster

    func chats(of account: Account) async throws -> AsyncThrowingStream<[Chat], Error>
    /// When the stream ends by itself, the next one of the same chat still has the older messages read for it.
    func conversation(inGroup groupID: String, account: Account) async throws -> AsyncThrowingStream<Conversation, Error>
    /// Call when the chat is no longer read, so nothing is kept for a next stream.
    func leaveConversation(inGroup groupID: String, account: Account) async
    /// Reads one page of rows from before those of the open chat, whose stream then carries them
    /// too. Answers how many of them are messages, which can be none, or nil when no row is older.
    func loadOlder(inGroup groupID: String, account: Account) async throws -> Int?
    func sendText(_ text: String, toGroup groupID: String, account: Account) async throws
    /// Takes a message that failed out of the chat, on this device alone. False when the message
    /// did not fail after all or is gone, and `KannuError.notReady` while it might still go out.
    func discardFailedSend(messageID: String, inGroup groupID: String, account: Account) async throws -> Bool
    /// What was written in the chat and not sent, or an empty text.
    func draft(inGroup groupID: String, account: Account) async throws -> String
    /// A text of spaces alone clears the draft.
    func saveDraft(_ text: String, inGroup groupID: String, account: Account) async throws
    func markRead(messageID: String, inGroup groupID: String, account: Account) async throws

    /// Sends an app-defined event to the group, encrypted like any message. The voice room's
    /// events and a location share's go through here. False when MarmotKit holds it back, to send
    /// it later or to drop it.
    @discardableResult
    func sendGroupEvent(
        kind: UInt64, content: String, tags: [[String]], toGroup groupID: String, account: Account
    ) async throws -> Bool
    /// Every group event of every account on this device, from the moment of the call.
    func groupEvents() async -> AsyncStream<GroupEvent>
    /// The group's events of these kinds that this device has stored, the newest last. One the
    /// group went on without is not among them. One of this device's own that was dropped stays, as
    /// not published.
    func storedGroupEvents(
        inGroup groupID: String, kinds: [UInt64], account: Account
    ) async throws -> [StoredGroupEvent]
}

public enum KannuError: Error, Sendable, Equatable {
    /// Another process holds the storage root.
    case storageBusy
    case invalidMemberReference
    case invalidSecretKey
    case accountAlreadyOnDevice
    case notReady
    /// The person or the system refused Kannu the microphone.
    case microphoneDenied
    /// The person or the system refused Kannu the screen.
    case screenRecordingDenied
    /// No relay took a guest room's event.
    case guestRelaysUnreachable
    /// No relay of a group answered, so a location share could not start there.
    case groupRelaysUnreachable
    /// MarmotKit's own description, for errors the app has no wording for.
    case other(String)
}
