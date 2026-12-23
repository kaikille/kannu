/// Starts, stops and mutes a room's engine in the order asked. A start may wait for the person to
/// answer for the microphone, and the stop of a room left meanwhile comes after it.
@MainActor
final class EngineSwitch {
    private let engine: any CallEngine
    private var last: Task<Void, any Error>?
    private var isOn = false

    init(_ engine: any CallEngine) {
        self.engine = engine
    }

    func start() async throws {
        isOn = true
        try await afterLast { try await $0.start() }.value
    }

    /// Returns once the engine is stopped, also when another call asked for that.
    func stop() async {
        if isOn {
            isOn = false
            _ = afterLast { await $0.stop() }
        }
        _ = await last?.result
    }

    /// Returns once the engine was told, after every mute asked for before this one.
    func setMuted(_ muted: Bool) async {
        _ = await afterLast { await $0.setMuted(muted) }.result
    }

    private func afterLast(
        _ change: @escaping @Sendable (any CallEngine) async throws -> Void
    ) -> Task<Void, any Error> {
        let task = Task { [engine, last] in
            _ = await last?.result
            try await change(engine)
        }
        last = task
        return task
    }
}
