#if os(iOS)
import BackgroundTasks
import CoreLocation
import UIKit

/// The iPhone's location from Core Location, and what wakes a closed Kannu for it. It asks for no
/// permission by itself, and no log names a position.
@MainActor
public final class SystemPhoneLocation: NSObject, PhoneLocation {
    /// The background refresh, which `Kannu-iOS.plist` names too.
    public static let refreshTask = "app.kannu.ios.location-refresh"
    /// Whether shares ran at the last look, so that the system may start Kannu for them.
    private static let watchedKey = "isSharingLocation"
    private static let circle = "here"
    /// Metres.
    private static let (good, enough) = (20.0, 100.0)
    /// How long a measurement waits for a good position before one that is good enough will do.
    private static let patience = Duration.seconds(10)

    public let events: AsyncStream<PhoneEvent>
    private let tell: AsyncStream<PhoneEvent>.Continuation
    /// Apart from each other, since both hand their positions to the same method.
    private let updates = CLLocationManager()
    private let changes = CLLocationManager()
    private let store: UserDefaults
    private var asking: CheckedContinuation<Void, Never>?
    private var isFollowing = false
    private var measurement: Measurement?
    private var isWatching = false
    /// Holds the permission for the circle while the app is closed.
    private var session: CLServiceSession?
    private var circles: AsyncStream<Position?>.Continuation?
    private var refreshDate: Date?

    private struct Measurement {
        let began = ContinuousClock.now
        var best: CLLocation?
        let finish: AsyncStream<Void>.Continuation
    }

    public init(store: UserDefaults = .standard) {
        self.store = store
        (events, tell) = AsyncStream.makeStream(of: PhoneEvent.self)
        super.init()
        for manager in [updates, changes] {
            manager.delegate = self
            manager.pausesLocationUpdatesAutomatically = false
        }
        // The system hands over what it started the app for only once these are back.
        if isSharing, access.permission == .always {
            watch(true)
            openCircles()
        }
    }

    /// Whether the system may have started the app for a share.
    public var isSharing: Bool { store.bool(forKey: Self.watchedKey) }

    // MARK: Permission

    public var access: LocationAccess {
        let permission: LocationAccess.Permission =
            switch updates.authorizationStatus {
            case .notDetermined: .notAsked
            case .authorizedAlways: .always
            case .authorizedWhenInUse: .whileUsing
            default: .denied
            }
        let refresh: LocationAccess.Refresh =
            switch UIApplication.shared.backgroundRefreshStatus {
            case .denied: .denied
            case .restricted: .restricted
            default: .available
            }
        return LocationAccess(
            permission: permission, isRough: updates.accuracyAuthorization == .reducedAccuracy, refresh: refresh)
    }

    public func askForPermission() async {
        guard asking == nil else { return }
        if updates.authorizationStatus == .notDetermined {
            await withCheckedContinuation {
                asking = $0
                updates.requestWhenInUseAuthorization()
            }
        }
        // Nothing tells of a person who leaves it at While Using, so nobody waits for this one.
        if updates.authorizationStatus == .authorizedWhenInUse { updates.requestAlwaysAuthorization() }
    }

    private func permissionChanged() {
        if updates.authorizationStatus != .notDetermined {
            asking?.resume()
            asking = nil
        }
        tell.yield(.accessChanged)
    }

    // MARK: Positions

    public func measure(within limit: Duration) async -> Position? {
        guard measurement == nil else { return nil }
        let (done, finish) = AsyncStream.makeStream(of: Void.self)
        measurement = Measurement(finish: finish)
        restart()
        let timer = Task {
            for part in [min(Self.patience, limit), limit - min(Self.patience, limit)] {
                try await Task.sleep(for: part)
                look(isOver: false)
            }
            look(isOver: true)
        }
        for await _ in done {}
        timer.cancel()
        let best = measurement?.best
        measurement = nil
        restart()
        return best.map(Position.init)
    }

    private func look(isOver: Bool) {
        guard let measurement else { return }
        let accuracy = measurement.best?.horizontalAccuracy ?? .infinity
        let isEnough = accuracy <= Self.enough && ContinuousClock.now - measurement.began >= Self.patience
        // A rough position gets no better.
        let isRough = measurement.best != nil && updates.accuracyAuthorization == .reducedAccuracy
        if isOver || accuracy <= Self.good || isEnough || isRough { measurement.finish.finish() }
    }

    private func moved(_ location: CLLocation) {
        guard location.horizontalAccuracy >= 0 else { return }
        // The first one can be from the last time that anyone asked.
        if measurement != nil, abs(location.timestamp.timeIntervalSinceNow) < 15 {
            let best = measurement?.best?.horizontalAccuracy ?? .infinity
            if location.horizontalAccuracy <= best { measurement?.best = location }
            look(isOver: false)
        }
        if isFollowing { tell.yield(.moved(Position(location))) }
    }

    public func follow(_ isOn: Bool) {
        guard isOn != isFollowing else { return }
        isFollowing = isOn
        restart()
    }

    /// Asks anew, which gives a position at once also for a phone that stands still.
    private func restart() {
        updates.stopUpdatingLocation()
        // Only Always lets a measurement go on in the background without the system's sign for it.
        updates.allowsBackgroundLocationUpdates = measurement != nil && updates.authorizationStatus == .authorizedAlways
        updates.desiredAccuracy = kCLLocationAccuracyNearestTenMeters
        updates.distanceFilter = measurement == nil ? 10 : kCLDistanceFilterNone
        if measurement != nil || isFollowing { updates.startUpdatingLocation() }
    }

    // MARK: Waking

    public func watch(_ isOn: Bool) {
        guard isOn != isWatching || isOn != isSharing else { return }
        isWatching = isOn
        store.set(isOn, forKey: Self.watchedKey)
        if isOn {
            session = CLServiceSession(authorization: .always)
            changes.startMonitoringSignificantLocationChanges()
        } else {
            session?.invalidate()
            session = nil
            changes.stopMonitoringSignificantLocationChanges()
        }
    }

    public func setCircle(around centre: Position?) {
        // Opening the monitor without a share would only make its file.
        guard centre != nil || circles != nil else { return }
        openCircles()
        circles?.yield(centre)
    }

    private func openCircles() {
        guard circles == nil else { return }
        let (wanted, circles) = AsyncStream.makeStream(of: Position?.self, bufferingPolicy: .bufferingNewest(1))
        self.circles = circles
        Task {
            // One with this name may be open at a time, so it stays open.
            let monitor = await CLMonitor("kannu")
            Task { [tell] in
                do {
                    for try await event in await monitor.events
                    where event.identifier == Self.circle && event.state == .unsatisfied {
                        tell.yield(.leftCircle)
                    }
                } catch {
                    CallLog.note("the circle's events ended")
                }
            }
            for await centre in wanted {
                guard let centre else {
                    await monitor.remove(Self.circle)
                    continue
                }
                let place = CLLocationCoordinate2D(latitude: centre.latitude, longitude: centre.longitude)
                await monitor.add(
                    CLMonitor.CircularGeographicCondition(center: place, radius: PositionSender.step),
                    identifier: Self.circle, assuming: .satisfied)
            }
        }
    }

    public func askForRefresh(at date: Date?) {
        // One whose time has come may have run, so it is asked for again.
        if let date, let refreshDate, refreshDate > .now, abs(refreshDate.timeIntervalSince(date)) < 60 { return }
        guard date != nil || refreshDate != nil || isSharing else { return }
        refreshDate = date
        guard let date else { return BGTaskScheduler.shared.cancel(taskRequestWithIdentifier: Self.refreshTask) }
        let request = BGAppRefreshTaskRequest(identifier: Self.refreshTask)
        request.earliestBeginDate = date
        do { try BGTaskScheduler.shared.submit(request) } catch {
            CallLog.note("no background refresh: \((error as NSError).code)")
        }
    }

    public func awake(_ work: @escaping @MainActor () async -> Void) async {
        let time = BackgroundTime()
        await work()
        time.end()
    }
}

extension SystemPhoneLocation: CLLocationManagerDelegate {
    // Core Location calls these on the thread the managers were made on, the main one.
    nonisolated public func locationManager(_ manager: CLLocationManager, didUpdateLocations all: [CLLocation]) {
        guard let last = all.last else { return }
        let manager = ObjectIdentifier(manager)
        MainActor.assumeIsolated {
            if manager == ObjectIdentifier(changes) {
                tell.yield(.movedFar(Position(last)))
            } else {
                moved(last)
            }
        }
    }

    nonisolated public func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        let manager = ObjectIdentifier(manager)
        MainActor.assumeIsolated {
            if manager == ObjectIdentifier(updates) { permissionChanged() }
        }
    }

    nonisolated public func locationManager(_ manager: CLLocationManager, didFailWithError error: any Error) {
        let isDenied = (error as? CLError)?.code == .denied
        MainActor.assumeIsolated {
            if isDenied { look(isOver: true) }
        }
    }
}

extension Position {
    fileprivate init(_ location: CLLocation) {
        self.init(
            latitude: location.coordinate.latitude, longitude: location.coordinate.longitude,
            accuracy: Int(location.horizontalAccuracy.rounded(.up)),
            measuredAt: Int(location.timestamp.timeIntervalSince1970))
    }
}

/// The time the system gives an app that has work left in the background.
@MainActor
private final class BackgroundTime {
    private var id = UIBackgroundTaskIdentifier.invalid

    init() {
        id = UIApplication.shared.beginBackgroundTask { [weak self] in self?.end() }
    }

    func end() {
        guard id != .invalid else { return }
        UIApplication.shared.endBackgroundTask(id)
        id = .invalid
    }
}
#endif
