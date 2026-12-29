import Foundation
import Synchronization
import Testing
@testable import KannuCore

/// A value that a test's hooks change from any thread.
final class Locked<Value: Sendable>: Sendable {
    private let held: Mutex<Value>

    init(_ value: Value) { held = Mutex(value) }

    var value: Value {
        get { held.withLock { $0 } }
        set { held.withLock { $0 = newValue } }
    }

    @discardableResult
    func change<Result: Sendable>(_ apply: @Sendable (inout Value) -> Result) -> Result {
        held.withLock { apply(&$0) }
    }
}

/// Keeps whoever passes waiting until it is opened. After 20 seconds it opens by itself, so that a
/// broken rule fails a test in place of holding the whole run.
actor HeldStep {
    private(set) var isReached = false
    private var isOpen = false
    private var waiting: [CheckedContinuation<Void, Never>] = []

    func pass() async {
        isReached = true
        if isOpen { return }
        let limit = Task {
            try await Task.sleep(for: .seconds(20))
            Issue.record("a held step was not opened")
            open()
        }
        await withCheckedContinuation { waiting.append($0) }
        limit.cancel()
    }

    func open() {
        isOpen = true
        waiting.forEach { $0.resume() }
        waiting = []
    }
}

/// A store in memory. Given to a second `LocationShares` it stands for a restart, and with one of
/// its `saved` lists for a phone stopped right after that save.
final class FakeLocationShareStore: LocationShareStore {
    private struct State {
        var shares: [OwnLocationShare]
        var failure: KannuError?
        var isFull = false
        var saved: [[OwnLocationShare]] = []
        var after: (@Sendable () -> Void)?
    }

    private let state: Mutex<State>

    init(_ shares: [OwnLocationShare] = []) { state = Mutex(State(shares: shares)) }

    /// Every list that was saved, in order.
    var saved: [[OwnLocationShare]] { state.withLock { $0.saved } }
    /// What a restart would find.
    var kept: [OwnLocationShare] { state.withLock { $0.shares } }

    func set(failure: KannuError?) { state.withLock { $0.failure = failure } }
    /// Fails every save of a share, as a full disk does. An empty list can still be saved.
    func set(isFull: Bool) { state.withLock { $0.isFull = isFull } }
    /// Runs after each save. It may not call the `LocationShares`.
    func onSave(_ after: (@Sendable () -> Void)?) { state.withLock { $0.after = after } }

    func load(accountID: String) throws -> [OwnLocationShare] {
        try state.withLock {
            if let failure = $0.failure { throw failure }
            return $0.shares
        }
    }

    func save(_ shares: [OwnLocationShare], accountID: String) throws {
        let after = try state.withLock {
            if let failure = $0.failure { throw failure }
            if $0.isFull, !shares.isEmpty { throw KannuError.other("the disk is full") }
            $0.shares = shares
            $0.saved.append(shares)
            return $0.after
        }
        after?()
    }
}

/// A relay in memory that keeps the newest event of each key and hands it to whoever asks for that
/// key, then each next one. It has no clock, so nothing expires there: a real relay may keep an
/// expired event too.
actor FakePositionRelay {
    typealias Handler = @Sendable (PositionEvent) async -> Void

    /// Every event the relay took, in order.
    private(set) var events: [PositionEvent] = []
    /// What it was asked for, in order.
    private(set) var asked: [[String]] = []
    private var refuses = false
    private var before: (@Sendable (PositionEvent) async throws -> Void)?
    private var kept: [String: PositionEvent] = [:]
    private var subscribers: [UUID: (authors: [String], onEvent: Handler)] = [:]

    /// The keys that it hands events of to someone now.
    var watched: Set<String> { Set(subscribers.values.flatMap(\.authors)) }

    func set(refuses: Bool) { self.refuses = refuses }
    /// Runs before the relay takes an event, while its sender waits.
    func onSend(_ before: (@Sendable (PositionEvent) async throws -> Void)?) { self.before = before }

    func carry(_ event: PositionEvent) async throws {
        try await before?(event)
        if refuses { throw KannuError.other("the fake relay refuses") }
        events.append(event)
        if let last = kept[event.pubkey], last.createdAt >= event.createdAt { return }
        kept[event.pubkey] = event
        await push(event)
    }

    /// Hands an event to those who asked for its key and keeps nothing, as a relay that repeats or
    /// makes up an event would.
    func push(_ event: PositionEvent) async {
        for subscriber in subscribers.values where subscriber.authors.contains(event.pubkey) {
            await subscriber.onEvent(event)
        }
    }

    func subscribe(to authors: [String], onEvent: @escaping Handler) async -> UUID {
        let id = UUID()
        asked.append(authors)
        subscribers[id] = (authors, onEvent)
        for event in authors.compactMap({ kept[$0] }) { await onEvent(event) }
        return id
    }

    func unsubscribe(_ id: UUID) { subscribers[id] = nil }
}

actor FakePositionTransport: PositionTransport {
    private let relays: [FakePositionRelay]
    private var isClosed = false
    private var subscriptions: [(relay: FakePositionRelay, id: UUID)] = []

    init(_ relays: [FakePositionRelay]) { self.relays = relays }

    func send(_ event: PositionEvent, reach: PositionReach) async throws {
        if isClosed { throw KannuError.other("the fake transport is closed") }
        var refusals: [Error] = []
        for relay in relays {
            do { try await relay.carry(event) } catch { refusals.append(error) }
        }
        if let refusal = refusals.first, reach == .all || refusals.count == relays.count { throw refusal }
    }

    func subscribe(to authors: [String], onEvent: @escaping FakePositionRelay.Handler) async {
        for (relay, id) in subscriptions { await relay.unsubscribe(id) }
        subscriptions = []
        guard !isClosed, !authors.isEmpty else { return }
        for relay in relays { subscriptions.append((relay, await relay.subscribe(to: authors, onEvent: onEvent))) }
    }

    func close() async {
        isClosed = true
        await subscribe(to: []) { _ in }
    }
}

let day = 24 * 3600

/// What the devices of a live map's test share: a clock, a group and two relays.
final class MapWorld: Sendable {
    static let start = LocationSignalTests.sent

    /// Milliseconds since 1970.
    let now = Locked(MapWorld.start * 1000)
    /// When the last pause of each length ends, in the same milliseconds.
    let pauses = Locked<[Duration: Int]>([:])
    let hub: FakeGroupHub
    let relay = FakePositionRelay()
    let secondRelay = FakePositionRelay()

    init() {
        let now = now
        hub = FakeGroupHub(now: { Date(milliseconds: now.value) })
    }

    var seconds: Int { now.value / 1000 }
    func pass(_ seconds: Int) { now.change { $0 += seconds * 1000 } }
    func set(relaysRefuse: Bool) async {
        await relay.set(refuses: relaysRefuse)
        await secondRelay.set(refuses: relaysRefuse)
    }
}

extension Date {
    fileprivate init(milliseconds: Int) { self.init(timeIntervalSince1970: Double(milliseconds) / 1000) }
}

/// One device of an account: its location shares and their fakes.
@MainActor
final class MapDevice {
    let world: MapWorld
    let account: String
    let service = FakeChatService()
    var store: FakeLocationShareStore
    /// Added to the world's clock, in milliseconds.
    let behind = Locked(0)
    private(set) var shares: LocationShares

    init(_ world: MapWorld, _ account: String, store: FakeLocationShareStore = FakeLocationShareStore()) async throws {
        self.world = world
        self.account = account
        self.store = store
        for groupID in ["group", "other"] { await service.set(members: ["alice", "bob", "carol"], ofGroup: groupID) }
        await service.set(clock: { Date(milliseconds: world.now.value) })
        await service.set(hub: world.hub)
        await world.hub.add(service, for: account)
        shares = try await Self.shares(world, account, service, store, behind)
    }

    private static func shares(
        _ world: MapWorld, _ account: String, _ service: FakeChatService, _ store: FakeLocationShareStore,
        _ behind: Locked<Int>
    ) async throws -> LocationShares {
        try await LocationShares(
            account: .test(account), service: service,
            transport: FakePositionTransport([world.relay, world.secondRelay]), store: store,
            now: { Date(milliseconds: world.now.value + behind.value) })
    }

    func restart() async throws {
        await shares.close()
        shares = try await Self.shares(world, account, service, store, behind)
    }

    /// Waits for the looks that a start or a stop set off, and leaves none under way.
    func rest() async throws {
        try await restart()
        try await shares.follow("group")
    }

    /// Delivers a notice to this device alone, as its MarmotKit would.
    func receive(_ notice: LocationShareNotice, from sender: String) async {
        let message = GroupMessage(
            id: "message", senderID: sender, kind: notice.kind, content: notice.content, tags: [], sentAt: Date())
        await service.push(event: GroupEvent(accountID: account, groupID: "group", payload: .message(message)))
    }

    func push(_ payload: GroupEvent.Payload) async {
        await service.push(event: GroupEvent(accountID: account, groupID: "group", payload: payload))
    }

    func sharer(_ accountID: String) async -> LocationShares.Sharer? {
        await shares.sharers(in: "group").first { $0.accountID == accountID }
    }

    func position(_ accountID: String) async -> Position? { await sharer(accountID)?.position }

    func here(_ latitude: Double = 1.5) -> Position {
        Position(latitude: latitude, longitude: 2.5, accuracy: 5, measuredAt: world.seconds)
    }

    /// Nil when no share of the group had a turn.
    @discardableResult
    func send(_ latitude: Double = 1.5) async -> LocationShares.Outcome? {
        await shares.send(here(latitude))["group"]
    }

    var sent: [LocationShareNotice] {
        get async {
            await service.sentEvents.compactMap { LocationShareNotice.parse(kind: $0.kind, content: $0.content) }
        }
    }

    var kept: [OwnLocationShare] { store.kept }
}

/// A share as another member's 4840 names it, whose events a test makes itself.
struct AnnouncedShare: Sendable {
    let author: GuestKey
    let share: String
    var key = String(repeating: "7", count: 64)

    init(_ number: Int, share: String = LocationSignalTests.share) {
        author = LocationSignalTests.numbered(number)
        self.share = share
    }

    func on(at: Int = MapWorld.start * 1000, until: Int? = nil) -> LocationShareNotice {
        LocationShareNotice(share: share, at: at, author: author.publicKey, key: key, until: until)
    }

    func event(_ latitude: Double, _ createdAt: Int) -> PositionEvent {
        let position = Position(latitude: latitude, longitude: 2.5, accuracy: 5, measuredAt: createdAt)
        return PositionEvent(position, author: author, key: key, createdAt: createdAt)!
    }

    func closing(_ createdAt: Int) -> PositionEvent {
        PositionEvent(nil, author: author, key: key, createdAt: createdAt)!
    }
}

/// The groups that the changes of a device's shares named, in order.
final class ToldChanges: Sendable {
    private let heard = Locked<[String]>([])
    private let listening: Task<Void, Never>

    init(_ shares: LocationShares) async {
        let changes = await shares.changes()
        listening = Task { [heard] in
            for await groupID in changes { heard.change { $0.append(groupID) } }
        }
    }

    deinit { listening.cancel() }

    var all: [String] { heard.value }
    func forget() { heard.value = [] }
}

/// Long enough for what a call set off to have begun.
func settle() async { try? await Task.sleep(for: .milliseconds(40)) }

/// Whether the task ends while a test waits for it.
@MainActor
func ends<Value, Failure>(_ task: Task<Value, Failure>) async -> Bool {
    let hasEnded = Locked(false)
    Task {
        _ = await task.result
        hasEnded.value = true
    }
    return await eventually { hasEnded.value }
}

/// A suite in which Alice's phone shares and Bob watches.
@MainActor
protocol SharingSuite {
    var world: MapWorld { get }
    var alice: MapDevice { get }
    var bob: MapDevice { get }
}

extension SharingSuite {
    static func devices() async throws -> (MapWorld, MapDevice, MapDevice) {
        let world = MapWorld()
        let alice = try await MapDevice(world, "alice")
        let bob = try await MapDevice(world, "bob")
        try await bob.shares.follow("group")
        try await bob.shares.openMap(of: "group")
        return (world, alice, bob)
    }

    /// Every event the first relay took.
    var events: [PositionEvent] { get async { await world.relay.events } }

    var latitude: Double? { get async { await bob.position("alice")?.latitude } }

    func isSeen(at expected: Double) async -> Bool { await eventually { await latitude == expected } }

    func isGone() async -> Bool { await eventually { await bob.sharer("alice") == nil } }

    /// Whether an event is under the keys a 4840 named, and what it holds.
    nonisolated func opened(_ event: PositionEvent, _ notice: LocationShareNotice) -> OpenedPosition? {
        event.pubkey == notice.author ? event.open(key: notice.key) : nil
    }

    nonisolated func isClosing(_ event: PositionEvent, _ notice: LocationShareNotice) -> Bool {
        opened(event, notice) == .end
    }

    /// Sends a position, waits a minute and changes the group, so that the next one needs a new key.
    func shareUntilAKeyIsDue() async throws -> LocationShareNotice {
        try await alice.shares.start(in: "group")
        #expect(await alice.send(1) == .sent)
        #expect(await isSeen(at: 1))
        world.pass(60)
        await alice.service.set(deviceCount: 2, of: "bob", inGroup: "group")
        return try #require(await alice.sent.first)
    }

    /// Holds the first relay's events that a test names, until the step is opened.
    func holdRelay(_ isHeld: @escaping @Sendable (PositionEvent) -> Bool = { _ in true }) async -> HeldStep {
        let step = HeldStep()
        await world.relay.onSend { if isHeld($0) { await step.pass() } }
        return step
    }
}
