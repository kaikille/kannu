import Foundation
import Testing
@testable import KannuCore

/// The real transport's connections, against relays on this machine's own address.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct PositionTransportTests {
    private let share = AnnouncedShare(3)
    private let event = AnnouncedShare(3).event(1, MapWorld.start)

    /// The relays of a test, which would close with their last use in it.
    private let running = Locked<[LoopbackRelay]>([])

    private func transport(_ relays: LoopbackRelay..., limit: Duration = .seconds(20)) -> RelayPositionTransport {
        running.change { $0 += relays }
        return RelayPositionTransport(relays: relays.map(\.url), sendLimit: limit, retryDelay: .milliseconds(20))
    }

    private nonisolated static func answer(_ id: String, _ isTaken: Bool, _ reason: String = "") -> String {
        #"["OK","\#(id)",\#(isTaken),"\#(reason)"]"#
    }

    private func relay(_ isTaken: Bool, _ reason: String = "") async throws -> LoopbackRelay {
        let id = event.id
        return try await LoopbackRelay { _ in [Self.answer(id, isTaken, reason)] }
    }

    @Test func aPositionGoesToEveryRelayAndOneIsEnough() async throws {
        let (taking, silent) = (try await relay(true), try await LoopbackRelay())
        let transport = transport(taking, silent)
        try await transport.send(event, reach: .one)
        #expect(taking.received == [event.frame])
        #expect(await eventually { silent.received == [event.frame] })
    }

    @Test func aClosingEventNeedsEveryRelay() async throws {
        let (first, second, refusing) = (try await relay(true), try await relay(true), try await relay(false, "error: x"))
        try await transport(first, second).send(event, reach: .all)
        #expect(first.received == [event.frame])
        #expect(second.received == [event.frame])
        await #expect(throws: KannuError.self) { try await transport(first, refusing).send(event, reach: .all) }
        try await transport(first, refusing).send(event, reach: .one)
    }

    @Test(arguments: ["duplicate: already have this event", "replaced: have newer event"])
    func aRelayThatHasTheEventOrALaterOneCountsAsOneThatTookIt(reason: String) async throws {
        let relay = try await relay(false, reason)
        try await transport(relay).send(event, reach: .all)
    }

    @Test(arguments: ["invalid: event expired", "blocked: duplicate:", "auth-required: sign in", ""])
    func anyOtherRefusalIsOne(reason: String) async throws {
        let relay = try await relay(false, reason)
        await #expect(throws: KannuError.self) { try await transport(relay).send(event, reach: .one) }
    }

    @Test func aRefusedDateIsToldApartFromAnyOtherRefusal() async throws {
        let late = try await relay(false, "invalid: created_at too late")
        let (refusing, taking) = (try await relay(false, "error: x"), try await relay(true))
        await #expect(throws: PositionDateRefused.self) {
            try await transport(late, refusing).send(event, reach: .one)
        }
        await #expect(throws: KannuError.self) { try await transport(refusing).send(event, reach: .one) }
        try await transport(late, taking).send(event, reach: .one)
    }

    @Test func anAnswerToAnotherEventIsNone() async throws {
        let relay = try await LoopbackRelay { _ in [Self.answer(String(repeating: "0", count: 64), true)] }
        await #expect(throws: KannuError.self) {
            try await transport(relay, limit: .milliseconds(300)).send(event, reach: .one)
        }
    }

    @Test func aSendWaitsNoLongerThanItsLimit() async throws {
        let (taking, silent) = (try await relay(true), try await LoopbackRelay())
        let transport = transport(taking, silent, limit: .milliseconds(300))
        await #expect(throws: KannuError.self) { try await transport.send(event, reach: .all) }
        #expect(await eventually { silent.openCount == 0 })
    }

    @Test func aRelayThatIsNotThereHoldsNoPositionUp() async throws {
        let taking = try await relay(true)
        running.value = [taking]
        // Nothing listens on the port of the discard service.
        let transport = RelayPositionTransport(relays: ["ws://127.0.0.1:9", taking.url], sendLimit: .seconds(20))
        try await transport.send(event, reach: .one)
        await #expect(throws: KannuError.self) { try await transport.send(event, reach: .all) }
    }

    @Test func aRelaysChallengeIsNeverAnswered() async throws {
        let id = event.id
        let relay = try await LoopbackRelay(greeting: #"["AUTH","challenge"]"#) { _ in
            [Self.answer(id, false, "auth-required: sign in"), #"["AUTH","again"]"#]
        }
        let transport = transport(relay)
        await #expect(throws: KannuError.self) { try await transport.send(event, reach: .one) }
        await transport.subscribe(to: [share.author.publicKey]) { _ in }
        #expect(await eventually { relay.received.count == 2 })
        relay.push(#"["AUTH","once more"]"#)
        await settle()
        #expect(relay.received == [event.frame, PositionEvent.request([share.author.publicKey])])
    }

    @Test func everyRelayIsAskedAndHandsItsEventsOver() async throws {
        let frame = event.frame.replacing(#"["EVENT","#, with: #"["EVENT","kannu","#)
        let (first, second) = (try await LoopbackRelay { _ in [frame] }, try await LoopbackRelay())
        let transport = transport(first, second)
        let seen = Locked<[PositionEvent]>([])
        await transport.subscribe(to: [share.author.publicKey]) { event in seen.change { $0.append(event) } }
        #expect(await eventually { seen.value.count == 1 })
        #expect(seen.value.first?.id == event.id)
        #expect(seen.value.first?.open(key: share.key) == event.open(key: share.key))
        let request = PositionEvent.request([share.author.publicKey])
        #expect(await eventually { second.received == [request] })
        #expect(first.received == [request])
        second.push(frame)
        #expect(await eventually { seen.value.count == 2 })
    }

    @Test func theNextAuthorsTakeThePlaceOfTheLast() async throws {
        let relay = try await LoopbackRelay()
        let transport = transport(relay)
        let (first, second) = (share.author.publicKey, AnnouncedShare(4).author.publicKey)
        await transport.subscribe(to: [first]) { _ in }
        #expect(await eventually { relay.received.count == 1 })
        await transport.subscribe(to: [second]) { _ in }
        #expect(await eventually { relay.received == [PositionEvent.request([first]), PositionEvent.request([second])] })
        #expect(await eventually { relay.openCount == 1 })
        await transport.subscribe(to: []) { _ in }
        #expect(await eventually { relay.openCount == 0 })
        await settle()
        #expect(relay.visits == 2)
    }

    @Test func aRelayThatDroppedTheConnectionIsAskedAgain() async throws {
        let relay = try await LoopbackRelay()
        let transport = transport(relay)
        await transport.subscribe(to: [share.author.publicKey]) { _ in }
        #expect(await eventually { relay.received.count == 1 })
        relay.dropEveryone()
        #expect(await eventually { relay.received.count == 2 })
        // As does one that ends the subscription.
        relay.push(#"["CLOSED","kannu","error: shutting down"]"#)
        #expect(await eventually { relay.received.count == 3 })
        #expect(Set(relay.received).count == 1)
    }

    @Test func aRelayThatTakesTheConnectionAndSaysNothingIsAskedAgain() async throws {
        let relay = try await LoopbackRelay(speaks: false)
        let transport = transport(relay, limit: .milliseconds(200))
        await transport.subscribe(to: [share.author.publicKey]) { _ in }
        #expect(await eventually { relay.visits == 3 })
    }

    @Test func aClosedTransportSendsAndAsksNothing() async throws {
        let relay = try await LoopbackRelay()
        let transport = transport(relay)
        await transport.subscribe(to: [share.author.publicKey]) { _ in }
        let sent = Task { try await transport.send(event, reach: .one) }
        #expect(await eventually { relay.received.count == 2 })
        await transport.close()
        await #expect(throws: KannuError.self) { try await sent.value }
        #expect(await eventually { relay.openCount == 0 })
        await #expect(throws: KannuError.self) { try await transport.send(event, reach: .one) }
        await transport.subscribe(to: [share.author.publicKey]) { _ in }
        await settle()
        #expect(relay.visits == 2)
    }

    @Test func aTransportNobodyHoldsAsksNoMore() async throws {
        let relay = try await LoopbackRelay()
        var transport: RelayPositionTransport? = transport(relay)
        await transport?.subscribe(to: [share.author.publicKey]) { _ in }
        #expect(await eventually { relay.received.count == 1 })
        transport = nil
        #expect(await eventually { relay.openCount == 0 })
        await settle()
        #expect(relay.visits == 1)
    }

    @Test func aRefusalIsLoggedByItsFirstWordAlone() {
        #expect(RelayPositionTransport.named("blocked: \(event.pubkey) may not write") == "blocked")
        #expect(RelayPositionTransport.named(event.pubkey) == "something else")
    }
}
