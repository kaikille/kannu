import Foundation
import Testing
@testable import KannuCore

private let start = MapWorld.start
private let offline = KannuError.other("offline")

/// What a member who watches learns, by the rules of src/docs/map.md, against a fake group, relays
/// in memory and a clock the test moves.
@MainActor
@Suite(.timeLimit(.minutes(1))) struct WatchedSharesTests {
    private let world = MapWorld()
    private let bob: MapDevice
    private let first = AnnouncedShare(3)
    private let second = AnnouncedShare(4)
    private let other = AnnouncedShare(5, share: "b2000000000000000000000000000002")

    init() async throws {
        bob = try await MapDevice(world, "bob")
        try await bob.shares.follow("group")
        try await bob.shares.openMap(of: "group")
    }

    /// Hands bob a notice and waits until it was read.
    private func receive(_ notice: LocationShareNotice, from sender: String = "alice") async {
        let told = await ToldChanges(bob.shares)
        await bob.receive(notice, from: sender)
        #expect(await eventually { !told.all.isEmpty })
    }

    private func latitude(_ accountID: String = "alice") async -> Double? { await bob.position(accountID)?.latitude }

    @Test func aMemberWhoSharesIsShownWithTheirLastPosition() async throws {
        await receive(first.on(until: start + 3600))
        world.pass(30)
        var alice = try #require(await bob.sharer("alice"))
        #expect(alice.until == start + 3600)
        #expect(alice.announcedAt == start)
        #expect(alice.position == nil)

        await world.relay.push(first.event(1, start + 30))
        world.pass(300)
        alice = try #require(await bob.sharer("alice"))
        #expect(alice.position == Position(latitude: 1, longitude: 2.5, accuracy: 5, measuredAt: start + 30))
        #expect(alice.age == 300)
        #expect(await bob.shares.sharers(in: "group").count == 1)
        #expect(await bob.shares.sharers(in: "other").isEmpty)
    }

    @Test func everyChangeIsToldWithItsGroup() async {
        let told = await ToldChanges(bob.shares)
        await receive(first.on())
        #expect(await eventually { told.all == ["group"] })
        let event = first.event(1, start)
        await world.relay.push(event)
        #expect(await eventually { told.all == ["group", "group"] })
        // The other relay's copy.
        await world.secondRelay.push(event)
        await settle()
        #expect(told.all.count == 2)
    }

    @Test func theNewestAnnouncementCounts() async {
        await receive(first.on(at: start * 1000 + 5))
        #expect(await bob.sharer("alice")?.announcedAt == start)
        await world.relay.push(first.event(1, start))
        await receive(second.on(at: start * 1000 + 4, until: start + 60))
        #expect(await bob.sharer("alice")?.until == nil)
        await receive(first.on(at: start * 1000 + 5))
        #expect(await latitude() == 1)

        await receive(second.on(at: start * 1000 + 6, until: start + 60))
        #expect(await bob.sharer("alice")?.until == start + 60)
        await world.relay.push(first.event(2, start + 1))
        #expect(await latitude() == 1)
        await world.relay.push(second.event(3, start + 1))
        #expect(await latitude() == 3)
    }

    @Test func ofTwoWithTheSameTimeTheHigherAuthorCounts() async {
        let isFirstHigher = first.author.publicKey > second.author.publicKey
        let (higher, lower) = isFirstHigher ? (first, second) : (second, first)
        await receive(higher.on())
        await receive(lower.on())
        await world.relay.push(lower.event(1, start))
        await world.relay.push(higher.event(2, start))
        #expect(await latitude() == 2)
        await receive(lower.on(), from: "carol")
        await receive(higher.on(), from: "carol")
        #expect(await latitude("carol") == nil)
        await world.relay.push(higher.event(3, start + 1))
        #expect(await latitude("carol") == 3)
    }

    @Test func anEndCountsUnderEveryKeyAndBeforeItsStart() async {
        await receive(first.on())
        await receive(.off(first.share))
        #expect(await bob.sharer("alice") == nil)
        // The phone changed its key before it learned of the Stop.
        await receive(second.on(at: start * 1000 + 9))
        #expect(await bob.sharer("alice") == nil)

        await receive(.off(other.share), from: "carol")
        await receive(other.on(), from: "carol")
        #expect(await bob.sharer("carol") == nil)
    }

    @Test func anotherMemberCannotEndAShare() async {
        await receive(first.on())
        await receive(.off(first.share), from: "carol")
        #expect(await bob.sharer("alice") != nil)
    }

    @Test func whatTheGroupWentOnWithoutCountsNoLonger() async {
        let newer = second.on(at: start * 1000 + 1)
        await receive(first.on())
        await receive(newer)
        await world.relay.push(second.event(2, start))
        #expect(await latitude() == 2)
        await bob.service.invalidate(newer.content)
        await bob.push(.stateChanged)
        #expect(
            await eventually {
                await world.relay.push(first.event(1, start + 1))
                return await latitude() == 1
            })

        let off = LocationShareNotice.off(first.share)
        await receive(off)
        #expect(await bob.sharer("alice") == nil)
        await bob.service.invalidate(off.content)
        await bob.push(.stateChanged)
        #expect(await eventually { await bob.sharer("alice") != nil })
    }

    @Test func noOlderShareTakesThePlaceOfOneThatEnded() async {
        await receive(first.on())
        await receive(other.on(at: start * 1000 + 1))
        await receive(.off(other.share))
        #expect(await bob.sharer("alice") == nil)

        await receive(first.on(), from: "carol")
        await receive(other.on(at: start * 1000 + 1, until: start + 60), from: "carol")
        world.pass(60)
        #expect(await bob.sharer("carol") == nil)
    }

    @Test func aShareCountsUntilItsEnd() async {
        await receive(first.on(until: start + 60))
        world.pass(59)
        #expect(await bob.sharer("alice") != nil)
        world.pass(1)
        #expect(await bob.sharer("alice") == nil)
    }

    @Test func anAnnouncementCountsForSevenDays() async {
        await receive(first.on())
        world.now.value = (start + 7 * day) * 1000 - 1
        #expect(await bob.sharer("alice") != nil)
        world.now.value += 1
        #expect(await bob.sharer("alice") == nil)
    }

    @Test func anAnnouncementFromFarAheadIsIgnored() async {
        await receive(first.on(at: (start + 7 * day) * 1000 + 1))
        #expect(await bob.sharer("alice") == nil)
        // It holds back no later one either.
        await receive(second.on())
        #expect(await bob.sharer("alice") != nil)
        await receive(first.on(at: (start + 7 * day) * 1000))
        await world.relay.push(first.event(1, start))
        #expect(await latitude() == 1)
    }

    @Test func anAnnouncementReadBeforeTheClockWasSetBackHoldsNothingBack() async {
        world.pass(30 * day)
        await receive(first.on(at: world.now.value))
        #expect(await bob.sharer("alice") != nil)
        world.pass(-30 * day)
        #expect(await bob.sharer("alice") == nil)
        await receive(second.on())
        #expect(await bob.sharer("alice") != nil)
    }

    @Test func onlyAMemberOfTheGroupNowIsShown() async {
        await receive(first.on(), from: "dave")
        #expect(await bob.sharer("dave") == nil)
        await receive(first.on())
        #expect(await bob.sharer("alice") != nil)
        await bob.service.set(members: ["bob", "carol", "dave"], ofGroup: "group")
        await bob.push(.stateChanged)
        #expect(await eventually { await bob.shares.sharers(in: "group").map(\.accountID) == ["dave"] })
        await bob.service.set(isInGroup: false, "group")
        await bob.push(.stateChanged)
        #expect(await eventually { await bob.shares.sharers(in: "group").isEmpty })
    }

    @Test func anAppThatStartsLaterReadsWhatIsStored() async throws {
        await receive(other.on(at: start * 1000 + 1), from: "carol")
        await receive(.off(other.share), from: "carol")
        await receive(first.on())
        try await bob.restart()
        #expect(await bob.shares.sharers(in: "group").isEmpty)
        try await bob.shares.follow("group")
        #expect(await bob.sharer("alice") != nil)
        #expect(await bob.sharer("carol") == nil)

        try await bob.restart()
        try await bob.shares.openMap(of: "group")
        #expect(await bob.sharer("alice") != nil)
    }

    @Test func theRelaysAreAskedOnlyWhileTheMapIsOpen() async throws {
        let authors = { (shares: AnnouncedShare...) in shares.map(\.author.publicKey).sorted() }
        await bob.shares.closeMap()
        await receive(first.on())
        #expect(await world.relay.asked.isEmpty)

        try await bob.shares.openMap(of: "group")
        // What a look finds unchanged is not asked again.
        try await bob.shares.follow("group")
        await receive(other.on(), from: "carol")
        await receive(second.on(at: start * 1000 + 1))
        await receive(.off(first.share))
        let asked = [authors(first), authors(first, other), authors(second, other), authors(other)]
        #expect(await world.relay.asked == asked)
        await bob.shares.closeMap()
        await world.relay.push(other.event(1, start))
        #expect(await bob.position("carol") == nil)
        #expect(await world.relay.asked.count == 4)
        #expect(await world.relay.watched.isEmpty)
    }

    @Test func aLateOrRepeatedPositionChangesNothing() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        await world.relay.push(first.event(2, start - 1))
        #expect(await latitude() == 1)
        await world.relay.push(first.event(3, start + 1))
        #expect(await latitude() == 3)
    }

    @Test func ofTwoPositionsWithTheSameTimeTheLowerIdCounts() async {
        await receive(first.on())
        let events = [(1.0, first.event(1, start)), (2.0, first.event(2, start))].sorted { $0.1.id < $1.1.id }
        await world.relay.push(events[1].1)
        await world.relay.push(events[0].1)
        #expect(await latitude() == events[0].0)
        await world.relay.push(events[1].1)
        #expect(await latitude() == events[0].0)
    }

    @Test func aPositionFromTheFutureWaitsForItsTime() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start + 600))
        #expect(await latitude() == 1)
        #expect(await bob.sharer("alice")?.age == 0)
        // A relay hands each of these over once.
        await world.relay.push(first.event(2, start + 601))
        #expect(await latitude() == 1)
        world.pass(1)
        #expect(await latitude() == 2)

        await world.relay.push(first.event(4, start + 700))
        await world.relay.push(first.event(3, start + 650))
        var elsewhere = first
        elsewhere.key = String(repeating: "8", count: 64)
        await world.relay.push(elsewhere.event(5, start + 701))
        world.pass(98)
        #expect(await latitude() == 2)
        world.pass(1)
        #expect(await latitude() == 4)
    }

    @Test func whatWaitedUnderAKeyGoesWithIt() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        await world.relay.push(first.event(2, start + 760))
        await receive(second.on(at: start * 1000 + 1))
        // It holds back none of the new key.
        await world.relay.push(second.event(3, start + 700))
        #expect(await latitude() == 1)
        world.pass(100)
        #expect(await latitude() == 3)
        world.pass(60)
        #expect(await latitude() == 3)
    }

    @Test func anExpiredPositionIsIgnored() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        world.pass(day + 1)
        await world.relay.push(first.event(2, start + 1))
        world.pass(-2)
        #expect(await latitude() == 1)
        await world.relay.push(first.event(2, start + 1))
        #expect(await latitude() == 2)
    }

    @Test func aPositionFromTheSharesEndOnIsIgnored() async {
        await receive(first.on(until: start + 60))
        await world.relay.push(first.event(1, start + 60))
        #expect(await latitude() == nil)
        await world.relay.push(first.event(2, start + 59))
        #expect(await latitude() == 2)
    }

    @Test func aPositionGoesADayAfterItWasMeasured() async throws {
        await receive(first.on())
        let position = Position(latitude: 1, longitude: 2.5, accuracy: 5, measuredAt: start - 1000)
        let event = PositionEvent(position, author: first.author, key: first.key, createdAt: start)
        await world.relay.push(try #require(event))
        world.pass(day - 1001)
        #expect(await latitude() == 1)
        #expect(await bob.sharer("alice")?.age == day - 1)
        world.pass(1)
        #expect(await latitude() == nil)
        #expect(await bob.sharer("alice") != nil)
    }

    @Test func aClosingEventTakesThePositionAwayAndTheShareGoesOn() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        await world.relay.push(first.closing(start + 1))
        #expect(await bob.sharer("alice") != nil)
        #expect(await latitude() == nil)
        await world.relay.push(first.event(1, start))
        #expect(await latitude() == nil)
        await world.relay.push(first.event(2, start + 2))
        #expect(await latitude() == 2)
    }

    @Test func thePositionStaysThroughAChangeOfKey() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        await receive(second.on(at: start * 1000 + 1))
        #expect(await latitude() == 1)
        await world.relay.push(first.closing(start + 1))
        #expect(await latitude() == 1)
        // The new key's clock starts anew.
        await world.relay.push(second.event(2, start - 5))
        #expect(await latitude() == 2)
    }

    @Test func thePositionGoesWithItsShare() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start))
        await receive(other.on(at: start * 1000 + 1))
        #expect(await bob.sharer("alice") != nil)
        #expect(await latitude() == nil)
    }

    @Test func anEventThatIsNotWholeOrNotOfTheShareIsIgnored() async {
        await receive(first.on())
        var changed = first.event(1, start)
        changed.sig = (changed.sig.hasPrefix("a") ? "b" : "a") + changed.sig.dropFirst()
        await world.relay.push(changed)
        var elsewhere = first
        elsewhere.key = String(repeating: "8", count: 64)
        await world.relay.push(elsewhere.event(1, start))
        #expect(await latitude() == nil)
        // Neither holds back a sound one of the same time.
        await world.relay.push(first.event(2, start - 1))
        #expect(await latitude() == 2)
    }

    @Test func aMemberWhoCopiesAnAuthorTakesNobodyOffTheMap() async {
        await receive(first.on())
        var copied = first.on(at: start * 1000 + 1)
        copied.key = String(repeating: "8", count: 64)
        await receive(copied, from: "carol")
        await world.relay.push(first.event(1, start))
        #expect(await latitude() == 1)
        #expect(await latitude("carol") == nil)
        copied.key = first.key
        copied.at += 1
        await receive(copied, from: "carol")
        await world.relay.push(first.event(2, start + 1))
        #expect(await latitude() == 2)
        #expect(await latitude("carol") == 2)
    }

    @Test func eventsOfAnotherAccountOfTheDeviceAreLeftAlone() async {
        let message = GroupMessage(
            id: "1", senderID: "alice", kind: first.on().kind, content: first.on().content, tags: [], sentAt: Date())
        await bob.service.push(event: GroupEvent(accountID: "dora", groupID: "group", payload: .message(message)))
        await settle()
        #expect(await bob.shares.sharers(in: "group").isEmpty)
    }

    @Test func openingTheMapJudgesTheGroupAgain() async throws {
        await receive(first.on())
        await receive(other.on(), from: "carol")
        await bob.shares.closeMap()
        // No event says so.
        await bob.service.invalidate(first.on().content)
        try await bob.shares.openMap(of: "group")
        #expect(await bob.sharer("alice") == nil)
        #expect(await bob.sharer("carol") != nil)
        await bob.service.set(members: ["alice", "bob"], ofGroup: "group")
        try await bob.shares.openMap(of: "group")
        #expect(await bob.sharer("carol") == nil)

        // One that cannot be read shows what was read last.
        await receive(first.on())
        await bob.service.set(failure: offline)
        try await bob.shares.openMap(of: "group")
        #expect(await bob.sharer("alice") != nil)
        await #expect(throws: offline) { try await bob.shares.openMap(of: "other") }
    }

    @Test func aGroupThatCouldNotBeReadIsReadAgain() async {
        await receive(first.on())
        await bob.service.set(failure: offline)
        await receive(.off(first.share))
        #expect(await bob.sharer("alice") != nil)
        await bob.service.set(failure: nil)
        await bob.shares.resume()
        #expect(await bob.sharer("alice") == nil)

        await receive(other.on(at: start * 1000 + 1))
        await bob.service.set(failure: offline)
        await receive(.off(other.share))
        #expect(await bob.sharer("alice") != nil)
        await bob.service.set(failure: nil)
        // Without anyone asking, after a second.
        #expect(await eventually { await bob.sharer("alice") == nil })
    }

    @Test func aFirstReadThatFailsIsRepeated() async throws {
        let carol = try await MapDevice(world, "carol")
        let told = await ToldChanges(carol.shares)
        await carol.service.set(failure: offline)
        await carol.receive(first.on(), from: "alice")
        #expect(await eventually { !told.all.isEmpty })
        await carol.service.set(failure: nil)
        #expect(await carol.sharer("alice") == nil)
        #expect(await eventually { await carol.sharer("alice") != nil })
    }

    @Test func onlyWhatMayChangeAShareIsRead() async {
        let reads = Locked(0)
        await bob.service.onRoster { reads.change { $0 += 1 } }
        let event = { (kind: UInt64, groupID: String) in
            let message = GroupMessage(
                id: "chat", senderID: "alice", kind: kind, content: first.on().content, tags: [], sentAt: Date())
            return GroupEvent(accountID: "bob", groupID: groupID, payload: .message(message))
        }
        // Neither of these is, or the one after them would not be the first.
        await bob.service.push(event: event(GroupMessage.chatKind, "group"))
        await bob.service.push(event: GroupEvent(accountID: "bob", groupID: "nobody follows", payload: .stateChanged))
        await bob.push(.stateChanged)
        #expect(await eventually { reads.value == 1 })
        await settle()
        #expect(reads.value == 1)
        await bob.service.push(event: event(LocationShareNotice.onKind, "nobody follows"))
        #expect(await eventually { reads.value == 2 })
    }

    @Test func aMapThatIsStillReadUndoesNoLaterCall() async throws {
        await receive(first.on())
        await receive(other.on(), from: "carol")
        await bob.service.onRoster { await bob.shares.closeMap() }
        try await bob.shares.openMap(of: "group")
        #expect(await world.relay.watched.isEmpty)

        let gate = HeldStep()
        await bob.service.onRoster { await gate.pass() }
        let older = Task { try await bob.shares.openMap(of: "group") }
        #expect(await eventually { await gate.isReached })
        let newer = Task { try await bob.shares.openMap(of: "other") }
        await settle()
        await gate.open()
        try await older.value
        try await newer.value
        await world.relay.push(first.event(1, start))
        #expect(await latitude() == nil)
    }

    @Test func aFloodOfEventsIsReadOnceMore() async {
        let gate = HeldStep()
        let looks = Locked(0)
        await bob.service.onRoster {
            looks.change { $0 += 1 }
            await gate.pass()
        }
        await bob.push(.stateChanged)
        #expect(await eventually { looks.value == 1 })
        for _ in 0..<50 { await bob.push(.stateChanged) }
        await bob.receive(first.on(), from: "alice")
        // Until all of them are heeded.
        for _ in 0..<5 { await settle() }
        await gate.open()
        #expect(await eventually { await bob.sharer("alice") != nil })
        await settle()
        #expect(looks.value == 2)
    }

    @Test func theRelaysAreAskedForMembersAlone() async {
        await receive(first.on(), from: "dave")
        #expect(await world.relay.asked.isEmpty)
        await bob.service.set(members: ["alice", "bob", "dave"], ofGroup: "group")
        await bob.push(.stateChanged)
        #expect(await eventually { await world.relay.asked.count == 1 })
        await bob.service.set(isInGroup: false, "group")
        await bob.push(.stateChanged)
        await world.relay.push(first.event(1, start))
        #expect(await eventually { await bob.shares.sharers(in: "group").isEmpty })
        #expect(await eventually { await world.relay.watched.isEmpty })
        #expect(await world.relay.asked.count == 1)
    }

    @Test func aCopiedAuthorThatComesFirstHidesNobody() async throws {
        var copied = first.on()
        copied.key = String(repeating: "8", count: 64)
        await receive(copied, from: "carol")
        try await world.relay.carry(first.event(1, start))
        #expect(await latitude("carol") == nil)
        // The relay is asked again, since it hands an event over once.
        await receive(first.on())
        #expect(await latitude() == 1)
    }

    @Test func nobodyMovesAnotherMember() async throws {
        var other = other
        other.key = String(repeating: "8", count: 64)
        await receive(first.on())
        await receive(other.on(), from: "carol")
        // Everyone in the group has every key, so Carol can seal with Alice's.
        let position = Position(latitude: 9, longitude: 2.5, accuracy: 5, measuredAt: start)
        let event = PositionEvent(position, author: other.author, key: first.key, createdAt: start)
        await world.relay.push(try #require(event))
        #expect(await latitude() == nil)
        #expect(await latitude("carol") == nil)
    }

    @Test func anEarlyEventOfAnEarlierKeyIsNeverTaken() async {
        await receive(first.on())
        await world.relay.push(first.event(1, start + 700))
        // The same person again under another author, whose key opens the old event too.
        await receive(second.on(at: start * 1000 + 1))
        world.pass(700)
        #expect(await bob.sharer("alice") != nil)
        #expect(await latitude() == nil)
    }
}
