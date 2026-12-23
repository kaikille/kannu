import Foundation

/// Notices that the app did not run for a while, as when the system pauses it, by the time
/// between two looks at the clock. A room then says its join again.
@MainActor
final class PauseWatch {
    private let interval: Duration
    private let longest: TimeInterval
    private let now: @Sendable () -> Date
    private var watching: Task<Void, Never>?

    init(interval: Duration, longest: TimeInterval, now: @escaping @Sendable () -> Date) {
        self.interval = interval
        self.longest = longest
        self.now = now
    }

    /// After a pause of more than `longest` seconds, calls `rejoin` at every look until it
    /// answers true or as many seconds have passed.
    func start(_ rejoin: @escaping @MainActor () async -> Bool) {
        watching?.cancel()
        watching = Task { [interval, longest, now] in
            var deadline: Date?
            var last = now()
            while (try? await Task.sleep(for: interval)) != nil {
                let date = now()
                if date.timeIntervalSince(last) > longest { deadline = date.addingTimeInterval(longest) }
                if let end = deadline, date > end { deadline = nil }
                if deadline != nil, await rejoin() { deadline = nil }
                last = date
            }
        }
    }

    func stop() {
        watching?.cancel()
        watching = nil
    }
}
