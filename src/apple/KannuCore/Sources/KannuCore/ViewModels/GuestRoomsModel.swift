import Foundation
import Observation

/// The guest rooms of one account's groups on this device: which group has one open, making
/// one, joining it as a host and ending it. The room itself, with its rules, is `room`.
/// src/docs/design.md has the two events a group is told with.
@MainActor
@Observable
public final class GuestRoomsModel {
    public struct OpenRoom: Sendable, Equatable {
        public let code: GuestRoomCode
        let secret: String
        public let openedAt: Date

        /// What is handed to guests.
        public var link: String { GuestRoom.link(to: code) }
    }

    public let account: Account
    public let room: GuestRoomModel
    /// By group, its newest open guest room. Only a hint, as who is in a voice room is: a
    /// room nobody closed stays listed until it is 12 hours old.
    public private(set) var open: [String: OpenRoom] = [:]
    /// The group whose guest room this device is in.
    public private(set) var joinedGroupID: String?
    public var isWorking: Bool { working != nil }
    /// Whether leaving the guest room this device is in ends it for everyone in it.
    public var leavingEndsRoom: Bool { joinedGroupID != nil && room.leavingEndsRoom }
    public var error: KannuError?

    /// The making or joining under way. Leaving ends it: one that finds another here, or none,
    /// stops.
    private var working: UUID?

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private weak var voice: VoiceRoomModel?
    @ObservationIgnored private let lifetime: TimeInterval
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private var announced: [String: [OpenRoom]] = [:]
    @ObservationIgnored private var closed: [String: Set<GuestRoomCode>] = [:]
    @ObservationIgnored private var members: [String: Set<String>] = [:]

    public init(
        account: Account, service: any ChatService, voice: VoiceRoomModel? = nil,
        room: GuestRoomModel = GuestRoomModel(), lifetime: TimeInterval = 12 * 3600,
        now: @escaping @Sendable () -> Date = { Date() }
    ) {
        self.account = account
        self.service = service
        self.voice = voice
        self.room = room
        self.lifetime = lifetime
        self.now = now
        // A device is in one room at a time, a group's or a guest room.
        voice?.beforeJoining = { [weak self] in await self?.leave() }
        room.onEnding = { [weak self] room, ending in self?.left(room, ending) }
    }

    /// Follows the groups' events and the room until the view goes away, then leaves the room.
    public func observe() async {
        await withTaskGroup(of: Void.self) { group in
            group.addTask {
                for await event in await self.service.groupEvents() { await self.handle(event) }
            }
            group.addTask { await self.room.observe() }
        }
        // In a task of its own: MarmotKit sends nothing from a cancelled one.
        await Task { await leave() }.value
    }

    /// Makes a guest room for the group, enters it as a host and tells the group.
    public func make(inGroup groupID: String) async {
        await work { attempt in
            let made = await GuestRoom.make()
            guard let key = made.key, await self.enter(made, ofGroup: groupID, as: attempt) else { return }
            let opened = OpenRoom(code: made.code, secret: key.secretHex, openedAt: self.now())
            do {
                try await self.tell(.open(code: opened.code, secret: opened.secret), group: groupID)
                self.announce(opened, inGroup: groupID)
            } catch {
                guard self.working == attempt else { return }
                self.joinedGroupID = nil
                self.error = SessionModel.kannuError(error)
                await self.room.leave()
            }
        }
    }

    /// Enters the group's open guest room as a host.
    public func join(groupID: String) async {
        guard joinedGroupID != groupID, let opened = open[groupID] else { return }
        await work { attempt in
            guard let room = await GuestRoom.open(opened.code, secretHex: opened.secret) else { return }
            _ = await self.enter(room, ofGroup: groupID, as: attempt)
        }
    }

    /// Leaves the room, or ends the joining under way. When no other host is left in the room,
    /// that ends it, and the group is told. The microphone is off when it returns.
    public func leave() async {
        working = nil
        await leaveRoom()
    }

    private func leaveRoom() async {
        guard let groupID = joinedGroupID, let code = room.room?.code else {
            await room.leave()
            return
        }
        joinedGroupID = nil
        if await room.leave() { await close(code, inGroup: groupID) }
    }

    /// Ends the room for everyone in it and tells the group.
    public func end() async {
        guard let groupID = joinedGroupID, let code = room.room?.code else { return }
        working = nil
        joinedGroupID = nil
        await room.end()
        await close(code, inGroup: groupID)
    }

    private func work(_ body: @escaping @MainActor (_ attempt: UUID) async -> Void) async {
        guard !isWorking else { return }
        let attempt = UUID()
        working = attempt
        defer { if working == attempt { working = nil } }
        // Before the room's keys are derived, so that the leave is the one the person was asked about.
        await leaveRoom()
        await body(attempt)
    }

    private func enter(_ entered: GuestRoom, ofGroup groupID: String, as attempt: UUID) async -> Bool {
        guard working == attempt else { return false }
        await voice?.leave()
        guard working == attempt else { return false }
        await room.join(entered, as: .host, name: account.displayName)
        guard working == attempt else { return false }
        guard room.room?.id == entered.id else {
            error = room.error
            room.error = nil
            return false
        }
        joinedGroupID = groupID
        return true
    }

    private func close(_ code: GuestRoomCode, inGroup groupID: String) async {
        closed[groupID, default: []].insert(code)
        publish()
        do {
            try await tell(.closed(code: code), group: groupID)
        } catch {
            self.error = SessionModel.kannuError(error)
        }
    }

    private func tell(_ notice: GuestRoomNotice, group groupID: String) async throws {
        try await service.sendGroupEvent(
            kind: notice.kind, content: notice.content, tags: [], toGroup: groupID, account: account)
    }

    /// The room this device was in ended without its doing.
    private func left(_ room: GuestRoom, _ ending: GuestRoomModel.Ending) {
        guard let groupID = joinedGroupID else { return }
        joinedGroupID = nil
        if ending == .ended {
            closed[groupID, default: []].insert(room.code)
            publish()
        }
    }

    // MARK: Events from the group

    private func handle(_ event: GroupEvent) async {
        guard event.accountID == account.id else { return }
        let groupID = event.groupID
        guard case .message(let message) = event.payload else {
            members[groupID] = nil
            return
        }
        guard let notice = GuestRoomNotice.parse(kind: message.kind, content: message.content),
            await isMember(message.senderID, of: groupID)
        else { return }
        switch notice {
        case .open(let code, let secret):
            announce(OpenRoom(code: code, secret: secret, openedAt: message.sentAt), inGroup: groupID)
        case .closed(let code):
            closed[groupID, default: []].insert(code)
            publish()
            // No device of the group answers under a closed room's code.
            if joinedGroupID == groupID, room.room?.code == code {
                joinedGroupID = nil
                await room.leave()
            }
        }
    }

    private func announce(_ opened: OpenRoom, inGroup groupID: String) {
        guard announced[groupID]?.contains(where: { $0.code == opened.code }) != true else { return }
        announced[groupID, default: []].append(opened)
        publish()
        let remaining = lifetime - now().timeIntervalSince(opened.openedAt)
        guard remaining > 0 else { return }
        Task { [weak self] in
            // The time is the event's own, and a sleep of more seconds than an Int64 holds crashes.
            try? await Task.sleep(for: .seconds(min(remaining, Double(Int32.max))))
            self?.publish()
        }
    }

    private func isMember(_ accountID: String, of groupID: String) async -> Bool {
        if members[groupID]?.contains(accountID) == true { return true }
        guard let list = try? await service.members(ofGroup: groupID, account: account) else { return false }
        members[groupID] = Set(list.map(\.id))
        return members[groupID]?.contains(accountID) == true
    }

    private func publish() {
        var open: [String: OpenRoom] = [:]
        for (groupID, rooms) in announced {
            open[groupID] = rooms.filter {
                closed[groupID]?.contains($0.code) != true && now().timeIntervalSince($0.openedAt) < lifetime
            }.max { $0.openedAt < $1.openedAt }
        }
        self.open = open
    }
}
