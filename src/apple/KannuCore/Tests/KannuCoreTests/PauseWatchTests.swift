import Foundation
import Testing

@testable import KannuCore

@MainActor
struct PauseWatchTests {
    @Test func aPauseAsksForTheJoinForAsLongAsAnEventStaysFresh() async {
        let clock = TestClock(Date(timeIntervalSince1970: 1_800_000_000))
        let watch = PauseWatch(interval: .milliseconds(5), longest: 60, now: { clock.now })
        var asked = 0
        watch.start {
            asked += 1
            return false
        }
        await clock.pass(60)
        #expect(asked == 0)
        await clock.pass(61)
        #expect(await eventually { asked > 1 })
        asked = 0
        await clock.pass(60)
        #expect(asked > 0)
        await clock.pass(1)
        asked = 0
        await clock.pass(0)
        #expect(asked == 0)
        watch.stop()
    }

    @Test func aPauseIsToldOnceAndALookSomebodyAskedForIsNone() async {
        let clock = TestClock(Date(timeIntervalSince1970: 1_800_000_000))
        let watch = PauseWatch(interval: .milliseconds(5), longest: 60, now: { clock.now })
        var pauses = 0
        var asked = 0
        watch.start(paused: { pauses += 1 }) {
            asked += 1
            return false
        }
        watch.look()
        #expect(await eventually { asked > 1 })
        #expect(pauses == 0)
        await clock.pass(61)
        #expect(await eventually { pauses == 1 })
        await clock.pass(30)
        await clock.pass(0)
        #expect(pauses == 1)
        watch.stop()
    }

    @Test func aLookAskedForDuringAJoinOutlastsIt() async {
        let clock = TestClock(Date(timeIntervalSince1970: 1_800_000_000))
        let watch = PauseWatch(interval: .milliseconds(5), longest: 60, now: { clock.now })
        var asked = 0
        let gate = Gate()
        watch.start {
            asked += 1
            while gate.isHeld { try? await Task.sleep(for: .milliseconds(5)) }
            return false
        }
        watch.look()
        #expect(await eventually { asked == 1 })
        clock.advance(by: 30)
        watch.look()
        gate.isHeld = false
        await clock.pass(0)
        await clock.pass(60)
        asked = 0
        await clock.pass(0)
        #expect(asked > 0)
        await clock.pass(1)
        asked = 0
        await clock.pass(0)
        #expect(asked == 0)
        watch.stop()
    }
}

@MainActor
private final class Gate {
    var isHeld = true
}
