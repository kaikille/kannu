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
    /// By group, the open guest room it shows: the one this device is in or enters, whatever its
    /// age, or else its newest. A room this device makes has none until the group was told.
    public var open: [String: OpenRoom] {
        var open = newest
        if let joinedGroupID { open[joinedGroupID] = joined }
        if let working { open[working.groupID] = working.opened }
        return open
    }
    /// Only a hint, as who is in a voice room is: a room nobody closed stays listed until it is
    /// 12 hours old.
    private var newest: [String: OpenRoom] = [:]
    /// The group whose guest room this device is in.
    public private(set) var joinedGroupID: String?
    private var joined: OpenRoom?
    public var isWorking: Bool { working != nil }
    /// Whether leaving the guest room this device is in ends it for everyone in it.
    public var leavingEndsRoom: Bool { joinedGroupID != nil && room.leavingEndsRoom }
    public var error: KannuError?

    /// Why the guest room this device was in, or was entering, is gone without its doing.
    public enum Notice: Sendable, Equatable {
        /// Another host ended it, or told the group that it is closed.
        case ended
        /// A host put this device out.
        case removed
        /// The account is out of the group.
        case noLongerMember
    }

    /// Set until it is read.
    public var roomGone: Notice?

    private struct Attempt: Equatable {
        let id = UUID()
        let groupID: String
        /// Nil for a room being made, whose code no other device knows yet.
        var opened: OpenRoom?
    }

    /// The making or joining under way. Leaving ends it: one that finds another here, or none,
    /// stops.
    private var working: Attempt?

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private weak var voice: VoiceRoomModel?
    @ObservationIgnored private let lifetime: TimeInterval
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let wait: @Sendable (Duration) async throws -> Void
    @ObservationIgnored private var announced: [String: [OpenRoom]] = [:]
    @ObservationIgnored private var closed: [String: Set<GuestRoomCode>] = [:]
    @ObservationIgnored private var members: [String: Set<String>] = [:]

    public init(
        account: Account, service: any ChatService, voice: VoiceRoomModel? = nil,
        room: GuestRoomModel = GuestRoomModel(), lifetime: TimeInterval = 12 * 3600,
        now: @escaping @Sendable () -> Date = { Date() },
        wait: @escaping @Sendable (Duration) async throws -> Void = { try await Task.sleep(for: $0) }
    ) {
        self.account = account
        self.service = service
        self.voice = voice
        self.room = room
        self.lifetime = lifetime
        self.now = now
        self.wait = wait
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
        await work(Attempt(groupID: groupID)) { attempt in
            let made = await GuestRoom.make()
            guard let key = made.key, await self.enter(made, as: attempt) else { return }
            let opened = OpenRoom(code: made.code, secret: key.secretHex, openedAt: self.now())
            do {
                try await self.tell(.open(code: opened.code, secret: opened.secret), group: groupID)
                self.announce(opened, inGroup: groupID)
                if self.working == attempt { self.joined = opened }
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
        await work(Attempt(groupID: groupID, opened: opened)) { attempt in
            guard let room = await GuestRoom.open(opened.code, secretHex: opened.secret) else { return }
            _ = await self.enter(room, as: attempt)
        }
    }

    /// Leaves the room, or ends the joining under way. When `leavingEndsRoom`, that ends it, and
    /// the group is told. The microphone is off when it returns.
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
        // Read in the same turn as the room reads it. The group hears of it at once, however long
        // the relays of the room take over its last event.
        let ends = room.leavingEndsRoom
        if ends { note(closed: code, inGroup: groupID) }
        async let telling: Void = ends ? tellClosed(code, inGroup: groupID) : ()
        await room.leave()
        await telling
    }

    /// Ends the room for everyone in it and tells the group.
    public func end() async {
        guard let groupID = joinedGroupID, let code = room.room?.code else { return }
        working = nil
        joinedGroupID = nil
        note(closed: code, inGroup: groupID)
        async let telling: Void = tellClosed(code, inGroup: groupID)
        await room.end()
        await telling
    }

    private func work(_ attempt: Attempt, _ body: @escaping @MainActor (_ attempt: Attempt) async -> Void) async {
        guard !isWorking else { return }
        working = attempt
        defer { if working == attempt { working = nil } }
        // Before the room's keys are derived, so that the leave is the one the person was asked about.
        await leaveRoom()
        await body(attempt)
    }

    private func enter(_ entered: GuestRoom, as attempt: Attempt) async -> Bool {
        guard working == attempt else { return false }
        await voice?.giveWay()
        guard working == attempt else { return false }
        await room.join(entered, as: .host, name: account.displayName, isMaker: attempt.opened == nil)
        guard working == attempt else { return false }
        guard room.room?.id == entered.id else {
            error = room.error
            room.error = nil
            return false
        }
        joinedGroupID = attempt.groupID
        joined = attempt.opened
        return true
    }

    private func note(closed code: GuestRoomCode, inGroup groupID: String) {
        closed[groupID, default: []].insert(code)
        publish()
    }

    private func tellClosed(_ code: GuestRoomCode, inGroup groupID: String) async {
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

    /// The room this device was in, or was entering, ended without its doing.
    private func left(_ room: GuestRoom, _ ending: GuestRoomModel.Ending) {
        let groupID = joinedGroupID ?? working?.groupID
        if groupID != nil { roomGone = ending == .removed ? .removed : .ended }
        joinedGroupID = nil
        working = nil
        if ending == .ended, let groupID { note(closed: room.code, inGroup: groupID) }
    }

    // MARK: Events from the group

    private func handle(_ event: GroupEvent) async {
        guard event.accountID == account.id else { return }
        let groupID = event.groupID
        let message: GroupMessage
        switch event.payload {
        case .message(let sent): message = sent
        case .joined, .stateChanged:
            members[groupID] = nil
            return
        case .ended:
            await forget(groupID)
            return
        }
        guard let notice = GuestRoomNotice.parse(kind: message.kind, content: message.content),
            await isMember(message.senderID, of: groupID)
        else { return }
        switch notice {
        case .open(let code, let secret):
            // The time is its sender's to write.
            announce(OpenRoom(code: code, secret: secret, openedAt: min(message.sentAt, now())), inGroup: groupID)
        case .closed(let code):
            note(closed: code, inGroup: groupID)
            // No device of the group answers under a closed room's code.
            if joinedGroupID == groupID, room.room?.code == code {
                roomGone = .ended
                joinedGroupID = nil
                await room.leave()
            } else if working?.groupID == groupID, working?.opened?.code == code {
                roomGone = .ended
                working = nil
                await room.leave()
            }
        }
    }

    /// The account is out of the group, so this device is no host any more. It leaves the group's
    /// guest room and ends it for nobody: the room is the group's, and the group is not told.
    private func forget(_ groupID: String) async {
        members[groupID] = nil
        announced[groupID] = nil
        let isHere = joinedGroupID == groupID || working?.groupID == groupID
        // Its own word of the room it is in may still come back from the group.
        if isHere, let code = room.room?.code { closed[groupID, default: []].insert(code) }
        publish()
        guard isHere else { return }
        roomGone = .noLongerMember
        joinedGroupID = nil
        working = nil
        await room.leave(mayEnd: false)
    }

    private func announce(_ opened: OpenRoom, inGroup groupID: String) {
        guard announced[groupID]?.contains(where: { $0.code == opened.code }) != true else { return }
        announced[groupID, default: []].append(opened)
        publish()
        Task { [weak self, lifetime, now, wait] in
            // Again when the clock was set back meanwhile.
            while case let remaining = lifetime - now().timeIntervalSince(opened.openedAt), remaining > 0 {
                guard (try? await wait(.seconds(remaining))) != nil else { return }
            }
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
        var newest: [String: OpenRoom] = [:]
        for (groupID, rooms) in announced {
            newest[groupID] = rooms.filter {
                closed[groupID]?.contains($0.code) != true && now().timeIntervalSince($0.openedAt) < lifetime
            }.max { $0.openedAt < $1.openedAt }
        }
        self.newest = newest
    }
}
