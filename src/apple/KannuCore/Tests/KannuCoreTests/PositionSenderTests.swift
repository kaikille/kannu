import Foundation
import Testing
@testable import KannuCore

/// When Alice's phone sends, and what it asks of the system meanwhile.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct PositionSenderTests {
    private let test: SharingPhone
    private var world: MapWorld { test.world }
    private var phone: FakePhoneLocation { test.phone }
    private var model: LocationSharingModel { test.model }
    /// A degree of latitude has some 111 km.
    private let metre = 1 / 111_195.0

    init() async throws { test = try await SharingPhone() }

    private func share(for length: ShareLength = .untilStopped) async {
        #expect(await test.share(for: length))
        #expect(await test.hasSent(1))
    }

    private func at(_ latitude: Double, accuracy: Int = 5) -> Position {
        Position(latitude: latitude, longitude: 2.5, accuracy: accuracy, measuredAt: world.seconds)
    }

    // MARK: When it sends

    @Test func comingToTheFrontSendsAndBeingCoveredForAMomentDoesNot() async {
        await share()
        world.pass(60)
        test.go(to: 2)
        await model.cameToFront()
        #expect(await test.latitudes == [1, 2])

        world.pass(60)
        test.go(to: 3)
        await model.cameToFront()
        #expect(await test.latitudes == [1, 2])
        await model.wentToBack()
        await model.cameToFront()
        #expect(await test.latitudes == [1, 2, 3])
    }

    @Test func onTheScreenItSendsAt150MetresFromTheLastPositionSent() async {
        await share()
        await model.cameToFront()
        world.pass(60)
        #expect(await test.hasSent(2))
        world.pass(60)
        phone.happen(.moved(at(1 + 100 * metre)))
        phone.happen(.moved(at(1 + 149 * metre)))
        await settle()
        #expect(await test.sent == 2)
        phone.happen(.moved(at(1 + 151 * metre)))
        #expect(await test.hasSent(3))
        #expect(abs((await test.latitudes.last ?? 0) - (1 + 151 * metre)) < metre)
    }

    @Test func aPositionThatTheMinuteHeldBackGoesAsTheNewestOne() async {
        await share()
        world.pass(20)
        phone.happen(.moved(at(2)))
        await settle()
        phone.happen(.moved(at(3)))
        await settle()
        #expect(await test.latitudes == [1])
        world.pass(39)
        await settle()
        #expect(await test.latitudes == [1])
        world.pass(1)
        #expect(await test.hasSent(2))
        #expect(await test.latitudes == [1, 3])
    }

    @Test func aPositionThatNoRelayTookGoesAgainAfterAMinute() async {
        await share()
        world.pass(60)
        await world.set(relaysRefuse: true)
        test.go(to: 2)
        phone.happen(.leftCircle)
        #expect(await eventually { !test.sender.unsent.isEmpty })
        await world.set(relaysRefuse: false)
        world.pass(59)
        await settle()
        #expect(await test.latitudes == [1])
        world.pass(1)
        #expect(await test.hasSent(2))
        #expect(test.sender.unsent.isEmpty)
    }

    @Test func aGroupWhoseRelaysAreSilentGetsThePositionOnceTheyAnswer() async {
        await share()
        world.pass(60)
        await test.alice.service.set(isSilent: true, "group")
        test.go(to: 2)
        phone.happen(.leftCircle)
        #expect(await eventually { model.notices(in: "group") == [.noRelayAnswers] })
        await test.alice.service.set(isSilent: false, "group")
        world.pass(60)
        #expect(await test.hasSent(2))
        #expect(await eventually { model.notices(in: "group").isEmpty })
    }

    @Test func aWakeSendsWhatItMeasures() async {
        await share()
        world.pass(60)
        test.go(to: 2)
        phone.happen(.leftCircle)
        #expect(await test.hasSent(2))
        world.pass(60)
        test.go(to: 3)
        phone.happen(.movedFar(at(2.9, accuracy: 900)))
        #expect(await test.hasSent(3))
        world.pass(60)
        phone.place = nil
        phone.happen(.movedFar(at(4, accuracy: 900)))
        #expect(await test.hasSent(4))
        #expect(await test.latitudes == [1, 2, 3, 4])
        #expect(phone.wasAlwaysAwake)
    }

    @Test func aWakeThatStartedTheAppIsNotLost() async {
        await share()
        for event in [PhoneEvent.leftCircle, .movedFar(at(2, accuracy: 900))] {
            world.pass(60)
            let count = await test.sent
            let phone = FakePhoneLocation()
            phone.place = at(3)
            phone.happen(event)
            let model = LocationSharingModel(shares: test.alice.shares, phone: phone, now: { [world] in world.date })
            #expect(await test.hasSent(count + 1))
            #expect(await test.latitudes.last == 3)
            #expect(phone.isWatching && phone.circle?.latitude == 3)
            #expect(model.own.count == 1)
        }
    }

    @Test func aCircleLeftFromAnEarlierRunGoesOnlyWhenNothingRuns() async {
        #expect(await eventually { phone.circlesSet == [nil] })
        await share()
        let next = FakePhoneLocation()
        let model = LocationSharingModel(shares: test.alice.shares, phone: next, now: { [world] in world.date })
        #expect(await eventually { model.own.count == 1 && next.isWatching })
        #expect(next.circlesSet.isEmpty)
    }

    @Test func aWakeMeasuresForAShorterTimeThanTheScreen() async {
        await share()
        #expect(phone.limits == [.seconds(15)])
        world.pass(60)
        await model.cameToFront()
        #expect(phone.limits == [.seconds(15), .seconds(45)])
    }

    @Test func aRefreshSendsAndNobodyMeasuresWithoutAShare() async {
        await model.backgroundRefresh()
        await model.cameToFront()
        #expect(phone.limits.isEmpty)
        #expect(await test.share())
        #expect(await test.hasSent(1))
        world.pass(60)
        test.go(to: 2)
        await model.backgroundRefresh()
        #expect(await test.latitudes == [1, 2])
    }

    @Test func aPositionThatIsNotSoundIsNeverTheNewest() async {
        await share()
        phone.happen(.moved(Position(latitude: 2, longitude: 2.5, accuracy: -1, measuredAt: world.seconds)))
        phone.happen(.moved(Position(latitude: 3, longitude: 2.5, accuracy: 5, measuredAt: world.seconds - 1)))
        await settle()
        #expect(test.sender.here?.latitude == 1)
    }

    // MARK: What it asks of the system

    @Test func theCircleLiesAroundTheNewestPositionSentOrNot() async {
        await share()
        #expect(phone.circle?.latitude == 1)
        #expect(phone.isWatching)
        phone.happen(.moved(at(2)))
        #expect(await eventually { phone.circle?.latitude == 2 })
        #expect(await test.latitudes == [1])

        try? await model.stop(in: "group")
        #expect(phone.circle == nil)
        #expect(!phone.isWatching)
    }

    @Test func noCircleWithARoughPositionAndNoWakeWithoutAlways() async {
        await share()
        phone.access.isRough = true
        phone.happen(.accessChanged)
        #expect(await eventually { phone.circle == nil })
        #expect(phone.isWatching)
        phone.access.isRough = false
        phone.set(permission: .whileUsing)
        #expect(await eventually { !phone.isWatching })
        #expect(phone.circle == nil)
        #expect(test.isShared)
    }

    @Test func ordinaryUpdatesRunOnlyOnTheScreen() async {
        await share()
        #expect(!phone.isFollowing)
        await model.cameToFront()
        #expect(phone.isFollowing)
        await model.wentToBack()
        #expect(!phone.isFollowing)
        await model.cameToFront()
        try? await model.stop(in: "group")
        #expect(!phone.isFollowing)
        await test.sender.showsMap(true)
        #expect(phone.isFollowing)
        phone.set(permission: .denied)
        #expect(await eventually { !phone.isFollowing })
    }

    @Test func theRefreshComesFourHoursAfterTheLastSendOrAtTheShareSEnd() async {
        #expect(phone.refresh == nil)
        await share()
        let sentAt = world.seconds
        #expect(await eventually { phone.refresh == Date(timeIntervalSince1970: Double(sentAt + 4 * 3600)) })
        #expect(await test.share(for: .hour, with: "other"))
        #expect(await eventually { phone.refresh == Date(timeIntervalSince1970: Double(sentAt + 3600)) })
        await model.stopAll()
        #expect(phone.refresh == nil)
    }

    @Test func aWakeStaysUntilTheGroupKnowsOfTheEnd() async throws {
        await share()
        await world.set(relaysRefuse: true)
        try await model.stop(in: "group")
        #expect(phone.refresh == Date(timeIntervalSince1970: Double(world.seconds + 15 * 60)))
        await world.set(relaysRefuse: false)
        await test.alice.shares.resume()
        #expect(await eventually { phone.refresh == nil })
    }

    @Test func aShareWhoseTimeCameIsTakenBackAtTheRefresh() async {
        await share(for: .hour)
        world.pass(3600)
        #expect(await eventually { model.own.isEmpty })
        #expect(phone.refresh != nil)
        await test.alice.shares.resume()
        await model.backgroundRefresh()
        #expect(phone.refresh == nil)
        #expect(test.alice.kept.isEmpty)
    }

    @Test func aBackgroundRefreshSends() async {
        await share()
        world.pass(4 * 3600)
        test.go(to: 2)
        await model.backgroundRefresh()
        #expect(await test.latitudes == [1, 2])
    }
}
