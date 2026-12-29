import Foundation
import Testing
@testable import KannuCore

/// A stop and a sign-out in every wait of a start and of a send: nothing runs on after either.
@MainActor
@Suite(.timeLimit(.minutes(2))) struct CrossedSharesTests {
    enum Work: CaseIterable { case firstStart, positionedStart, secondStart, send }
    enum Wait: CaseIterable { case catchUp, group, relay }

    struct Crossing: Sendable, CustomTestStringConvertible {
        let work: Work
        let wait: Wait
        let isSignOut: Bool
        var testDescription: String { "\(isSignOut ? "signed out" : "stopped") in \(wait) of \(work)" }
    }

    nonisolated static let crossings = Work.allCases.flatMap { work in
        Wait.allCases.flatMap { wait in
            [false, true].map { Crossing(work: work, wait: wait, isSignOut: $0) }
        }
    }
    // A first start has no position to take away.
    .filter { $0.work != .firstStart || $0.wait != .relay }

    /// Lets the count-th call that comes by wait until it is released.
    private actor Hold {
        private var left: Int
        /// Whether what waits here is itself the end of a share.
        private(set) var isEnding = false
        private(set) var isReached = false
        private let step = HeldStep()

        init(_ count: Int) { left = count }

        func pass(isEnding: Bool = false) async {
            left -= 1
            guard left == 0 else { return }
            self.isEnding = isEnding
            isReached = true
            await step.pass()
        }

        func release() async { await step.open() }
    }

    /// Every key that was in the store at any time.
    private nonisolated static func keys(in store: FakeLocationShareStore) -> Set<String> {
        Set(store.saved.joined().flatMap { [$0.current].compactMap(\.self) + $0.replaced }.map(\.key))
    }

    private nonisolated static func opened(_ event: PositionEvent, _ store: FakeLocationShareStore) -> OpenedPosition? {
        keys(in: store).lazy.compactMap { event.open(key: $0) }.first
    }

    /// The positions that the relay would hand to whoever asks.
    private static func openPositions(_ device: MapDevice) async -> Int {
        var newest: [String: PositionEvent] = [:]
        for event in await device.world.relay.events
        where newest[event.pubkey].map({ $0.createdAt < event.createdAt }) ?? true { newest[event.pubkey] = event }
        return newest.values.filter { opened($0, device.store) != .end }.count
    }

    private static func expectNothingTwice(_ device: MapDevice, _ at: Comment) async {
        let notices = await device.sent.map(\.content)
        #expect(await device.service.sentEvents.count == notices.count, at)
        #expect(Set(notices).count == notices.count, at)
        let closed = await device.world.relay.events.filter { opened($0, device.store) == .end }.map(\.pubkey)
        #expect(Set(closed).count == closed.count, at)
    }

    /// False once the work has fewer than count waits of that kind.
    private func cross(_ crossing: Crossing, _ count: Int) async throws -> Bool {
        let at: Comment = "wait \(count)"
        let world = MapWorld()
        let alice = try await MapDevice(world, "alice")
        let bob = try await MapDevice(world, "bob")
        try await bob.shares.follow("group")
        if crossing.work == .secondStart || crossing.work == .send {
            try await alice.shares.start(in: "group")
            await alice.send(1)
            world.pass(60)
            await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        }

        let hold = Hold(count)
        let store = alice.store
        switch crossing.wait {
        case .catchUp: await alice.service.onCatchUp { await hold.pass() }
        case .group:
            await alice.service.onSendEvent { await hold.pass(isEnding: $0.kind == LocationShareNotice.offKind) }
        case .relay: await world.relay.onSend { await hold.pass(isEnding: Self.opened($0, store) == .end) }
        }
        let isDone = Locked(false)
        let work = Task {
            defer { isDone.value = true }
            switch crossing.work {
            case .send: await alice.send(2)
            case .positionedStart: try await alice.shares.start(in: "group", position: alice.here(2))
            case .firstStart, .secondStart: try await alice.shares.start(in: "group")
            }
        }
        #expect(await eventually { if isDone.value { true } else { await hold.isReached } }, at)
        guard await hold.isReached else {
            try await work.value
            return false
        }

        let end = Task {
            if crossing.isSignOut {
                _ = try await alice.shares.stopAll()
            } else {
                try await alice.shares.stop(in: "group")
            }
        }
        // The end waits only for what ends a share already.
        if await hold.isEnding { await settle() } else { #expect(await ends(end), at) }
        await hold.release()
        try await end.value
        try await work.value

        #expect(await alice.shares.own().isEmpty, at)
        #expect(await eventually { alice.kept.isEmpty }, at)
        #expect(await eventually { await Self.openPositions(alice) == 0 }, at)
        #expect(await eventually { await bob.sharer("alice") == nil }, at)
        await Self.expectNothingTwice(alice, at)
        world.pass(60)
        let sent = await world.relay.events.count
        #expect(await alice.send() == nil, at)
        #expect(await world.relay.events.count == sent, at)
        // The next start is another matter, but none comes after signing out.
        try await alice.shares.start(in: "group")
        #expect(await alice.shares.own().count == (crossing.isSignOut ? 0 : 1), at)
        return true
    }

    @Test(arguments: crossings)
    func nothingRunsOnAfterTheEnd(_ crossing: Crossing) async throws {
        var count = 1
        while try await cross(crossing, count) { count += 1 }
        #expect(count > 1)
    }
}
