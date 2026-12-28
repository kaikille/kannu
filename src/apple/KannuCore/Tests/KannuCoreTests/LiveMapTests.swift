import Foundation
import Testing
@testable import KannuCore

/// Alice's open map, while Bob shares from his own device.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct LiveMapTests {
    private let test: SharingPhone
    private let bob: MapDevice
    private let map: LiveMapModel
    private var world: MapWorld { test.world }

    init() async throws {
        let test = try await SharingPhone()
        let world = test.world
        self.test = test
        bob = try await MapDevice(world, "bob")
        map = LiveMapModel(
            account: .test("alice"), groupID: "group", service: test.alice.service, sharing: test.model,
            now: { world.date }, tick: .milliseconds(10), retryInterval: .milliseconds(5))
    }

    /// Runs with the map open, and closes it at the end.
    private func open(_ body: () async throws -> Void) async throws {
        let watching = Task { await map.observe() }
        #expect(await eventually { map.isLoaded })
        try await body()
        watching.cancel()
        await watching.value
    }

    private var latitude: Double? { map.people.first { $0.id == "bob" }?.position?.latitude }

    @Test func thePositionsComeOnlyWhileTheMapIsOpen() async throws {
        try await bob.shares.start(in: "group", position: bob.here(1))
        #expect(await world.relay.watched.isEmpty)
        try await open {
            #expect(await eventually { latitude == 1 })
            #expect(map.people.map(\.id) == ["bob", "alice", "carol"])
            #expect(!map.isSharing)
            #expect(await !world.relay.watched.isEmpty)
        }
        #expect(await world.relay.watched.isEmpty)
    }

    @Test func thePersonsOwnShareIsFirst() async throws {
        try await bob.shares.start(in: "group")
        #expect(await test.share())
        try await open {
            #expect(await eventually { map.isSharing })
            #expect(map.people.map(\.id) == ["alice", "bob", "carol"])
        }
    }

    @Test func stoppingFromTheMapSaysWhatFailed() async throws {
        #expect(await test.share())
        try await open {
            #expect(await eventually { map.isSharing })
            await map.stop()
            #expect(!map.isSharing)
            #expect(map.error == nil)

            await test.alice.service.set(rosterFailure: .other("locked"), ofGroup: "group")
            await map.stop()
            #expect(map.error != nil)
        }
    }

    @Test func aReadThatFailsIsToldOnceAndTriedAgain() async throws {
        await test.alice.service.set(rosterFailure: .other("locked"), ofGroup: "group")
        let watching = Task { await map.observe() }
        #expect(await eventually { map.error != nil })
        map.error = nil
        await settle()
        #expect(map.error == nil)
        await test.alice.service.set(rosterFailure: nil, ofGroup: "group")
        #expect(await eventually { map.isLoaded })
        watching.cancel()
        await watching.value
    }

    @Test func theMapShowsEveryoneUntilThePersonMovesIt() async throws {
        try await bob.shares.start(in: "group", position: bob.here(1))
        try await open {
            #expect(await eventually { map.aim == .everyone(MapFrame([bob.here(1)])) })
            world.pass(60)
            let second = bob.here(2)
            _ = await bob.shares.send(second)
            #expect(await eventually { map.aim == .everyone(MapFrame([second])) })

            map.wasMoved()
            world.pass(60)
            _ = await bob.shares.send(bob.here(3))
            #expect(await eventually { latitude == 3 })
            await settle()
            #expect(map.aim == .free)

            map.showEveryone()
            #expect(map.aim == .everyone(MapFrame([bob.here(3)])))
        }
    }

    @Test func theMapGoesToThePersonPicked() async throws {
        try await bob.shares.start(in: "group", position: bob.here(1))
        try await open {
            #expect(await eventually { latitude == 1 })
            let first = bob.here(1)
            map.pick("bob")
            #expect(map.picked == "bob")
            #expect(map.aim == .one(first))
            map.pick(nil)
            #expect(map.picked == nil)
            #expect(map.aim == .one(first))

            map.pick("bob")
            _ = try await bob.shares.stop(in: "group")
            #expect(await eventually { map.picked == nil })
        }
    }

    @Test func distancesAndTheOwnPositionNeedThisPhonesOwn() async throws {
        try await bob.shares.start(in: "group", position: bob.here(2))
        try await open {
            #expect(await eventually { latitude == 2 })
            let person = try #require(map.people.first)
            #expect(map.distance(to: person) == nil)
            let before = map.aim
            map.showMyself()
            #expect(map.aim == before)

            let here = test.go(to: 1)
            test.phone.happen(.moved(here))
            #expect(await eventually { test.sender.here == here })
            #expect(abs((map.distance(to: person) ?? 0) - 111_195) < 1)
            map.showMyself()
            #expect(map.aim == .one(here))
        }
    }

    @Test func agesGrowWithoutAnEvent() async throws {
        try await bob.shares.start(in: "group", position: bob.here(1))
        try await open {
            #expect(await eventually { latitude == 1 })
            world.pass(90)
            #expect(await eventually { map.people.first?.age == 90 })
            world.pass(day)
            #expect(await eventually { map.people.first?.isSilent == true })
        }
    }

    @Test func theMapHasThePhoneMeasureOnlyWhileItIsOpen() async throws {
        await test.model.cameToFront()
        #expect(!test.phone.isFollowing)
        try await open { #expect(test.phone.isFollowing) }
        #expect(!test.phone.isFollowing)
    }
}
