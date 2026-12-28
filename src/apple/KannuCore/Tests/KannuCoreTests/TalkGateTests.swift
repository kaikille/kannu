import Foundation
import Testing

@testable import KannuCore

/// What goes out of the microphone's sound, on made-up sound.
@Suite struct TalkGateTests {
    private static let rate = 48000
    private static let piece = 480

    /// A made-up vowel: a pitch of 140 Hz and what stands above it.
    static func voice(_ at: Int) -> Float {
        (1...12).reduce(Float(0)) { sum, part in
            sum + 4000 / Float(part) * sin(Float((at * part * 140) % rate) * 2 * .pi / Float(rate))
        }
    }

    /// Sends pieces of 10 ms through the gate and says how loud each came out.
    private static func through(_ gate: TalkGate, _ pieces: Int, from start: Int = 0, _ sound: (Int) -> Float) -> [Float] {
        (0..<pieces).map { index in
            var samples = (0..<piece).map { sound((start + index) * piece + $0) }
            samples.withUnsafeMutableBufferPointer { gate.process($0, rate: rate) }
            return samples.withUnsafeBufferPointer { SpeechFinder.loudness($0) }
        }
    }

    /// The microphone closes with the last link. A key still down then, or sound held back, is not to
    /// open the gate when it opens again.
    @Test func nothingFromBeforeTheMicrophoneWasClosedGoesOut() {
        let gate = TalkGate()
        gate.send(.whileHeld(releaseDelay: 2000))
        gate.setHeld(true)
        let before = ContinuousClock.now
        func send(at time: ContinuousClock.Instant) -> Float {
            var samples = (0..<Self.piece).map(Self.voice)
            samples.withUnsafeMutableBufferPointer { gate.process($0, rate: Self.rate, at: time) }
            return samples.withUnsafeBufferPointer { SpeechFinder.loudness($0) }
        }
        _ = send(at: before)
        #expect(send(at: before + .milliseconds(10)) < 40)
        gate.setHeld(false)
        #expect(send(at: before + .seconds(5)) == SpeechFinder.silence)
        #expect(gate.reading?.isOpen == false)
    }

    @Test func speechGoesOutWithItsBeginningAndTheRestIsSilence() {
        let gate = TalkGate()
        gate.send(.speech)
        #expect(gate.reading == nil)
        #expect(Self.through(gate, 100) { _ in 0 }.allSatisfy { $0 == SpeechFinder.silence })
        // Late by 60 ms, and nothing of the first piece is missing but the fade over it.
        let spoken = Self.through(gate, 50, Self.voice)
        #expect(spoken.prefix(5).allSatisfy { $0 == SpeechFinder.silence })
        #expect(spoken.dropFirst(6).allSatisfy { $0 < 40 })
        #expect(gate.reading?.isOpen == true)
        // It stays open for 0.6 seconds and what was held back, from the last 20 ms with a sound in them.
        _ = Self.through(gate, 67) { _ in 0 }
        #expect(gate.reading?.isOpen == true)
        _ = Self.through(gate, 2) { _ in 0 }
        #expect(gate.reading?.isOpen == false)
        gate.close()
        #expect(gate.reading == nil)
    }

    @Test func clicksAndASteadyNoiseAreNoSpeech() {
        let clicked = TalkGate()
        clicked.send(.speech)
        let clicks = Self.through(clicked, 300) { at in at % 9600 < 700 ? (at % 2 == 0 ? 6000 : -6000) : 0 }
        #expect(clicks.allSatisfy { $0 == SpeechFinder.silence })
        // Low noise, as a fan's, from the first moment on.
        let blown = TalkGate()
        blown.send(.speech)
        var state: UInt32 = 20
        var low: Float = 0
        let noise = Self.through(blown, 1000) { _ in
            state = state &* 1_664_525 &+ 1_013_904_223
            low += (Float(Int32(bitPattern: state)) / Float(Int32.max) * 2000 - low) * 0.1
            return low
        }
        #expect(noise.allSatisfy { $0 == SpeechFinder.silence })
    }

    @Test func aNoteHeldForLongGoesOutToItsEnd() {
        let gate = TalkGate()
        gate.send(.speech)
        let note = Self.through(gate, 1500, Self.voice)
        #expect(note.dropFirst(6).allSatisfy { $0 < 40 })
    }

    @Test func aNewRateStartsAfreshAndAPieceOfAnotherLengthIsNoSpeech() {
        var kept = SpeechFinder()
        for rate in [48000, 16000, 44100, 24000] {
            // A vowel, then nothing.
            let sound = (0..<rate).map { $0 < rate / 2 ? Self.voice($0 * Self.rate / rate) : 0 }
            var fresh = SpeechFinder()
            sound.withUnsafeBufferPointer { sound in
                for index in 0..<100 {
                    let piece = UnsafeBufferPointer(rebasing: sound[(index * rate / 100)..<((index + 1) * rate / 100)])
                    let short = kept.isSpeech(UnsafeBufferPointer(rebasing: piece.dropLast()), rate: rate, goesOn: true)
                    #expect(!short)
                    let isSpeech = kept.isSpeech(piece, rate: rate, goesOn: index > 0)
                    let isSpeechAfresh = fresh.isSpeech(piece, rate: rate, goesOn: index > 0)
                    #expect(isSpeech == isSpeechAfresh)
                    if index == 25 || index == 75 { #expect(isSpeech == (index == 25)) }
                }
            }
        }
    }

    @Test func theSliderLetsOutWhatIsLoudEnough() {
        let gate = TalkGate()
        gate.send(.loud(40))
        let noise: (Int) -> Float = { $0 % 2 == 0 ? 100 : -100 }  // 50 dB below the loudest
        #expect(Self.through(gate, 50, noise).allSatisfy { $0 == SpeechFinder.silence })
        #expect(gate.reading == TalkGate.Reading(loudness: 50, isOpen: false))
        gate.send(.loud(50))
        #expect(Self.through(gate, 50, noise).suffix(40).allSatisfy { $0 < 51 })
        gate.send(.everything)
        #expect(Self.through(gate, 3, noise).suffix(2).allSatisfy { $0 < 51 })
    }

    @Test(arguments: [(0, 1), (200, 20), (2000, 200)])
    func theKeyLetsOutEverythingAndAWhileAfterIt(delay: Int, pieces: Int) {
        let gate = TalkGate()
        gate.send(.whileHeld(releaseDelay: delay))
        #expect(Self.through(gate, 20, Self.voice).allSatisfy { $0 == SpeechFinder.silence })
        gate.setHeld(true)
        // Not late: the key says when.
        #expect(Self.through(gate, 5, Self.voice).allSatisfy { $0 < 40 })
        gate.setHeld(false)
        let after = Self.through(gate, 300, Self.voice)
        #expect(after.prefix { $0 != SpeechFinder.silence }.count == pieces)
        #expect(after.dropFirst(pieces).allSatisfy { $0 == SpeechFinder.silence })
    }

    /// The 60 ms held back when the person mutes would else go out as they unmute.
    @Test func whatWasSaidBeforeAMuteNeverGoesOutAfterIt() {
        let gate = TalkGate()
        gate.send(.speech)
        _ = Self.through(gate, 50, Self.voice)
        gate.setMuted(true)
        // Whatever still comes from the microphone goes nowhere.
        #expect(Self.through(gate, 50, Self.voice).allSatisfy { $0 == SpeechFinder.silence })
        #expect(gate.reading == nil)
        gate.setMuted(false)
        #expect(Self.through(gate, 100) { _ in 0 }.allSatisfy { $0 == SpeechFinder.silence })
    }
}
