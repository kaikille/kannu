import Foundation

/// Notices that the app did not run for a while, as when the system pauses it, by the time
/// between two looks at the clock. A room then says its join again, as it does when it calls
/// `look`.
@MainActor
final class PauseWatch {
    private let interval: Duration
    private let longest: TimeInterval
    private let now: @Sendable () -> Date
    private var watching: Task<Void, Never>?
    /// Until when each look asks for the join.
    private var deadline: Date?

    init(interval: Duration, longest: TimeInterval, now: @escaping @Sendable () -> Date) {
        self.interval = interval
        self.longest = longest
        self.now = now
    }

    /// After a pause of more than `longest` seconds, calls `paused` once, and `rejoin` at every
    /// look until it answers true or as many seconds have passed. `looked` comes at every look.
    func start(
        paused: @escaping @MainActor () -> Void = {}, looked: @escaping @MainActor () async -> Void = {},
        _ rejoin: @escaping @MainActor () async -> Bool
    ) {
        stop()
        watching = Task { [interval, longest, now] in
            var last = now()
            while (try? await Task.sleep(for: interval)) != nil, !Task.isCancelled {
                let date = now()
                if date.timeIntervalSince(last) > longest {
                    paused()
                    look()
                }
                last = date
                if let end = deadline {
                    deadline = nil
                    // `look` may have been called meanwhile.
                    if date <= end, await !rejoin(), !Task.isCancelled { deadline = deadline ?? end }
                }
                if !Task.isCancelled { await looked() }
            }
        }
    }

    /// Has every look from the next one on call `rejoin`, as after a pause.
    func look() {
        deadline = now().addingTimeInterval(longest)
    }

    /// The join was said meanwhile, for another reason.
    func isAnswered() {
        deadline = nil
    }

    func stop() {
        watching?.cancel()
        watching = nil
        deadline = nil
    }
}
