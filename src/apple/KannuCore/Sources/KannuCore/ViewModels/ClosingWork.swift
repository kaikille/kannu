import Foundation

/// Work that ends with something others wait for, such as leaving a room, or that is worth
/// keeping, such as a draft. The app ends all of it, and waits for it, before it quits.
@MainActor
public final class ClosingWork {
    private var tasks: [UUID: Task<Void, Never>] = [:]

    public init() {}

    public var isIdle: Bool { tasks.isEmpty }

    /// Runs `body` until it is done. Cancelling the caller cancels it, as does `finish`.
    public func run(_ body: @escaping @MainActor () async -> Void) async {
        let id = UUID()
        let task = Task { await body() }
        tasks[id] = task
        await withTaskCancellationHandler {
            await task.value
        } onCancel: {
            task.cancel()
        }
        tasks[id] = nil
    }

    /// Cancels the work and returns when all of it has ended, or when the time is up.
    public func finish(within limit: Duration) async {
        let end = ContinuousClock.now + limit
        tasks.values.forEach { $0.cancel() }
        while !isIdle, ContinuousClock.now < end { try? await Task.sleep(for: .milliseconds(20)) }
    }
}
