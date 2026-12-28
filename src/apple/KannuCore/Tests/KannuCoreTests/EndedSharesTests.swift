import Foundation
import Testing
@testable import KannuCore

private let start = MapWorld.start
private let offline = KannuError.other("offline")

/// Every way a share ends, and what the group and the relays still learn of it, by the rules of
/// src/docs/map.md.
@MainActor
@Suite(.timeLimit(.minutes(1))) struct EndedSharesTests: SharingSuite {
    let world: MapWorld
    let alice: MapDevice
    let bob: MapDevice

    init() async throws { (world, alice, bob) = try await Self.devices() }

    /// Tells Alice's phone that its copy of the group is over, and waits until it has heard.
    private func takeOut() async {
        let told = await ToldChanges(alice.shares)
        await alice.push(.ended)
        #expect(await eventually { !told.all.isEmpty })
    }

    // MARK: Stop

    @Test func stopTellsTheGroupTakesThePositionAwayAndDeletesTheKeys() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        #expect(await isSeen(at: 1))
        #expect(try await alice.shares.stop(in: "group") == .told)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1] == .off(sent[0].share))
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], sent[0]))
        #expect(positions[1].createdAt == start + 1)
        #expect(alice.kept.isEmpty)
        #expect(await alice.shares.own().isEmpty)
        #expect(await isGone())
        #expect(await alice.send() == nil)
    }

    @Test func aShareWithoutAPositionNeedsNoClosingEvent() async throws {
        try await alice.shares.start(in: "group")
        #expect(try await alice.shares.stop(in: "group") == .told)
        #expect(await events.isEmpty)
        #expect(alice.kept.isEmpty)
    }

    @Test func aStopWithoutANetworkIsNotLost() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(sendEventFailure: offline)
        await world.set(relaysRefuse: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.sharer("alice") == nil)
        world.pass(60)
        #expect(await alice.send() == nil)

        try await alice.restart()
        #expect(await alice.shares.own().isEmpty)
        // Each part goes once it can, alone.
        await world.set(relaysRefuse: false)
        await alice.shares.resume()
        #expect(await events.count == 2)
        #expect(await alice.sent.count == 1)
        #expect(alice.kept.count == 1)
        await alice.service.set(sendEventFailure: nil)
        await alice.shares.resume()
        #expect(await events.count == 2)
        #expect(await alice.sent.count == 2)
        #expect(alice.kept.isEmpty)
    }

    @Test func aStopGoesOnWhenItsCallerIsCancelled() async throws {
        try await alice.shares.start(in: "group")
        let step = HeldStep()
        await alice.service.onSendEvent { _ in await step.pass() }
        let stopped = Task { try await alice.shares.stop(in: "group") }
        #expect(await eventually { await step.isReached })
        stopped.cancel()
        await step.open()
        #expect(await eventually { alice.kept.isEmpty })
        #expect(await alice.sent.count == 2)
    }

    @Test func aClosingEventGoesAgainUntilEveryRelayTookIt() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await world.secondRelay.set(refuses: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        await alice.shares.resume()
        #expect(alice.kept.map(\.replaced.count) == [1])
        await world.secondRelay.set(refuses: false)
        world.pass(100)
        await alice.shares.resume()
        #expect(alice.kept.isEmpty)
        let positions = await world.secondRelay.events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))
        #expect(positions[1].createdAt == world.seconds)
        #expect(await alice.sent.count == 2)
    }

    @Test func anEndCountsAsToldOnlyOnceItIsPublished() async throws {
        try await alice.shares.start(in: "group")
        await alice.service.set(holdsBack: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        await alice.shares.resume()
        #expect(await alice.sent.count == 2)
        #expect(alice.kept.count == 1)
        await alice.service.dropHeld()
        await alice.shares.resume()
        #expect(await alice.sent.count == 3)
        #expect(alice.kept.count == 1)
        await alice.service.publishHeld()
        #expect(await eventually { alice.kept.isEmpty })
        #expect(await alice.sent.count == 3)
        #expect(await isGone())
    }

    @Test func whatIsLeftOfAStopWaitsForNoSend() async throws {
        try await alice.shares.start(in: "other")
        try await alice.shares.start(in: "group")
        await alice.service.set(sendEventFailure: offline)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        try await alice.rest()
        await alice.service.set(sendEventFailure: nil)
        let step = HeldStep()
        await alice.service.onCatchUp { await step.pass() }
        let sent = Task { await alice.send() }
        #expect(await eventually { await step.isReached })

        #expect(alice.kept.count == 2)
        await alice.push(.stateChanged)
        #expect(await eventually { alice.kept.count == 1 })
        await step.open()
        _ = await sent.value
    }

    @Test func whatIsLeftOfAStopIsGivenUpOnceItChangesNothing() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(sendEventFailure: offline)
        await world.set(relaysRefuse: true)
        try await alice.shares.stop(in: "group")
        // Leaves no look of the share's own under way.
        try await alice.restart()
        world.pass(day - 1)
        await alice.shares.resume()
        #expect(alice.kept.first?.replaced.count == 1)
        world.pass(1)
        let tries = Locked(0)
        await world.relay.onSend { _ in tries.change { $0 += 1 } }
        await alice.shares.resume()
        #expect(alice.kept.first?.replaced == [])
        #expect(tries.value == 0)
        world.now.value = (start + 7 * day) * 1000 - 1
        await alice.shares.resume()
        #expect(alice.kept.count == 1)
        world.now.value += 1
        await alice.shares.resume()
        #expect(alice.kept.isEmpty)
    }

    @Test func aStopAnswersAlsoWhenTheGroupCannotBeRead() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(failure: offline)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        #expect(await alice.shares.own().isEmpty)
        await alice.service.set(failure: nil)

        try await alice.shares.start(in: "group")
        await alice.service.set(failure: offline)
        alice.store.set(failure: offline)
        #expect(try await alice.shares.stop(in: "group") == .notKept)
        alice.store.set(failure: nil)
    }

    @Test func aStopThatCannotReadTheGroupSaysSo() async {
        await alice.service.set(failure: offline)
        await #expect(throws: offline) { try await alice.shares.stop(in: "group") }
    }

    @Test func aStopDoesNotWaitUntilTheGroupIsRead() async throws {
        try await alice.shares.start(in: "group")
        try await alice.rest()
        // One look at a time, so the stop's own waits behind this one.
        let step = HeldStep()
        let looks = Locked(0)
        await alice.service.onRoster {
            let look = looks.change {
                $0 += 1
                return $0
            }
            if look == 1 { await step.pass() }
        }
        let following = Task { try await alice.shares.follow("group") }
        #expect(await eventually { await step.isReached })
        let stopped = Task { try await alice.shares.stop(in: "group") }
        #expect(await eventually { await alice.sent.count == 2 })
        let sent = await alice.sent
        #expect(sent.last == .off(sent[0].share))
        await step.open()
        try await following.value
        #expect(try await stopped.value == .told)
        #expect(await alice.sent.count == 2)
    }

    @Test func thePositionGoesWhileTheGroupIsNotReachedAndTheOtherWayRound() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send(1)
        #expect(await isSeen(at: 1))
        #expect(await events.count == 2)
        try await alice.rest()

        let step = HeldStep()
        await alice.service.onSendEvent { _ in await step.pass() }
        let first = Task { try await alice.shares.stop(in: "group") }
        #expect(await eventually { await events.count == 3 })
        #expect(isClosing(await events[2], await alice.sent[0]))
        #expect(await alice.sent.count == 2)

        await alice.service.onSendEvent(nil)
        await world.relay.onSend { _ in await step.pass() }
        let second = Task { try await alice.shares.stop(in: "other") }
        #expect(await eventually { await alice.sent.count == 3 })
        let sent = await alice.sent
        #expect(sent[2] == .off(sent[1].share))
        #expect(await events.count == 3)
        await step.open()
        #expect(try await first.value == .told)
        #expect(try await second.value == .told)
        #expect(alice.kept.isEmpty)
    }

    @Test func aStartThatAStopOvertookIsNoFailure() async throws {
        let outcome = Locked<LocationShares.Stopped?>(nil)
        await alice.service.onSendEvent { event in
            guard event.kind == LocationShareNotice.onKind else { return }
            outcome.value = try? await alice.shares.stop(in: "group")
            await alice.service.set(sendEventFailure: offline)
        }
        try await alice.shares.start(in: "group")
        #expect(outcome.value == .told)
        #expect(alice.kept.isEmpty)
    }

    @Test func aStartAfterAStopThatIsUnderWayRunsOn() async throws {
        try await alice.shares.start(in: "group")
        let step = HeldStep()
        await alice.service.onSendEvent { if $0.kind == LocationShareNotice.offKind { await step.pass() } }
        let stopped = Task { try await alice.shares.stop(in: "group") }
        #expect(await eventually { await step.isReached })
        let hasAsked = Locked(false)
        await alice.service.onCatchUp { hasAsked.value = true }
        // The first share's end waits here too, so the new one starts once it is through.
        let started = Task { try await alice.shares.start(in: "group", until: start + 3600) }
        #expect(await eventually { hasAsked.value })
        await settle()
        #expect(await alice.shares.own().isEmpty)
        await step.open()
        #expect(try await stopped.value == .told)
        try await started.value
        #expect(await alice.shares.own() == [.init(groupID: "group", until: start + 3600)])
        #expect(await alice.sent.count == 3)
    }

    @Test func aStopInOneGroupLeavesAStartInAnotherAlone() async throws {
        await alice.service.onCatchUp { _ = try? await alice.shares.stop(in: "other") }
        try await alice.shares.start(in: "group")
        #expect(await alice.shares.own().count == 1)
    }

    // MARK: A stop on another device

    @Test func aStopOnTheComputerEndsTheShareOfThePhone() async throws {
        let computer = try await MapDevice(world, "alice")
        try await alice.shares.start(in: "group")
        await alice.send(1)
        #expect(try await computer.shares.stop(in: "group") == .told)
        #expect(await computer.sent == [.off(await alice.sent[0].share)])
        #expect(await eventually { alice.kept.isEmpty })
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))
        #expect(await alice.sent.count == 1)
        #expect(await isGone())

        // Nothing is left to stop.
        #expect(try await computer.shares.stop(in: "group") == .told)
        #expect(await computer.sent.count == 1)
        await computer.service.set(failure: offline)
        await #expect(throws: offline) { try await computer.shares.stop(in: "group") }
    }

    @Test func aStopOnAComputerWithoutANetworkIsNotLostEither() async throws {
        let computer = try await MapDevice(world, "alice")
        try await alice.shares.start(in: "group", until: start + 3600)
        await computer.service.set(sendEventFailure: offline)
        #expect(try await computer.shares.stop(in: "group") == .waiting)
        #expect(await computer.sharer("alice") == nil)
        #expect(await computer.shares.own().isEmpty)
        #expect(computer.kept.map(\.until) == [start + 3600])

        try await computer.restart()
        await computer.service.set(sendEventFailure: nil)
        await computer.shares.resume()
        #expect(await computer.sent == [.off(await alice.sent[0].share)])
        #expect(computer.kept.isEmpty)
        #expect(await eventually { alice.kept.isEmpty })
    }

    @Test func aStopTellsOfAShareElsewhereWhileThisDevicesOwnWaits() async throws {
        let tablet = try await MapDevice(world, "alice")
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(sendEventFailure: offline)
        await world.set(relaysRefuse: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        try await alice.rest()
        await alice.service.set(sendEventFailure: nil)
        await world.set(relaysRefuse: false)
        let step = await holdRelay()
        try await tablet.shares.start(in: "group")
        let hasStopped = Locked(false)
        let stopped = Task {
            defer { hasStopped.value = true }
            return try await alice.shares.stop(in: "group")
        }
        #expect(await eventually { await tablet.shares.own().isEmpty })
        #expect(!hasStopped.value)
        await step.open()
        #expect(try await stopped.value == .told)
    }

    @Test func aComputerThatCannotWriteStillStopsThePhone() async throws {
        let computer = try await MapDevice(world, "alice")
        computer.store.set(failure: offline)
        try await alice.shares.start(in: "group")
        #expect(try await computer.shares.stop(in: "group") == .told)
        try await alice.shares.start(in: "group")
        await computer.service.set(sendEventFailure: offline)
        // A restart would forget to tell the group.
        #expect(try await computer.shares.stop(in: "group") == .notKept)
        computer.store.set(failure: nil)
    }

    @Test func anotherMembersEndOfAShareEndsNothing() async throws {
        try await alice.shares.start(in: "group")
        let off = LocationShareNotice.off(await alice.sent[0].share)
        await alice.receive(off, from: "carol")
        try await alice.rest()
        #expect(await alice.send(1) == .sent)
        #expect(await alice.shares.own().count == 1)
        #expect(try await alice.shares.stop(in: "group") == .told)
        let sent = await alice.sent
        #expect(sent.count == 2)
        #expect(sent.last == off)
    }

    @Test func aStopThatCrossesAChangeOfKeyStillEndsTheShare() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        let first = await alice.sent[0]
        world.pass(60)
        await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        // The computer's 4841 reaches the others first and the phone only after its new 4840.
        await bob.receive(.off(first.share), from: "alice")
        #expect(await alice.send(2) == .sent)
        #expect(await isGone())
        await alice.receive(.off(first.share), from: "alice")
        #expect(await eventually { alice.kept.isEmpty })
        // With all of it read.
        try await bob.rest()
        #expect(await bob.sharer("alice") == nil)
        let sent = await alice.sent
        try #require(sent.count == 2)
        let last = try #require(await events.last)
        #expect(isClosing(last, sent[1]))
    }

    // MARK: Clocks

    @Test func aClockThatWasMovedAheadMakesNoStopSilent() async throws {
        try await alice.shares.start(in: "group", until: start + 3600)
        await alice.send(1)
        #expect(await isSeen(at: 1))
        try await alice.rest()
        alice.behind.value = 30 * day * 1000
        #expect(try await alice.shares.stop(in: "group") == .told)
        var sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1] == .off(sent[0].share))
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], sent[0]))
        #expect(positions[1].createdAt == start + 1)
        #expect(await isGone())

        alice.behind.value = 0
        let computer = try await MapDevice(world, "alice")
        try await alice.shares.start(in: "group", until: start + 3600)
        computer.behind.value = 30 * day * 1000
        #expect(try await computer.shares.stop(in: "group") == .told)
        sent = await alice.sent
        #expect(await computer.sent == [.off(sent[2].share)])
    }

    @Test(arguments: [false, true])
    func aStopThatFailedWithAClockMovedAheadIsTriedAgain(hasRestarted: Bool) async throws {
        try await alice.shares.start(in: "group", until: start + 3600, position: alice.here(1))
        try await alice.rest()
        alice.behind.value = 30 * day * 1000
        await alice.service.set(sendEventFailure: offline)
        await world.set(relaysRefuse: true)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        // Stops that the app does not know of any more, so that the next one has to say so again.
        if hasRestarted { try await alice.restart() }
        await alice.service.set(sendEventFailure: nil)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        await world.set(relaysRefuse: false)
        #expect(try await alice.shares.stop(in: "group") == .told)
        let sent = await alice.sent
        try #require(sent.count == 2)
        #expect(sent[1] == .off(sent[0].share))
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], sent[0]))
        #expect(alice.kept.isEmpty)
    }

    @Test func aPositionThatIsADayOldHoldsNoStopUp() async throws {
        // The relays have dropped it, and refuse what has expired.
        for relay in [world.relay, world.secondRelay] {
            await relay.onSend { [world] in if $0.expiration ?? 0 <= world.seconds { throw offline } }
        }
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(day + 1)
        #expect(try await alice.shares.stop(in: "group") == .told)
        #expect(alice.kept.isEmpty)
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))

        try await alice.shares.start(in: "group")
        await alice.send(2)
        world.pass(day + 1)
        // No look runs beside the sign-out, also none after a 4841, which would delete the key too.
        await alice.service.disband("group")
        try await alice.restart()
        #expect(try await alice.shares.stopAll().isEmpty)
    }

    // MARK: The share's own end

    @Test func atItsTimeAShareEndsAndItsPositionIsTakenAway() async throws {
        try await alice.shares.start(in: "group", until: start + 60)
        await alice.send(1)
        world.pass(60)
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.send(2) == .ended)
        #expect(alice.kept.isEmpty)
        #expect(await bob.sharer("alice") == nil)
        #expect(await events.count == 2)
        #expect(isClosing(await events[1], await alice.sent[0]))

        try await alice.shares.start(in: "group", until: start + 120)
        await alice.send(3)
        world.pass(60)
        await alice.shares.resume()
        #expect(alice.kept.isEmpty)
        #expect(await events.count == 4)
        #expect(isClosing(await events[3], await alice.sent[1]))
        // The group knows the end, so no 4841 goes.
        #expect(await alice.sent.count == 2)
    }

    @Test func noPositionIsDatedAtTheSharesEnd() async throws {
        try await alice.shares.start(in: "group", until: start + 60)
        world.pass(59)
        #expect(await alice.send(1) == .sent)
        world.pass(-30)
        #expect(await alice.send(2) == .ended)
        #expect(await events.count == 1)
    }

    @Test func aStopFromBeforeARestartTellsNobodyPastTheSharesEnd() async throws {
        try await alice.shares.start(in: "group", until: start + 60)
        await alice.service.set(sendEventFailure: offline)
        #expect(try await alice.shares.stop(in: "group") == .waiting)
        try await alice.restart()
        world.pass(60)
        await alice.service.set(sendEventFailure: nil)
        await alice.shares.resume()
        #expect(await alice.sent.count == 1)
        #expect(alice.kept.isEmpty)
    }

    // MARK: A device out of the group

    @Test func aRemovedDeviceStopsAndTellsTheGroupOnceItIsBack() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        try await alice.restart()
        await alice.service.set(isInGroup: false, "group")
        await alice.push(.stateChanged)
        #expect(await eventually { await events.count == 2 })
        let sent = await alice.sent
        #expect(isClosing(await events[1], sent[0]))
        await alice.shares.resume()
        #expect(await alice.shares.own().isEmpty)
        try #require(alice.kept.count == 1)
        #expect(alice.kept[0].replaced.isEmpty)
        #expect(alice.kept[0].current == nil)
        #expect(await alice.sent.count == 1)

        await alice.service.set(isInGroup: true, "group")
        await alice.push(.stateChanged)
        #expect(await eventually { alice.kept.isEmpty })
        #expect(await alice.sent.last == .off(sent[0].share))
        #expect(await isGone())
        #expect(await alice.send() == nil)
    }

    @Test func aRemovalLearnedBeforeASendEndsTheShareToo() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        world.pass(60)
        await alice.service.set(isInGroup: false, "group")
        #expect(await alice.send(2) == .ended)
        let positions = await events
        try #require(positions.count == 2)
        #expect(isClosing(positions[1], await alice.sent[0]))
        #expect(await alice.shares.own().isEmpty)
    }

    @Test func aDeviceThatLeftTheGroupEndsItsShareAlsoWhenTheGroupCannotBeRead() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.receive(AnnouncedShare(5).on(), from: "bob")
        #expect(await eventually { await alice.sharer("bob") != nil })
        await alice.service.set(failure: offline)
        await alice.push(.ended)
        #expect(await eventually { await alice.shares.sharers(in: "group").isEmpty })
        #expect(await eventually { await events.count == 2 })
        #expect(isClosing(await events[1], await alice.sent[0]))
        #expect(await alice.shares.own().isEmpty)
        await alice.service.set(failure: nil)
    }

    @Test func aRemovalEndsTheShareAlsoWhereThisDeviceIsBackAlready() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await settle()
        await alice.push(.ended)
        #expect(await eventually { await alice.shares.own().isEmpty })
        #expect(await eventually { alice.kept.isEmpty })
        let sent = await alice.sent
        #expect(sent.count == 2)
        #expect(sent.last == .off(sent[0].share))
        #expect(await events.count == 2)

        // One that was started since runs on, and one that was starting then does not.
        try await alice.shares.start(in: "group")
        await alice.push(.stateChanged)
        await settle()
        #expect(await alice.send(2) == .sent)
        await alice.service.onSendEvent { if $0.kind == LocationShareNotice.offKind { await takeOut() } }
        await #expect(throws: KannuError.notReady) { try await alice.shares.start(in: "group") }
        await alice.service.onSendEvent(nil)
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.sent.count == 4)
    }

    @Test func aRemovalInTheMiddleOfASendStopsIt() async throws {
        try await alice.shares.start(in: "group")
        await alice.service.onCatchUp { await takeOut() }
        #expect(await alice.send() == .ended)
        #expect(await events.isEmpty)
    }

    @Test func aLookThatBeganBeforeThisDeviceLeftDoesNotBringItBack() async throws {
        try await alice.shares.start(in: "group")
        await alice.receive(AnnouncedShare(5).on(), from: "bob")
        #expect(await eventually { await alice.sharer("bob") != nil })
        try await alice.rest()
        #expect(await alice.sharer("bob") != nil)
        await alice.service.onRoster {
            await alice.service.set(rosterFailure: offline, ofGroup: "group")
            await alice.push(.ended)
            #expect(await eventually { await alice.shares.own().isEmpty })
        }
        try await alice.shares.follow("group")
        #expect(await alice.shares.own().isEmpty)
        #expect(await alice.shares.sharers(in: "group").isEmpty)
    }

    @Test(arguments: [false, true])
    func aStartThatWaitedThroughARemovalSharesNothing(isAccepted: Bool) async throws {
        try await alice.shares.start(in: "other")
        let step = HeldStep()
        await alice.service.onCatchUp { await step.pass() }
        let sent = Task { await alice.send(1) }
        #expect(await eventually { await step.isReached })
        let started = Task { try await alice.shares.start(in: "group") }
        // Begun, and behind the send.
        await settle()
        // The person asked from before the invitation that puts this device back.
        if isAccepted { await alice.shares.endBeforeAccepting("group") } else { await takeOut() }
        await step.open()
        _ = await sent.value
        if isAccepted {
            try await started.value
        } else {
            await #expect(throws: KannuError.notReady) { try await started.value }
        }
        #expect(await alice.shares.own().count == 1)
        #expect(await alice.sent.count == 1)
    }

    // MARK: A disbanded group

    @Test func aGroupThatMarmotSaysIsDisbandedEndsTheShareAtOnce() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.disband("group")
        await alice.push(.ended)
        #expect(await eventually { await alice.shares.own().isEmpty })
        #expect(await eventually { alice.kept.isEmpty })
        #expect(await events.count == 2)
        #expect(isClosing(await events[1], await alice.sent[0]))
        // MarmotKit can say it again at the next start.
        try await alice.restart()
        await alice.push(.ended)
        #expect(await alice.send() == nil)
        #expect(await alice.sent.count == 1)
        #expect(await events.count == 2)
    }

    // What MarmotKit says of a disbanded group can be missed.

    @Test func aWakeKeepsNothingOfAShareInADisbandedGroup() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.disband("group")
        try await alice.restart()
        await alice.shares.resume()
        #expect(await alice.shares.own().isEmpty)
        #expect(alice.kept.isEmpty)
        #expect(await alice.sent.count == 1)
        #expect(await events.count == 2)
        #expect(isClosing(await events[1], await alice.sent[0]))
    }

    @Test func noShareStartsInADisbandedGroupAndOneThatRunsThereEnds() async throws {
        try await alice.shares.start(in: "group")
        await alice.service.disband("group")
        let asked = await alice.service.catchUps.count
        await #expect(throws: KannuError.notReady) { try await alice.shares.start(in: "group") }
        #expect(await alice.shares.own().isEmpty)
        #expect(alice.kept.isEmpty)
        #expect(await alice.sent.count == 1)
        #expect(await alice.service.catchUps.count == asked)
    }

    @Test func aSendEndsTheShareInADisbandedGroupAndAsksNoRelayForIt() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send(1)
        world.pass(60)
        await alice.service.disband("group")
        #expect(await alice.shares.send(alice.here(2)) == ["group": .ended, "other": .sent])
        #expect(await alice.service.catchUps.last == ["other"])
        #expect(alice.kept.map(\.groupID) == ["other"])
        #expect(await alice.sent.count == 2)
        #expect(await events.count == 4)
        #expect(isClosing(await events[3], await alice.sent[0]))
    }

    @Test func aGroupDisbandedWhileTheRelaysAreAskedGetsNoPosition() async throws {
        try await alice.shares.start(in: "group")
        await alice.service.onCatchUp { await alice.service.disband("group") }
        #expect(await alice.send(1) == .noAnswer)
        #expect(await events.isEmpty)
        world.pass(60)
        #expect(await alice.send(1) == .ended)
        #expect(alice.kept.isEmpty)
    }

    // MARK: Signing out

    @Test func signingOutEndsEveryShareOfThisDevice() async throws {
        let tablet = try await MapDevice(world, "alice")
        try await alice.shares.start(in: "group")
        await alice.send(1)
        try await tablet.shares.start(in: "other")
        #expect(try await alice.shares.stopAll().isEmpty)
        #expect(await alice.sent.map(\.type) == [.on, .off])
        #expect(await events.count == 2)
        #expect(alice.kept.isEmpty)
        #expect(await tablet.shares.own().count == 1)
    }

    @Test func signingOutWaitsNoLongerThanItsLimit() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        let step = await holdRelay()
        let signedOut = Task { try await alice.shares.stopAll(within: .milliseconds(100)) }
        #expect(await ends(signedOut))
        #expect(alice.kept.isEmpty)
        await step.open()
        #expect(try await signedOut.value == ["group"])
        await alice.shares.close()
        #expect(alice.kept.isEmpty)
        #expect(LocationShares.signOutLimit == .seconds(10))
    }

    @Test func signingOutWithoutANetworkNamesTheGroupsAndDeletesTheKeys() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send(1)
        try await alice.shares.stop(in: "other")
        await world.set(relaysRefuse: true)
        #expect(try await alice.shares.stopAll() == ["group"])
        #expect(alice.kept.isEmpty)
    }

    @Test func aSignOutThatCannotDeleteTheKeysSaysSo() async throws {
        try await alice.shares.start(in: "group")
        alice.store.set(failure: offline)
        await #expect(throws: offline) { try await alice.shares.stopAll() }
        #expect(await alice.shares.own().isEmpty)
        alice.store.set(failure: nil)
    }

    // MARK: A stop that cannot be kept

    @Test func aStopThatCannotBeKeptIsSaidAndTriedAgain() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(sendEventFailure: offline)
        alice.store.set(failure: offline)
        #expect(try await alice.shares.stop(in: "group") == .notKept)
        #expect(await alice.shares.own().isEmpty)
        alice.store.set(failure: nil)
        #expect(alice.kept.map(\.hasEnded) == [false])
        await alice.shares.resume()
        #expect(alice.kept.map(\.hasEnded) == [true])

        try await alice.restart()
        #expect(await alice.shares.own().isEmpty)
        await alice.service.set(sendEventFailure: nil)
        await alice.shares.resume()
        #expect(await alice.sent.count == 2)
        #expect(alice.kept.isEmpty)
    }

    /// Something the app does after a stop that could not be written down.
    enum Later: CaseIterable { case send, start, stop, resume, close }

    /// Whether the group was told all the same, after which nothing of the share is left to keep.
    @Test(arguments: Later.allCases, [true, false])
    func everyLaterStepTriesToKeepAStop(_ step: Later, isTold: Bool) async throws {
        try await alice.shares.start(in: "group")
        if !isTold { await alice.service.set(sendEventFailure: offline) }
        alice.store.set(failure: offline)
        #expect(try await alice.shares.stop(in: "group") == .notKept)
        alice.store.set(failure: nil)
        switch step {
        case .send: await alice.send()
        case .start: try await alice.shares.start(in: "other", until: start)
        case .stop: try await alice.shares.stop(in: "other")
        case .resume: await alice.shares.resume()
        case .close: await alice.shares.close()
        }
        #expect(alice.kept.map(\.hasEnded) == (isTold ? [] : [true]))
    }

    @Test func onAFullDiskAStoppedShareDoesNotRunAgain() async throws {
        try await alice.shares.start(in: "group")
        await alice.service.set(sendEventFailure: offline)
        alice.store.set(isFull: true)
        #expect(try await alice.shares.stop(in: "group") == .notKept)
        #expect(alice.kept.isEmpty)
        // The rest of the stop is still known, and kept once there is room.
        alice.store.set(isFull: false)
        await alice.shares.resume()
        #expect(alice.kept.map(\.hasEnded) == [true])
    }

    @Test func aStopThatMarmotHoldsBackIsHeededAfterARestart() async throws {
        try await alice.shares.start(in: "group")
        await alice.send(1)
        await alice.service.set(holdsBack: true)
        alice.store.set(failure: offline)
        #expect(try await alice.shares.stop(in: "group") == .notKept)
        let before = await events.count
        // An app that was killed: nothing more is saved.
        alice.store.set(failure: nil)
        let older = alice.kept
        #expect(older.map(\.hasEnded) == [false])
        await alice.shares.close()
        alice.store = FakeLocationShareStore(older)
        try await alice.restart()
        world.pass(60)
        #expect(await alice.send(2) == .ended)
        #expect(await alice.shares.own().isEmpty)
        let sent = await alice.sent
        for event in await events[before...] { #expect(isClosing(event, sent[0])) }
        #expect(sent.count == 2)
        await alice.service.publishHeld()
        #expect(await eventually { alice.kept.isEmpty })
    }

    // MARK: Accepting an invitation

    @Test func acceptingAnInvitationEndsAShareFromBeforeIt() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.send(1)
        // Taken out and invited again while the app was closed.
        try await alice.restart()
        let told = await ToldChanges(alice.shares)
        await alice.shares.endBeforeAccepting("group")
        #expect(await eventually { told.all == ["group"] })
        #expect(await alice.shares.own() == [.init(groupID: "other")])
        #expect(alice.kept.first?.hasEnded == true)
        #expect(await alice.sent.count == 2)
        #expect(await events.count == 2)
        await alice.shares.resume()
        let sent = await alice.sent
        try #require(sent.count == 3)
        #expect(sent[2] == .off(sent[0].share))
        #expect(await events.count == 3)
        #expect(isClosing(await events[2], sent[0]))
        #expect(alice.kept.count == 1)

        try await alice.shares.start(in: "group")
        await alice.shares.resume()
        world.pass(60)
        #expect(await alice.send(2) == .sent)
        #expect(await alice.shares.own().count == 2)
    }

    @Test func acceptingWaitsForNoSend() async throws {
        try await alice.shares.start(in: "group")
        let step = HeldStep()
        await alice.service.onCatchUp { await step.pass() }
        let sent = Task { await alice.send(1) }
        #expect(await eventually { await step.isReached })
        #expect(await ends(Task { await alice.shares.endBeforeAccepting("group") }))
        #expect(await alice.shares.own().isEmpty)
        await step.open()
        #expect(await sent.value == .ended)
        #expect(await events.isEmpty)
    }

    @Test func acceptingWaitsForNothingAndFailsNever() async throws {
        try await alice.shares.start(in: "group")
        alice.store.set(failure: offline)
        // A send that is under way.
        await alice.service.onCatchUp { await alice.shares.endBeforeAccepting("group") }
        #expect(await alice.send() == .ended)
        await alice.service.onCatchUp(nil)
        #expect(await events.isEmpty)
        #expect(await alice.shares.own().isEmpty)
        alice.store.set(failure: nil)
        await alice.shares.resume()
        #expect(alice.kept.isEmpty)
    }

    // MARK: One group among others

    @Test func aGroupThatCannotBeReadHoldsUpNoOther() async throws {
        try await alice.shares.start(in: "group")
        try await alice.shares.start(in: "other")
        await alice.service.set(rosterFailure: offline, ofGroup: "group")
        #expect(await alice.shares.send(alice.here()) == ["group": .failed, "other": .sent])
        #expect(await events.count == 1)
        #expect(opened(await events[0], await alice.sent[1]) != nil)

        await alice.service.set(failure: offline)
        world.pass(60)
        #expect(await alice.send() == .noAnswer)
    }
}
