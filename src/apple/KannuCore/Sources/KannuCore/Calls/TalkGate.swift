import Synchronization

/// What of the microphone's sound goes out to the others.
public enum Sending: Sendable, Equatable {
    case everything
    /// While the person speaks, as Kannu finds it.
    case speech
    /// What is at least this loud, in decibels below the loudest there is.
    case loud(Int)
    /// While the person holds a key, and for this many milliseconds after it.
    case whileHeld(releaseDelay: Int)
}

/// Lets the microphone's sound out to the others or puts silence in its place, by the rules under
/// "Sending while the person speaks" in src/docs/design.md. It stands behind the echo canceller,
/// which goes on hearing the room, and is set from any thread. One gate serves every call of the
/// app, since a device is in one at a time.
public final class TalkGate: Sendable {
    public struct Reading: Sendable, Equatable {
        /// How loud the newest sound was, in decibels below the loudest there is.
        public let loudness: Int
        /// Whether it went out.
        public let isOpen: Bool
    }

    private let state = Mutex(State())

    public init() {}

    public func send(_ sending: Sending) {
        state.withLock {
            guard $0.sending != sending else { return }
            $0.sending = sending
            $0.forget()
        }
    }

    public func setHeld(_ isHeld: Bool) {
        state.withLock { $0.isHeld = isHeld }
    }

    /// Muted, nothing goes out from this moment on, whatever a microphone still records.
    func setMuted(_ isMuted: Bool) {
        state.withLock {
            guard $0.isMuted != isMuted else { return }
            $0.isMuted = isMuted
            $0.close()
        }
    }

    /// Nil while no microphone gives sound, and for a muted person.
    public var reading: Reading? {
        state.withLock { ContinuousClock.now - $0.readAt < .milliseconds(200) ? $0.reading : nil }
    }

    /// The microphone was closed.
    func close() {
        state.withLock { $0.close() }
    }

    /// The next 10 ms of one channel, on WebRTC's thread. They are changed in place.
    func process(_ sound: UnsafeMutableBufferPointer<Float>, rate: Int, at now: ContinuousClock.Instant = .now) {
        state.withLock { $0.process(sound, rate: rate, at: now) }
    }

    private struct State {
        /// Of 10 ms each. The gate opens this long before what it found, so all sound is late by it.
        static let piecesBefore = 6
        /// How long it stays open after the last that counted, that sound being as late as the rest.
        static let piecesHeld = 60 + piecesBefore

        var sending = Sending.speech
        var isMuted = false
        var isHeld = false
        var reading: Reading?
        var readAt = ContinuousClock.now
        var finder = SpeechFinder()
        /// The sound held back, and the newest, in places used again and again: WebRTC's thread
        /// makes no new ones once they have their size.
        var earlier = [[Float]](repeating: [], count: piecesBefore + 1)
        /// Where the next piece goes, and how many of the places hold one.
        var next = 0
        var count = 0
        var left = 0
        var level: Float = 0

        /// What was recorded until now never goes out after this.
        mutating func forget() {
            count = 0
            left = 0
            level = 0
        }

        mutating func close() {
            forget()
            finder = SpeechFinder()
            reading = nil
        }

        mutating func process(_ sound: UnsafeMutableBufferPointer<Float>, rate: Int, at now: ContinuousClock.Instant) {
            guard !isMuted else { return sound.update(repeating: 0) }
            // No sound for this long is a microphone that was closed, as when the last link went. What
            // was held or open then is not to go out now.
            if now - readAt > .milliseconds(200) { forget() }
            let loudness = Int(SpeechFinder.loudness(UnsafeBufferPointer(sound)).rounded())
            // Asked for every sound, so that the floor under it is known when speech is looked for.
            let isSpeech = finder.isSpeech(UnsafeBufferPointer(sound), rate: rate, goesOn: left > 0)
            let isOpen: Bool
            switch sending {
            case .everything:
                isOpen = true
            case .speech:
                isOpen = open(for: isSpeech, sound)
            case .loud(let quietest):
                isOpen = open(for: loudness <= quietest, sound)
            case .whileHeld(let releaseDelay):
                // The fade is the last of them.
                left = isHeld ? max(1, releaseDelay / 10) : max(0, left - 1)
                isOpen = isHeld || left > 0
            }
            reading = Reading(loudness: loudness, isOpen: isOpen)
            readAt = now
            fade(sound, to: isOpen ? 1 : 0)
        }

        /// Holds this sound back, puts the one of `piecesBefore` earlier in its place, and says
        /// whether that one goes out.
        private mutating func open(for counts: Bool, _ sound: UnsafeMutableBufferPointer<Float>) -> Bool {
            left = counts ? Self.piecesHeld : max(0, left - 1)
            if earlier[next].count != sound.count { earlier[next] = [Float](repeating: 0, count: sound.count) }
            earlier[next].withUnsafeMutableBufferPointer { place in
                for index in sound.indices { place[index] = sound[index] }
            }
            next = (next + 1) % earlier.count
            count = min(count + 1, earlier.count)
            // With every place taken, the next to be written over holds the oldest.
            let due = count == earlier.count ? earlier[next] : []
            for index in sound.indices { sound[index] = index < due.count ? due[index] : 0 }
            return left > 0
        }

        private mutating func fade(_ sound: UnsafeMutableBufferPointer<Float>, to target: Float) {
            defer { level = target }
            if level == 1, target == 1 { return }
            let step = (target - level) / Float(max(sound.count, 1))
            for index in sound.indices { sound[index] *= level + step * Float(index) }
        }
    }
}
