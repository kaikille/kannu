/// A member of the group as the map and its list show them.
public struct MapPerson: Identifiable, Sendable, Equatable {
    public let accountID: String
    public let name: String
    public var isOwn = false
    public var isSharing = false
    /// The share's end in seconds since 1970. Nil for one that runs until the person stops it.
    public var until: Int?
    public var position: Position?
    /// How old the position is, in seconds.
    public var age = 0
    /// Whether they have shared for a day with no position in it.
    public var isSilent = false

    public var id: String { accountID }

    /// Each member once: this account's own share first, then the others who share, then the rest.
    static func people(
        _ members: [GroupMember], sharers: [LocationShares.Sharer], ownID: String, now: Int
    ) -> [MapPerson] {
        let people = members.map { member in
            var person = MapPerson(accountID: member.id, name: member.displayName, isOwn: member.id == ownID)
            if let sharer = sharers.first(where: { $0.accountID == member.id }) {
                person.isSharing = true
                person.until = sharer.until
                person.position = sharer.position
                person.age = sharer.age
                person.isSilent = sharer.position == nil && now - sharer.announcedAt >= PositionEvent.lifetime
            }
            return person
        }
        return people.filter { $0.isSharing && $0.isOwn } + people.filter { $0.isSharing && !$0.isOwn }
            + people.filter { !$0.isSharing }
    }
}
