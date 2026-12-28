import Foundation
import Observation

/// For how long a person shares where they are.
public enum ShareLength: CaseIterable, Sendable {
    case hour, day, untilStopped

    /// The end in seconds since 1970. A day ends at the next midnight on the phone's own clock.
    func end(from date: Date, in calendar: Calendar) -> Int? {
        switch self {
        case .hour: Int(date.timeIntervalSince1970) + 3600
        case .day: calendar.dateInterval(of: .day, for: date).map { Int($0.end.timeIntervalSince1970) }
        case .untilStopped: nil
        }
    }
}

/// What a person has to know of a share of theirs that runs.
public enum ShareNotice: Hashable, Sendable {
    /// Why others see the person move only while Kannu is open.
    public enum Reason: Sendable { case whileUsing, refreshDenied, refreshRestricted }

    case onlyWhileOpen(Reason)
    case rough
    case noRelayAnswers
    /// The others have got no new position for half an hour, though the phone tried. Since when, in
    /// seconds since 1970, or nil when they never got one.
    case oldPosition(since: Int?, isDateRefused: Bool)
}

/// The shares of this phone as a person starts, sees and stops them, and the number of those who
/// share in each chat. It lives as long as the account is on the phone, in the background too. A
/// computer has it for the numbers and to stop what the person's phone shares.
@MainActor
@Observable
public final class LocationSharingModel {
    public struct Request: Identifiable, Sendable, Equatable {
        public let groupID: String
        public let length: ShareLength

        public var id: String { groupID }
    }

    public struct FailedStart: Sendable, Equatable {
        public enum Reason: Sendable { case notAllowed, noRelayAnswered, notSent }

        public let groupID: String
        public let reason: Reason
    }

    /// What is left after a stop, for the person to read once.
    public enum Unfinished: Sendable { case waiting, notKept }

    /// How long a start that no relay answers is tried again, in seconds, and the pause between.
    static let patience = 60
    static let retryPause = Duration.seconds(1)
    /// Seconds without a relay that took a position after which the person is told.
    static let oldAfter = 30 * 60
    /// The pause between a computer's tries to tell of a stop.
    static let owingPause = Duration.seconds(60)

    /// A share that waits for Kannu's own page before the system's question.
    public private(set) var explaining: Request?
    /// The group whose relays a start waits for.
    public private(set) var starting: String?
    public private(set) var failedStart: FailedStart?
    public private(set) var unfinished: Unfinished?
    /// How many share in each chat that was opened, this account too. Without those where nobody
    /// does.
    public private(set) var counts: [String: Int] = [:]
    public let sender: PositionSender

    let shares: LocationShares
    @ObservationIgnored private let phone: any PhoneLocation
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let calendar: Calendar
    @ObservationIgnored private let wait: @Sendable (Duration) async -> Void
    @ObservationIgnored private var followed: Set<String> = []
    /// Of the start under way. A person who gives up leaves it with another number.
    @ObservationIgnored private var attempt = 0
    @ObservationIgnored private var watching: Task<Void, Never>?
    @ObservationIgnored private var ticking: Task<Void, Never>?
    @ObservationIgnored private var retrying: Task<Void, Never>?

    /// On a computer `phone` is nil. `wait` pauses for that long, or until its task is cancelled.
    public init(
        shares: LocationShares, phone: (any PhoneLocation)?, now: @escaping @Sendable () -> Date = { Date() },
        calendar: Calendar = .autoupdatingCurrent, tick: Duration = .seconds(10),
        wait: @escaping @Sendable (Duration) async -> Void = { try? await Task.sleep(for: $0) }
    ) {
        let isComputer = phone == nil
        let phone = phone ?? NoLocation()
        self.shares = shares
        self.phone = phone
        self.now = now
        self.calendar = calendar
        self.wait = wait
        sender = PositionSender(shares: shares, phone: phone, now: now, wait: wait)
        sender.lostPermission = { [weak self] in await self?.stopAll() }
        watching = Task { [weak self] in
            for await _ in await shares.changes() { await self?.refresh() }
        }
        // Time alone ends a share, which nothing tells of.
        ticking = Task { [weak self] in
            while !Task.isCancelled {
                await self?.refresh()
                try? await Task.sleep(for: tick)
            }
        }
        guard isComputer else { return }
        // No system wakes it for what is left of a stop.
        retrying = Task { [weak self] in
            while !Task.isCancelled {
                await wait(Self.owingPause)
                await self?.goOnWithStops()
            }
        }
    }

    deinit {
        watching?.cancel()
        ticking?.cancel()
        retrying?.cancel()
    }

    private var seconds: Int { Int(now().timeIntervalSince1970) }

    private func refresh() async {
        await sender.update()
        if unfinished != nil, !sender.isOwing { unfinished = nil }
        var counts: [String: Int] = [:]
        for groupID in followed {
            let count = await shares.sharers(in: groupID).count
            if count > 0 { counts[groupID] = count }
        }
        if self.counts != counts { self.counts = counts }
    }

    // MARK: What a person sees

    /// The shares this phone runs, for the bar and the profile.
    public var own: [LocationShares.Own] { sender.own }

    public func notices(in groupID: String) -> [ShareNotice] {
        guard let share = own.first(where: { $0.groupID == groupID }) else { return [] }
        var notices: [ShareNotice] = []
        let access = sender.access
        if access.permission == .whileUsing {
            notices.append(.onlyWhileOpen(.whileUsing))
        } else if access.refresh != .available {
            notices.append(.onlyWhileOpen(access.refresh == .denied ? .refreshDenied : .refreshRestricted))
        }
        if access.isRough { notices.append(.rough) }
        if share.state == .noAnswer { notices.append(.noRelayAnswers) }
        if let unsent = sender.unsent[groupID], seconds - unsent.since >= Self.oldAfter {
            notices.append(.oldPosition(since: share.sentAt, isDateRefused: unsent.isDateRefused))
        }
        return notices
    }

    /// Counts who shares in a chat from now on.
    public func follow(_ groupID: String) async {
        followed.insert(groupID)
        // One that fails is read again with the group's next event.
        try? await shares.follow(groupID)
        await refresh()
    }

    // MARK: Starting

    /// Starts a share, or shows the page that comes before the system's question.
    public func share(with groupID: String, for length: ShareLength) {
        guard starting == nil else { return }
        failedStart = nil
        unfinished = nil
        let request = Request(groupID: groupID, length: length)
        if phone.access.permission == .notAsked { explaining = request } else { begin(request) }
    }

    /// The person has read the page and goes on.
    public func goOn() async {
        guard let request = explaining else { return }
        explaining = nil
        await phone.askForPermission()
        begin(request)
    }

    private func begin(_ request: Request) {
        guard starting == nil else { return }
        guard phone.access.isAllowed else {
            failedStart = FailedStart(groupID: request.groupID, reason: .notAllowed)
            return
        }
        starting = request.groupID
        attempt += 1
        let until = request.length.end(from: now(), in: calendar)
        Task { [attempt] in await start(request.groupID, until: until, attempt) }
    }

    /// Tries again while no relay of the group answers, as for someone who has just joined it.
    private func start(_ groupID: String, until: Int?, _ attempt: Int) async {
        let deadline = seconds + Self.patience
        var reason: FailedStart.Reason?
        repeat {
            do {
                try await shares.start(in: groupID, until: until, position: sender.inHand)
                reason = nil
            } catch {
                reason = error as? KannuError == .groupRelaysUnreachable ? .noRelayAnswered : .notSent
            }
            guard self.attempt == attempt, reason == .noRelayAnswered, seconds < deadline else { break }
            await wait(Self.retryPause)
        } while self.attempt == attempt
        guard self.attempt == attempt else { return }
        await sender.update()
        starting = nil
        if let reason {
            failedStart = FailedStart(groupID: groupID, reason: reason)
        } else {
            await sender.shareBegan(in: groupID)
        }
    }

    /// Gives up the start that waits.
    public func giveUp() async {
        guard let groupID = starting else { return }
        starting = nil
        attempt += 1
        await shares.giveUpStart(in: groupID)
        await shares.resume()
        await refresh()
    }

    public func forgetFailedStart() { failedStart = nil }

    // MARK: Stopping

    /// Ends the account's share with a group, whichever device runs it. Throws when the group could
    /// not be read and no share is known there.
    public func stop(in groupID: String) async throws {
        if starting == groupID { await giveUp() }
        var stopped: LocationShares.Stopped?
        var failure: Error?
        await phone.awake {
            // The bar goes at once, while a silent relay keeps the rest waiting.
            let stopping = Task { try await self.shares.stop(in: groupID) }
            do { stopped = try await stopping.value } catch { failure = error }
        }
        if let stopped { note(stopped) }
        await refresh()
        if let failure { throw failure }
    }

    /// Ends every share of this phone, side by side: a silent relay keeps each waiting.
    public func stopAll() async {
        await withTaskGroup(of: Void.self) { all in
            for share in own { all.addTask { try? await self.stop(in: share.groupID) } }
        }
    }

    private func note(_ stopped: LocationShares.Stopped) {
        switch stopped {
        case .told: break
        case .waiting: if unfinished == nil { unfinished = .waiting }
        case .notKept: unfinished = .notKept
        }
    }

    private func goOnWithStops() async {
        guard sender.isOwing else { return }
        await shares.resume()
        await refresh()
    }

    public func forgetUnfinished() { unfinished = nil }

    // MARK: The app's comings and goings

    public func cameToFront() async { await sender.cameToFront() }

    public func wentToBack() async { await sender.wentToBack() }

    /// Everything that is due in a background refresh.
    public func backgroundRefresh() async {
        await sender.sendNow()
        await refresh()
    }
}
