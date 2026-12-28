import Foundation
import Testing

@testable import KannuCore

/// When a group's relays count as having answered, as src/docs/map.md has it, over values that
/// Marmot could give.
@Suite struct RelayProofTests {
    /// A proof whose looks come every tenth of a second, by a clock the test moves.
    private struct Run {
        var now = Duration.seconds(3600)
        var isRenewed = true
        var groups: [String: RelayProof.Group] = [:]
        var proof: RelayProof

        init(_ groupIDs: Set<String> = ["a", "b"], listedBefore: Set<String> = []) {
            proof = RelayProof(groupIDs: groupIDs, listedBefore: listedBefore, now: now)
            for id in groupIDs {
                groups[id] = RelayProof.Group(isListed: false, isConnected: true, takesChangesIn: true, epoch: 1)
            }
        }

        mutating func look(after: Int = 100, taking: Int = 0) {
            now += .milliseconds(after)
            let from = now
            now += .milliseconds(taking)
            proof.add(RelayProof.Look(from: from, to: now, isRenewed: isRenewed, groups: groups))
        }

        mutating func look(for milliseconds: Int) {
            let end = now + .milliseconds(milliseconds)
            while now < end { look() }
        }

        /// Lists a group once, as Marmot does until its relays have answered.
        mutating func answer(_ id: String) {
            groups[id]?.isListed = true
            look()
            groups[id]?.isListed = false
            look()
        }
    }

    @Test func aGroupCountsOnceItWasQuietForThreeSeconds() {
        var run = Run(["a"])
        run.answer("a")
        run.look(for: 2800)
        #expect(run.proof.proven.isEmpty)
        #expect(!run.proof.isOver)
        run.look()
        #expect(run.proof.proven == ["a"])
        #expect(run.proof.isOver)
    }

    @Test func ofTwoGroupsTheOneWithASilentRelayDoesNotCount() {
        var run = Run()
        run.groups["b"]?.isListed = true
        run.answer("a")
        run.look(for: 9700)
        #expect(run.proof.proven == ["a"])
        #expect(!run.proof.isOver)
        run.look(for: 200)
        #expect(run.proof.isOver)
        #expect(run.proof.proven == ["a"])
    }

    @Test func aGroupThatWasNeverListedDoesNotCount() {
        var run = Run()
        run.answer("a")
        run.look(for: 1700)
        #expect(run.proof.unlisted.isEmpty)
        run.look()
        #expect(run.proof.unlisted == ["b"])
        run.proof.connectedAgain(at: run.now)
        run.look(for: 3000)
        // Its relay is connected once more and no oftener.
        #expect(run.proof.unlisted.isEmpty)
        #expect(run.proof.proven == ["a"])
        run.look(for: 6000)
        #expect(run.proof.isOver)
        #expect(run.proof.proven == ["a"])
    }

    @Test func aGroupListedAfterItsSecondConnectionCounts() {
        var run = Run(["a"])
        run.look(for: 2000)
        #expect(run.proof.unlisted == ["a"])
        run.proof.connectedAgain(at: run.now)
        run.look()
        // Between two looks.
        run.proof.list(["a"])
        #expect(!run.proof.isWaitingForListing)
        run.proof.list([])
        run.look()
        run.look(for: 3000)
        #expect(run.proof.proven == ["a"])
    }

    @Test func aListingIsLookedForInTheTwoSecondsAfterEachConnection() {
        var run = Run(["a"])
        run.look(for: 1900)
        #expect(run.proof.isWaitingForListing)
        run.look()
        #expect(!run.proof.isWaitingForListing)
        run.proof.connectedAgain(at: run.now)
        #expect(run.proof.isWaitingForListing)
    }

    @Test func aConnectionIsMadeAtTheStartOfASecond() {
        #expect(RelayProof.untilConnecting(at: 1_766_480_000_000) == .zero)
        #expect(RelayProof.untilConnecting(at: 1_766_480_000_100) == .zero)
        #expect(RelayProof.untilConnecting(at: 1_766_480_000_101) == .milliseconds(899))
        #expect(RelayProof.untilConnecting(at: 1_766_480_000_999) == .milliseconds(1))
    }

    @Test func aListingFromBeforeTheNewConnectionSaysNothing() {
        var run = Run(["a"], listedBefore: ["a"])
        run.groups["a"]?.isListed = true
        run.look(for: 2500)
        #expect(run.proof.unlisted.isEmpty)
        run.groups["a"]?.isListed = false
        run.look(for: 4000)
        #expect(run.proof.proven.isEmpty)
        #expect(run.proof.unlisted == ["a"])
        run.answer("a")
        run.look(for: 3000)
        #expect(run.proof.proven == ["a"])
    }

    @Test func whatIsNotQuietStartsTheThreeSecondsAgain() {
        func isStillProven(after change: (inout Run) -> Void) -> Bool {
            var run = Run()
            run.answer("a")
            run.look(for: 3000)
            #expect(run.proof.proven == ["a"])
            change(&run)
            let isStill = run.proof.proven.contains("a")
            // Nor is it proven before another three seconds have passed.
            run.look(for: 2900)
            if !isStill { #expect(run.proof.proven.isEmpty) }
            run.look()
            #expect(run.proof.proven == ["a"])
            return isStill
        }
        func once(_ change: @escaping (inout RelayProof.Group) -> Void) -> (inout Run) -> Void {
            { run in
                let before = run.groups
                change(&run.groups["a"]!)
                run.look()
                run.groups = before
            }
        }
        #expect(isStillProven { $0.look() })
        #expect(!isStillProven(after: once { $0.isListed = true }))
        #expect(!isStillProven(after: once { $0.isConnected = false }))
        #expect(!isStillProven(after: once { $0.takesChangesIn = false }))
        #expect(
            !isStillProven {
                $0.isRenewed = false
                $0.look()
                $0.isRenewed = true
            })
        // Marmot took in a change, and the next one may be on its way.
        #expect(
            !isStillProven {
                $0.groups["a"]?.epoch = 2
                $0.look()
            })
        #expect(!isStillProven { $0.proof.startAgain(at: $0.now) })
    }

    @Test func aGapBetweenTwoLooksStartsEveryGroupAgain() {
        for (gap, isStill) in [(1000, true), (1100, false)] {
            var run = Run()
            run.answer("a")
            run.look(for: 2900)
            run.look(after: gap)
            #expect(run.proof.proven.contains("a") == isStill)
            run.look(for: 3000)
            #expect(run.proof.proven == ["a"])
        }
    }

    @Test func theTimeALookTakesIsNotQuiet() {
        var run = Run(["a"])
        run.answer("a")
        // What was read last may have changed right after.
        for _ in 0..<4 { run.look(after: 0, taking: 800) }
        #expect(run.proof.proven.isEmpty)
        run.look(after: 0, taking: 800)
        #expect(run.proof.proven == ["a"])
    }

    @Test func aSleepEndsTheProofWithNothing() {
        var run = Run()
        run.answer("a")
        run.look(for: 3000)
        #expect(run.proof.proven == ["a"])
        run.look(after: 5100)
        #expect(run.proof.isOver)
        #expect(run.proof.proven.isEmpty)
        // Also with time left for three quiet seconds.
        var early = Run()
        early.answer("a")
        early.look(after: 5100)
        early.look(for: 3500)
        #expect(early.proof.proven.isEmpty)
    }

    @Test func nothingIsProvenAfterTenSeconds() {
        var run = Run()
        run.answer("a")
        run.look(for: 6800)
        run.answer("b")
        // Three seconds after b was last listed, the ten are over.
        run.look(for: 2800)
        #expect(!run.proof.isOver)
        run.look()
        #expect(run.proof.isOver)
        #expect(run.proof.proven == ["a"])

        // What was proven in time is so no longer when the last look finds something new.
        var other = Run()
        other.answer("a")
        other.look(for: 9800)
        #expect(other.proof.proven == ["a"])
        other.groups["a"]?.epoch = 2
        other.look()
        #expect(other.proof.isOver)
        #expect(other.proof.proven.isEmpty)
    }

    @Test func itSaysWhenMarmotKeepsChangesBackInAGroupWhoseRelaysAnswered() {
        var run = Run()
        run.groups["a"]?.takesChangesIn = false
        run.look()
        #expect(!run.proof.isHeldBack)
        run.answer("a")
        #expect(run.proof.isHeldBack)
        run.groups["a"]?.takesChangesIn = true
        run.look()
        #expect(!run.proof.isHeldBack)
    }
}
