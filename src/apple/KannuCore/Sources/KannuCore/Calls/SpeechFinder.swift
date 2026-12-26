import Accelerate
import SpeechDetector

/// Whether what the microphone recorded is speech, by WebRTC's own detector, as on Linux and
/// Windows. src/docs/design.md has the measurement behind the numbers.
struct SpeechFinder {
    /// Samples come in WebRTC's range, whose loudest is this.
    static let fullScale: Float = 32768
    /// What silence counts as, in decibels below the loudest there is.
    static let silence: Float = 127

    private static let beginsAbove: Float = 0.8
    private static let goesOnAbove: Float = 0.5

    private var detector: Detector?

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

    /// The next 10 ms. Speech that goes on is taken for speech at a lower certainty than speech
    /// that begins.
    mutating func isSpeech(_ sound: UnsafeBufferPointer<Float>, rate: Int, goesOn: Bool) -> Bool {
        // The detector ends the app at any other length.
        guard let first = sound.baseAddress, sound.count * 100 == rate else { return false }
        let detector = detector.flatMap { $0.rate == rate ? $0 : nil } ?? Detector(rate: rate)
        self.detector = detector
        return detector.certainty(first) > (goesOn ? Self.goesOnAbove : Self.beginsAbove)
    }

    /// Holds WebRTC's detector, which one thread at a time may ask: `TalkGate` does behind its lock.
    private final class Detector: @unchecked Sendable {
        let rate: Int
        private let detector: OpaquePointer

        init(rate: Int) {
            self.rate = rate
            detector = kannu_speech_detector_create(Int32(rate))
        }

        deinit { kannu_speech_detector_destroy(detector) }

        func certainty(_ sound: UnsafePointer<Float>) -> Float {
            kannu_speech_detector_analyze(detector, sound)
        }
    }
}
