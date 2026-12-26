import Testing

@testable import KannuCore

/// The sounds of a call, as a speaker would take them: 10 ms at a time at 48 kHz.
@Suite struct ChimesTests {
    private static let rate = 48000
    private static let piece = 480
    private static let loudest = ChimePlayer.loudest

    /// The next piece of one channel that holds `value` already.
    private static func piece(
        of player: ChimePlayer, at now: ContinuousClock.Instant, on value: Float = 0
    ) -> [Float] {
        var samples = [Float](repeating: value, count: Self.piece)
        samples.withUnsafeMutableBufferPointer { player.add(to: CollectionOfOne($0), rate: rate, now: now) }
        return samples
    }

    /// The pieces until nothing sounds any more, the clock going on as they are taken.
    private static func read(_ player: ChimePlayer, at now: inout ContinuousClock.Instant) -> [Float] {
        var all: [Float] = []
        while player.isSounding(now: now) {
            all += piece(of: player, at: now)
            now += .milliseconds(10)
        }
        return all
    }

    /// The pitch of one note, from how often it crosses zero.
    private static func pitch(_ sound: [Float], _ range: Range<Int>) -> Double {
        let crossings = range.dropFirst().count { (sound[$0 - 1] < 0) != (sound[$0] < 0) }
        return Double(crossings) / 2 / (Double(range.count) / Double(rate))
    }

    @Test(arguments: [CallChime.came, .went])
    func aChimeRisesWhenSomeoneCameAndFallsWhenSomeoneWent(_ chime: CallChime) {
        let player = ChimePlayer()
        var at = ContinuousClock.now
        #expect(!player.isSounding(now: at) && Self.read(player, at: &at).isEmpty)
        player.play(chime, now: at)
        #expect(player.isSounding(now: at))
        let sound = Self.read(player, at: &at)
        #expect(sound.count == Self.rate * 300 / 1000)
        let first = Self.pitch(sound, 0..<4800)
        let second = Self.pitch(sound, 6000..<13000)
        #expect(chime == .came ? first < second - 100 : first > second + 100)
        let peak = sound.map(abs).max() ?? 0
        #expect(peak <= Self.loudest && peak > 0.7 * Self.loudest)
        // The steepest a sine of the higher note is: no click.
        let step = zip(sound, [0] + sound).map { abs($0 - $1) }.max() ?? 0
        #expect(step < 0.11 * Self.loudest)
        #expect(abs(sound.last ?? Self.loudest) < 0.01 * Self.loudest)
    }

    @Test func chimesWaitForEachOtherButNotForASpeaker() {
        let player = ChimePlayer()
        var at = ContinuousClock.now
        player.play(.came, now: at)
        player.play(.came, now: at)
        let one = Self.rate * 300 / 1000
        _ = Self.piece(of: player, at: at)
        // One of the kind that sounds is one with it.
        player.play(.came, now: at)
        #expect(Self.read(player, at: &at).count + Self.piece == one)

        player.play(.came, now: at)
        player.play(.went, now: at)
        let both = Self.read(player, at: &at)
        #expect(both.count == 2 * one)
        #expect(Self.pitch(both, one..<one + 4800) > Self.pitch(both, 0..<4800) + 100)

        player.play(.came, now: at)
        #expect(player.isSounding(now: at + .milliseconds(499)))
        at += .milliseconds(500)
        #expect(!player.isSounding(now: at) && Self.read(player, at: &at).isEmpty)
        // One whose speaker stopped asking for more holds nothing open, and is not taken up again.
        player.play(.came, now: at)
        _ = Self.piece(of: player, at: at)
        #expect(player.isSounding(now: at) && !player.isSounding(now: at + .milliseconds(500)))
        at += .milliseconds(500)
        #expect(Self.piece(of: player, at: at).allSatisfy { $0 == 0 })
        player.play(.came, now: at)
        #expect(Self.read(player, at: &at).count == one)

        player.play(.came, now: at)
        _ = Self.piece(of: player, at: at)
        player.play(.went, now: at)
        player.stop()
        #expect(!player.isSounding(now: at) && Self.piece(of: player, at: at).allSatisfy { $0 == 0 })
    }

    @Test func theKeyHasASoundOfItsOwnEachWay() {
        var peaks: [Float] = []
        var pitches: [Double] = []
        for chime in [CallChime.keyDown, .keyUp] {
            let player = ChimePlayer()
            var at = ContinuousClock.now
            player.play(chime, now: at)
            let sound = Self.read(player, at: &at)
            #expect(sound.count == Self.rate * 80 / 1000)
            pitches.append(Self.pitch(sound, 0..<sound.count))
            peaks.append(sound.map(abs).max() ?? 0)
            #expect(abs(sound.last ?? Self.loudest) < 0.01 * Self.loudest)
        }
        #expect(pitches[0] > pitches[1] + 100)
        // Quieter than the sounds of people who come and go.
        #expect(peaks.allSatisfy { $0 < 0.5 * Self.loudest && $0 > 0.3 * Self.loudest })
    }

    @Test func aSoundIsAddedToEveryChannelThatPlaysAndStaysInRange() {
        let now = ContinuousClock.now
        let alone = ChimePlayer()
        alone.play(.came, now: now)
        let sound = Self.piece(of: alone, at: now)

        let player = ChimePlayer()
        player.play(.came, now: now)
        let channels = [1000, 32000, -32000].map { value -> UnsafeMutableBufferPointer<Float> in
            let channel = UnsafeMutableBufferPointer<Float>.allocate(capacity: Self.piece)
            channel.initialize(repeating: Float(value))
            return channel
        }
        defer { channels.forEach { $0.deallocate() } }
        player.add(to: channels, rate: Self.rate, now: now)
        for (channel, value) in zip(channels, [Float(1000), 32000, -32000]) {
            #expect(Array(channel) == sound.map { min(max(value + $0, -32768), 32767) })
        }
        #expect(channels[1].contains(32767) && channels[2].contains(-32768))
    }
}
