import Foundation
import Testing
@testable import KannuCore

private let start = MapWorld.start
private let offline = KannuError.other("offline")

/// When a share gets new keys, how the group gets them and what becomes of the old ones, by the
/// rules of src/docs/map.md.
@MainActor
@Suite(.timeLimit(.minutes(1))) struct ShareKeysTests: SharingSuite {
    let world: MapWorld
    let alice: MapDevice
    let bob: MapDevice

    init() async throws { (world, alice, bob) = try await Self.devices() }

    // MARK: When

    @Test func theKeyStaysWhileTheMembersDo() async throws {
        try await alice.shares.start(in: "group")
        for _ in 0..<3 {
            #expect(await alice.send() == .sent)
            world.pass(3600)
            try await alice.restart()
        }
        #expect(await alice.sent.count == 1)
    }

    @Test func theKeyStaysWhileTheEpochDoes() async throws {
        await alice.service.set(epoch: 7, ofGroup: "group")
        try await alice.shares.start(in: "group")
        #expect(await alice.send() == .sent)
        #expect(await alice.sent.count == 1)
        await alice.service.set(epoch: 8, ofGroup: "group")
        for _ in 0..<2 {
            world.pass(60)
            #expect(await alice.send() == .sent)
            #expect(await alice.sent.count == 2)
        }
    }

    @Test func theKeyChangesWithTheMembersAndTheirDevices() async throws {
        let service = alice.service
        let changes: [() async -> Void] = [
            { await service.set(members: ["alice", "bob", "carol", "dave"], ofGroup: "group") },
            { await service.set(members: ["alice", "bob", "dave"], ofGroup: "group") },
            { await service.set(members: ["alice", "bob", "erin"], ofGroup: "group") },
            { await service.set(deviceCount: 2, of: "bob", inGroup: "group") },
            { await service.set(deviceCount: 1, of: "bob", inGroup: "group") },
            // One device of an account in place of another leaves the counts alone.
            { await service.set(epoch: 7, ofGroup: "group") },
        ]
        try await alice.shares.start(in: "group", until: start + day)
        var latitude = 0.0
        for (index, change) in changes.enumerated() {
            latitude += 1
            #expect(await alice.send(latitude) == .sent)
            await change()
            world.pass(60)
            let before = await events.count
            latitude += 1
            #expect(await alice.send(latitude) == .sent)
            let sent = await alice.sent
            try #require(sent.count == index + 2)
            let (last, next) = (sent[index], sent[index + 1])
            #expect(next.type == .on)
            #expect(next.share == last.share)
            #expect(next.until == last.until)
            #expect(next.author != last.author)
            #expect(next.key != last.key)
            #expect(next.at > last.at)
            let positions = await events
            try #require(positions.count == before + 2)
            #expect(opened(positions[before], next)?.position?.latitude == latitude)
            #expect(isClosing(positions[before + 1], last))
            #expect(await isSeen(at: latitude))
            world.pass(60)
        }
    }

    @Test func theFirstPositionUnderANewKeyDoesNotWait() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        #expect(await alice.send(2) == .tooSoon)
        await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        await alice.push(.stateChanged)
        #expect(await eventually { await alice.send(2) == .sent })
        #expect(await alice.sent.count == 2)
        #expect(await isSeen(at: 2))
        #expect(await alice.send(3) == .tooSoon)
    }

    @Test func theKeyChangesAfterSixDays() async throws {
        try await alice.shares.start(in: "group")
        await alice.send()
        world.now.value = (start + 6 * day) * 1000 - 1
        await alice.send()
        #expect(await alice.sent.count == 1)
        world.pass(61)
        #expect(await alice.send(3) == .sent)
        #expect(await alice.sent.count == 2)
        #expect(await isSeen(at: 3))
        world.pass(2 * day)
        #expect(await bob.sharer("alice") != nil)
    }

    @Test func theKeyChangesWhenTheClockWasSetBack() async throws {
        // The phone's clock is an hour ahead when it starts, and then right.
        alice.behind.value = 3_600_000
        try await alice.shares.start(in: "group")
        await alice.shares.send(Position(latitude: 1, longitude: 2.5, accuracy: 5, measuredAt: start + 3600))
        #expect(await latitude == nil)
        alice.behind.value = 0
        world.pass(60)
        #expect(await alice.send(2) == .sent)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].at > sent[0].at)
        #expect(await isSeen(at: 2))
        let positions = await events
        try #require(positions.count == 3)
        #expect(isClosing(positions[2], sent[0]))
        #expect(positions[2].createdAt == start + 3601)
        #expect(alice.kept.first?.replaced == [])
        world.pass(3600)
        #expect(await latitude == 2)
    }

    @Test func anAnnouncementLeftFarAheadBySettingTheClockBackIsSentAgain() async throws {
        alice.behind.value = 30 * day * 1000
        try await alice.shares.start(in: "group")
        alice.behind.value = 0
        await settle()
        #expect(await bob.sharer("alice") == nil)
        #expect(await alice.send(2) == .sent)
        #expect(await alice.sent.last?.at == start * 1000)
        #expect(await isSeen(at: 2))
    }

    // MARK: In which order

    @Test func aNewKeyIsKeptThenUsedThenToldAndTheOldOneClosedLast() async throws {
        let old = try await shareUntilAKeyIsDue()
        let order = Locked<[String]>([])
        let add = { @Sendable (step: String) in
            order.change { if $0.last != step { $0.append(step) } }
        }
        alice.store.onSave { add("kept") }
        await alice.service.onSendEvent { _ in add("told") }
        await world.relay.onSend { add(isClosing($0, old) ? "closed" : "sent") }
        #expect(await alice.send() == .sent)
        await world.relay.onSend(nil)
        alice.store.onSave(nil)
        #expect(order.value == ["kept", "sent", "kept", "told", "kept", "closed", "kept"])
    }

    @Test func aPhoneStoppedAnywhereInAChangeOfKeyGoesOn() async throws {
        let old = try await shareUntilAKeyIsDue()
        let before = alice.store.saved.count
        await alice.send(2)
        let saved = alice.store.saved
        let (sent, positions) = (await alice.sent, await events)
        // The new keys, the position's time before and after it went, the 4840's time before and
        // after it went, and the old keys gone.
        try #require(saved.count == before + 6)

        for index in (before - 1)..<saved.count {
            let at: Comment = "stopped after save \(index + 1 - before)"
            let isPositionOut = index >= before + 2
            let isTold = index >= before + 4
            // The world as it was then, for a phone that wakes with this list.
            let later = MapWorld()
            let woken = try await MapDevice(later, "alice", store: FakeLocationShareStore(saved[index]))
            let watcher = try await MapDevice(later, "bob")
            await woken.service.set(deviceCount: 2, of: "bob", inGroup: "group")
            try await watcher.shares.follow("group")
            try await watcher.shares.openMap(of: "group")
            later.pass(180)
            try await later.relay.carry(positions[0])
            if isPositionOut { try await later.relay.carry(positions[1]) }
            for device in [watcher, woken] {
                await device.receive(old, from: "alice")
                if isTold { await device.receive(sent[1], from: "alice") }
            }
            let isSeen = { @MainActor (latitude: Double) in
                await eventually { await watcher.position("alice")?.latitude == latitude }
            }
            #expect(await isSeen(isTold ? 2 : 1), at)

            #expect(await woken.send(3) == .sent, at)
            #expect(await isSeen(3), at)
            let kept = woken.kept
            try #require(kept.count == 1, at)
            #expect(kept[0].replaced.isEmpty, at)
            #expect(kept[0].isAnnounced, at)
            #expect(kept[0].current?.secret != saved[before - 1][0].current?.secret, at)
            if index >= before { #expect(kept[0].current?.secret == saved[index][0].current?.secret, at) }
            #expect(await woken.sent.isEmpty == isTold, at)
            let isOldClosed = await later.relay.events.contains { isClosing($0, old) }
            // Only the last list no longer holds the old key.
            #expect(isOldClosed == (index + 1 < saved.count), at)
        }
    }

    @Test func aRefusedAnnouncementGoesAgainUnderTheSameKeys() async throws {
        let old = try await shareUntilAKeyIsDue()
        await alice.service.set(sendEventFailure: offline)
        #expect(await alice.send(2) == .failed)
        #expect(await !alice.shares.own().isEmpty)
        let tried = alice.kept[0]
        #expect(tried.replaced.count == 1)
        #expect(tried.current?.secret != tried.replaced.first?.secret)
        #expect(!tried.isAnnounced)
        // Whoever still reads the old key keeps its position.
        #expect(await events.count == 2)
        #expect(await latitude == 1)

        await alice.service.set(sendEventFailure: nil)
        #expect(await alice.send(3) == .tooSoon)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].key == tried.current?.key)
        #expect(sent[1].at > tried.at)
        let positions = await events
        try #require(positions.count == 3)
        #expect(isClosing(positions[2], old))
        #expect(await isSeen(at: 2))
    }

    @Test func keysThatMayHaveGoneOutAreNotUsedAfterAnotherChange() async throws {
        let old = try await shareUntilAKeyIsDue()
        await alice.service.set(sendEventFailure: offline)
        #expect(await alice.send(2) == .failed)
        let tried = try #require(alice.kept[0].current)

        await alice.service.set(deviceCount: 1, of: "bob", inGroup: "group")
        await alice.service.set(sendEventFailure: nil)
        #expect(await alice.send(3) == .sent)
        #expect(alice.kept[0].current?.secret != tried.secret)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].key != tried.key)
        // A position under each of the three keys, and the end of the first two in either order.
        let positions = await events
        try #require(positions.count == 5)
        for key in [old.key, tried.key] { #expect(positions[3...].contains { $0.open(key: key) == .end }) }
        #expect(alice.kept[0].replaced.isEmpty)
    }

    // MARK: What MarmotKit holds back or drops

    @Test func aHeldBackAnnouncementIsNotSentTwiceAndHoldsNoPositionUp() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        #expect(await alice.shares.own().count == 1)
        #expect(!alice.kept[0].isAnnounced)
        #expect(await alice.sharer("alice") == nil)
        #expect(await alice.send(1) == .sent)
        let looks = await alice.service.catchUps.count
        #expect(await alice.send(1) == .tooSoon)
        #expect(await alice.service.catchUps.count == looks)
        world.pass(60)
        #expect(await alice.send(2) == .sent)
        #expect(await alice.sent.count == 1)
        #expect(!alice.kept[0].isAnnounced)
        #expect(await bob.sharer("alice") == nil)

        await alice.service.publishHeld()
        #expect(await isSeen(at: 2))
        #expect(await eventually { alice.kept[0].isAnnounced })
        #expect(await alice.sent.count == 1)
    }

    @Test func aHeldBackAnnouncementCountsNowhere() async throws {
        try await alice.shares.follow("group")
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        try await alice.shares.follow("group")
        #expect(await alice.sharer("alice") == nil)
        await alice.service.publishHeld()
        #expect(await eventually { await alice.sharer("alice") != nil })
    }

    @Test func theOldPositionStaysUntilTheNewKeyIsPublished() async throws {
        let old = try await shareUntilAKeyIsDue()
        await alice.service.set(holdsBack: true)
        #expect(await alice.send(2) == .sent)
        await alice.shares.resume()
        #expect(await events.count == 2)
        #expect(alice.kept[0].replaced.count == 1)
        #expect(await latitude == 1)

        // It need not wait for the next position.
        await alice.service.publishHeld()
        #expect(await eventually { alice.kept[0].replaced.isEmpty })
        let positions = await events
        try #require(positions.count == 3)
        #expect(isClosing(positions[2], old))
        #expect(await isSeen(at: 2))
    }

    @Test func anAnnouncementTheGroupNeverGotGoesAgain() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        await alice.service.dropHeld()
        await alice.service.set(holdsBack: false)
        #expect(await alice.send(1) == .sent)
        var sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].key == sent[0].key)
        #expect(sent[1].at > sent[0].at)
        #expect(await isSeen(at: 1))

        // One that was published and then left out, also with the clock behind it.
        await alice.service.invalidate(sent[1].content)
        world.pass(-300)
        #expect(await alice.send(2) == .sent)
        sent = await alice.sent
        try #require(sent.count == 3)
        #expect(sent[2].key == sent[0].key)
        #expect(sent[2].at > sent[1].at)
    }

    @Test func aChangeWhileAnAnnouncementWaitsMakesAnotherKey() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(60)
        await alice.service.set(epoch: 1, ofGroup: "group")
        #expect(await alice.send(2) == .sent)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].key != sent[0].key)
        #expect(sent[1].at > sent[0].at)
        await alice.service.publishHeld()
        #expect(await isSeen(at: 2))
        #expect(await eventually { alice.kept[0].replaced.isEmpty })
        let last = try #require(await events.last)
        #expect(isClosing(last, sent[0]))
    }

    @Test func whatMarmotRefusedGoesAgainAfterAnHour() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        await alice.service.refuseHeld()
        world.pass(3599)
        await alice.send(1)
        #expect(await alice.sent.count == 1)
        world.pass(60)
        await alice.service.set(holdsBack: false)
        await alice.send(2)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1].key == sent[0].key)
        #expect(await isSeen(at: 2))

        await alice.service.set(holdsBack: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        await alice.service.refuseHeld()
        world.pass(3599)
        await alice.shares.resume()
        #expect(await alice.sent.count == 3)
        world.pass(1)
        await alice.service.set(holdsBack: false)
        await alice.shares.resume()
        #expect(await alice.sent.count == 4)
        #expect(alice.kept.isEmpty)
    }

    @Test func anAnnouncementTheGroupNeverGotHoldsNoPlaceAgainstALaterShare() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(70)
        await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        await alice.send(2)
        let sent = await alice.sent
        try #require(sent.count == 2)
        await alice.service.invalidate(sent[1].content)
        // From a second phone whose clock is 50 seconds behind.
        let second = AnnouncedShare(4, share: "b2000000000000000000000000000002").on(at: (start + 20) * 1000)
        await alice.service.onCatchUp { await alice.receive(second, from: "alice") }
        world.pass(60)
        #expect(await alice.send(3) == .ended)
        #expect(await alice.sent.count == 2)
        #expect(await eventually { alice.kept.isEmpty })
    }

    @Test func aStartTheGroupNeverGotIsNotEndedByTheShareBeforeIt() async throws {
        let before = AnnouncedShare(4, share: "b2000000000000000000000000000002")
        await alice.receive(before.on(at: (start - 60) * 1000), from: "alice")
        await alice.receive(.off(before.share), from: "alice")
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group")
        await alice.service.dropHeld()
        await alice.service.set(holdsBack: false)
        #expect(await alice.send(1) == .sent)
        #expect(await isSeen(at: 1))
    }

    // MARK: What waits for what

    @Test func aRelaySilentToAnOldKeysEndHoldsNoPositionUp() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send(1)
        let old = await alice.sent[0]
        world.pass(60)
        await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        #expect(await alice.shares.send(alice.here(2)) == ["group": .sent, "other": .sent])
        let positions = await events
        try #require(positions.count == 5)
        #expect(isClosing(positions[4], old))

        // Nor a start, when the new key was published later.
        world.pass(60)
        await alice.service.set(deviceCount: 1, of: "bob", inGroup: "group")
        await alice.service.set(holdsBack: true)
        await alice.send(3)
        #expect(await events.count == 7)
        let step = await holdRelay()
        await alice.service.publishHeld()
        await alice.service.set(holdsBack: false)
        #expect(await eventually { await step.isReached })
        #expect(await ends(Task { try await alice.shares.start(in: "third") }))
        await step.open()
    }

    @Test func aSendThatClosesAnOldKeyHoldsNoStartUp() async throws {
        let old = try await shareUntilAKeyIsDue()
        let step = await holdRelay { $0.pubkey == old.author }
        let sent = Task { await alice.send(2) }
        #expect(await eventually { await step.isReached })
        #expect(await ends(Task { try await alice.shares.start(in: "third") }))
        await step.open()
        #expect(await sent.value == .sent)
    }

    @Test func oneOldKeysEndWaitsForNoOther() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group", position: alice.here(1))
        for epoch in 1...3 {
            world.pass(60)
            await alice.service.set(epoch: UInt64(epoch), ofGroup: "group")
            #expect(await alice.send() == .sent)
        }
        try #require(alice.kept[0].replaced.count == 3)
        let count = await events.count
        let tries = Locked(0)
        let step = await holdRelay { _ in
            tries.change {
                $0 += 1
                return $0 == 1
            }
        }
        let stopped = Task { try await alice.shares.stop(in: "group") }
        #expect(await eventually { await events.count == count + 2 })
        await step.open()
        // The 4841 is held back.
        #expect(try await stopped.value == .waiting)
        #expect(await events.count == count + 3)
    }

    @Test func aCheckThatWaitedClosesNoKeyTheGroupStillHas() async throws {
        let first = try await shareUntilAKeyIsDue()
        let step = await holdRelay { $0.pubkey == first.author }
        await alice.service.set(holdsBack: true)
        #expect(await alice.send(2) == .sent)
        let second = await alice.sent[1]
        await alice.service.publishHeld()
        // One check sends the first key's end, and another one waits for it.
        #expect(await eventually { await step.isReached })
        let resumed = Task { await alice.shares.resume() }
        await settle()
        world.pass(60)
        await alice.service.set(deviceCount: 1, of: "bob", inGroup: "group")
        #expect(await alice.send(3) == .sent)
        #expect(!alice.kept[0].isAnnounced)
        await step.open()
        await resumed.value
        let isClosed = { @MainActor in await events.contains { isClosing($0, second) } }
        #expect(await !isClosed())
        #expect(await isSeen(at: 2))
        await alice.service.publishHeld()
        #expect(await eventually(isClosed))
        #expect(await isSeen(at: 3))
    }
}
