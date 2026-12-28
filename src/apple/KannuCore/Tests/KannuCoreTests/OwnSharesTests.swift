import Foundation
import Testing
@testable import KannuCore

private let start = MapWorld.start
private let offline = KannuError.other("offline")

/// How a device starts a share and sends its positions, by the rules of src/docs/map.md.
@MainActor
@Suite(.timeLimit(.minutes(1))) struct OwnSharesTests: SharingSuite {
    let world: MapWorld
    let alice: MapDevice
    let bob: MapDevice

    init() async throws { (world, alice, bob) = try await Self.devices() }

    // MARK: Start

    @Test func aShareTellsTheGroupAndThenSendsPositions() async throws {
        try await alice.shares.start(in: "group", until: start + 3600)
        let notice = try #require(await alice.sent.first)
        #expect(notice.type == .on)
        #expect(notice.at == start * 1000)
        #expect(notice.until == start + 3600)
        #expect(await events.isEmpty)
        #expect(await alice.shares.own() == [.init(groupID: "group", until: start + 3600)])
        #expect(await alice.sharer("alice") != nil)

        #expect(await alice.send() == .sent)
        let sent = await events
        #expect(sent.count == 1)
        #expect(sent[0].createdAt == start)
        // Its end would tell the relay when the share ends.
        #expect(sent[0].expiration == start + day)
        #expect(await world.secondRelay.events.map(\.id) == sent.map(\.id))
        #expect(opened(sent[0], notice) == .position(alice.here()))
        #expect(await isSeen(at: 1.5))
        #expect(await alice.sent.count == 1)
    }

    @Test func twoSharesHaveNothingInCommon() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send()
        let sent = await alice.sent
        #expect(sent.count == 2)
        #expect(sent[0].share != sent[1].share)
        #expect(sent[0].author != sent[1].author)
        #expect(sent[0].key != sent[1].key)
        let positions = await events
        #expect(positions.count == 2)
        #expect(opened(positions[0], sent[0]) != nil)
        #expect(opened(positions[1], sent[1]) != nil)
    }

    @Test func anEndThatHasPassedStartsNothing() async throws {
        try await alice.shares.start(in: "group", until: start)
        #expect(await alice.sent.isEmpty)
        #expect(await alice.shares.own().isEmpty)
        #expect(alice.kept.isEmpty)
    }

    @Test func aStartTheGroupWasNotToldOfSharesNothing() async {
        await alice.service.set(sendEventFailure: offline)
        await #expect(throws: offline) { try await alice.shares.start(in: "group") }
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.send() == nil)
        #expect(await events.isEmpty)

        // The 4840 may have gone out all the same, so its end is still told.
        await alice.service.set(sendEventFailure: nil)
        await alice.shares.resume()
        #expect(await alice.sent.map(\.type) == [.off])
        #expect(alice.kept.isEmpty)
    }

    @Test func nothingStartsWhereTheGroupCannotBeLookedAt() async {
        await alice.service.set(catchUpFailure: offline)
        await #expect(throws: KannuError.self) { try await alice.shares.start(in: "group") }
        await alice.service.set(catchUpFailure: nil)
        await alice.service.set(isInGroup: false, "group")
        await #expect(throws: KannuError.notReady) { try await alice.shares.start(in: "group") }
        #expect(await alice.sent.isEmpty)
        #expect(alice.kept.isEmpty)
    }

    @Test func noShareStartsInASilentGroup() async {
        await alice.service.set(isSilent: true, "group")
        await #expect(throws: KannuError.other("no relay of the group answered")) {
            try await alice.shares.start(in: "group")
        }
        #expect(await alice.sent.isEmpty)
        #expect(await alice.shares.own().isEmpty)
    }

    @Test func keysThatCannotBeKeptAreNeverHandedOut() async throws {
        alice.store.set(failure: offline)
        await #expect(throws: offline) { try await alice.shares.start(in: "group") }
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.sent.isEmpty)
        await #expect(throws: offline) { try await alice.restart() }
        alice.store.set(failure: nil)
        try await alice.restart()
    }

    @Test func onAFullDiskAFailedStartLeavesTheOtherShares() async throws {
        try await alice.shares.start(in: "other")
        alice.store.set(isFull: true)
        await #expect(throws: KannuError.self) { try await alice.shares.start(in: "group") }
        #expect(await alice.shares.own() == [.init(groupID: "other")])
        #expect(await alice.sent.count == 1)
        try await alice.restart()
        #expect(await alice.shares.own() == [.init(groupID: "other")])
    }

    @Test func aStartGoesOnWhenItsCallerIsCancelled() async throws {
        let step = HeldStep()
        await alice.service.onCatchUp { await step.pass() }
        let started = Task { try await alice.shares.start(in: "group") }
        #expect(await eventually { await step.isReached })
        started.cancel()
        await step.open()
        #expect(await eventually { await alice.sent.count == 1 })
        #expect(await alice.shares.own().count == 1)
    }

    // MARK: A start with a position at hand

    @Test func aPositionAtHandGoesOutWithTheStart() async throws {
        await world.relay.onSend { _ in #expect(await alice.sent.count == 1) }
        try await alice.shares.start(in: "group", position: alice.here(1))
        let sent = await events
        #expect(sent.count == 1)
        #expect(opened(sent[0], await alice.sent[0]) == .position(alice.here(1)))
        #expect(await isSeen(at: 1))
        #expect(await alice.service.catchUps.count == 1)
        #expect(await alice.send(2) == .tooSoon)
        #expect(await alice.service.catchUps.count == 1)
    }

    @Test func aPositionAtHandWaitsWhileMarmotHoldsTheAnnouncementBack() async throws {
        await alice.service.set(holdsBack: true)
        try await alice.shares.start(in: "group", position: alice.here(1))
        #expect(await events.isEmpty)
        #expect(await alice.send(2) == .sent)
        #expect(await alice.service.catchUps.count == 2)
    }

    /// A change of the group that calls for a new key.
    enum Change: CaseIterable { case epoch, devices, members }

    @Test(arguments: Change.allCases)
    func aPositionAtHandWaitsWhenTheGroupChangedSinceItsRelaysAnswered(_ change: Change) async throws {
        await alice.service.onSendEvent { event in
            guard event.kind == LocationShareNotice.onKind else { return }
            switch change {
            case .epoch: await alice.service.set(epoch: 7, ofGroup: "group")
            case .devices: await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
            case .members: await alice.service.set(members: ["alice", "bob"], ofGroup: "group")
            }
        }
        try await alice.shares.start(in: "group", position: alice.here(1))
        await alice.service.onSendEvent(nil)
        #expect(await events.isEmpty)
        let old = try #require(alice.kept.last?.current)
        #expect(await alice.send(2) == .sent)
        let first = try #require(await events.first)
        #expect(first.open(key: old.key) == nil)
    }

    @Test(arguments: [(10, 1), (11, 0), (-1, 0)])
    func aPositionAtHandWaitsWhenTheRelaysAnsweredTooLongAgo(seconds: Int, count: Int) async throws {
        await alice.service.onSendEvent { [world] event in
            if event.kind == LocationShareNotice.onKind { world.pass(seconds) }
        }
        try await alice.shares.start(in: "group", position: alice.here(1))
        await alice.service.onSendEvent(nil)
        #expect(await events.count == count)
        #expect(await alice.send(2) == (count == 1 ? .tooSoon : .sent))
    }

    @Test(arguments: [false, true])
    func noPositionAtHandGoesOutAfterAStop(isSignOut: Bool) async throws {
        await alice.service.onSendEvent { event in
            guard event.kind == LocationShareNotice.onKind else { return }
            if isSignOut {
                _ = try? await alice.shares.stopAll()
            } else {
                _ = try? await alice.shares.stop(in: "group")
            }
        }
        try await alice.shares.start(in: "group", position: alice.here(1))
        #expect(await events.isEmpty)
        #expect(await alice.shares.own().isEmpty)
    }

    @Test func aPositionAtHandThatCannotGoLeavesTheShareRunning() async throws {
        await world.set(relaysRefuse: true)
        try await alice.shares.start(in: "group", position: alice.here(1))
        await world.set(relaysRefuse: false)
        #expect(await alice.send(2) == .sent)
        try await alice.shares.stop(in: "group")

        let before = await events.count
        var old = alice.here(1)
        old.measuredAt -= PositionEvent.maxMeasuredBefore + 1
        try await alice.shares.start(in: "group", position: old)
        #expect(await events.count == before)
        #expect(alice.kept.first?.current?.lastEventAt == 0)
        #expect(await alice.shares.own().count == 1)
    }

    @Test func noPositionAtHandGoesOutWhereThisDeviceIsNotInTheGroupAnyMore() async throws {
        await alice.service.onSendEvent { _ in await alice.service.set(isInGroup: false, "group") }
        try await alice.shares.start(in: "group", position: alice.here(1))
        #expect(await events.isEmpty)
        #expect(await alice.shares.own().isEmpty)
        // It owes the 4841, and has no key left.
        #expect(alice.kept.map(\.replaced) == [[]])
    }

    // MARK: Two shares of one account

    @Test func aSecondStartEndsTheFirst() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        try await alice.shares.start(in: "group", until: start + 60)
        let sent = await alice.sent
        #expect(sent.count == 3)
        #expect(sent[1] == .off(sent[0].share))
        #expect(sent[2].share != sent[0].share)
        #expect(sent[2].at > sent[0].at)
        let positions = await events
        #expect(positions.count == 2)
        #expect(isClosing(positions[1], sent[0]))
        #expect(await alice.shares.own() == [.init(groupID: "group", until: start + 60)])
        // The new share's first position does not wait for the last one of the old.
        #expect(await alice.send(2) == .sent)
    }

    @Test func aShareOnASecondPhoneEndsTheFirstAlsoWithItsClockBehind() async throws {
        let tablet = try await MapDevice(world, "alice")
        tablet.behind.value = -3_600_000
        try await alice.shares.start(in: "group")
        await alice.send(1)
        #expect(await isSeen(at: 1))
        try await tablet.shares.start(in: "group")
        #expect(await tablet.sent.first?.at == start * 1000 + 1)
        #expect(await eventually { await alice.shares.own().isEmpty })
        #expect(await eventually { alice.kept.isEmpty })
        var positions = await events
        #expect(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))
        world.pass(60)
        #expect(await alice.send() == nil)
        positions = await events
        #expect(positions.count == 2)
        #expect(await alice.sent.count == 1)
        #expect(await tablet.send(2) == .sent)
        #expect(await isSeen(at: 2))
    }

    @Test func aPhoneThatWasAsleepLearnsOfTheSecondOneBeforeItSends() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(60)
        let second = AnnouncedShare(4, share: "b2000000000000000000000000000002").on(at: world.now.value)
        let told = await ToldChanges(alice.shares)
        await alice.service.onCatchUp {
            told.forget()
            await alice.receive(second, from: "alice")
            #expect(await eventually { !told.all.isEmpty })
        }
        #expect(await alice.send(2) == .ended)
        #expect(await eventually { alice.kept.isEmpty })
        let positions = await events
        #expect(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))
        #expect(await alice.sent.count == 1)
    }

    // MARK: Positions

    @Test func atMostOnePositionAMinute() async throws {
        try await alice.shares.start(in: "group")
        #expect(await alice.send(1) == .sent)
        world.pass(59)
        let looks = await alice.service.catchUps.count
        #expect(await alice.send(2) == .tooSoon)
        #expect(await alice.service.catchUps.count == looks)
        world.pass(1)
        #expect(await alice.send(3) == .sent)
        // A clock that was set back holds nothing up.
        world.pass(-300)
        #expect(await alice.send(4) == .sent)
        #expect(await events.count == 3)
    }

    @Test func aPositionNoRelayTookDoesNotCount() async throws {
        try await alice.shares.start(in: "group")
        await world.set(relaysRefuse: true)
        #expect(await alice.send(1) == .failed)
        await world.set(relaysRefuse: false)
        #expect(await alice.send(2) == .sent)
        // The first try may have reached a relay unnoticed.
        #expect(await events.map(\.createdAt) == [start + 1])
    }

    @Test func oneRelayIsEnoughForAPosition() async throws {
        try await alice.shares.start(in: "group")
        await world.relay.set(refuses: true)
        #expect(await alice.send(1) == .sent)
        #expect(await isSeen(at: 1))
        #expect(await alice.send(2) == .tooSoon)
    }

    @Test func eachEventIsDatedAfterTheLastOneOfItsKey() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(-300)
        await alice.send(2)
        let positions = await events
        #expect(positions.count == 2)
        #expect(positions[1].pubkey == positions[0].pubkey)
        #expect(positions[1].createdAt == start + 1)
    }

    @Test func onePositionGoesToEveryGroupAfterOneCatchUp() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        let looks = await alice.service.catchUps.count
        #expect(await alice.shares.send(alice.here()) == ["group": .sent, "other": .sent])
        #expect(await alice.service.catchUps.count == looks + 1)
        #expect(await events.count == 2)
    }

    @Test func withoutALookAtTheGroupNothingIsSent() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.service.set(catchUpFailure: offline)
        #expect(await alice.shares.send(alice.here()) == ["group": .noAnswer, "other": .noAnswer])
        #expect(await events.isEmpty)
        await alice.service.set(catchUpFailure: nil)
        world.pass(60)
        #expect(await alice.send() == .sent)
    }

    @Test func aPositionThatIsNotSoundOrOldIsNotSent() async throws {
        try await alice.shares.start(in: "group")
        var position = alice.here()
        position.accuracy = -1
        #expect(await alice.shares.send(position).isEmpty)
        position = alice.here()
        position.measuredAt -= 3601
        #expect(await alice.shares.send(position).isEmpty)
        #expect(await events.isEmpty)
        // Only the start asked the relays.
        #expect(await alice.service.catchUps.count == 1)
        position.measuredAt += 1
        #expect(await alice.shares.send(position) == ["group": .sent])
    }

    @Test func aSilentGroupGetsNoPositionAndItsShareSaysSo() async throws {
        let states = { @MainActor in
            Dictionary(uniqueKeysWithValues: await alice.shares.own().map { ($0.groupID, $0.state) })
        }
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        // The 4840s' own changes are told by now.
        try await alice.rest()
        await alice.service.set(isSilent: true, "group")
        let told = await ToldChanges(alice.shares)
        let count = { told.all.filter { $0 == "group" }.count }
        #expect(await alice.shares.send(alice.here()) == ["group": .noAnswer, "other": .sent])
        #expect(await states() == ["group": .noAnswer, "other": .running])
        #expect(await eventually { count() == 1 })
        let positions = await events
        #expect(positions.count == 1)
        #expect(opened(positions[0], await alice.sent[1]) != nil)

        // The relays are asked again once a minute, and the first answer ends it.
        let looks = await alice.service.catchUps.count
        #expect(await alice.send() == .noAnswer)
        #expect(await alice.service.catchUps.count == looks)
        world.pass(60)
        #expect(await alice.send() == .noAnswer)
        #expect(await alice.service.catchUps.count == looks + 1)
        await settle()
        #expect(count() == 1)
        world.pass(60)
        await alice.service.set(isSilent: false, "group")
        #expect(await alice.send() == .sent)
        #expect(await states()["group"] == .running)
        #expect(await eventually { count() == 2 })
    }

    @Test func aPositionGoesOutOnlyWhileTheRelaysAnswerHolds() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        let late = Locked(0)
        let hasAnswered = Locked(false)
        await alice.service.onCatchUp { hasAnswered.value = true }
        // In the look after the relays' answer, as when the computer sleeps there.
        await alice.service.onRoster { [world] in
            let isFirst = hasAnswered.change { hasAnswered in
                defer { hasAnswered = false }
                return hasAnswered
            }
            if isFirst { world.pass(late.value) }
        }
        for seconds in [11, 3600, -1] {
            world.pass(120)
            await alice.service.set(epoch: UInt64(world.now.value), ofGroup: "group")
            late.value = seconds
            let count = await events.count
            #expect(await alice.send(2) == .noAnswer, "after \(seconds)")
            #expect(await events.count == count, "after \(seconds)")
            #expect(await alice.shares.own().first?.state == .noAnswer, "after \(seconds)")
        }
        // Nor does the group get a key without a position under it.
        #expect(await alice.sent.count == 1)
        world.pass(120)
        late.value = 10
        #expect(await alice.send(3) == .sent)
        #expect(await alice.sent.count == 2)
        #expect(await alice.shares.own().first?.state == .running)
    }

    @Test func aGroupThatIsSentToLateIsLeftOut() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await world.relay.onSend { [world] _ in world.pass(11) }
        #expect(await alice.shares.send(alice.here()) == ["group": .sent, "other": .noAnswer])
        #expect(await events.count == 1)
    }

    @Test func aPositionThatGrewOldWhileTheRelaysWereAskedIsNotSent() async throws {
        try await alice.shares.start(in: "group")
        var position = alice.here()
        position.measuredAt -= 3600
        await alice.service.onCatchUp { [world] in world.pass(1) }
        #expect(await alice.shares.send(position).isEmpty)
        #expect(await events.isEmpty)
        #expect(await alice.shares.own().count == 1)
    }

    @Test func theRelaysAreAskedOnceAMinuteForAllShares() async throws {
        try await alice.shares.start(in: "group")
        #expect(await alice.send() == .sent)
        world.pass(30)
        try await alice.shares.start(in: "other")
        // The first position of a share does not wait.
        let looks = await alice.service.catchUps.count
        #expect(await alice.shares.send(alice.here()) == ["group": .tooSoon, "other": .sent])
        #expect(await alice.service.catchUps.count == looks + 1)
        // From then on they go together.
        world.pass(30)
        #expect(await alice.shares.send(alice.here()) == ["group": .tooSoon, "other": .tooSoon])
        #expect(await alice.service.catchUps.count == looks + 1)
        world.pass(30)
        #expect(await alice.shares.send(alice.here()) == ["group": .sent, "other": .sent])
        #expect(await alice.service.catchUps.count == looks + 2)
    }

    @Test func whatTheOthersShareIsReadWhileASendWaits() async throws {
        try await alice.shares.start(in: "group")
        try await alice.rest()
        let step = HeldStep()
        await alice.service.onCatchUp { await step.pass() }
        let sent = Task { await alice.send() }
        #expect(await eventually { await step.isReached })
        try await bob.shares.start(in: "group")
        #expect(await eventually { await alice.sharer("bob") != nil })
        await step.open()
        #expect(await sent.value == .sent)
    }
}
