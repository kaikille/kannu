import Foundation
import Observation

/// Whether any relay can be reached. It looks at a fixed pace, since only a loss that lasts is shown.
@MainActor
@Observable
public final class ConnectionModel {
    public private(set) var isLost = false

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private let interval: Duration
    @ObservationIgnored private let patience: Int
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let cameBack: () -> Void

    /// The connection counts as lost after `patience` looks in a row found none, so neither a
    /// start nor a short break shows. `cameBack` runs once a relay is there after a short break too,
    /// and after a pause of the app or a sleep of the device.
    public init(
        service: any ChatService, interval: Duration = .seconds(5), patience: Int = 4,
        now: @escaping @Sendable () -> Date = { Date() }, cameBack: @escaping () -> Void = {}
    ) {
        self.service = service
        self.interval = interval
        self.patience = patience
        self.now = now
        self.cameBack = cameBack
    }

    /// Looks until the view goes away.
    public func observe() async {
        var misses = 0
        var last = now()
        var isAway = false
        while !Task.isCancelled {
            let date = now()
            // The app was paused, and its connections had no time to come back yet.
            if date.timeIntervalSince(last) > 2 * (interval / .seconds(1)) {
                misses = 0
                isAway = true
            }
            last = date
            misses = await service.isConnected() ? 0 : misses + 1
            if isAway, misses == 0 { cameBack() }
            isAway = misses > 0
            // After a pause too, the line goes only once a relay is there.
            let lost = misses >= patience || (isLost && misses > 0)
            if isLost != lost { isLost = lost }
            try? await Task.sleep(for: interval)
        }
    }
}
