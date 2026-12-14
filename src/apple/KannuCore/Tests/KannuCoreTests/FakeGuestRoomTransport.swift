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

    func set(refuses: Bool) { self.refuses = refuses }
    var subscriberCount: Int { subscribers.count }

    func subscribe(_ id: UUID, roomID: String) -> AsyncStream<GuestRoomEvent> {
        subscribers[id]?.feed.finish()
        let (stream, feed) = AsyncStream.makeStream(of: GuestRoomEvent.self)
        subscribers[id] = Subscriber(roomID: roomID, feed: feed)
        return stream
    }

    func unsubscribe(_ id: UUID) {
        subscribers.removeValue(forKey: id)?.feed.finish()
    }

    func carry(_ event: GuestRoomEvent) throws {
        if refuses { throw KannuError.guestRelaysUnreachable }
        events.append(event)
        for id in Array(subscribers.keys) {
            guard let roomID = subscribers[id]?.roomID, subscribers[id]?.filter.takes(event, roomID: roomID) == true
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
