import Foundation
@testable import KannuCore

/// A relay in memory. What one transport sends reaches every transport open for that room,
/// the sender's own too, as a relay delivers it: once each, and only whole and signed.
actor FakeGuestRelay {
    private struct Subscriber {
        let roomID: String
        let feed: AsyncStream<GuestRoomEvent>.Continuation
        var filter = GuestEventFilter()
    }

    private var subscribers: [UUID: Subscriber] = [:]
    /// Every event the relay took, in order.
    private(set) var events: [GuestRoomEvent] = []
    private var refuses = false
    /// The events that wait as long as they are in it, by the order they came in, as at a relay that
    /// answers late.
    private var held = 0..<0
    private(set) var waiting = 0
    private var arrived = 0

    /// Makes a transport wait while it opens, until it is false again.
    private var holdsOpening = false
    private(set) var opening = 0

    func set(refuses: Bool) { self.refuses = refuses }
    func set(holdsOpening: Bool) { self.holdsOpening = holdsOpening }
    func set(holds: Bool) { held = holds ? 1..<Int.max : 0..<0 }
    func hold(_ numbers: Range<Int>) { held = numbers }
    var subscriberCount: Int { subscribers.count }

    func subscribe(_ id: UUID, roomID: String) async -> AsyncStream<GuestRoomEvent> {
        opening += 1
        while holdsOpening { try? await Task.sleep(for: .milliseconds(5)) }
        opening -= 1
        subscribers[id]?.feed.finish()
        let (stream, feed) = AsyncStream.makeStream(of: GuestRoomEvent.self)
        subscribers[id] = Subscriber(roomID: roomID, feed: feed)
        return stream
    }

    func unsubscribe(_ id: UUID) {
        subscribers.removeValue(forKey: id)?.feed.finish()
    }

    func carry(_ event: GuestRoomEvent) async throws {
        waiting += 1
        arrived += 1
        let number = arrived
        while held.contains(number) { try? await Task.sleep(for: .milliseconds(5)) }
        waiting -= 1
        if refuses { throw KannuError.guestRelaysUnreachable }
        events.append(event)
        // The tests' devices have clocks of their own, so an event counts as one of now.
        let now = Date(timeIntervalSince1970: Double(event.createdAt))
        for id in Array(subscribers.keys) {
            guard let roomID = subscribers[id]?.roomID,
                subscribers[id]?.filter.takes(event, roomID: roomID, now: now) == true
            else { continue }
            subscribers[id]?.feed.yield(event)
        }
    }
}

struct FakeGuestRoomTransport: GuestRoomTransport {
    let relay: FakeGuestRelay
    private let id = UUID()

    init(relay: FakeGuestRelay) { self.relay = relay }

    func open(roomID: String) async -> AsyncStream<GuestRoomEvent> {
        await relay.subscribe(id, roomID: roomID)
    }

    func send(_ event: GuestRoomEvent) async throws {
        try await relay.carry(event)
    }

    func close() async {
        await relay.unsubscribe(id)
    }
}
