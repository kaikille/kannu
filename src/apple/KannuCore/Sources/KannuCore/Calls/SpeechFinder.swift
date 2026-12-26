import Accelerate

/// Whether what the microphone recorded is speech. WebRTC's own detector, which Linux and Windows
/// ask, is not within reach in the WebRTC build for Apple's systems, so this is Kannu's own:
/// speech is louder than what was there before, and either has a pitch, as a vowel does, or lasts,
/// as an "s" does and the click of a key does not. src/docs/design.md has the measurement.
struct SpeechFinder {
    /// Samples come in WebRTC's range, whose loudest is this.
    static let fullScale: Float = 32768
    /// What silence counts as, in decibels below the loudest there is.
    static let silence: Float = 127

    private static let pitchRate = 8000
    /// Lags of 400 down to 70 Hz.
    private static let lags = 20...114
    private static let window = 240
    /// The floor is the quietest of these many half seconds.
    private static let blocks = 10
    private static let piecesInBlock = 50
    /// Until the room was heard for a while it is taken to be this quiet.
    private static let assumedFloor: Float = 65

    private var heard = [Float](repeating: 0, count: lags.upperBound + window)
    private var floors = [Float](repeating: assumedFloor, count: blocks)
    private var quietest: Float = 0
    private var pieces = 0
    private var smoothed = assumedFloor
    private var pitchedRun = 0
    private var loudRun = 0

    /// How loud 10 ms are, in decibels below the loudest there is, 0 to 127.
    static func loudness(_ sound: UnsafeBufferPointer<Float>) -> Float {
        guard let first = sound.baseAddress, !sound.isEmpty else { return silence }
        var mean: Float = 0
        vDSP_measqv(first, 1, &mean, vDSP_Length(sound.count))
        return loudness(ofPower: mean / (fullScale * fullScale))
    }

    /// The same of a power, where 1 is the loudest there is.
    static func loudness(ofPower power: Float) -> Float {
        power > 0 ? min(max(-10 * log10(power), 0), silence) : silence
    }

    /// The next 10 ms. Speech that goes on is taken for speech more easily than speech that begins.
    mutating func isSpeech(_ sound: UnsafeBufferPointer<Float>, rate: Int, goesOn: Bool) -> Bool {
        let level = Self.loudness(sound)
        let above = follow(level) - level
        keep(sound, step: max(1, rate / Self.pitchRate))
        guard above > (goesOn ? 7 : 10), level < 60 else {
            pitchedRun = 0
            loudRun = 0
            return false
        }
        loudRun += 1
        pitchedRun = pitch() > (goesOn ? 0.45 : 0.6) ? pitchedRun + 1 : 0
        if goesOn { return pitchedRun > 0 || loudRun >= 4 }
        return pitchedRun >= 3 || (loudRun >= 6 && above > 14)
    }

    /// The floor under the sound: the quietest there was in the last seconds.
    private mutating func follow(_ level: Float) -> Float {
        smoothed += (level - smoothed) * 0.3
        quietest = max(quietest, smoothed)
        pieces += 1
        if pieces == Self.piecesInBlock {
            floors.removeFirst()
            floors.append(quietest)
            quietest = 0
            pieces = 0
        }
        return min(max(floors.max() ?? 0, quietest), 75)
    }

    private mutating func keep(_ sound: UnsafeBufferPointer<Float>, step: Int) {
        let count = sound.count / step
        guard count > 0, count <= heard.count else { return }
        heard.removeFirst(count)
        for index in 0..<count {
            var sum: Float = 0
            for offset in 0..<step { sum += sound[index * step + offset] }
            heard.append(sum / Float(step))
        }
    }

    /// How alike the newest 30 ms are to themselves one period of a voice earlier, 1 at most.
    private func pitch() -> Float {
        heard.withUnsafeBufferPointer { heard in
            guard let first = heard.baseAddress else { return 0 }
            let length = vDSP_Length(Self.window)
            let newest = first + Self.lags.upperBound
            var own: Float = 0
            vDSP_svesq(newest, 1, &own, length)
            var best: Float = 0
            for lag in Self.lags {
                var product: Float = 0
                var earlier: Float = 0
                vDSP_dotpr(newest, 1, newest - lag, 1, &product, length)
                vDSP_svesq(newest - lag, 1, &earlier, length)
                if product > 0 { best = max(best, product / (own * earlier).squareRoot()) }
            }
            return best
        }
    }
}
