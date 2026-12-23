import Foundation
import Testing

@testable import KannuCore

/// The group's side of a guest room: the two events that tell the group of it, against a fake
/// group, a relay in memory and fake engines.
@MainActor
@Suite(.serialized) struct GuestRoomsTests {
    static let group = "group"

    @Test func aMemberMakesARoomAndAnotherJoinsItAsAHost() async throws {
        let hub = FakeGroupHub()
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay, hub: hub)
        let bob = try await Member("bob", relay: relay, hub: hub)

        await alice.model.make(inGroup: Self.group)
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.room.role == .host)
        let room = try #require(alice.model.room.room)
        let told = try #require(await alice.service.sentEvents.first)
        #expect(told.kind == 4820)
        #expect(told.groupID == Self.group)
        guard case .open(let code, let secret)? = GuestRoomNotice.parse(kind: told.kind, content: told.content)
        else { throw Unexpected() }
        #expect(code == room.code)
        #expect(GuestKey(secretHex: secret)?.publicKey == room.key?.publicKey)
        #expect(alice.model.open[Self.group]?.code == room.code)
        #expect(alice.model.open[Self.group]?.link == "kaikille.github.io/kannu/#\(room.code.shown)")
        // The room took the member's join under the account's name.
        let join = try #require(await relay.events.first)
        #expect(GuestSignal.open(join, in: room)?.signal == .join(name: "alice"))

        // Every member's app sees the room open, and can join it as a host.
        #expect(await eventually { bob.model.open[Self.group]?.code == room.code })
        #expect(bob.model.joinedGroupID == nil)
        await bob.model.join(groupID: Self.group)
        #expect(bob.model.joinedGroupID == Self.group)
        #expect(bob.model.room.room == room)
        #expect(bob.model.room.role == .host)
        #expect(await eventually { await alice.engine.offered.count == 1 })
        #expect(await eventually { await bob.engine.answered.count == 1 })
        #expect(await eventually { alice.model.room.participants.map(\.isHost) == [true] })
        #expect(alice.model.room.participants.map(\.name) == ["bob"])

        // Any host ends it: the room is told, and the group.
        await bob.model.end()
        #expect(bob.model.joinedGroupID == nil)
        #expect(bob.model.open[Self.group] == nil)
        let closed = try #require(await bob.service.sentEvents.last)
        #expect(GuestRoomNotice.parse(kind: closed.kind, content: closed.content) == .closed(code: room.code))
        #expect(await eventually { alice.model.room.room == nil })
        #expect(await eventually { alice.model.joinedGroupID == nil })
        #expect(await eventually { alice.model.open[Self.group] == nil })
        #expect(await eventually { await alice.engine.stopCount == 1 })
        // Nobody joins a room that was closed.
        await alice.model.join(groupID: Self.group)
        #expect(alice.model.joinedGroupID == nil)
    }

    @Test func theLastHostToLeaveClosesTheRoom() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        await alice.model.leave()
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(alice.model.open[Self.group] == nil)
        #expect(await alice.service.sentEvents.map(\.kind) == [4820, 4821])
        let last = try #require(await relay.events.last)
        #expect(GuestSignal.open(last, in: room)?.signal == .end)
    }

    @Test func aRoomIsOpenOnlyByTheSpecsRules() async throws {
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        let alice = try await Member("alice", relay: FakeGuestRelay(), now: now)
        let first = Announced()
        let second = Announced()

        // Not from someone outside the group, and not 12 hours old.
        await alice.receive(Announced().open, from: "mallory", sentAt: now)
        await alice.receive(Announced().open, from: "bob", sentAt: now.addingTimeInterval(-12 * 3600))
        await alice.settle()
        #expect(alice.model.open.isEmpty)

        await alice.receive(first.open, from: "bob", sentAt: now.addingTimeInterval(-12 * 3600 + 60))
        #expect(await eventually { alice.model.open[Self.group]?.code == first.code })
        #expect(alice.model.open[Self.group]?.link == "kaikille.github.io/kannu/#\(first.code.shown)")

        // A group shows its newest open room, whichever arrived last.
        await alice.receive(second.open, from: "carol", sentAt: now.addingTimeInterval(-60))
        #expect(await eventually { alice.model.open[Self.group]?.code == second.code })
        await alice.receive(Announced().open, from: "bob", sentAt: now.addingTimeInterval(-3600))
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == second.code)

        // Only a member closes a room, and then the one before it shows again.
        await alice.receive(.closed(code: second.code), from: "mallory", sentAt: now)
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == second.code)
        await alice.receive(.closed(code: second.code), from: "bob", sentAt: now)
        #expect(await eventually { alice.model.open[Self.group]?.code != second.code })

        // Relays keep no order: a room whose closing came first never shows.
        let late = Announced()
        await alice.receive(.closed(code: late.code), from: "bob", sentAt: now)
        await alice.receive(late.open, from: "bob", sentAt: now)
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code != late.code)
        // Another group's rooms are its own.
        #expect(alice.model.open["another group"] == nil)
        #expect(await alice.service.sentEvents.isEmpty)
    }

    @Test func aRoomStopsShowingWhenItIsTwelveHoursOld() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay(), lifetime: 1)
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group]?.code == room.code })
        #expect(await eventually { alice.model.open[Self.group] == nil })
    }

    /// MarmotKit gives an event's time as a UInt64 of seconds.
    @Test func aRoomAnnouncedWithAnyTimeIsReadWithoutACrash() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: Date(timeIntervalSince1970: Double(UInt64.max)))
        #expect(await eventually { alice.model.open[Self.group]?.code == room.code })
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == room.code)
    }

    @Test func aDeviceIsInOneRoomAtATime() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        await alice.voice.join(groupID: Self.group)
        #expect(alice.voice.joinedGroupID == Self.group)

        // Making a guest room leaves the group's room.
        await alice.model.make(inGroup: Self.group)
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.voice.joinedGroupID == nil)
        #expect(await alice.voiceEngine.stopCount == 1)

        // And joining the group's room leaves the guest room, which ends it here.
        await alice.voice.join(groupID: Self.group)
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(await alice.engine.stopCount == 1)
        #expect(await alice.service.sentEvents.map(\.kind).contains(4821))
    }

    @Test func aClosedRoomIsLeftAlsoWhenItsEndNeverArrived() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.room.room == nil })
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.open[Self.group] == nil)
        // The group was told already.
        #expect(await alice.service.sentEvents.map(\.kind) == [4820])
    }

    @Test func aRoomThatCannotBeToldOfIsNotMade() async throws {
        // No relay takes the room's join: the group hears nothing.
        let relay = FakeGuestRelay()
        await relay.set(refuses: true)
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.error == .guestRelaysUnreachable)
        #expect(alice.model.open.isEmpty)
        #expect(await alice.service.sentEvents.isEmpty)

        // The group cannot be told: the room is left again.
        let bob = try await Member("bob", relay: FakeGuestRelay())
        await bob.service.set(failure: .other("offline"))
        await bob.model.make(inGroup: Self.group)
        #expect(bob.model.joinedGroupID == nil)
        #expect(bob.model.room.room == nil)
        #expect(bob.model.error == .other("offline"))
        #expect(bob.model.open.isEmpty)
    }
}

private struct Unexpected: Error {}

/// A room as a member's 4820 names it.
private struct Announced {
    let key = GuestKey()
    var code: GuestRoomCode { GuestRoom.code(of: key) }
    var open: GuestRoomNotice { .open(code: code, secret: key.secretHex) }
}

/// One member's device: the guest rooms' model, the voice room's, and their fakes.
@MainActor
private struct Member {
    let service = FakeChatService()
    let engine = FakeCallEngine(canShareScreen: false)
    let voiceEngine = FakeCallEngine()
    let voice: VoiceRoomModel
    let model: GuestRoomsModel
    let name: String
    private let observing: [Task<Void, Never>]

    init(
        _ name: String, relay: FakeGuestRelay, hub: FakeGroupHub? = nil, lifetime: TimeInterval = 12 * 3600,
        now: Date? = nil
    ) async throws {
        self.name = name
        await service.set(members: ["alice", "bob", "carol"], ofGroup: GuestRoomsTests.group)
        if let hub {
            await service.set(hub: hub)
            await hub.add(service, for: name)
        }
        voice = VoiceRoomModel(account: .test(name), service: service, engine: voiceEngine)
        let room = GuestRoomModel(engine: engine, makeTransport: { FakeGuestRoomTransport(relay: relay) })
        model = GuestRoomsModel(
            account: .test(name), service: service, voice: voice, room: room, lifetime: lifetime,
            now: { now ?? Date() })
        let (voice, model) = (self.voice, self.model)
        observing = [Task { await voice.observe() }, Task { await model.observe() }]
        let (service, engine, voiceEngine) = (self.service, self.engine, self.voiceEngine)
        guard await eventually({
            let events = await service.openEventFeeds
            let links = await engine.openFeeds
            let voiceLinks = await voiceEngine.openFeeds
            return events == 2 && links == 1 && voiceLinks == 1
        }) else { throw Unexpected() }
    }

    /// Delivers a notice as this account's MarmotKit would.
    func receive(_ notice: GuestRoomNotice, from sender: String, sentAt: Date) async {
        let message = GroupMessage(
            id: UUID().uuidString, senderID: sender, kind: notice.kind, content: notice.content, tags: [],
            sentAt: sentAt)
        await service.push(
            event: GroupEvent(accountID: name, groupID: GuestRoomsTests.group, payload: .message(message)))
    }

    func settle() async {
        try? await Task.sleep(for: .milliseconds(40))
    }
}
