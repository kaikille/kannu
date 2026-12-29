import Foundation
import Observation

/// The open map of one group: its members, those who share first, and which part of the world it
/// shows.
@MainActor
@Observable
public final class LiveMapModel {
    /// What the map is to show. It moves there when this changes.
    public enum Aim: Sendable, Equatable {
        /// Everyone who has a position, as they move and as others start.
        case everyone(MapFrame?)
        case one(Position)
        /// Where the person moved it.
        case free
    }

    public let groupID: String
    public private(set) var people: [MapPerson] = []
    public private(set) var isLoaded = false
    public private(set) var aim = Aim.everyone(nil)
    public private(set) var picked: MapPerson.ID?
    public var error: KannuError?

    @ObservationIgnored private let account: Account
    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private let sharing: LocationSharingModel
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let tick: Duration
    @ObservationIgnored private let retryInterval: Duration
    @ObservationIgnored private var members: [GroupMember] = []
    @ObservationIgnored private var hasFailed = false

    public init(
        account: Account, groupID: String, service: any ChatService, sharing: LocationSharingModel,
        now: @escaping @Sendable () -> Date = { Date() }, tick: Duration = .seconds(10),
        retryInterval: Duration = .seconds(1)
    ) {
        self.account = account
        self.groupID = groupID
        self.service = service
        self.sharing = sharing
        self.now = now
        self.tick = tick
        self.retryInterval = retryInterval
    }

    private var shares: LocationShares { sharing.shares }

    /// Takes the members' positions from the relays until the view goes away.
    public func observe() async {
        await sharing.sender.showsMap(true)
        let changes = await shares.changes()
        while !Task.isCancelled {
            do {
                try await shares.openMap(of: groupID)
                break
            } catch {
                failOnce(error)
                try? await Task.sleep(for: retryInterval)
            }
        }
        let reading = Task {
            await readMembers()
            for await changed in changes where changed == groupID { await readMembers() }
        }
        // Ages grow and shares end with time alone.
        let ticking = Task {
            while !Task.isCancelled {
                if isLoaded { await refresh() } else { await readMembers() }
                try? await Task.sleep(for: tick)
            }
        }
        await withTaskCancellationHandler {
            await reading.value
            await ticking.value
        } onCancel: {
            reading.cancel()
            ticking.cancel()
        }
        await shares.closeMap()
        await sharing.sender.showsMap(false)
    }

    private func readMembers() async {
        do {
            members = try await service.members(ofGroup: groupID, account: account)
            isLoaded = true
        } catch {
            failOnce(error)
        }
        await refresh()
    }

    /// Both reads are tried again by themselves, so one that goes on failing says so once.
    private func failOnce(_ error: Error) {
        guard !hasFailed, !Task.isCancelled else { return }
        hasFailed = true
        self.error = SessionModel.kannuError(error)
    }

    private func refresh() async {
        guard isLoaded else { return }
        let sharers = await shares.sharers(in: groupID)
        let people = MapPerson.people(
            members, sharers: sharers, ownID: account.id, now: Int(now().timeIntervalSince1970))
        if self.people != people { self.people = people }
        if let picked, !people.contains(where: { $0.id == picked && $0.position != nil }) { self.picked = nil }
        if case .everyone = aim { showEveryone() }
    }

    /// Whether this account shares with the group, from this phone or from another device.
    public var isSharing: Bool { people.contains { $0.isOwn && $0.isSharing } }

    /// Ends this account's share with the group, whichever device runs it.
    public func stop() async {
        do { try await sharing.stop(in: groupID) } catch { self.error = SessionModel.kannuError(error) }
        await refresh()
    }

    /// Metres from this phone to someone else. Nil while either position is unknown.
    public func distance(to person: MapPerson) -> Double? {
        guard !person.isOwn, let position = person.position else { return nil }
        return sharing.sender.here?.distance(to: position)
    }

    // MARK: What it shows

    public func showEveryone() {
        let aim = Aim.everyone(MapFrame(people.compactMap(\.position)))
        if self.aim != aim { self.aim = aim }
    }

    public func showMyself() {
        guard let here = sharing.sender.here else { return }
        aim = .one(here)
    }

    /// Picks a person, or nobody. The map goes to them and stays there.
    public func pick(_ id: MapPerson.ID?) {
        picked = id
        if let position = people.first(where: { $0.id == id })?.position { aim = .one(position) }
    }

    /// The person moved the map by hand.
    public func wasMoved() { aim = .free }
}
