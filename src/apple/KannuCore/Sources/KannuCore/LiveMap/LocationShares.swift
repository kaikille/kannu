import Foundation

/// The location shares in one account's groups: who shares now and where they are, and the shares
/// this device runs. src/docs/map.md has the rules, which every platform implements alike.
///
/// Whatever stands between two awaits here is one step for everything else that happens.
public actor LocationShares {
    /// A member whose location share counts now.
    public struct Sharer: Sendable, Equatable {
        public let accountID: String
        /// The share's end in seconds since 1970. Nil for one that runs until the person stops it.
        public let until: Int?
        /// When its last 4840 was sent, in seconds since 1970.
        public let announcedAt: Int
        /// Nil before the first position, after the closing event and for one a day old.
        public var position: Position?
        /// How old the position is, in seconds.
        public var age = 0
    }

    /// A share this device runs.
    public struct Own: Sendable, Equatable {
        public enum State: Sendable {
            case running
            /// No relay of the group answered at the last send, so the others get no position.
            /// Over with the first send that one answers, which each later send tries for.
            case noAnswer
        }

        public let groupID: String
        public var until: Int?
        public var state = State.running
        /// When a relay last took a position, in seconds since 1970. Nil before the first.
        public var sentAt: Int?
    }

    /// What became of a position in one group.
    public enum Outcome: Sendable {
        case sent
        /// Less than `minInterval` after the last one under the share's key, or after the last
        /// time the relays were asked, which serves every share at once.
        case tooSoon
        /// The share is over: its time came, another device of the account ended or replaced it,
        /// or this device is no longer in the group.
        case ended
        /// No relay of the group answered, so someone taken out of it could still have the key.
        case noAnswer
        /// The group could not be read, the position not sent or a new key not handed out.
        case failed
        /// No relay took it, and one of them refused it for its date.
        case refusedDate
    }

    /// How far a stop came.
    public enum Stopped: Sendable {
        /// The group was told, and no position is left on a relay.
        case told
        /// It has ended here. The group or a relay is still to be told, which `resume` does.
        case waiting
        /// As waiting, and this device could not write it down. Every later call tries again. An
        /// app that is closed before one succeeds may run the share again after its next start, or
        /// leave the group untold.
        case notKept
    }

    /// How long a 4840 counts, in milliseconds, how far ahead of the clock one may be, and how old
    /// one gets before the next goes out.
    static let noticeLifetime = 7 * 24 * 3600 * 1000
    static let renewAfter = 6 * 24 * 3600 * 1000
    /// Seconds between two positions under one key.
    public static let minInterval = 60
    /// How many seconds ahead of the clock a position's event may be before it has to wait.
    static let maxAhead = 600
    /// How long after the relays answered a position may still go out, in milliseconds.
    static let answerLifetime = 10_000
    public static let signOutLimit = Duration.seconds(10)
    /// Seconds after which a notice that MarmotKit still holds back counts as refused: it keeps
    /// the row of one it refused as it keeps that of one that waits.
    private static let refusedAfter = 3600

    private static let kinds = [LocationShareNotice.onKind, LocationShareNotice.offKind]

    /// How far a notice of this account's has come. One the group went on without is no longer
    /// among the stored ones.
    private enum Told: Comparable { case no, refused, waiting, published }

    /// What one account said of its shares in a group.
    private struct Said {
        /// The 4840 with the highest at.
        var latest: LocationShareNotice?
        var ended: Set<String> = []
    }

    /// The newest event taken from an account's share.
    private struct Taken {
        let share: String
        let author: String
        let id: String
        let createdAt: Int
        let position: Position?
    }

    private enum Work { case reading, checking }

    /// Whether work for a group is under way, and whether it was asked for since that began.
    private struct Turn {
        var isRunning = false
        var isDue = false
    }

    private struct Group {
        var isRead = false
        /// The reads that failed since the last one that worked, and the next one.
        var failures = 0
        var rereading: Task<Void, Never>?
        /// How often this device left it.
        var departures = 0
        var turns: [Work: Turn] = [:]
        var roster = GroupRoster()
        /// By account, as the rest.
        var said: [String: Said] = [:]
        var taken: [String: Taken] = [:]
        /// The newest event of the share that counts that is still too far ahead of the clock.
        var early: [String: PositionEvent] = [:]
    }

    /// An account, and the author and the key its share has now.
    private struct Asked: Hashable {
        let accountID: String
        let author: String
        let key: String
    }

    /// One closing event and one 4841 of a share at a time.
    private struct Turns {
        let closing = Turnstile()
        let telling = Turnstile()
    }

    private let account: Account
    private let service: any ChatService
    private let transport: any PositionTransport
    private let store: any LocationShareStore
    private let now: @Sendable () -> Date

    /// One start, one send or one look at a running share at a time. Ending a share never waits
    /// for it.
    private let working = Turnstile()
    /// One change of what the relays are asked at a time.
    private let asking = Turnstile()
    private var asked: Set<Asked> = []
    /// One look at a group at a time, so that no older one replaces a newer.
    private let looking = Turnstile()

    private var groups: [String: Group] = [:]
    private var openGroup: String?
    /// How often a map was opened or closed. An `openMap` that finds another count after its look
    /// leaves the map to the later call.
    private var mapChanges = 0
    private var ownShares: [OwnLocationShare]
    private var turns: [String: Turns] = [:]
    /// The shares that were stopped since the app started and still owe something.
    private var stopped: Set<String> = []
    /// The shares for whose group no relay answered at the last look, and when that was.
    private var unanswered: Set<String> = []
    private var lookedAt = 0
    /// How often a group's share was stopped here, or its invitation accepted. A start that finds
    /// another count than it began with gives up.
    private var stops: [String: Int] = [:]
    private var isSigningOut = false
    private var hasSignedOut = false
    /// Whether the store has the shares as they are, and whether it has every end among them.
    private var isSaved = true
    private var isStopSaved = true

    private var listeners: [UUID: AsyncStream<String>.Continuation] = [:]
    /// Waits for each piece of work that is under way.
    private var underWay: [UUID: @Sendable () async -> Void] = [:]
    private var following: Task<Void, Never>?

    /// Follows the groups' events from here on. Throws when the store cannot be read.
    public init(
        account: Account, service: any ChatService, transport: any PositionTransport, store: any LocationShareStore,
        now: @escaping @Sendable () -> Date = { Date() }
    ) async throws {
        self.account = account
        self.service = service
        self.transport = transport
        self.store = store
        self.now = now
        ownShares = try store.load(accountID: account.id)
        // A change of these groups is heeded from the start on.
        for share in ownShares { heed(share.groupID) }
        let events = await service.groupEvents()
        following = Task { [weak self] in
            for await event in events { await self?.handle(event) }
        }
    }

    deinit { following?.cancel() }

    /// Ends the watching and waits for what is under way, which with a silent relay takes some 20
    /// seconds.
    public func close() async {
        following?.cancel()
        await closeMap()
        await transport.close()
        for group in groups.values { group.rereading?.cancel() }
        while let wait = underWay.values.first { await wait() }
        listeners.values.forEach { $0.finish() }
        keep()
    }

    private var milliseconds: Int { Int((now().timeIntervalSince1970 * 1000).rounded()) }
    private var seconds: Int { milliseconds / 1000 }

    /// The group in which something changed, a share of this device's too. What only time changes,
    /// such as an age or an end, is not told: ask `sharers` again.
    public func changes() -> AsyncStream<String> {
        let id = UUID()
        return AsyncStream { continuation in
            listeners[id] = continuation
            continuation.onTermination = { [weak self] _ in
                Task { await self?.removeListener(id) }
            }
        }
    }

    private func removeListener(_ id: UUID) { listeners[id] = nil }

    private func deliver(_ groupID: String) { listeners.values.forEach { $0.yield(groupID) } }

    /// Runs work in a task of its own, which `close` waits for. It goes on when the caller is
    /// cancelled, such as a view that goes away: MarmotKit sends nothing from a cancelled task.
    @discardableResult
    private func spawn<Value: Sendable>(_ work: @escaping @Sendable () async -> Value) -> Task<Value, Never> {
        let id = UUID()
        let task = Task {
            let value = await work()
            underWay[id] = nil
            return value
        }
        underWay[id] = { _ = await task.value }
        return task
    }

    private func seeThrough<Value: Sendable>(_ work: @escaping @Sendable () async throws -> Value) async throws -> Value {
        let task = Task { try await work() }
        spawn { _ = await task.result }
        return try await task.value
    }

    private func note(_ line: String) { CallLog.note("location shares: \(line)") }

    // MARK: What the group says

    private func handle(_ event: GroupEvent) {
        guard event.accountID == account.id else { return }
        let groupID = event.groupID
        switch event.payload {
        case .message(let message):
            guard LocationShareNotice.parse(kind: message.kind, content: message.content) != nil else { return }
        case .joined, .stateChanged:
            // Who is a member may have changed.
            guard groups[groupID] != nil else { return }
        case .ended:
            guard groups[groupID] != nil else { return }
            groups[groupID, default: Group()].isRead = true
            groups[groupID, default: Group()].roster.isThisDeviceIn = false
            groups[groupID, default: Group()].departures += 1
            // Now and not by the look, which may find this device back in the group already.
            endAll(in: groupID)
        }
        // A check waits for a send, which the look at what the others share does not.
        inTurn(.reading, groupID) {
            await self.read(groupID)
            await self.publish(groupID)
            if await !self.ownIDs(in: groupID).isEmpty {
                await self.inTurn(.checking, groupID) { await self.checkAll(in: groupID) }
            }
        }
    }

    /// Runs one kind of work for a group, one at a time. However often it is asked for meanwhile,
    /// it runs once more after that.
    private func inTurn(_ kind: Work, _ groupID: String, _ work: @escaping @Sendable () async -> Void) {
        var turn = groups[groupID]?.turns[kind] ?? Turn()
        turn.isDue = true
        let isRunning = turn.isRunning
        turn.isRunning = true
        groups[groupID, default: Group()].turns[kind] = turn
        if isRunning { return }
        spawn {
            while await self.isDue(kind, groupID) { await work() }
        }
    }

    private func isDue(_ kind: Work, _ groupID: String) -> Bool {
        let isDue = groups[groupID]?.turns[kind]?.isDue ?? false
        groups[groupID, default: Group()].turns[kind] = Turn(isRunning: isDue)
        return isDue
    }

    /// Makes the group one whose changes count from here on.
    private func heed(_ groupID: String) {
        if groups[groupID] == nil { groups[groupID] = Group() }
    }

    private func react(to groupID: String) async {
        await read(groupID)
        await publish(groupID)
        await checkAll(in: groupID)
    }

    private func checkAll(in groupID: String) async {
        for id in ownIDs(in: groupID) { await check(id) }
    }

    private func counts(_ said: Said) -> Bool {
        guard let latest = said.latest, !said.ended.contains(latest.share) else { return false }
        let now = milliseconds
        return latest.at <= now + Self.noticeLifetime && now - latest.at < Self.noticeLifetime
            && latest.until.map { now / 1000 < $0 } ?? true
    }

    /// Judges everything that is stored of the group anew: what counted before may be left out now.
    @discardableResult
    private func look(at groupID: String) async throws -> GroupRoster {
        try await looking.pass {
            var everyone: [String: Said] = [:]
            // One that is through meanwhile is gone from the shares, and its 4841 may not be among
            // those read.
            let addEnded = { (everyone: inout [String: Said]) in
                for share in self.ownShares where share.hasEnded && share.groupID == groupID {
                    everyone[self.account.id, default: Said()].ended.insert(share.share)
                }
            }
            addEnded(&everyone)
            heed(groupID)
            let departures = groups[groupID]?.departures
            var roster = try await service.roster(ofGroup: groupID, account: account)
            let last = milliseconds + Self.noticeLifetime
            for stored in try await service.storedGroupEvents(inGroup: groupID, kinds: Self.kinds, account: account)
            where stored.isPublished {
                let message = stored.message
                guard let notice = LocationShareNotice.parse(kind: message.kind, content: message.content)
                else { continue }
                var said = everyone[message.senderID] ?? Said()
                if notice.type == .off {
                    said.ended.insert(notice.share)
                } else if notice.at <= last,
                    said.latest.map({ (notice.at, notice.author) > ($0.at, $0.author) }) ?? true {
                    said.latest = notice
                }
                everyone[message.senderID] = said
            }
            addEnded(&everyone)
            var group = groups[groupID] ?? Group()
            // The roster may be from before this device was taken out.
            if group.departures != departures { roster.isThisDeviceIn = false }
            group.isRead = true
            group.failures = 0
            group.roster = roster
            group.said = everyone
            groups[groupID] = group
            return roster
        }
    }

    /// Looks whether the group still is one. MarmotKit may not have told that an admin disbanded it.
    private func isDisbanded(_ groupID: String) async -> Bool {
        do {
            return try await look(at: groupID).isDisbanded
        } catch {
            note("reading a group failed: \(error)")
            return false
        }
    }

    /// Looks at a group that was read before. When that fails, what was read stays, and it goes
    /// again after a second and then at longer and longer intervals.
    private func read(_ groupID: String) async {
        do {
            try await look(at: groupID)
            return
        } catch {
            note("reading a group failed: \(error)")
        }
        var group = groups[groupID] ?? Group()
        let delay = Duration.seconds(1 << min(group.failures, 6))
        group.failures += 1
        let hasLeft = group.isRead && !group.roster.isThisDeviceIn
        if !hasLeft, group.rereading == nil {
            group.rereading = Task { [weak self] in
                guard (try? await Task.sleep(for: delay)) != nil else { return }
                await self?.readAgain(groupID)
            }
        }
        groups[groupID] = group
    }

    private func readAgain(_ groupID: String) {
        groups[groupID]?.rereading = nil
        guard let group = groups[groupID], group.failures > 0 else { return }
        spawn { await self.react(to: groupID) }
    }

    /// Reads who shares with a group from this device's storage, which every later event of a
    /// share there does too. Throws what the service throws.
    public func follow(_ groupID: String) async throws {
        try await look(at: groupID)
        await publish(groupID)
    }

    private func publish(_ groupID: String) async {
        await ask()
        deliver(groupID)
    }

    /// False while MarmotKit holds the notice back.
    private func tell(_ notice: LocationShareNotice, to groupID: String) async throws -> Bool {
        let isPublished = try await service.sendGroupEvent(
            kind: notice.kind, content: notice.content, tags: [], toGroup: groupID, account: account)
        await read(groupID)
        await publish(groupID)
        return isPublished
    }

    /// What this account told a group, and how far each notice came.
    private func ownNotices(in groupID: String) async throws -> [(notice: LocationShareNotice, told: Told)] {
        try await service.storedGroupEvents(inGroup: groupID, kinds: Self.kinds, account: account).compactMap {
            let message = $0.message
            guard message.senderID == account.id,
                let notice = LocationShareNotice.parse(kind: message.kind, content: message.content)
            else { return nil }
            if $0.isPublished { return (notice, .published) }
            let isWaiting = seconds - Int(message.sentAt.timeIntervalSince1970) < Self.refusedAfter
            return (notice, isWaiting ? .waiting : .refused)
        }
    }

    private func told(_ groupID: String, of isIt: (LocationShareNotice) -> Bool) async throws -> Told {
        try await ownNotices(in: groupID).filter { isIt($0.notice) }.map(\.told).max() ?? .no
    }

    // MARK: The map

    /// The members who share with the group now, this account too.
    public func sharers(in groupID: String) -> [Sharer] {
        guard var group = groups[groupID], group.roster.isThisDeviceIn else { return [] }
        takeDue(&group)
        groups[groupID] = group
        let now = seconds
        return group.said.sorted { $0.key < $1.key }.compactMap { accountID, said in
            guard counts(said), let latest = said.latest, group.roster.devices[accountID] != nil else { return nil }
            var sharer = Sharer(accountID: accountID, until: latest.until, announcedAt: latest.at / 1000)
            if let taken = group.taken[accountID], taken.share == latest.share, let position = taken.position,
                now - position.measuredAt < PositionEvent.lifetime {
                sharer.position = position
                sharer.age = max(0, now - position.measuredAt)
            }
            return sharer
        }
    }

    /// Takes the group's positions from the relays until `closeMap` or the next `openMap`. Reads
    /// the group as `follow` does, and throws only when nothing has read it before.
    public func openMap(of groupID: String) async throws {
        mapChanges += 1
        let change = mapChanges
        // What counted when it was read may have been left out since, with no event of its own.
        if groups[groupID]?.isRead == true { await read(groupID) } else { try await look(at: groupID) }
        guard mapChanges == change else { return }
        openGroup = groupID
        await ask()
    }

    public func closeMap() async {
        mapChanges += 1
        openGroup = nil
        await ask()
    }

    private func ask() async {
        await asking.pass {
            var wanted: Set<Asked> = []
            if let openGroup, let group = groups[openGroup], group.roster.isThisDeviceIn {
                for (accountID, said) in group.said where counts(said) && group.roster.devices[accountID] != nil {
                    guard let latest = said.latest else { continue }
                    wanted.insert(Asked(accountID: accountID, author: latest.author, key: latest.key))
                }
            }
            // Asked again also for the same authors under another account or key: a relay hands an
            // event over once, and one that no key opened then may open now.
            guard wanted != asked else { return }
            asked = wanted
            await transport.subscribe(to: Set(wanted.map(\.author)).sorted()) { [weak self] event in
                guard event.isSound else { return }
                await self?.take(event)
            }
        }
    }

    /// Takes an event that is whole and signed.
    private func take(_ event: PositionEvent) {
        guard let openGroup, var group = groups[openGroup] else { return }
        var isTaken = false
        // Two accounts can name the same author: a member can copy another one's 4840.
        for (accountID, said) in group.said where counts(said) {
            guard let latest = said.latest, latest.author == event.pubkey else { continue }
            if event.createdAt <= seconds + Self.maxAhead {
                if let taken = taken(from: event, by: latest, after: group.taken[accountID]) {
                    group.taken[accountID] = taken
                    isTaken = true
                }
                continue
            }
            // The relay hands it over once, so it waits here for its time.
            let early = group.early[accountID]
            let isNewest = early.map { $0.pubkey != event.pubkey || event.isNewer(than: $0.createdAt, $0.id) } ?? true
            if isNewest, event.open(key: latest.key) != nil { group.early[accountID] = event }
        }
        groups[openGroup] = group
        if isTaken { deliver(openGroup) }
    }

    private func taken(from event: PositionEvent, by notice: LocationShareNotice, after last: Taken?) -> Taken? {
        guard let expiration = event.expiration, expiration > seconds,
            notice.until.map({ event.createdAt < $0 }) ?? true
        else { return nil }
        if let last, last.author == event.pubkey, !event.isNewer(than: last.createdAt, last.id) { return nil }
        guard let opened = event.open(key: notice.key) else { return nil }
        return Taken(
            share: notice.share, author: event.pubkey, id: event.id, createdAt: event.createdAt,
            position: opened.position)
    }

    /// Takes the events that came too early and are no longer.
    private func takeDue(_ group: inout Group) {
        for (accountID, event) in group.early where event.createdAt <= seconds + Self.maxAhead {
            group.early[accountID] = nil
            guard let said = group.said[accountID], counts(said), let latest = said.latest,
                latest.author == event.pubkey,
                let taken = taken(from: event, by: latest, after: group.taken[accountID])
            else { continue }
            group.taken[accountID] = taken
        }
    }

    // MARK: The shares of this device

    private func ownIDs(in groupID: String? = nil) -> [String] {
        ownShares.filter { groupID == nil || $0.groupID == groupID }.map(\.share)
    }

    private func ownShare(_ id: String) -> OwnLocationShare? { ownShares.first { $0.share == id } }

    /// Keeps the shares as they are now, and none of them once the account has signed out.
    private func save() throws {
        isSaved = false
        try store.save(hasSignedOut ? [] : ownShares, accountID: account.id)
        isSaved = true
        isStopSaved = true
    }

    /// Tries again to keep what could not be kept.
    private func keep() {
        guard !isSaved else { return }
        do {
            try save()
            return
        } catch {
            note("keeping the shares failed: \(error)")
        }
        // The older list would have a share that was stopped run again after a restart. On a full
        // disk it can still be deleted.
        if !isStopSaved, (try? store.save([], accountID: account.id)) != nil { isStopSaved = true }
    }

    /// Applies and keeps a change of a share. Nil when the share is gone.
    @discardableResult
    private func change(_ id: String, _ apply: (inout OwnLocationShare) -> Void) throws -> OwnLocationShare? {
        guard let index = ownShares.firstIndex(where: { $0.share == id }) else { return nil }
        var share = ownShares[index]
        apply(&share)
        ownShares[index] = share
        try save()
        return share
    }

    /// The shares this device runs now.
    public func own() -> [Own] {
        ownShares.filter { !$0.hasEnded && !isOver($0) }.map {
            let sentAt = ([$0.current].compactMap(\.self) + $0.replaced).map(\.lastSentAt).max() ?? 0
            return Own(
                groupID: $0.groupID, until: $0.until, state: unanswered.contains($0.share) ? .noAnswer : .running,
                sentAt: sentAt > 0 ? sentAt : nil)
        }
    }

    /// Whether something is left of a share that is over, for which the app has to wake once more.
    public func isOwing() -> Bool { !isSaved || ownShares.contains { $0.hasEnded || isOver($0) } }

    /// Ends a share here, which `keep` then writes down.
    private func endNow(_ id: String, owesOff: Bool) {
        guard let index = ownShares.firstIndex(where: { $0.share == id }) else { return }
        var share = ownShares[index]
        groups[share.groupID, default: Group()].said[account.id, default: Said()].ended.insert(id)
        if owesOff { stopped.insert(id) }
        if share.hasEnded { return }
        isSaved = false
        share.hasEnded = true
        share.owesOff = owesOff
        // Without keys it is another device's, which no restart runs here.
        if let keys = share.current {
            isStopSaved = false
            share.replaced.append(keys)
            share.current = nil
        }
        ownShares[index] = share
    }

    /// Ends every share of this device in a group.
    private func endAll(in groupID: String) {
        for id in ownIDs(in: groupID) { endNow(id, owesOff: true) }
    }

    /// Ends a share, here also when that cannot be written down.
    private func end(_ id: String, owesOff: Bool) async {
        guard let groupID = ownShare(id)?.groupID else { return }
        endNow(id, owesOff: owesOff)
        keep()
        await publish(groupID)
    }

    /// Ends this device's shares of a group whose invitation the person accepts, since one from
    /// before it is not to go on. For the app to call before `ChatService.acceptInvitation`: it
    /// sends nothing, and the next `resume` or look tells the group. A start that waits meanwhile
    /// shares nothing. When it cannot be written down the share has ended all the same and every
    /// later call tries again, but an app that is closed before one succeeds may run the share
    /// again after its next start.
    public func endBeforeAccepting(_ groupID: String) {
        stops[groupID, default: 0] += 1
        endAll(in: groupID)
        keep()
        deliver(groupID)
    }

    /// Ends a start that is under way, for a person who gives it up. A share that another device of
    /// the account runs there goes on.
    public func giveUpStart(in groupID: String) { endBeforeAccepting(groupID) }

    /// Above the highest at of the account's own 4840s in the group, this device's unpublished
    /// ones too, also when its clock is behind.
    private func nextAt(in groupID: String) -> Int {
        let now = milliseconds
        let latest = groups[groupID]?.said[account.id]?.latest?.at
        let all = ownShares.filter { $0.groupID == groupID }.map(\.at) + [latest].compactMap(\.self)
        return all.filter { $0 <= now + Self.noticeLifetime }.map { $0 + 1 }.reduce(now, max)
    }

    private func isOver(_ share: OwnLocationShare) -> Bool { share.until.map { $0 <= seconds } ?? false }

    private func isRecent(_ at: Int) -> Bool { (0..<Self.minInterval).contains(seconds - at) }

    private func isNewKeyDue(_ share: OwnLocationShare, in roster: GroupRoster, told: Told) -> Bool {
        if share.epoch != roster.epoch || share.devices != roster.devices { return true }
        // A clock that was set back leaves the next event under the key, or the 4840, too far
        // ahead for a reader.
        if let keys = share.current, keys.lastEventAt > seconds + Self.maxAhead { return true }
        let age = milliseconds - share.at
        return told >= .waiting && (age >= Self.renewAfter || age < -Self.noticeLifetime)
    }

    /// How far the 4840 with the share's current keys has come.
    private func announced(_ share: OwnLocationShare) async throws -> Told {
        guard let author = share.current?.author else { return .no }
        return try await told(share.groupID) { $0.share == share.share && $0.author == author }
    }

    /// Looks up how far the 4840 has come, and keeps whether it was published.
    @discardableResult
    private func settle(_ id: String) async throws -> Told {
        guard let share = ownShare(id), !share.hasEnded else { return .no }
        let told = try await announced(share)
        let isAnnounced = told == .published
        if share.isAnnounced != isAnnounced { try change(id) { $0.isAnnounced = isAnnounced } }
        return told
    }

    /// Hands the share's current keys to the group.
    private func announce(_ id: String) async throws {
        let share = try change(id) {
            guard !$0.hasEnded else { return }
            $0.at = nextAt(in: $0.groupID)
            $0.isAnnounced = false
        }
        guard let share, !share.hasEnded, let keys = share.current, let author = keys.author else { return }
        let notice = LocationShareNotice(share: id, at: share.at, author: author, key: keys.key, until: share.until)
        if try await tell(notice, to: share.groupID) { try change(id) { $0.isAnnounced = true } }
    }

    /// Whether nobody stopped the group's share or signed out since the count was read.
    private func isWanted(_ groupID: String, since count: Int) -> Bool {
        !isSigningOut && stops[groupID, default: 0] == count
    }

    private func isCurrent(_ position: Position) -> Bool {
        position.isSound && seconds - position.measuredAt <= PositionEvent.maxMeasuredBefore
    }

    /// Whether what the relays answered then still says who is in the group. Not after a sleep, nor
    /// once the clock was set back.
    private func holds(_ answeredAt: Int) -> Bool { (0...Self.answerLifetime).contains(milliseconds - answeredAt) }

    /// Shares with a group until a time in seconds since 1970, or until `stop`, in place of a share
    /// of this account that runs there. An end that has passed starts nothing, nor does a start
    /// that a `stop` or `stopAll` overtakes. Takes as long as `ChatService.catchUp`. Throws when no
    /// relay of the group answered or the group could not be told, and nothing is shared then.
    ///
    /// A position goes out in the same call when MarmotKit published the 4840 at once and the group
    /// is still as the relays had it. The next `send` is due at once when it did not.
    public func start(in groupID: String, until: Int? = nil, position: Position? = nil) async throws {
        let count = stops[groupID, default: 0]
        heed(groupID)
        let departures = groups[groupID]?.departures
        try await seeThrough {
            try await self.start(in: groupID, until: until, position: position, stops: count, departures: departures)
        }
    }

    private func start(
        in groupID: String, until: Int?, position: Position?, stops count: Int, departures: Int?
    ) async throws {
        try await working.pass {
            keep()
            guard isWanted(groupID, since: count), until.map({ $0 > seconds }) ?? true else { return }
            if await isDisbanded(groupID) {
                for id in ownIDs(in: groupID) {
                    await end(id, owesOff: false)
                    await tidy(id)
                }
                throw KannuError.notReady
            }
            let isCaughtUp = await catchUp([groupID]).contains(groupID)
            let answeredAt = milliseconds
            guard isWanted(groupID, since: count) else { return }
            guard isCaughtUp else { throw KannuError.groupRelaysUnreachable }
            let roster = try await look(at: groupID)
            guard roster.isThisDeviceIn else { throw KannuError.notReady }
            for id in ownIDs(in: groupID) {
                await end(id, owesOff: true)
                await finish(id)
            }
            guard isWanted(groupID, since: count) else { return }
            guard groups[groupID]?.departures == departures else { throw KannuError.notReady }
            let share = OwnLocationShare(
                groupID: groupID, share: Self.random(bytes: 16), until: until, current: .init(), epoch: roster.epoch,
                devices: roster.devices)
            // From here on a stop finds it and ends it.
            ownShares.append(share)
            do {
                try save()
            } catch {
                ownShares.removeLast()
                throw error
            }
            do {
                try await announce(share.share)
            } catch {
                // The 4840 may have gone out all the same.
                await end(share.share, owesOff: true)
                if isWanted(groupID, since: count) { throw error }
            }
            if let position { await sendFirst(share.share, position, answeredAt: answeredAt) }
        }
    }

    fileprivate static func random(bytes count: Int) -> String {
        Data((0..<count).map { _ in UInt8.random(in: .min ... .max) }).hex
    }

    /// Sends a new share's position right after its 4840, while the relays' answer from before that
    /// still holds. One that cannot go is left to the next send, which asks the relays itself.
    private func sendFirst(_ id: String, _ position: Position, answeredAt: Int) async {
        do {
            guard let share = ownShare(id), share.isAnnounced, isCurrent(position) else { return }
            let roster = try await look(at: share.groupID)
            if holds(answeredAt), try await goesOn(id), !isNewKeyDue(share, in: roster, told: .published) {
                _ = try await put(id, position, answeredAt: answeredAt)
            }
        } catch {
            note("sending the first position failed: \(error)")
        }
        await tidy(id)
    }

    /// Sends the position to every group this device shares with, by group. Empty when there is
    /// none and for a position that is not sound or was measured over an hour ago. Takes as long as
    /// `start` when a position is due: it goes only to a group whose relays answered in this call.
    /// One that was measured an hour ago by then goes nowhere, and those groups are not among these.
    @discardableResult
    public func send(_ position: Position) async -> [String: Outcome] {
        await spawn {
            let (outcomes, looked) = await self.sendAll(position)
            // Only now, so that a relay which is silent to one of these holds up no position and
            // no start.
            for id in looked { await self.tidy(id) }
            return outcomes
        }.value
    }

    /// Sends the position and gives the shares that may owe something else since.
    private func sendAll(_ position: Position) async -> (outcomes: [String: Outcome], looked: [String]) {
        await working.pass {
            var outcomes: [String: Outcome] = [:]
            var looked: [String] = []
            keep()
            guard isCurrent(position) else { return (outcomes, looked) }
            var due: [(id: String, groupID: String)] = []
            for id in ownIDs() {
                guard let share = ownShare(id), !share.hasEnded else { continue }
                var isDone = isOver(share)
                if !isDone {
                    if let waiting = await waitingOutcome(of: share) {
                        outcomes[share.groupID] = waiting
                        continue
                    }
                    isDone = await isDisbanded(share.groupID)
                }
                if isDone {
                    await end(id, owesOff: false)
                    looked.append(id)
                    outcomes[share.groupID] = .ended
                } else {
                    due.append((id, share.groupID))
                }
            }
            guard !due.isEmpty else { return (outcomes, looked) }
            let caughtUp = await catchUp(due.map(\.groupID))
            let answeredAt = milliseconds
            lookedAt = answeredAt / 1000
            let isStillCurrent = isCurrent(position)
            for (id, groupID) in due {
                let isAnswered = caughtUp.contains(groupID)
                let hasEnded = ownShare(id)?.hasEnded ?? true
                if isAnswered { looked.append(id) }
                if isAnswered && !isStillCurrent { continue }
                let outcome: Outcome =
                    if hasEnded {
                        .ended
                    } else if isAnswered {
                        await send(position, under: id, answeredAt: answeredAt)
                    } else {
                        .noAnswer
                    }
                noteAnswer(id, groupID, isAnswered: isAnswered && outcome != .noAnswer)
                outcomes[groupID] = outcome
            }
            return (outcomes, looked)
        }
    }

    /// Sends what a share owes besides its positions, by what is known of it now.
    private func tidy(_ id: String) async {
        guard let share = ownShare(id) else { return }
        if share.hasEnded {
            await finish(id)
        } else if share.isAnnounced {
            await closeReplaced(id)
        }
    }

    private func noteAnswer(_ id: String, _ groupID: String, isAnswered: Bool) {
        let isChanged = isAnswered ? unanswered.remove(id) != nil : unanswered.insert(id).inserted
        if isChanged { deliver(groupID) }
    }

    /// The groups whose roster is as their relays have it. Someone who was taken out still has the
    /// key of a group that is not among them, so nothing goes there.
    private func catchUp(_ groupIDs: [String]) async -> Set<String> {
        do {
            return try await service.catchUp(groupIDs, account: account)
        } catch {
            note("catching up failed: \(error)")
            return []
        }
    }

    /// Whether the group has the share's current keys, or will without another 4840.
    private func isOnItsWay(_ share: OwnLocationShare) async -> Bool {
        if share.isAnnounced { return true }
        do {
            return try await announced(share) >= .waiting
        } catch {
            note("reading a group failed: \(error)")
            return false
        }
    }

    /// What becomes of a share's next position when it has to wait, by what is known of its group.
    private func waitingOutcome(of share: OwnLocationShare) async -> Outcome? {
        let isOnItsWay = await isOnItsWay(share)
        // Every share goes out after the same look at the relays, so none asks for another within
        // the minute, apart from the first position under a key.
        let hasLooked = isRecent(lookedAt)
        if unanswered.contains(share.share) { return hasLooked ? .noAnswer : nil }
        let last = share.current?.lastSentAt ?? 0
        guard isOnItsWay, isRecent(last) || (last > 0 && hasLooked) else { return nil }
        if let group = groups[share.groupID], group.isRead, isNewKeyDue(share, in: group.roster, told: .published) {
            return nil
        }
        return .tooSoon
    }

    private func send(_ position: Position, under id: String, answeredAt: Int) async -> Outcome {
        guard let share = ownShare(id) else { return .ended }
        do {
            let roster = try await look(at: share.groupID)
            guard try await goesOn(id) else { return .ended }
            var told = try await settle(id)
            if isNewKeyDue(share, in: roster, told: told) {
                try change(id) {
                    guard !$0.hasEnded, let keys = $0.current else { return }
                    $0.replaced.append(keys)
                    $0.current = .init()
                    $0.epoch = roster.epoch
                    $0.devices = roster.devices
                    $0.isAnnounced = false
                }
                told = .no
            }
            // Before the 4840, so that whoever reads the new key finds a position under it.
            let outcome = try await put(id, position, answeredAt: answeredAt)
            if outcome == .ended || outcome == .noAnswer { return outcome }
            if told < .waiting { try await announce(id) }
            return outcome
        } catch {
            note("sending a position failed: \(error)")
            return error is PositionDateRefused ? .refusedDate : .failed
        }
    }

    /// Sends the position under the share's current keys.
    private func put(_ id: String, _ position: Position, answeredAt: Int) async throws -> Outcome {
        if let keys = ownShare(id)?.current, isRecent(keys.lastSentAt) { return .tooSoon }
        let share = try change(id) {
            guard let last = $0.current?.lastEventAt else { return }
            $0.current?.lastEventAt = max(seconds, last + 1)
        }
        guard let share, !share.hasEnded, let keys = share.current,
            share.until.map({ keys.lastEventAt < $0 }) ?? true
        else { return .ended }
        guard let author = GuestKey(secretHex: keys.secret),
            let event = PositionEvent(position, author: author, key: keys.key, createdAt: keys.lastEventAt)
        else { throw KannuError.other("the position could not be encrypted") }
        guard holds(answeredAt) else { return .noAnswer }
        try await transport.send(event, reach: .one)
        try change(id) { $0.current?.lastSentAt = seconds }
        return .sent
    }

    /// Ends a share that is over by what the group said at the last look. False for one that has
    /// ended.
    private func goesOn(_ id: String) async throws -> Bool {
        guard let share = ownShare(id), !share.hasEnded, let author = share.current?.author else { return false }
        let group = groups[share.groupID] ?? Group()
        let said = group.said[account.id]
        let isIn = !group.isRead || group.roster.isThisDeviceIn
        let isStopped = said?.ended.contains(id) ?? false
        var isReplaced = false
        var isStopping = false
        if isIn && !isStopped {
            // One that was refused or left out holds no place against a share started since.
            var newest: (at: Int, author: String)?
            for (notice, told) in try await ownNotices(in: share.groupID) where notice.share == id {
                if notice.type == .off {
                    // Of a stop that this device could not keep before a restart.
                    isStopping = true
                } else if told >= .waiting, newest.map({ (notice.at, notice.author) > $0 }) ?? true {
                    newest = (notice.at, notice.author)
                }
            }
            if let latest = said?.latest, latest.share != id {
                isReplaced = (latest.at, latest.author) > (newest ?? (share.at, author))
            }
        }
        // A stop may have come while the notices were read.
        if isIn && !isStopped && !isStopping && !isReplaced { return ownShare(id)?.hasEnded == false }
        // A device that is out of the group owes it the 4841 until it is in it again: a new
        // invitation would show the person as sharing, with no device that does.
        await end(id, owesOff: !isReplaced)
        return false
    }

    /// Sends what an ended share still owes. True once nothing is left and its keys are gone.
    /// Never waits for a start or a send.
    @discardableResult
    private func finish(_ id: String) async -> Bool {
        guard let share = ownShare(id) else { return true }
        guard share.hasEnded else { return false }
        // Neither waits for the other: the group's relays can be silent while the position's answer.
        let closing = spawn { await self.closeReplaced(id) }
        await tellEnd(of: id)
        await closing.value

        guard let index = ownShares.firstIndex(where: { $0.share == id }) else { return true }
        guard !ownShares[index].owesOff, ownShares[index].replaced.isEmpty else { return false }
        ownShares.remove(at: index)
        stopped.remove(id)
        turns[id] = nil
        unanswered.remove(id)
        do {
            try save()
        } catch {
            note("deleting the keys of a share failed: \(error)")
        }
        return true
    }

    /// Finishes shares side by side, and gives those that are not through, or not within a limit.
    private func finishAll(_ ids: [String], within limit: Duration? = nil) async -> Set<String> {
        var left = Set(ids)
        guard !left.isEmpty else { return left }
        let (finished, finishing) = AsyncStream.makeStream(of: (id: String, isThrough: Bool).self)
        for id in left { spawn { _ = finishing.yield((id, await self.finish(id))) } }
        let deadline = limit.map { limit in
            Task {
                try await Task.sleep(for: limit)
                finishing.finish()
            }
        }
        defer { deadline?.cancel() }
        var count = left.count
        for await (id, isThrough) in finished {
            if isThrough { left.remove(id) }
            count -= 1
            if count == 0 { break }
        }
        return left
    }

    private func turns(of id: String) -> Turns {
        if let turns = turns[id] { return turns }
        let made = Turns()
        turns[id] = made
        return made
    }

    private func tellEnd(of id: String) async {
        await turns(of: id).telling.pass {
            guard let share = ownShare(id), share.owesOff else { return }
            do {
                if try await isEndTold(share) { try change(id) { $0.owesOff = false } }
            } catch {
                note("telling the group that a share ended failed: \(error)")
            }
        }
    }

    /// Tells the group that a share has ended. True once the 4841 is published or changes nothing.
    private func isEndTold(_ share: OwnLocationShare) async throws -> Bool {
        // What a share owes that was stopped since the app started goes out whatever the clock
        // says, which may have been moved ahead.
        if !stopped.contains(share.share), isOver(share) || milliseconds - share.at >= Self.noticeLifetime {
            return true
        }
        let roster = try await service.roster(ofGroup: share.groupID, account: account)
        if roster.isDisbanded { return true }
        let off = LocationShareNotice.off(share.share)
        let told = try await told(share.groupID) { $0 == off }
        if told >= .waiting { return told == .published }
        guard roster.isThisDeviceIn else { return false }
        return try await tell(off, to: share.groupID)
    }

    /// Takes away the position under each earlier key of the share, and then deletes the key.
    private func closeReplaced(_ id: String) async {
        await turns(of: id).closing.pass {
            // The key may have changed again since, and the group has the last one until the next
            // 4840.
            guard let share = ownShare(id), share.hasEnded || share.isAnnounced else { return }
            // Side by side, since a silent relay keeps each waiting.
            await withTaskGroup(of: Void.self) { all in
                for keys in share.replaced {
                    all.addTask { if await self.isPositionGone(id, keys) { await self.forget(id, keys) } }
                }
            }
        }
    }

    /// Takes away the position under a key. False when a relay may still have it.
    private func isPositionGone(_ id: String, _ keys: OwnLocationShare.Keys) async -> Bool {
        guard keys.lastEventAt > 0, let author = GuestKey(secretHex: keys.secret) else { return true }
        let now = seconds
        let next = keys.lastEventAt + 1
        var dates = [max(now, next)]
        if now >= keys.lastEventAt + PositionEvent.lifetime {
            // By this clock the relays have dropped the position.
            guard stopped.contains(id) else { return true }
            // With a clock that was moved ahead they take the first of these, otherwise the second.
            dates = [next, now]
        }
        for date in dates {
            guard let event = PositionEvent(nil, author: author, key: keys.key, createdAt: date) else { return true }
            do {
                // A relay that missed it would go on handing out the position.
                try await transport.send(event, reach: .all)
                return true
            } catch {
                note("taking a position away failed: \(error)")
            }
        }
        return false
    }

    /// Deletes an earlier key of a share.
    private func forget(_ id: String, _ keys: OwnLocationShare.Keys) {
        do {
            try change(id) { $0.replaced.removeAll { $0.secret == keys.secret } }
        } catch {
            note("deleting a key failed: \(error)")
        }
    }

    /// Ends the account's share with the group, whichever device runs it. Waits for no `start` or
    /// `send` that is under way, and neither shares anything more. Throws only when the group could
    /// not be read and no share of the account is known there.
    @discardableResult
    public func stop(in groupID: String) async throws -> Stopped {
        stops[groupID, default: 0] += 1
        endAll(in: groupID)
        return try await seeThrough { try await self.stopNow(in: groupID) }
    }

    private func stopNow(in groupID: String) async throws -> Stopped {
        let ids = ownIDs(in: groupID)
        for id in ids { await end(id, owesOff: true) }
        // Beside the look, which takes longer the more the group has said.
        let finishing = spawn { await self.finishAll(ids).isEmpty }
        var failure: Error?
        do {
            try await look(at: groupID)
        } catch {
            // What was read last stands.
            failure = error
            note("reading a group failed: \(error)")
        }
        let elsewhere = shareElsewhere(in: groupID)
        if let elsewhere { await end(elsewhere, owesOff: true) }
        if let failure, ids.isEmpty, elsewhere == nil { throw failure }
        var isTold = true
        if let elsewhere { isTold = await finishAll([elsewhere]).isEmpty }
        isTold = await finishing.value && isTold
        keep()
        if !isStopSaved || (!isTold && !isSaved) { return .notKept }
        return isTold ? .told : .waiting
    }

    /// The account's share that another device runs, kept here without its keys until its 4841 is
    /// published. The clock has no say in it: one that was moved ahead would call the share over.
    private func shareElsewhere(in groupID: String) -> String? {
        guard let said = groups[groupID]?.said[account.id], let latest = said.latest,
            !said.ended.contains(latest.share), ownShare(latest.share) == nil
        else { return nil }
        ownShares.append(
            OwnLocationShare(groupID: groupID, share: latest.share, until: latest.until, at: latest.at))
        return latest.share
    }

    /// Ends every share of this device before the account signs out, within the limit, and deletes
    /// their keys whether that worked or not. This object shares nothing from then on. Gives the
    /// groups that were not told, or whose last position is still on a relay. Throws when the store
    /// cannot be written.
    public func stopAll(within limit: Duration = LocationShares.signOutLimit) async throws -> [String] {
        isSigningOut = true
        return try await seeThrough { try await self.stopAllNow(within: limit) }
    }

    private func stopAllNow(within limit: Duration) async throws -> [String] {
        let shares = ownShares
        for share in shares { await end(share.share, owesOff: true) }
        let left = await finishAll(shares.map(\.share), within: limit)
        // What is still under way has its keys in memory alone from here on.
        hasSignedOut = true
        try save()
        return Set(shares.filter { left.contains($0.share) }.map(\.groupID)).sorted()
    }

    /// Goes on with what is left of a stop or a change of key and ends the shares that are over; a
    /// new key goes out with the next position. For the app's start and for each time the system
    /// wakes it.
    public func resume() async {
        await spawn { await self.resumeNow() }.value
    }

    private func resumeNow() async {
        keep()
        let failed = groups.filter { $0.value.failures > 0 }.keys
        for groupID in Set(ownShares.map(\.groupID)).union(failed).sorted() { await react(to: groupID) }
    }

    /// Goes on with a share by what the group said at the last look.
    private func check(_ id: String) async {
        guard let share = ownShare(id) else { return }
        if share.hasEnded || isOver(share) {
            await end(id, owesOff: false)
        } else {
            let isChecked = await working.pass {
                do {
                    if try await goesOn(id) { try await settle(id) }
                    return true
                } catch {
                    note("checking a share failed: \(error)")
                    return false
                }
            }
            guard isChecked else { return }
        }
        await tidy(id)
    }
}

extension OwnLocationShare.Keys {
    /// Fresh ones, which nothing links to any other.
    init() {
        self.init(secret: GuestKey().secretHex, key: LocationShares.random(bytes: 32))
    }

    var author: String? { GuestKey(secretHex: secret)?.publicKey }
}

extension PositionEvent {
    /// Whether it is newer than one with that time and id. Of two with the same time the one with
    /// the lower id counts, as relays have it.
    fileprivate func isNewer(than createdAt: Int, _ id: String) -> Bool {
        (self.createdAt, id) > (createdAt, self.id)
    }
}
