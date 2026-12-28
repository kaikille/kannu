import Foundation
import Testing
@testable import KannuCore

/// Alice's computer, which has no location, while her phone shares.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct ComputerMapTests {
    private let world = MapWorld()
    private let phone: MapDevice
    private let computer: MapDevice
    private let model: LocationSharingModel
    private let map: LiveMapModel

    init() async throws {
        let world = world
        phone = try await MapDevice(world, "alice")
        computer = try await MapDevice(world, "alice")
        model = LocationSharingModel(
            shares: computer.shares, phone: nil, now: { world.date }, tick: .milliseconds(10),
            wait: { await world.wait($0) })
        map = LiveMapModel(
            account: .test("alice"), groupID: "group", service: computer.service, sharing: model,
            now: { world.date }, tick: .milliseconds(10), retryInterval: .milliseconds(5))
    }

    private var offline: KannuError { .other("offline") }
    private var hasTold: Bool { get async { await computer.sent.map(\.type) == [.off] } }

    /// Has the computer count, and stop the phone's share while the group hears nothing of it.
    private func stopUnheard() async throws {
        await model.follow("group")
        try await phone.shares.start(in: "group")
        #expect(await eventually { model.counts == ["group": 1] })
        await computer.service.set(sendEventFailure: offline)
        try await model.stop(in: "group")
        #expect(model.unfinished == .waiting)
    }

    @Test func aComputerCountsAndShowsThoseWhoShareAndSharesNothing() async throws {
        let bob = try await MapDevice(world, "bob")
        try await bob.shares.start(in: "group", position: bob.here(1))
        await model.follow("group")
        #expect(await eventually { model.counts == ["group": 1] })
        #expect(await world.relay.watched.isEmpty)

        let watching = Task { await map.observe() }
        #expect(await eventually { map.people.first?.position?.latitude == 1 })
        #expect(map.people.map(\.id) == ["bob", "alice", "carol"])
        #expect(!map.isSharing)
        #expect(map.people.first.map { map.distance(to: $0) == nil } == true)
        watching.cancel()
        await watching.value

        model.share(with: "group", for: .untilStopped)
        #expect(model.failedStart?.reason == .notAllowed)
        #expect(model.explaining == nil)
        #expect(await computer.sent.isEmpty)
    }

    @Test func theMapOnAComputerStopsTheShareOfThePhone() async throws {
        try await phone.shares.start(in: "group", position: phone.here(1))
        let watching = Task { await map.observe() }
        #expect(await eventually { map.isSharing })
        #expect(model.own.isEmpty)
        await map.stop()
        #expect(!map.isSharing)
        #expect(map.error == nil)
        #expect(model.unfinished == nil)
        #expect(await hasTold)
        #expect(await eventually { phone.kept.isEmpty })
        watching.cancel()
        await watching.value
    }

    @Test func aComputerTriesEachMinuteToTellOfAStop() async throws {
        try await stopUnheard()
        await settle()
        world.pass(60)
        await settle()
        #expect(model.unfinished == .waiting)

        await computer.service.set(sendEventFailure: nil)
        world.pass(59)
        await settle()
        #expect(await !hasTold)
        world.pass(1)
        #expect(await eventually { model.unfinished == nil })
        #expect(await hasTold)
        #expect(await eventually { phone.kept.isEmpty })
    }

    @Test func aPhoneLeavesTheNextTryToItsSystem() async throws {
        let world = world
        let model = LocationSharingModel(
            shares: phone.shares, phone: FakePhoneLocation(), now: { world.date }, tick: .milliseconds(10),
            wait: { await world.wait($0) })
        try await phone.shares.start(in: "group")
        await phone.service.set(sendEventFailure: offline)
        try await model.stop(in: "group")
        await phone.service.set(sendEventFailure: nil)
        world.pass(60)
        await settle()
        #expect(model.unfinished == .waiting)
    }
}
