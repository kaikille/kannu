import Foundation

/// Which groups have had an answer from their relays since those were connected anew, judged look
/// by look from what Marmot says of them. It has no network and no clock of its own, so that the
/// rule can be tested alone. src/docs/map.md has what Marmot does behind it.
struct RelayProof {
    /// How long a group has to be quiet for its roster to be as the relays have it.
    static let settleTime = Duration.milliseconds(3000)
    /// How long the relays get to answer with that.
    static let answerTime = Duration.milliseconds(10_000)
    /// How soon after a new connection Marmot lists the group whose relay it is.
    static let listingTime = Duration.milliseconds(2000)
    /// Nobody knows what went on between two looks that are further apart.
    static let longestGap = Duration.milliseconds(1000)
    /// After a longer one the device slept, and the connections are from before that.
    static let longestPause = Duration.milliseconds(5000)
    /// How far into a second of the system's clock a new connection is still made, in
    /// milliseconds.
    static let latestStart = 100

    /// How long a new connection waits, by the system's clock in milliseconds since 1970. Marmot
    /// counts in whole seconds what a relay owes: with the connection in one second and the answer
    /// in the next it lists the group on, for seconds or until the connection after that.
    static func untilConnecting(at wallClock: Int) -> Duration {
        let into = wallClock % 1000
        return .milliseconds(into > latestStart ? 1000 - into : 0)
    }

    struct Group {
        /// Whether Marmot lists it as catching up.
        var isListed = false
        /// Whether every relay it has is connected.
        var isConnected = false
        /// Whether Marmot takes in what others change there.
        var takesChangesIn = false
        var epoch: UInt64 = 0
    }

    struct Look {
        /// When it began and when all of it was read, by a clock that counts a sleep too.
        var from: Duration
        var to: Duration
        /// Whether the account's worker answered at once. The rest is an old copy when it did not.
        var isRenewed = false
        var groups: [String: Group] = [:]
    }

    private struct State {
        /// Listed without a break since before the new connection.
        var isOldListing: Bool
        var isListed = false
        /// Listed at least once since then.
        var wasListed = false
        var isHeldBack = false
        var isProven = false
        var epoch: UInt64?
        /// When it was last not quiet.
        var since: Duration
    }

    private let begun: Duration
    private var connected: Duration
    private var last: Duration
    private var isRepeated = false
    private var isLate = false
    private var hasSlept = false
    private var states: [String: State]

    /// For relays that were connected at this time, with the groups that were listed before that.
    init(groupIDs: Set<String>, listedBefore: Set<String>, now: Duration) {
        begun = now
        connected = now
        last = now
        states = Dictionary(
            uniqueKeysWithValues: groupIDs.map { ($0, State(isOldListing: listedBefore.contains($0), since: now)) })
    }

    /// A group that is not listed may just as well not have been looked at yet, so it counts only
    /// once it was listed after the new connection and is not any more.
    mutating func list(_ groupIDs: Set<String>) {
        for (id, var state) in states {
            state.isListed = groupIDs.contains(id)
            if !state.isListed {
                state.isOldListing = false
            } else if !state.isOldListing {
                state.wasListed = true
            }
            states[id] = state
        }
    }

    mutating func add(_ look: Look) {
        let gap = look.to - last
        last = look.to
        isLate = look.to - begun > Self.answerTime
        hasSlept = hasSlept || gap > Self.longestPause
        list(Set(look.groups.filter(\.value.isListed).keys))
        for (id, var state) in states {
            let group = look.groups[id] ?? Group()
            let isSameEpoch = state.epoch == group.epoch
            state.epoch = group.epoch
            let hasAnswered = look.isRenewed && group.isConnected && state.wasListed && !state.isListed
            state.isHeldBack = hasAnswered && !group.takesChangesIn
            if !hasAnswered || !group.takesChangesIn || !isSameEpoch || gap > Self.longestGap {
                state.since = look.to
                state.isProven = false
            } else if look.from - state.since >= Self.settleTime, !isLate {
                state.isProven = true
            }
            states[id] = state
        }
    }

    /// Starts the quiet time of every group again.
    mutating func startAgain(at now: Duration) {
        for id in states.keys {
            states[id]?.since = now
            states[id]?.isProven = false
        }
    }

    /// The groups whose relays are to be connected once more, which happens once: the new
    /// connection had nothing to ask for, or Marmot has not looked at it yet.
    var unlisted: Set<String> {
        guard !isRepeated, last - connected >= Self.listingTime else { return [] }
        return Set(states.filter { !$0.value.wasListed && !$0.value.isListed }.keys)
    }

    mutating func connectedAgain(at now: Duration) {
        isRepeated = true
        connected = now
    }

    /// Whether a listing is still waited for, which can be over within a few milliseconds.
    var isWaitingForListing: Bool {
        last - connected < Self.listingTime && states.values.contains { !$0.wasListed }
    }

    /// Whether Marmot keeps the changes back in a group whose relays answered.
    var isHeldBack: Bool { states.values.contains(where: \.isHeldBack) }

    var isOver: Bool { hasSlept || isLate || proven.count == states.count }

    /// The groups whose relays answered and which have been quiet since, as of the last look.
    var proven: Set<String> {
        hasSlept ? [] : Set(states.filter(\.value.isProven).keys)
    }
}
