import Foundation

/// How many of the relays have to take a position's event.
public enum PositionReach: Sendable { case one, all }

/// What carries the positions between the members' devices, outside the group's messages.
/// `RelayPositionTransport` is the real one, over Nostr relays; tests use a fake.
public protocol PositionTransport: Sendable {
    /// Hands the event to every relay side by side and returns once as many took it, after 5
    /// seconds at most, connecting included. Throws when they did not, `PositionDateRefused` when
    /// one of them named its date. A relay that refuses it as "duplicate:" or "replaced:" has it or
    /// a later one of the same key, and counts as one that took it.
    func send(_ event: PositionEvent, reach: PositionReach) async throws
    /// Asks the relays for the newest event of each author and for the next ones as they come, in
    /// place of the authors asked for before. Without authors it asks for nothing. Does not wait
    /// for a relay. `onEvent` gets each event unchecked, and one that was on its way may still
    /// come after the next `subscribe` or `close`.
    func subscribe(
        to authors: [String], onEvent: @escaping @Sendable (PositionEvent) async -> Void
    ) async
    /// A send still waiting fails, and every later one at once.
    func close() async
}

/// A relay refused a position's event for its `created_at`, so this phone's clock may be wrong.
struct PositionDateRefused: Error {}

/// Positions over every relay of a list at once. The connections are Kannu's own, apart from
/// MarmotKit's, and never sign in: a relay's NIP-42 challenge stays unanswered, since an answer
/// signed by the account would tell the relay whose the share's key is.
public actor RelayPositionTransport: PositionTransport {
    private let relays: [URL]
    private let connections: Connections
    private let sendLimit: Duration
    private let retryDelay: Duration
    private let pingInterval: Duration

    private var isClosed = false
    private var watching: [Task<Void, Never>] = []
    private var sends: [UUID: Send] = [:]

    /// An event on its way to the relays. Each gets it over a connection of its own, since one
    /// that has been open for a while may have gone silent.
    private struct Send {
        let tries: [Task<Void, Never>]
        let answers: AsyncStream<Answer>.Continuation

        func end() {
            tries.forEach { $0.cancel() }
            answers.finish()
        }
    }

    private enum Answer { case taken, refused, dateRefused }

    /// The session, which goes with the last task that uses it: one that was invalidated stops the
    /// app when a task asks it for another connection.
    private final class Connections: Sendable {
        private static let openings = Openings()
        private let session: URLSession

        init() {
            // A cookie would tell a relay which keys belong to one device.
            let configuration = URLSessionConfiguration.ephemeral
            configuration.httpCookieStorage = nil
            session = URLSession(configuration: configuration)
        }

        deinit { session.finishTasksAndInvalidate() }

        func open(to relay: URL) async throws -> URLSessionWebSocketTask {
            try await Self.openings.waitForNext()
            let socket = session.webSocketTask(with: relay)
            socket.resume()
            return socket
        }
    }

    /// Keeps connections from opening in the same moment. Of those that do, macOS 27.3 now and
    /// then leaves one waiting for the 60 seconds of its timeout, right after checking its address.
    private actor Openings {
        private let gap = Duration.milliseconds(50)
        private var last: ContinuousClock.Instant?

        func waitForNext() async throws {
            while let next = last?.advanced(by: gap), next > .now {
                try await Task.sleep(until: next, clock: .continuous)
            }
            try Task.checkCancellation()
            last = .now
        }
    }

    public init(
        relays: [String] = KannuConfiguration.defaultPositionRelays, sendLimit: Duration = .seconds(5),
        retryDelay: Duration = .seconds(2), pingInterval: Duration = .seconds(30)
    ) {
        self.relays = relays.compactMap(URL.init(string:))
        connections = Connections()
        self.sendLimit = sendLimit
        self.retryDelay = retryDelay
        self.pingInterval = pingInterval
    }

    deinit { watching.forEach { $0.cancel() } }

    // MARK: Sending

    public func send(_ event: PositionEvent, reach: PositionReach) async throws {
        guard !isClosed, !relays.isEmpty else { throw Self.unsent }
        let id = UUID()
        let (stream, answers) = AsyncStream.makeStream(of: Answer.self)
        let tries = relays.map { relay in
            Task { [connections] in _ = answers.yield(await Self.hand(event, to: relay, over: connections)) }
        }
        let send = Send(tries: tries, answers: answers)
        sends[id] = send
        // One relay is enough for some events, and the others get the rest of the time all the same.
        Task { [weak self, sendLimit] in
            try? await Task.sleep(for: sendLimit)
            send.end()
            await self?.forget(id)
        }
        let needed = reach == .one ? 1 : relays.count
        var taken = 0
        var refused = 0
        var isDateRefused = false
        for await answer in stream {
            if answer == .taken { taken += 1 } else { refused += 1 }
            if answer == .dateRefused { isDateRefused = true }
            if taken == needed { return }
            if relays.count - refused < needed { break }
        }
        if isDateRefused { throw PositionDateRefused() }
        throw Self.unsent
    }

    private static let unsent = KannuError.other("the relays did not take a position's event")

    private func forget(_ id: UUID) { sends[id] = nil }

    /// Whether the relay has the event now.
    private static func hand(_ event: PositionEvent, to relay: URL, over connections: Connections) async -> Answer {
        guard let socket = try? await connections.open(to: relay) else { return .refused }
        return await withTaskCancellationHandler {
            defer { socket.cancel(with: .normalClosure, reason: nil) }
            do {
                try await socket.send(.string(event.frame))
                while true {
                    guard case .string(let text) = try await socket.receive(),
                        case .answer(event.id, let isTaken, let reason)? = GuestRelayMessage(text)
                    else { continue }
                    if isTaken || ["duplicate:", "replaced:"].contains(where: reason.hasPrefix) { return .taken }
                    CallLog.note("positions: \(relay.host ?? "relay") refused an event as \(named(reason))")
                    return reason.contains("created_at") ? .dateRefused : .refused
                }
            } catch {
                if !Task.isCancelled { noteDrop(of: relay, error) }
                return .refused
            }
        } onCancel: {
            socket.cancel()
        }
    }

    /// The word that NIP-01 begins a reason with. What follows can name the event's key.
    static func named(_ reason: String) -> String {
        let words = ["pow", "blocked", "rate-limited", "invalid", "restricted", "auth-required", "mute", "error"]
        return words.first { reason.hasPrefix($0 + ":") } ?? "something else"
    }

    private static func noteDrop(of relay: URL, _ error: Error) {
        CallLog.note("positions: \(relay.host ?? "relay") dropped: \(error.localizedDescription)")
    }

    // MARK: Watching

    public func subscribe(
        to authors: [String], onEvent: @escaping @Sendable (PositionEvent) async -> Void
    ) {
        watching.forEach { $0.cancel() }
        watching = []
        guard !isClosed, !authors.isEmpty else { return }
        let request = PositionEvent.request(authors)
        watching = relays.map { relay in
            Task { [connections, sendLimit, retryDelay, pingInterval] in
                while !Task.isCancelled {
                    await Self.watch(
                        relay, with: request, over: connections, askLimit: sendLimit,
                        pingInterval: pingInterval, onEvent: onEvent)
                    try? await Task.sleep(for: retryDelay)
                }
            }
        }
    }

    /// Returns once the connection is gone or the relay ended the subscription.
    private static func watch(
        _ relay: URL, with request: String, over connections: Connections, askLimit: Duration,
        pingInterval: Duration, onEvent: @Sendable (PositionEvent) async -> Void
    ) async {
        guard let socket = try? await connections.open(to: relay) else { return }
        await withTaskCancellationHandler {
            defer { socket.cancel(with: .normalClosure, reason: nil) }
            let pinging = Task {
                while (try? await Task.sleep(for: pingInterval)) != nil {
                    // A connection that died without a word fails here, and its receive with it.
                    socket.sendPing { error in
                        if error != nil { socket.cancel(with: .abnormalClosure, reason: nil) }
                    }
                }
            }
            defer { pinging.cancel() }
            let asking = Task {
                try await Task.sleep(for: askLimit)
                socket.cancel()
            }
            defer { asking.cancel() }
            do {
                try await socket.send(.string(request))
                asking.cancel()
                while !Task.isCancelled {
                    guard case .string(let text) = try await socket.receive() else { continue }
                    switch GuestRelayMessage(text) {
                    case .event(let event): await onEvent(PositionEvent(event))
                    case .closed: return
                    case .answer, nil: break
                    }
                }
            } catch {
                if !Task.isCancelled { noteDrop(of: relay, error) }
            }
        } onCancel: {
            socket.cancel()
        }
    }

    public func close() {
        isClosed = true
        subscribe(to: []) { _ in }
        sends.values.forEach { $0.end() }
        sends = [:]
    }
}
