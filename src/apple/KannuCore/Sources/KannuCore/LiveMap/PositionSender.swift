import Foundation
import Observation

/// When this phone sends where it is to the groups it shares with, and what it asks of the system
/// for that. src/docs/map.md has the rules, under What the device that shares does.
@MainActor
@Observable
public final class PositionSender {
    /// The circle's radius, and how far from the last position the others got the next one goes
    /// while Kannu is on the screen. In metres.
    public static let step = 150.0
    /// Seconds after the last send at which a phone that stays put sends again.
    static let refreshAfter = 4 * 3600
    /// Seconds until the next try to tell of a share's end.
    static let owingAfter = 15 * 60
    /// How long a position may take to measure. Less at a wake, which the system soon ends.
    static let measureLimit = Duration.seconds(45)
    static let wakeLimit = Duration.seconds(15)

    /// The newest position this phone measured. In memory only.
    public private(set) var here: Position?
    public private(set) var access: LocationAccess
    /// The shares this phone runs.
    public private(set) var own: [LocationShares.Own] = []
    /// Whether something is left of a share that is over.
    public private(set) var isOwing = false
    /// The groups that did not get the last position, and since when they have had none.
    private(set) var unsent: [String: Unsent] = [:]

    struct Unsent: Equatable {
        var since: Int
        var isDateRefused: Bool
    }

    @ObservationIgnored private let shares: LocationShares
    @ObservationIgnored private let phone: any PhoneLocation
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let wait: @Sendable (Duration) async -> Void
    /// Called when shares run that the person's permission no longer covers.
    @ObservationIgnored var lostPermission: (() async -> Void)?

    @ObservationIgnored private var isInFront = false
    @ObservationIgnored private var isMapOpen = false
    /// The last position a relay took.
    @ObservationIgnored private var sent: Position?
    /// When the groups' relays were last asked.
    @ObservationIgnored private var lookedAt: Int?
    /// The last one asked for, or nil when the system may still watch one of an earlier run.
    @ObservationIgnored private var circle: Position??
    @ObservationIgnored private var isSending = false
    @ObservationIgnored private var isEnding = false
    /// Whether the system has told what the person allows, which it does soon after every start.
    @ObservationIgnored private var isAccessTold = false
    /// Waits until the 60 seconds are over that held a position back.
    @ObservationIgnored private var holding: Task<Void, Never>?
    @ObservationIgnored private var measuring: Task<Void, Never>?
    @ObservationIgnored private var listening: Task<Void, Never>?

    init(
        shares: LocationShares, phone: any PhoneLocation, now: @escaping @Sendable () -> Date,
        wait: @escaping @Sendable (Duration) async -> Void
    ) {
        self.shares = shares
        self.phone = phone
        self.now = now
        self.wait = wait
        access = phone.access
        let events = phone.events
        listening = Task { [weak self] in
            for await event in events { self?.handle(event) }
        }
    }

    deinit {
        listening?.cancel()
        holding?.cancel()
    }

    private var seconds: Int { Int(now().timeIntervalSince1970) }

    /// A position fresh enough for a share to start with.
    var inHand: Position? {
        here.flatMap { seconds - $0.measuredAt <= LocationShares.minInterval ? $0 : nil }
    }

    // MARK: What makes it send

    /// Also called when the app was only covered for a moment, which sends nothing.
    func cameToFront() async {
        let wasAway = !isInFront
        isInFront = true
        await update()
        if wasAway { await measureAndSend() }
    }

    func wentToBack() async {
        isInFront = false
        await update()
    }

    func showsMap(_ isOpen: Bool) async {
        isMapOpen = isOpen
        await update()
    }

    /// For a wake that brings no position with it.
    func sendNow() async {
        await update()
        await measureAndSend()
    }

    /// Sends the first position of a share that has just started, unless the start did.
    func shareBegan(in groupID: String) async {
        await update()
        guard isFirstDue(in: groupID) else {
            sent = here
            return
        }
        await measureAndSend()
        // What was under way may have been sent before this share ran.
        if isFirstDue(in: groupID), holding == nil { await send() }
    }

    private func isFirstDue(in groupID: String) -> Bool {
        own.contains { $0.groupID == groupID && $0.sentAt == nil }
    }

    private func handle(_ event: PhoneEvent) {
        switch event {
        case .moved(let position):
            take(position)
            guard holding == nil, !isSending, sent.map({ $0.distance(to: position) >= Self.step }) ?? true
            else { return }
            Task { await send() }
        // Either may be what started the app, before anyone looked at which shares run.
        case .movedFar(let position):
            Task {
                await update()
                take(position)
                await measureAndSend()
            }
        case .leftCircle:
            Task { await sendNow() }
        case .accessChanged:
            isAccessTold = true
            Task { await update() }
        }
    }

    private func take(_ position: Position) {
        guard position.isSound, position.measuredAt >= here?.measuredAt ?? 0 else { return }
        here = position
        centre()
    }

    /// Measures once for everyone who asks meanwhile.
    private func measureAndSend() async {
        guard !own.isEmpty, access.isAllowed else { return }
        let work = measuring ?? Task {
            await phone.awake {
                let limit = self.isInFront ? Self.measureLimit : Self.wakeLimit
                if let position = await self.phone.measure(within: limit) { self.take(position) }
                await self.send()
            }
            measuring = nil
        }
        measuring = work
        await work.value
    }

    private func send() async {
        guard let position = here, !own.isEmpty, access.isAllowed else { return }
        isSending = true
        let outcomes = await shares.send(position)
        isSending = false
        if outcomes.values.contains(where: { $0 != .tooSoon }) { lookedAt = seconds }
        if outcomes.values.contains(.sent) { sent = position }
        for (groupID, outcome) in outcomes { note(outcome, groupID) }
        if outcomes.values.contains(where: { $0 != .sent && $0 != .ended }) {
            hold()
        } else {
            holding?.cancel()
            holding = nil
        }
        await update()
    }

    private func note(_ outcome: LocationShares.Outcome, _ groupID: String) {
        switch outcome {
        case .sent, .ended:
            unsent[groupID] = nil
        case .failed, .refusedDate, .noAnswer:
            let since = unsent[groupID]?.since ?? own.first { $0.groupID == groupID }?.sentAt ?? seconds
            unsent[groupID] = Unsent(since: since, isDateRefused: outcome == .refusedDate)
        case .tooSoon:
            break
        }
    }

    /// Sends the newest position known once the 60 seconds are over.
    private func hold() {
        guard holding == nil else { return }
        let passed = lookedAt.map { max(0, seconds - $0) } ?? 0
        holding = Task { [weak self, wait] in
            await wait(.seconds(max(1, LocationShares.minInterval - passed)))
            guard !Task.isCancelled, let self else { return }
            self.holding = nil
            await self.send()
        }
    }

    // MARK: What it asks of the system

    /// Looks again at which shares run and what the phone allows, and asks for the wakes they need.
    func update() async {
        access = phone.access
        let own = await shares.own()
        let isOwing = await shares.isOwing()
        if self.own != own { self.own = own }
        if self.isOwing != isOwing { self.isOwing = isOwing }
        unsent = unsent.filter { entry in own.contains { $0.groupID == entry.key } }
        if own.isEmpty {
            sent = nil
            holding?.cancel()
            holding = nil
        }
        phone.follow(isInFront && access.isAllowed && (!own.isEmpty || isMapOpen))
        // Without Always the system wakes nobody for these, and asking would bring up its question.
        phone.watch(!own.isEmpty && access.permission == .always)
        centre()
        phone.askForRefresh(at: refreshDate.map { Date(timeIntervalSince1970: Double($0)) })
        // Until the system has told, "not asked" may only mean that it does not know yet.
        if !own.isEmpty, !access.isAllowed, access.permission == .denied || isAccessTold, !isEnding {
            isEnding = true
            await lostPermission?()
            isEnding = false
        }
    }

    /// Around the newest position, sent or not. The system watches no circle with a rough one.
    private func centre() {
        let isWatched = !own.isEmpty && access.permission == .always && !access.isRough
        guard here != nil || !isWatched else { return }
        let centre = isWatched ? here : nil
        guard circle != .some(centre) else { return }
        circle = .some(centre)
        phone.setCircle(around: centre)
    }

    /// When a phone that nothing else wakes is to look again.
    private var refreshDate: Int? {
        var dates = own.compactMap(\.until)
        if !own.isEmpty { dates.append((own.compactMap(\.sentAt).max() ?? seconds) + Self.refreshAfter) }
        if isOwing { dates.append(seconds + Self.owingAfter) }
        return dates.min().map { max($0, seconds) }
    }
}
