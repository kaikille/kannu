import Foundation
import Testing

@testable import KannuCore

/// The group's side of a guest room: the two events that tell the group of it, against a fake
/// group, a relay in memory and fake engines.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct GuestRoomsTests {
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
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        let alice = try await Member("alice", relay: FakeGuestRelay(), now: now)
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: now)
        #expect(await eventually { alice.model.open[Self.group]?.code == room.code })
        // An hour more when somebody sets the clock back by one meanwhile.
        alice.clock.set(by: -3600)
        await alice.clock.advance(by: 12 * 3600, inWaitOf: .seconds(12 * 3600))
        #expect(await eventually { alice.clock.waits(for: .seconds(3600)) })
        #expect(alice.model.open[Self.group]?.code == room.code)
        alice.clock.advance(by: 3600)
        #expect(await eventually { alice.model.open[Self.group] == nil })
    }

    /// The time of an event is its sender's to write.
    @Test func aRoomAnnouncedAheadOfTheClockCountsFromItsArrival() async throws {
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        let alice = try await Member("alice", relay: FakeGuestRelay(), now: now)
        let ahead = Announced()
        let later = Announced()
        await alice.receive(ahead.open, from: "bob", sentAt: now.addingTimeInterval(24 * 3600))
        #expect(await eventually { alice.model.open[Self.group]?.code == ahead.code })
        alice.clock.advance(by: 60)
        await alice.receive(later.open, from: "carol", sentAt: now.addingTimeInterval(60))
        #expect(await eventually { alice.model.open[Self.group]?.code == later.code })
        await alice.receive(.closed(code: later.code), from: "carol", sentAt: now)
        #expect(await eventually { alice.model.open[Self.group]?.code == ahead.code })
        alice.clock.advance(by: 12 * 3600 - 60)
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

    @Test func joiningTheVoiceRoomEndsAGuestRoomsJoin() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await relay.set(holds: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        #expect(await alice.engine.isOn)

        let joining = Task { await alice.voice.join(groupID: Self.group) }
        #expect(await eventually { await relay.waiting == 2 })
        #expect(await alice.engine.isOn == false)
        #expect(alice.model.isWorking == false)
        await relay.set(holds: false)
        await making.value
        await joining.value
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(await alice.voiceEngine.isOn)
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(await alice.engine.isOn == false)
        #expect(await alice.microphones.most == 1)
        #expect(alice.model.error == nil)
        // The group hears of no room that nobody entered.
        #expect(await alice.service.sentEvents.map(\.kind) == [CallSignal.joinKind])
    }

    @Test func makingAGuestRoomEndsAVoiceRoomsJoin() async throws {
        // The voice room's join waits for the members, for the microphone, then for the relay.
        for step in 0..<3 {
            let alice = try await Member("alice", relay: FakeGuestRelay())
            await alice.service.set(holdsMembers: step == 0)
            await alice.voiceEngine.set(holdsStarts: step == 1)
            await alice.service.set(holdsEvents: step == 2)
            let joining = Task { await alice.voice.join(groupID: Self.group) }
            #expect(await eventually { alice.voice.isJoining })
            await alice.settle()
            let making = Task { await alice.model.make(inGroup: Self.group) }
            #expect(await alice.reaches { alice.voice.isJoining == false })
            // The guest room waits for the voice room's microphone alone, not for its relay.
            if step == 1 {
                await alice.settle()
                #expect(await alice.engine.isOn == false)
            } else {
                #expect(await eventually { await alice.engine.isOn })
            }
            await alice.service.set(holdsMembers: false)
            await alice.voiceEngine.set(holdsStarts: false)
            await alice.service.set(holdsEvents: false)
            await joining.value
            await making.value
            #expect(alice.model.joinedGroupID == Self.group)
            #expect(await alice.engine.isOn)
            #expect(alice.voice.joinedGroupID == nil)
            #expect(await alice.voiceEngine.isOn == false)
            #expect(await alice.microphones.most == 1)
            #expect(alice.voice.error == nil)
        }
    }

    @Test func aRoomStartsOnlyOnceTheOtherMicrophoneIsOff() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        await alice.voice.join(groupID: Self.group)
        await alice.voiceEngine.set(holdsStops: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { alice.voice.joinedGroupID == nil })
        await alice.settle()
        #expect(await alice.engine.isOn == false)
        await alice.voiceEngine.set(holdsStops: false)
        await making.value
        #expect(alice.model.joinedGroupID == Self.group)

        await alice.engine.set(holdsStops: true)
        let ending = Task { await alice.model.end() }
        #expect(await eventually { alice.model.joinedGroupID == nil })
        let joining = Task { await alice.voice.join(groupID: Self.group) }
        await alice.settle()
        #expect(await alice.voiceEngine.isOn == false)
        await alice.engine.set(holdsStops: false)
        await ending.value
        await joining.value
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(await alice.microphones.most == 1)
    }

    @Test func aJoinThatWasOvertakenLeavesTheNewerRoomAlone() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        // The first join waits for the relay to take the guest room's end, the second does not.
        await relay.set(holds: true)
        let slowVoice = Task { await alice.voice.join(groupID: Self.group) }
        try #require(await eventually { await relay.waiting == 1 })
        await alice.voice.leave()
        await alice.voice.join(groupID: Self.group)
        await relay.set(holds: false)
        await slowVoice.value
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(await alice.voiceEngine.isOn)

        for group in ["other", "third"] {
            await alice.service.set(members: ["alice", "bob"], ofGroup: group)
            await alice.receive(Announced().open, from: "bob", sentAt: Date(), group: group)
            #expect(await eventually { alice.model.open[group] != nil })
        }
        // The same the other way round, with the voice room's leave late.
        await alice.service.set(holdsEvents: true)
        let slowGuest = Task { await alice.model.join(groupID: "other") }
        try #require(await alice.reaches { await alice.service.waitingEvents == [CallSignal.leaveKind] })
        await alice.model.leave()
        await alice.model.join(groupID: "third")
        await alice.service.set(holdsEvents: false)
        await slowGuest.value
        #expect(alice.model.joinedGroupID == "third")
        #expect(alice.model.room.room?.code == alice.model.open["third"]?.code)
        #expect(await alice.engine.isOn)
        #expect(await alice.microphones.most == 1)
    }

    @Test func aGuestRoomStillBeingMadeLeavesTheVoiceRoomAlone() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        let making = Task { await alice.model.make(inGroup: Self.group) }
        #expect(await eventually { alice.model.isWorking })
        await alice.voice.join(groupID: Self.group)
        await making.value
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(await alice.voiceEngine.isOn)
        #expect(await alice.engine.startCount == 0)
    }

    @Test func joiningTheVoiceRoomEndsAMoveBetweenGuestRooms() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        await alice.service.set(members: ["alice", "bob"], ofGroup: "other")
        await alice.receive(Announced().open, from: "bob", sentAt: Date(), group: "other")
        #expect(await eventually { alice.model.open["other"] != nil })
        // The move waits for the relay to take the first room's end.
        await relay.set(holds: true)
        let moving = Task { await alice.model.join(groupID: "other") }
        try #require(await alice.reaches { await relay.waiting == 1 })
        await alice.voice.join(groupID: Self.group)
        await relay.set(holds: false)
        await moving.value
        #expect(alice.voice.joinedGroupID == Self.group)
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(await alice.engine.isOn == false)
        #expect(await alice.microphones.most == 1)
    }

    @Test func aJoinThatWasLeftDoesNotCountForTheNextOne() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.receive(Announced().open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group] != nil })
        await relay.set(holds: true)
        let first = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        let leaving = Task { await alice.model.leave() }
        #expect(await eventually { await relay.waiting == 2 })
        let second = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 3 })

        // The relay takes the first join and its leave, and never the second join.
        await relay.hold(3..<Int.max)
        await first.value
        await leaving.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.isWorking)
        await relay.set(refuses: true)
        await relay.set(holds: false)
        await second.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.error == .guestRelaysUnreachable)
        #expect(await alice.engine.isOn == false)
    }

    @Test func leavingEndsAGuestRoomsJoin() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        // Before the room is even made, and while its join waits for the relay.
        let first = Task { await alice.model.make(inGroup: Self.group) }
        #expect(await eventually { alice.model.isWorking })
        await alice.model.leave()
        await first.value
        #expect(await alice.engine.startCount == 0)
        await relay.set(holds: true)
        let second = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        let leaving = Task { await alice.model.leave() }
        #expect(await eventually { await alice.engine.isOn == false })
        await relay.set(holds: false)
        await second.value
        await leaving.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(alice.model.open.isEmpty)
        #expect(alice.model.error == nil)
        #expect(await alice.service.sentEvents.isEmpty)
    }

    @Test func aJoinNoRelayTakesShowsOneFault() async throws {
        let relay = FakeGuestRelay()
        await relay.set(refuses: true)
        let alice = try await Member("alice", relay: relay)
        // The app shows a fault of either model, so none may be set while the room is being left.
        await alice.engine.set(holdsStops: true)
        let first = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await alice.engine.waitingStops == 1 })
        #expect(alice.model.room.error == nil)
        #expect(alice.model.error == nil)
        await alice.engine.set(holdsStops: false)
        await first.value
        #expect(alice.model.room.error == nil)
        #expect(alice.model.error == .guestRelaysUnreachable)

        // Left meanwhile, the join has no fault to show.
        alice.model.error = nil
        await alice.engine.set(holdsStops: true)
        let second = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await alice.engine.waitingStops == 1 })
        let leaving = Task { await alice.model.leave() }
        #expect(await eventually { alice.model.isWorking == false })
        await alice.engine.set(holdsStops: false)
        await second.value
        await leaving.value
        #expect(alice.model.room.error == nil)
        #expect(alice.model.error == nil)
    }

    @Test func aMoveLeavesTheFirstRoomAsItWasAtTheTap() async throws {
        let hub = FakeGroupHub()
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay, hub: hub)
        let bob = try await Member("bob", relay: relay, hub: hub)
        await alice.model.make(inGroup: Self.group)
        #expect(await eventually { bob.model.open[Self.group] != nil })
        await bob.model.join(groupID: Self.group)
        #expect(await eventually { alice.model.leavingEndsRoom == false })
        // Bob leaves right after Alice's tap, while the keys of the next room are derived.
        let moving = Task { await alice.model.make(inGroup: "other") }
        #expect(await eventually { alice.model.isWorking })
        await bob.model.leave()
        await moving.value
        #expect(alice.model.joinedGroupID == "other")
        // Alice ended nothing: the group hears of no closed room from that device.
        #expect(await alice.service.sentEvents.map(\.kind) == [4820, 4820])
    }

    @Test func aHostWhoseWindowClosesEndsTheRoomAndTellsTheGroup() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        await alice.stopObserving()
        let last = try #require(await relay.events.last)
        #expect(GuestSignal.open(last, in: room)?.signal == .end)
        #expect(await alice.service.sentEvents.map(\.kind) == [4820, 4821])
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.error == nil)
        #expect(await alice.engine.isOn == false)
    }

    @Test func aLateFailureLeavesTheRoomJoinedSinceAlone() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        let other = Announced()
        await alice.service.set(members: ["alice", "bob"], ofGroup: "other")
        await alice.receive(other.open, from: "bob", sentAt: Date(), group: "other")
        #expect(await eventually { alice.model.open["other"] != nil })

        await alice.service.set(holdsEvents: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await alice.service.waitingEvents == [4820] })
        let leaving = Task { await alice.model.leave() }
        #expect(await eventually { alice.model.isWorking == false })
        await alice.model.join(groupID: "other")
        #expect(alice.model.joinedGroupID == "other")
        await alice.service.set(failure: .other("offline"))
        await alice.service.set(holdsEvents: false)
        await making.value
        await leaving.value
        #expect(alice.model.joinedGroupID == "other")
        #expect(alice.model.room.room?.code == other.code)
        #expect(await alice.engine.isOn)
        // The relays may have taken the 4820 that failed, so the 4821 that failed is a fault to show.
        #expect(alice.model.error == .other("offline"))
    }

    /// Six orders side by side. At least one has to enter a guest room before its last step.
    @Test func noOrderOfTapsOpensTwoRooms() async throws {
        let orders = (1...6).map { seed in Task { try await Self.tap(inOrder: UInt64(seed)) } }
        var starts = 0
        for order in orders { starts += try await order.value }
        #expect(starts > 0)
    }

    /// Taps in an order drawn by lot, with relays that answer late, refuse and answer again. Before
    /// some steps everything answers, and the guest room being entered opens. The answer is how often
    /// that room's microphone came on during the steps.
    private static func tap(inOrder seed: UInt64) async throws -> Int {
        var lot = Lot(state: seed)
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        let groups = [Self.group, "other"]
        await alice.service.set(members: ["alice", "bob"], ofGroup: "other")
        for group in groups {
            await alice.receive(Announced().open, from: "bob", sentAt: Date(), group: group)
            #expect(await eventually { alice.model.open[group] != nil })
        }
        var taps: [Task<Void, Never>] = []
        for _ in 0..<40 {
            let group = groups.randomElement(using: &lot)!
            switch Int.random(in: 0..<11, using: &lot) {
            case 0, 1: taps.append(Task { await alice.voice.join(groupID: group) })
            case 2: taps.append(Task { await alice.model.join(groupID: group) })
            case 3: taps.append(Task { await alice.model.make(inGroup: group) })
            case 4: taps.append(Task { await alice.voice.leave() })
            case 5: taps.append(Task { await alice.model.leave() })
            case 10: taps.append(Task { await alice.model.end() })
            case 6: await relay.set(holds: Bool.random(using: &lot))
            case 7: await alice.service.set(holdsEvents: Bool.random(using: &lot))
            case 8: await alice.voiceEngine.set(holdsStarts: Bool.random(using: &lot))
            default: await relay.set(refuses: Bool.random(using: &lot))
            }
            try await Task.sleep(for: .milliseconds(Int.random(in: 0...60, using: &lot)))
            if Int.random(in: 0..<8, using: &lot) == 0 {
                await relay.set(holds: false)
                await relay.set(refuses: false)
                await alice.service.set(holdsEvents: false)
                await alice.voiceEngine.set(holdsStarts: false)
                await alice.finishesWork()
            }
            #expect(alice.voice.joinedGroupID == nil || alice.model.joinedGroupID == nil, "order \(seed)")
            #expect(alice.voice.joinedGroupID == nil || alice.model.room.room == nil, "order \(seed)")
        }
        let starts = await alice.engine.startCount
        await relay.set(holds: false)
        await alice.service.set(holdsEvents: false)
        await alice.voiceEngine.set(holdsStarts: false)
        for tap in taps { await tap.value }
        #expect(await alice.microphones.most <= 1, "order \(seed)")
        // Each microphone is on in the room the app says it is in, and nowhere else.
        #expect(await alice.voiceEngine.isOn == (alice.voice.joinedGroupID != nil), "order \(seed)")
        #expect(await alice.engine.isOn == (alice.model.joinedGroupID != nil), "order \(seed)")
        #expect((alice.model.room.room != nil) == (alice.model.joinedGroupID != nil), "order \(seed)")
        #expect(alice.voice.isJoining == false, "order \(seed)")
        #expect(alice.model.isWorking == false, "order \(seed)")
        return starts
    }

    @Test func aMemberKnowsWhetherLeavingEndsTheRoom() async throws {
        let hub = FakeGroupHub()
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay, hub: hub)
        let bob = try await Member("bob", relay: relay, hub: hub)
        #expect(alice.model.leavingEndsRoom == false)
        await alice.model.make(inGroup: Self.group)
        #expect(alice.model.leavingEndsRoom)
        #expect(await eventually { bob.model.open[Self.group] != nil })
        await bob.model.join(groupID: Self.group)
        #expect(await eventually { alice.model.leavingEndsRoom == false })
        #expect(await eventually { bob.model.leavingEndsRoom == false })
        await alice.model.leave()
        #expect(alice.model.leavingEndsRoom == false)
        #expect(await eventually { bob.model.room.participants.isEmpty })
        #expect(bob.model.leavingEndsRoom == false)
        await bob.clock.advance(by: 30, inWaitOf: .seconds(30))
        #expect(await eventually { bob.model.leavingEndsRoom })
        #expect(await alice.service.sentEvents.map(\.kind) == [4820])
    }

    /// Alice first leaves the room she made, while Bob is there. After that each leaves a room it did
    /// not make in that stay, before its 30 seconds are up.
    @Test func whoeverLeavesSoonAfterJoiningClosesNothing() async throws {
        let hub = FakeGroupHub()
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay, hub: hub)
        let bob = try await Member("bob", relay: relay, hub: hub)
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        #expect(await eventually { bob.model.open[Self.group] != nil })
        await bob.model.join(groupID: Self.group)
        #expect(await eventually { alice.model.leavingEndsRoom == false })
        await alice.model.leave()
        #expect(await eventually { bob.model.room.participants.isEmpty })
        await bob.model.leave()
        await alice.model.join(groupID: Self.group)
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.leavingEndsRoom == false)
        await alice.model.leave()
        let signals = await relay.events.compactMap { GuestSignal.open($0, in: room)?.signal }
        #expect(signals.count { $0 == .leave } == 3)
        #expect(signals.contains(.end) == false)
        #expect(await alice.service.sentEvents.map(\.kind) == [4820])
        #expect(await bob.service.sentEvents.isEmpty)
        #expect(alice.model.open[Self.group]?.code == room.code)
    }

    @Test func theGroupHearsOfTheEndWhateverTheRoomsRelaysDo() async throws {
        for endsByHand in [true, false] {
            let relay = FakeGuestRelay()
            let alice = try await Member("alice", relay: relay)
            await alice.model.make(inGroup: Self.group)
            await relay.set(holds: true)
            let leaving = Task { if endsByHand { await alice.model.end() } else { await alice.model.leave() } }
            #expect(await eventually { await alice.service.sentEvents.map(\.kind) == [4820, 4821] })
            #expect(await eventually { await relay.waiting == 1 })
            #expect(alice.model.open[Self.group] == nil)
            await relay.set(holds: false)
            await leaving.value
            #expect(await relay.events.count == 2)
        }
    }

    @Test func aMemberWhoIsOutOfTheGroupOpensAndClosesNothing() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group]?.code == room.code })
        await alice.service.set(members: ["alice", "carol"], ofGroup: Self.group)
        await alice.push(.stateChanged)
        await alice.receive(Announced().open, from: "bob", sentAt: Date().addingTimeInterval(1))
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date())
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == room.code)
        await alice.receive(.closed(code: room.code), from: "carol", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group] == nil })
    }

    @Test func aRoomClosedWhileItIsBeingJoinedIsNotEntered() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.service.set(members: ["alice", "bob"], ofGroup: "other")
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group] != nil })
        await relay.set(holds: true)
        let joining = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        let entered = try #require(alice.model.room.room)

        // Another room's end is none of its business, nor what another group is told of this one.
        await alice.receive(.closed(code: Announced().code), from: "bob", sentAt: Date())
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date(), group: "other")
        await alice.settle()
        #expect(alice.model.isWorking)
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.isWorking == false })
        #expect(await eventually { await alice.engine.isOn == false })
        #expect(await eventually { await relay.waiting == 2 })
        await relay.set(holds: false)
        await joining.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.room.room == nil)
        #expect(alice.model.error == nil)
        #expect(await eventually { await relay.events.count == 2 })
        let signals = await relay.events.compactMap { GuestSignal.open($0, in: entered)?.signal }
        #expect(signals.contains(.leave))
        #expect(signals.contains(.end) == false)
        #expect(await alice.service.sentEvents.isEmpty)
    }

    @Test func aRoomClosedBeforeTheMicrophoneIsOnIsNotEntered() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        let room = Announced()
        await alice.receive(room.open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group] != nil })
        await alice.engine.set(holdsStarts: true)
        let joining = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await alice.engine.waitingStarts == 1 })
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.isWorking == false })
        #expect(alice.model.open[Self.group] == nil)
        await alice.engine.set(holdsStarts: false)
        await joining.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(await eventually { await alice.engine.isOn == false })
        #expect(await relay.events.isEmpty)
        #expect(alice.model.error == nil)
    }

    /// The room's own `end` may come before the group's word of it.
    @Test func aRoomThatEndsWhileItIsBeingJoinedIsNotEntered() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        let announced = Announced()
        await alice.receive(announced.open, from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.open[Self.group] != nil })
        await relay.hold(1..<2)
        let joining = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        let room = try #require(alice.model.room.room)
        let bob = GuestKey()
        let end = GuestSignal.end.sealed(
            in: room, by: bob, host: room.hostProof(for: bob.publicKey), at: Date())
        try await relay.carry(try #require(end))
        #expect(await eventually { alice.model.isWorking == false })
        #expect(alice.model.room.isJoining == false)
        #expect(alice.model.open[Self.group] == nil)
        #expect(alice.model.joinedGroupID == nil)

        // The relay's late answer keeps nobody from the next room, nor does it change it.
        await alice.model.make(inGroup: Self.group)
        let made = try #require(alice.model.open[Self.group])
        #expect(made.code != announced.code)
        await relay.set(refuses: true)
        await relay.hold(0..<0)
        await joining.value
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.open[Self.group] == made)
        #expect(alice.model.error == nil)
        #expect(await alice.service.sentEvents.map(\.kind) == [4820])
    }

    @Test func nobodyJoinsTheRoomTheyAreEnding() async throws {
        for endsByHand in [true, false] {
            let alice = try await Member("alice", relay: FakeGuestRelay())
            await alice.model.make(inGroup: Self.group)
            #expect(alice.model.leavingEndsRoom)
            await alice.engine.set(holdsStops: true)
            let ending = Task { if endsByHand { await alice.model.end() } else { await alice.model.leave() } }
            #expect(await eventually { await alice.engine.waitingStops == 1 })
            #expect(alice.model.open[Self.group] == nil)
            let joining = Task { await alice.model.join(groupID: Self.group) }
            await alice.settle()
            #expect(alice.model.isWorking == false)
            await alice.engine.set(holdsStops: false)
            await ending.value
            await joining.value
            #expect(alice.model.joinedGroupID == nil)
            #expect(await alice.engine.startCount == 1)
        }
    }

    @Test func aGroupShowsTheRoomThisDeviceIsIn() async throws {
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay, now: now)
        let first = Announced()
        let second = Announced()
        await alice.receive(first.open, from: "bob", sentAt: now.addingTimeInterval(-60))
        #expect(await eventually { alice.model.open[Self.group]?.code == first.code })
        await relay.set(holds: true)
        let joining = Task { await alice.model.join(groupID: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        // A newer room changes nothing for a device in this one, or on its way there.
        await alice.receive(second.open, from: "carol", sentAt: now)
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == first.code)
        await relay.set(holds: false)
        await joining.value
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.open[Self.group]?.code == first.code)
        await alice.model.leave()
        #expect(alice.model.open[Self.group]?.code == second.code)

        // One being made has no link before the group was told.
        await alice.service.set(holdsEvents: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        #expect(await eventually { alice.model.isWorking })
        #expect(alice.model.open[Self.group] == nil)
        try #require(await alice.reaches { await alice.service.waitingEvents == [4820] })
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.open[Self.group] == nil)
        await alice.service.set(holdsEvents: false)
        await making.value
        let made = try #require(alice.model.room.room?.code)
        #expect(alice.model.open[Self.group]?.code == made)

        // It shows for as long as the device is there, however old it is.
        await alice.clock.advance(by: 13 * 3600, inWaitOf: .seconds(12 * 3600))
        await alice.settle()
        #expect(alice.model.open[Self.group]?.code == made)
        await alice.receive(.closed(code: made), from: "bob", sentAt: now)
        #expect(await eventually { alice.model.open[Self.group] == nil })
        #expect(alice.model.joinedGroupID == nil)
    }

    @Test func aDeviceOutOfTheGroupLeavesItsGuestRoomAndEndsItForNobody() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        #expect(alice.model.leavingEndsRoom)

        // Another group's end is none of its business, nor is any other change of its own group.
        await alice.push(.ended, group: "other")
        await alice.service.set(failure: .other("offline"))
        await alice.push(.stateChanged)
        await alice.settle()
        #expect(alice.model.joinedGroupID == Self.group)
        #expect(alice.model.open[Self.group] != nil)

        await alice.push(.ended)
        #expect(await eventually { alice.model.joinedGroupID == nil })
        #expect(await eventually { await relay.events.count == 2 })
        #expect(alice.model.open.isEmpty)
        #expect(alice.model.room.room == nil)
        #expect(await alice.engine.isOn == false)
        let last = try #require(await relay.events.last)
        #expect(GuestSignal.open(last, in: room)?.signal == .leave)
        #expect(await alice.service.sentEvents.map(\.kind) == [4820])
        #expect(alice.model.error == nil)
    }

    @Test func aGuestRoomsJoinEndsWithTheGroup() async throws {
        let relay = FakeGuestRelay()
        let alice = try await Member("alice", relay: relay)
        await relay.set(holds: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await relay.waiting == 1 })
        await alice.push(.ended, group: "other")
        await alice.settle()
        #expect(alice.model.isWorking)
        await alice.push(.ended)
        #expect(await eventually { alice.model.isWorking == false })
        await relay.set(holds: false)
        await making.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(await eventually { await alice.engine.isOn == false })
        #expect(alice.model.room.room == nil)
        #expect(await alice.service.sentEvents.isEmpty)
        #expect(alice.model.error == nil)
    }

    @Test func theWordOfItsOwnRoomDoesNotBringItBackAfterTheGroup() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        await alice.service.set(holdsEvents: true)
        let making = Task { await alice.model.make(inGroup: Self.group) }
        try #require(await alice.reaches { await alice.service.waitingEvents == [4820] })
        await alice.push(.ended)
        #expect(await eventually { alice.model.isWorking == false })
        await alice.service.set(holdsEvents: false)
        await making.value
        #expect(alice.model.joinedGroupID == nil)
        #expect(alice.model.open[Self.group] == nil)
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

    /// Why the room went is kept to be said: it was closed, or the account is out of the group.
    @Test func aRoomThatGoesByItselfSaysWhy() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        await alice.model.make(inGroup: Self.group)
        let room = try #require(alice.model.room.room)
        #expect(alice.model.roomGone == nil)
        await alice.receive(.closed(code: room.code), from: "bob", sentAt: Date())
        #expect(await eventually { alice.model.roomGone == .ended })

        alice.model.roomGone = nil
        await alice.model.make(inGroup: Self.group)
        await alice.push(.ended)
        #expect(await eventually { alice.model.roomGone == .noLongerMember })
    }

    @Test func aRoomThisDeviceEndsSaysNothing() async throws {
        let alice = try await Member("alice", relay: FakeGuestRelay())
        await alice.model.make(inGroup: Self.group)
        await alice.model.end()
        await alice.settle()
        #expect(alice.model.roomGone == nil)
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

/// Random numbers that are the same in every run (SplitMix64).
private struct Lot: RandomNumberGenerator {
    var state: UInt64

    mutating func next() -> UInt64 {
        state &+= 0x9E37_79B9_7F4A_7C15
        var value = state
        value = (value ^ (value >> 30)) &* 0xBF58_476D_1CE4_E5B9
        value = (value ^ (value >> 27)) &* 0x94D0_49BB_1331_11EB
        return value ^ (value >> 31)
    }
}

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
    let microphones: OpenMicrophones
    let engine: FakeCallEngine
    let voiceEngine: FakeCallEngine
    let voice: VoiceRoomModel
    let model: GuestRoomsModel
    let name: String
    /// What the rooms' waits go by, and the time too for a member given a date.
    let clock: TestClock
    private let observing: [Task<Void, Never>]

    init(
        _ name: String, relay: FakeGuestRelay, hub: FakeGroupHub? = nil, now: Date? = nil
    ) async throws {
        self.name = name
        let clock = TestClock(now ?? Date())
        self.clock = clock
        let microphones = OpenMicrophones()
        self.microphones = microphones
        engine = FakeCallEngine(canShareScreen: false, microphones: microphones)
        voiceEngine = FakeCallEngine(microphones: microphones)
        await service.set(members: ["alice", "bob", "carol"], ofGroup: GuestRoomsTests.group)
        if let hub {
            await service.set(hub: hub)
            await hub.add(service, for: name)
        }
        voice = VoiceRoomModel(account: .test(name), service: service, engine: voiceEngine)
        let room = GuestRoomModel(
            engine: engine, makeTransport: { FakeGuestRoomTransport(relay: relay) },
            wait: { try await clock.wait($0) })
        model = GuestRoomsModel(
            account: .test(name), service: service, voice: voice, room: room,
            now: { now == nil ? Date() : clock.now }, wait: { try await clock.wait($0) })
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
    func receive(
        _ notice: GuestRoomNotice, from sender: String, sentAt: Date, group: String = GuestRoomsTests.group
    ) async {
        let message = GroupMessage(
            id: UUID().uuidString, senderID: sender, kind: notice.kind, content: notice.content, tags: [],
            sentAt: sentAt)
        await push(.message(message), group: group)
    }

    func push(_ payload: GroupEvent.Payload, group: String = GuestRoomsTests.group) async {
        await service.push(event: GroupEvent(accountID: name, groupID: group, payload: payload))
    }

    /// Whether the making or joining just begun gets as far as the step. It derives the room's keys
    /// first, which has no set time.
    func reaches(_ step: () async -> Bool) async -> Bool {
        _ = await eventually { model.isWorking }
        while model.isWorking, !Task.isCancelled {
            if await step() { return true }
            try? await Task.sleep(for: .milliseconds(5))
        }
        return await step()
    }

    /// Waits for the end of the making or joining under way, if any.
    func finishesWork() async {
        while model.isWorking, !Task.isCancelled { try? await Task.sleep(for: .milliseconds(5)) }
    }

    /// What closing the app's window does.
    func stopObserving() async {
        observing.forEach { $0.cancel() }
        for task in observing { await task.value }
    }

    func settle() async {
        try? await Task.sleep(for: .milliseconds(40))
    }
}
