import Foundation
import KannuCore
import Network
import Testing

/// A relay of this machine as if it stood 20 ms away. Marmot often misses the answer of one that is
/// nearer than about 5 ms, and then no share starts: "Proof that a relay answered" in
/// src/docs/map.md.
final class FarRelay: Sendable {
    private typealias Part = (arrival: ContinuousClock.Instant, bytes: Data)

    private static let oneWay = Duration.milliseconds(20)

    private let listener: NWListener
    private let relay: NWEndpoint
    private let queue = DispatchQueue(label: "far-relay")
    private let open = Locked([NWConnection]())

    init(_ url: String) async throws {
        let address = try #require(URLComponents(string: url))
        let port = try #require(address.port.flatMap { NWEndpoint.Port(rawValue: UInt16($0)) })
        relay = .hostPort(host: NWEndpoint.Host(try #require(address.host)), port: port)
        let parameters = NWParameters.tcp
        parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        listener = try NWListener(using: parameters)
        listener.newConnectionHandler = { [weak self] in self?.welcome($0) }
        try await listener.begin(on: queue)
    }

    deinit {
        listener.cancel()
        open.value.forEach { $0.cancel() }
    }

    var url: String { "ws://127.0.0.1:\(listener.port?.rawValue ?? 0)" }

    private func welcome(_ visitor: NWConnection) {
        let relay = NWConnection(to: relay, using: .tcp)
        open.change { $0 += [visitor, relay] }
        for connection in [visitor, relay] { connection.start(queue: queue) }
        carry(from: visitor, to: relay)
        carry(from: relay, to: visitor)
    }

    private func carry(from: NWConnection, to: NWConnection) {
        let (parts, part) = AsyncStream.makeStream(of: Part.self)
        Self.read(from, into: part)
        Task {
            for await (arrival, bytes) in parts {
                try? await Task.sleep(until: arrival + Self.oneWay, clock: .continuous)
                to.send(content: bytes, completion: .idempotent)
            }
            to.cancel()
        }
    }

    private static func read(_ connection: NWConnection, into part: AsyncStream<Part>.Continuation) {
        connection.receive(minimumIncompleteLength: 1, maximumLength: 65_536) { bytes, _, isComplete, error in
            if let bytes { part.yield((.now, bytes)) }
            if isComplete || error != nil { part.finish() } else { read(connection, into: part) }
        }
    }
}

extension NWListener {
    /// Returns once others can connect.
    func begin(on queue: DispatchQueue) async throws {
        let (states, changes) = AsyncStream.makeStream(of: NWListener.State.self)
        stateUpdateHandler = { changes.yield($0) }
        start(queue: queue)
        for await state in states {
            if case .ready = state { break }
            if case .failed(let error) = state { throw error }
        }
    }
}
