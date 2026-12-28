import Foundation

/// What the person and the system let Kannu know of where the phone is.
public struct LocationAccess: Sendable, Equatable {
    public enum Permission: Sendable { case notAsked, denied, whileUsing, always }
    /// Background App Refresh, without which the system wakes no app for a change of place.
    public enum Refresh: Sendable { case available, denied, restricted }

    public var permission = Permission.notAsked
    /// Whether the phone gives only a rough position.
    public var isRough = false
    public var refresh = Refresh.available

    public init(permission: Permission = .notAsked, isRough: Bool = false, refresh: Refresh = .available) {
        self.permission = permission
        self.isRough = isRough
        self.refresh = refresh
    }

    public var isAllowed: Bool { permission == .whileUsing || permission == .always }
}

public enum PhoneEvent: Sendable, Equatable {
    /// An ordinary update, which comes only while `follow` asks for them.
    case moved(Position)
    /// The system's significant change of place, which wakes a closed app.
    case movedFar(Position)
    /// The phone left the circle, which wakes a closed app too.
    case leftCircle
    case accessChanged
}

/// The phone's own location and what wakes Kannu for it. The app has it from Core Location, tests
/// from a fake.
@MainActor
public protocol PhoneLocation: AnyObject {
    var access: LocationAccess { get }
    /// What happened since the object was made, also before anyone listened. One listener at most.
    var events: AsyncStream<PhoneEvent> { get }
    /// Has the system ask the person, first for While Using and then for Always. Returns once the
    /// first question is answered.
    func askForPermission() async
    /// The best position found within the limit. Nil when there was none.
    func measure(within limit: Duration) async -> Position?
    /// Ordinary updates.
    func follow(_ isOn: Bool)
    /// Significant changes, also while Kannu is closed.
    func watch(_ isOn: Bool)
    /// The one circle whose edge wakes Kannu. Nil takes it away.
    func setCircle(around centre: Position?)
    /// Asks for one background refresh, not before the date. Nil takes the request back.
    func askForRefresh(at date: Date?)
    /// Keeps the system from pausing the app while the work goes on, as long as it allows.
    func awake(_ work: @escaping @MainActor () async -> Void) async
}

/// A computer's, which has no location and shares none.
@MainActor
final class NoLocation: PhoneLocation {
    let access = LocationAccess(permission: .denied)
    let events = AsyncStream<PhoneEvent> { $0.finish() }

    func askForPermission() async {}
    func measure(within limit: Duration) async -> Position? { nil }
    func follow(_ isOn: Bool) {}
    func watch(_ isOn: Bool) {}
    func setCircle(around centre: Position?) {}
    func askForRefresh(at date: Date?) {}
    func awake(_ work: @escaping @MainActor () async -> Void) async { await work() }
}
