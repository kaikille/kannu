import Foundation
import Network

/// A relay on this machine's own address, for the tests of a transport's real connections. It
/// answers each frame as the test says and knows nothing of Nostr itself.
final class LoopbackRelay: Sendable {
    typealias Answers = @Sendable (_ frame: String) -> [String]

    private struct State {
        var open: [ObjectIdentifier: NWConnection] = [:]
        var received: [String] = []
        var visits = 0
    }

    private let listener: NWListener
    private let queue = DispatchQueue(label: "loopback-relay")
    private let greeting: String?
    private let answers: Answers
    private let state = Locked(State())

    /// A greeting goes to whoever connects, before anything is asked. A relay that does not speak
    /// takes the connection and never opens it for frames.
    init(speaks: Bool = true, greeting: String? = nil, answers: @escaping Answers = { _ in [] }) async throws {
        self.greeting = greeting
        self.answers = answers
        let parameters = NWParameters.tcp
        parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        let options = NWProtocolWebSocket.Options()
        options.autoReplyPing = true
        if speaks { parameters.defaultProtocolStack.applicationProtocols.insert(options, at: 0) }
        listener = try NWListener(using: parameters)
        let (states, changes) = AsyncStream.makeStream(of: NWListener.State.self)
        listener.stateUpdateHandler = { changes.yield($0) }
        listener.newConnectionHandler = { [weak self] in self?.welcome($0) }
        listener.start(queue: queue)
        for await state in states {
            if case .ready = state { break }
            if case .failed(let error) = state { throw error }
        }
    }

    deinit {
        listener.cancel()
        state.value.open.values.forEach { $0.cancel() }
    }

    var url: String { "ws://127.0.0.1:\(listener.port?.rawValue ?? 0)" }
    /// Every frame that came, in order.
    var received: [String] { state.value.received }
    var visits: Int { state.value.visits }
    var openCount: Int { state.value.open.count }

    func push(_ frame: String) { state.value.open.values.forEach { send(frame, to: $0) } }
    func dropEveryone() { state.value.open.values.forEach { $0.cancel() } }

    private func welcome(_ connection: NWConnection) {
        let id = ObjectIdentifier(connection)
        state.change {
            $0.open[id] = connection
            $0.visits += 1
        }
        connection.stateUpdateHandler = { [weak self] state in
            switch state {
            case .ready:
                if let self, let greeting { send(greeting, to: connection) }
            case .cancelled, .failed: self?.state.change { $0.open[id] = nil }
            default: break
            }
        }
        connection.start(queue: queue)
        listen(to: connection)
    }

    private func listen(to connection: NWConnection) {
        connection.receiveMessage { [weak self] data, context, _, error in
            let metadata = context?.protocolMetadata(definition: NWProtocolWebSocket.definition)
            let isClosing = (metadata as? NWProtocolWebSocket.Metadata)?.opcode == .close
            guard let self, let data, error == nil, !isClosing else { return connection.cancel() }
            let frame = String(decoding: data, as: UTF8.self)
            state.change { $0.received.append(frame) }
            answers(frame).forEach { self.send($0, to: connection) }
            listen(to: connection)
        }
    }

    private func send(_ frame: String, to connection: NWConnection) {
        let context = NWConnection.ContentContext(
            identifier: "frame", metadata: [NWProtocolWebSocket.Metadata(opcode: .text)])
        connection.send(content: Data(frame.utf8), contentContext: context, completion: .idempotent)
    }
}
