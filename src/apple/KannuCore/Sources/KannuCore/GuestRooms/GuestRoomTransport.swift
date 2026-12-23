import Foundation

/// What carries a guest room's events between its devices. `RelayGuestRoomTransport` is the
/// real one, over Nostr relays; tests use a fake. One transport serves one stay in one room.
public protocol GuestRoomTransport: Sendable {
    /// Starts taking the room's events, from 60 seconds back. The stream gives an event dated
    /// within 120 seconds of now once, and any other maybe more often, with its id and signature
    /// checked, and ends at `close`.
    func open(roomID: String) async -> AsyncStream<GuestRoomEvent>
    /// Returns once one relay took the event. Throws `KannuError.guestRelaysUnreachable`
    /// when none did.
    func send(_ event: GuestRoomEvent) async throws
    func close() async
}

/// Lets an event of the room through once, and only whole and signed. One dated too far from
/// now comes through each time: the room acts only on a leave then, and a second one changes
/// nothing.
struct GuestEventFilter {
    /// How far from now a host acts on an event.
    static let maxEventAge: TimeInterval = 120

    /// By the id of an event, the time it is dated.
    private(set) var seen: [String: Int] = [:]
    private var sweptAt: TimeInterval = 0

    mutating func takes(_ event: GuestRoomEvent, roomID: String, now: Date) -> Bool {
        guard seen[event.id] == nil, event.isSound(inRoom: roomID) else { return false }
        let now = now.timeIntervalSince1970
        guard abs(now - Double(event.createdAt)) <= Self.maxEventAge else { return true }
        // Anybody can fill it with events under a key of their own. Kept twice as long as an
        // event is acted on, for a clock that is set back a little.
        if abs(now - sweptAt) >= Self.maxEventAge {
            seen = seen.filter { abs(now - Double($0.value)) <= 2 * Self.maxEventAge }
            sweptAt = now
        }
        seen[event.id] = event.createdAt
        return true
    }
}

/// What a relay says about a room, as far as a device needs it.
enum GuestRelayMessage {
    case event(GuestRoomEvent)
    /// Whether the relay took an event of this device.
    case answer(id: String, took: Bool, reason: String)
    /// The relay ended the subscription.
    case closed

    init?(_ text: String) {
        guard let message = GuestJSON(text.utf8)?.array else { return nil }
        switch message.first?.text(upTo: 6) {
        case "EVENT":
            guard message.count == 3, let event = GuestRoomEvent(message[2]) else { return nil }
            self = .event(event)
        case "OK":
            guard message.count >= 3, let id = message[1].text, GuestSignal.isKey(id), let took = message[2].bool
            else { return nil }
            self = .answer(id: id, took: took, reason: message.last?.text ?? "")
        case "CLOSED": self = .closed
        default: return nil
        }
    }
}

/// A guest room's events over every relay of a list at once: each event goes to all that are
/// connected, and arrives from whichever delivers it first.
public actor RelayGuestRoomTransport: GuestRoomTransport {
    /// How far back a relay is asked for events.
    public static let maxEventAge: TimeInterval = 60

    private let relays: [URL]
    private let session: URLSession
    private let takeTimeout: Duration
    private let retryDelay: Duration
    private let pingInterval: Duration

    private var roomID: String?
    private var feed: AsyncStream<GuestRoomEvent>.Continuation?
    private var filter = GuestEventFilter()
    private var connections: [Task<Void, Never>] = []
    /// The relays that took this stay's subscription.
    private var sockets: [URL: URLSessionWebSocketTask] = [:]
    private var pending: [String: Pending] = [:]

    private struct Pending {
        let frame: String
        let done: CheckedContinuation<Bool, Never>
        var refused: Set<URL> = []
    }

    public init(
        relays: [String] = KannuConfiguration.defaultGuestRelays, session: URLSession = .shared,
        takeTimeout: Duration = .seconds(10), retryDelay: Duration = .seconds(2), pingInterval: Duration = .seconds(30)
    ) {
        self.relays = relays.compactMap(URL.init(string:))
        self.session = session
        self.takeTimeout = takeTimeout
        self.retryDelay = retryDelay
        self.pingInterval = pingInterval
    }

    public func open(roomID: String) async -> AsyncStream<GuestRoomEvent> {
        close()
        self.roomID = roomID
        let (stream, continuation) = AsyncStream.makeStream(of: GuestRoomEvent.self)
        feed = continuation
        connections = relays.map { relay in
            Task { [weak self] in await self?.keepConnected(to: relay, roomID: roomID) }
        }
        return stream
    }

    public func send(_ event: GuestRoomEvent) async throws {
        guard roomID != nil else { throw KannuError.guestRelaysUnreachable }
        let frame = event.frame
        let took = await withCheckedContinuation { done in
            pending[event.id] = Pending(frame: frame, done: done)
            for (relay, socket) in sockets { post(frame, id: event.id, to: socket, at: relay) }
            // A relay that connects before this fires still gets the event.
            Task { [weak self, takeTimeout] in
                try? await Task.sleep(for: takeTimeout)
                await self?.settle(event.id, took: false)
            }
        }
        CallLog.note("guest room: event \(event.id.prefix(8)), \(frame.utf8.count) bytes, taken: \(took)")
        if !took { throw KannuError.guestRelaysUnreachable }
    }

    public func close() {
        roomID = nil
        connections.forEach { $0.cancel() }
        connections = []
        sockets.values.forEach { $0.cancel(with: .normalClosure, reason: nil) }
        sockets = [:]
        feed?.finish()
        feed = nil
        filter = GuestEventFilter()
        for id in Array(pending.keys) { settle(id, took: false) }
    }

    // MARK: One relay

    private func keepConnected(to relay: URL, roomID: String) async {
        while !Task.isCancelled, self.roomID == roomID {
            let socket = session.webSocketTask(with: relay)
            socket.resume()
            do {
                try await socket.send(.string(Self.request(roomID: roomID)))
                guard self.roomID == roomID else {
                    socket.cancel(with: .normalClosure, reason: nil)
                    return
                }
                sockets[relay] = socket
                for (id, waiting) in pending { post(waiting.frame, id: id, to: socket, at: relay) }
                let pinging = Task { [pingInterval] in
                    while (try? await Task.sleep(for: pingInterval)) != nil {
                        // A connection that died without a word fails here, and its receive with it.
                        socket.sendPing { error in
                            if error != nil { socket.cancel(with: .abnormalClosure, reason: nil) }
                        }
                    }
                }
                defer { pinging.cancel() }
                while self.roomID == roomID {
                    guard case .string(let text) = try await socket.receive() else { continue }
                    guard take(text, from: relay, roomID: roomID) else { break }
                }
            } catch {
                CallLog.note("guest room: \(relay.host ?? "relay") dropped: \(error.localizedDescription)")
            }
            socket.cancel(with: .normalClosure, reason: nil)
            if sockets[relay] === socket {
                sockets[relay] = nil
                for id in Array(pending.keys) { refuse(id, by: relay) }
            }
            try? await Task.sleep(for: retryDelay)
        }
    }

    private static func request(roomID: String) -> String {
        let since = Int(Date().timeIntervalSince1970 - maxEventAge)
        return ##"["REQ","kannu",{"#h":["\##(roomID)"],"kinds":[\##(GuestRoomEvent.kind)],"since":\##(since)}]"##
    }

    /// Handles one message of a relay. False when the relay ended the subscription.
    private func take(_ text: String, from relay: URL, roomID: String) -> Bool {
        guard self.roomID == roomID, let message = GuestRelayMessage(text) else { return true }
        switch message {
        case .event(let event):
            if filter.takes(event, roomID: roomID, now: Date()) { feed?.yield(event) }
        case .answer(let id, true, _):
            settle(id, took: true)
        case .answer(let id, false, let reason):
            CallLog.note("guest room: \(relay.host ?? "relay") refused \(id.prefix(8)): \(reason)")
            refuse(id, by: relay)
        case .closed: return false
        }
        return true
    }

    private func post(_ frame: String, id: String, to socket: URLSessionWebSocketTask, at relay: URL) {
        socket.send(.string(frame)) { [weak self] error in
            guard error != nil else { return }
            Task { await self?.refuse(id, by: relay) }
        }
    }

    private func refuse(_ id: String, by relay: URL) {
        pending[id]?.refused.insert(relay)
        if let refused = pending[id]?.refused, refused.count == relays.count { settle(id, took: false) }
    }

    private func settle(_ id: String, took: Bool) {
        pending.removeValue(forKey: id)?.done.resume(returning: took)
    }
}
