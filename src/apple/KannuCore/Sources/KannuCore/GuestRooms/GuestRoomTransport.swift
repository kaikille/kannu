import Foundation

/// What carries a guest room's events between its devices. `RelayGuestRoomTransport` is the
/// real one, over Nostr relays; tests use a fake. One transport serves one stay in one room.
public protocol GuestRoomTransport: Sendable {
    /// Starts taking the room's events, from 60 seconds back. The stream gives each event
    /// once, with its id and signature checked, and ends at `close`.
    func open(roomID: String) async -> AsyncStream<GuestRoomEvent>
    /// Returns once one relay took the event. Throws `KannuError.guestRelaysUnreachable`
    /// when none did.
    func send(_ event: GuestRoomEvent) async throws
    func close() async
}

/// Lets an event of the room through once, and only whole and signed.
struct GuestEventFilter {
    private var seen: Set<String> = []

    mutating func takes(_ event: GuestRoomEvent, roomID: String) -> Bool {
        guard !seen.contains(event.id), event.isSound(inRoom: roomID) else { return false }
        seen.insert(event.id)
        return true
    }
}

/// A guest room's events over every relay of a list at once: each event goes to all that are
/// connected, and arrives from whichever delivers it first.
public actor RelayGuestRoomTransport: GuestRoomTransport {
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
        guard self.roomID == roomID,
            let message = try? JSONSerialization.jsonObject(with: Data(text.utf8)) as? [Any],
            let type = message.first as? String
        else { return true }
        switch type {
        case "EVENT":
            guard message.count == 3, JSONSerialization.isValidJSONObject(message[2]),
                let data = try? JSONSerialization.data(withJSONObject: message[2]),
                let event = try? JSONDecoder().decode(GuestRoomEvent.self, from: data),
                filter.takes(event, roomID: roomID)
            else { return true }
            feed?.yield(event)
        case "OK":
            guard message.count >= 3, let id = message[1] as? String, let took = message[2] as? Bool
            else { return true }
            if took {
                settle(id, took: true)
            } else {
                CallLog.note("guest room: \(relay.host ?? "relay") refused \(id.prefix(8)): \(message.last ?? "")")
                refuse(id, by: relay)
            }
        case "CLOSED": return false
        default: break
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
