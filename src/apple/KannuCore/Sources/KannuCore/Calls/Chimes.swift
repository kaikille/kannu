import Foundation
import Synchronization

/// The short sounds a call plays to the person at this device alone.
enum CallChime: Int, CaseIterable, Sendable {
    case came, went, keyDown, keyUp
}

/// Makes the sounds of a call: two notes, up when someone came and down when someone went, and one
/// shorter and quieter for the push-to-talk key, high as it goes down and low as it comes up. One
/// sounds at a time, the one asked for first going first. Asked for on any thread, and added to what
/// is played on WebRTC's.
final class ChimePlayer: Sendable {
    /// One that no speaker took up within this time is not played, and one under way whose samples
    /// nobody asked for in this time is over.
    static let patience = Duration.milliseconds(500)
    /// The loudest a sound adds, of samples of +-32768.
    static let loudest: Float = 4700

    private struct State {
        /// By `CallChime.rawValue`, when each that waits was asked for.
        var wanted = [ContinuousClock.Instant?](repeating: nil, count: CallChime.allCases.count)
        /// The one taken up, and how far in it is, in seconds.
        var playing: (chime: CallChime, at: Double)?
        /// When its samples were last asked for.
        var askedAt = ContinuousClock.now

        /// The one under way. One that nobody asked for any more is not resumed.
        func underWay(at now: ContinuousClock.Instant) -> (chime: CallChime, at: Double)? {
            now - askedAt < ChimePlayer.patience ? playing : nil
        }

        /// The one that waits the longest and still does.
        func next(at now: ContinuousClock.Instant) -> CallChime? {
            var found: (chime: Int, askedAt: ContinuousClock.Instant)?
            for (chime, askedAt) in wanted.enumerated() {
                guard let askedAt, now - askedAt < ChimePlayer.patience else { continue }
                if found.map({ askedAt < $0.askedAt }) ?? true { found = (chime, askedAt) }
            }
            return found.flatMap { CallChime(rawValue: $0.chime) }
        }
    }

    private let state = Mutex(State())

    func play(_ chime: CallChime, now: ContinuousClock.Instant = .now) {
        state.withLock {
            // One of the kind that sounds is one with it.
            if $0.underWay(at: now)?.chime != chime { $0.wanted[chime.rawValue] = now }
        }
    }

    /// Whether one is under way or waits to be.
    func isSounding(now: ContinuousClock.Instant = .now) -> Bool {
        state.withLock { $0.underWay(at: now) != nil || $0.next(at: now) != nil }
    }

    /// Adds the next piece of the sound to each channel of what is about to be played, whose samples
    /// are +-32768.
    func add(
        to channels: some Sequence<UnsafeMutableBufferPointer<Float>>, rate: Int,
        now: ContinuousClock.Instant = .now
    ) {
        state.withLock {
            var playing = $0.underWay(at: now)
            $0.askedAt = now
            if playing == nil, let chime = $0.next(at: now) {
                $0.wanted[chime.rawValue] = nil
                playing = (chime, 0)
            }
            guard let (chime, at) = playing else { return $0.playing = nil }
            var frames = 0
            for channel in channels {
                frames = channel.count
                for index in channel.indices {
                    let added = Self.loudest * Self.sample(chime, at: at + Double(index) / Double(rate))
                    channel[index] = min(max(channel[index] + added, -32768), 32767)
                }
            }
            let reached = at + Double(frames) / Double(rate)
            // Pieces of 10 ms that add up to a little less than the length are the length.
            $0.playing = reached > Self.length(of: chime) - 1e-6 ? nil : (chime, reached)
        }
    }

    /// Nothing that was asked for is played after this.
    func stop() {
        state.withLock { $0 = State() }
    }

    private static func length(of chime: CallChime) -> Double {
        switch chime {
        case .came, .went: 0.3
        case .keyDown, .keyUp: 0.08
        }
    }

    /// One sample of a sound, between -1 and 1, that many seconds after its start.
    private static func sample(_ chime: CallChime, at: Double) -> Float {
        let isKey = chime == .keyDown || chime == .keyUp
        let length = length(of: chime)
        let first = isKey ? length : 0.11
        let isFirst = at < first
        let since = isFirst ? at : at - first
        let left = (isFirst ? first : length) - at
        guard left > 0 else { return 0 }
        let isLow = isKey ? chime == .keyUp : (chime == .came) == isFirst
        // Both ends of a note are drawn in, so that neither clicks.
        let edge = min(1, since / 0.005, left / 0.02)
        let wave = sin(2 * .pi * (isLow ? 523.25 : 783.99) * since)
        return Float((isKey ? 0.5 : 1) * edge * exp(-since / 0.12) * wave)
    }
}

/// Which of the others came and went while this device is in a room, and which sound that calls for.
/// Only one who was not there before comes, once a link to them connects, and only one who connected
/// goes.
struct Comings<Peer: Hashable> {
    /// Several of a kind within this time are one sound.
    private let apart: Duration
    private var enteredAt = Date.distantPast
    private var present: Set<Peer> = []
    private var coming: Set<Peer> = []
    /// Those whose link connected in this stay.
    private var heard: Set<Peer> = []
    private var last: [CallChime: ContinuousClock.Instant] = [:]

    init(apart: Duration) {
        self.apart = apart
    }

    /// This device entered a room where `present` are known to be already. Events carry whole
    /// seconds, so its own entering counts as one too.
    mutating func start(enteredAt: Date, present: Set<Peer>) {
        self = Comings(apart: apart)
        self.enteredAt = Date(timeIntervalSince1970: enteredAt.timeIntervalSince1970.rounded(.down))
        self.present = present
    }

    mutating func joined(_ peer: Peer, sentAt: Date) {
        if sentAt >= enteredAt, !present.contains(peer) { coming.insert(peer) }
    }

    mutating func connected(_ peer: Peer, at now: ContinuousClock.Instant) -> CallChime? {
        let isFirst = heard.insert(peer).inserted
        let isComing = coming.remove(peer) != nil
        return isFirst && isComing ? due(.came, at: now) : nil
    }

    mutating func left(_ peer: Peer, at now: ContinuousClock.Instant) -> CallChime? {
        coming.remove(peer)
        return heard.remove(peer) != nil ? due(.went, at: now) : nil
    }

    private mutating func due(_ chime: CallChime, at now: ContinuousClock.Instant) -> CallChime? {
        if let before = last[chime], now - before < apart { return nil }
        last[chime] = now
        return chime
    }
}
