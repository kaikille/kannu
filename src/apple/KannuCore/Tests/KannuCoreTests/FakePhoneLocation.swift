import Foundation
@testable import KannuCore

/// A phone whose place, permission and wakes a test sets. It asks the system for nothing.
@MainActor
final class FakePhoneLocation: PhoneLocation {
    var access = LocationAccess(permission: .always)
    /// What the person answers to the system's question.
    var answer = LocationAccess.Permission.always
    /// What a measurement finds.
    var place: Position?
    /// Keeps each measurement waiting until it is opened.
    var measuring: HeldStep?

    private(set) var questions = 0
    private(set) var limits: [Duration] = []
    private(set) var isFollowing = false
    private(set) var isWatching = false
    private(set) var circlesSet: [Position?] = []
    var circle: Position? { circlesSet.last ?? nil }
    private(set) var refresh: Date?
    private(set) var isAwake = false
    /// Whether every measurement was made while the system let the app go on.
    private(set) var wasAlwaysAwake = true

    let events: AsyncStream<PhoneEvent>
    private let tell: AsyncStream<PhoneEvent>.Continuation

    init() { (events, tell) = AsyncStream.makeStream(of: PhoneEvent.self) }

    func happen(_ event: PhoneEvent) { tell.yield(event) }

    func set(permission: LocationAccess.Permission) {
        access.permission = permission
        happen(.accessChanged)
    }

    func askForPermission() async {
        questions += 1
        access.permission = answer
    }

    func measure(within limit: Duration) async -> Position? {
        limits.append(limit)
        if !isAwake { wasAlwaysAwake = false }
        await measuring?.pass()
        return place
    }

    func follow(_ isOn: Bool) { isFollowing = isOn }
    func watch(_ isOn: Bool) { isWatching = isOn }
    func setCircle(around centre: Position?) { circlesSet.append(centre) }
    func askForRefresh(at date: Date?) { refresh = date }

    func awake(_ work: @escaping @MainActor () async -> Void) async {
        let wasAwake = isAwake
        isAwake = true
        await work()
        isAwake = wasAwake
    }
}

/// Alice's phone with the model her views have, in a world whose clock the test moves.
@MainActor
final class SharingPhone {
    let world = MapWorld()
    let alice: MapDevice
    let phone = FakePhoneLocation()
    let model: LocationSharingModel

    init(permission: LocationAccess.Permission = .always) async throws {
        let world = world
        alice = try await MapDevice(world, "alice")
        phone.access.permission = permission
        phone.place = Position(latitude: 1, longitude: 2.5, accuracy: 5, measuredAt: world.seconds)
        model = LocationSharingModel(
            shares: alice.shares, phone: phone, now: { world.date }, tick: .milliseconds(10),
            wait: { await world.wait($0) })
    }

    var sender: PositionSender { model.sender }
    var isShared: Bool { model.own.contains { $0.groupID == "group" } }

    /// Moves what the next measurement finds, and gives it.
    @discardableResult
    func go(to latitude: Double) -> Position {
        let position = Position(latitude: latitude, longitude: 2.5, accuracy: 5, measuredAt: world.seconds)
        phone.place = position
        return position
    }

    func share(for length: ShareLength = .untilStopped, with groupID: String = "group") async -> Bool {
        model.share(with: groupID, for: length)
        return await eventually { model.starting == nil && model.own.contains { $0.groupID == groupID } }
    }

    /// How many positions a relay took, closing events left out.
    var sent: Int { get async { await latitudes.count } }

    /// The latitude of each position that a relay took, in order.
    var latitudes: [Double] {
        get async {
            let notices = await alice.sent
            return await world.relay.events.compactMap { event in
                notices.first { $0.author == event.pubkey }.flatMap { event.open(key: $0.key)?.position?.latitude }
            }
        }
    }

    /// Whether so many positions were sent, and no more a moment later.
    func hasSent(_ count: Int) async -> Bool {
        guard await eventually({ await sent >= count }) else { return false }
        await settle()
        return await sent == count
    }
}

extension MapWorld {
    var date: Date { Date(timeIntervalSince1970: Double(now.value) / 1000) }

    /// Pauses until a test has moved the clock that far.
    func wait(_ pause: Duration) async {
        let end = now.value + Int(pause / .milliseconds(1))
        pauses.change { $0[pause] = end }
        while now.value < end, (try? await Task.sleep(for: .milliseconds(1))) != nil {}
    }

    /// Whether a pause of that length runs.
    func isAwaited(_ pause: Duration) -> Bool { pauses.value[pause].map { now.value < $0 } ?? false }
}
