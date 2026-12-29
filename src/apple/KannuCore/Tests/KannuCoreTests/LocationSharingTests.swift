import Foundation
import Testing
@testable import KannuCore

/// What a person does with their shares, and what they are told of them.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1))) struct LocationSharingTests {
    private let test: SharingPhone
    private var world: MapWorld { test.world }
    private var phone: FakePhoneLocation { test.phone }
    private var model: LocationSharingModel { test.model }
    private var service: FakeChatService { test.alice.service }

    init() async throws { test = try await SharingPhone() }

    /// Moves the clock on a second at a time, each once a start has tried and pauses again.
    private func pass(_ seconds: Int) async {
        await pause()
        for _ in 0..<seconds {
            world.pass(1)
            await pause()
        }
    }

    /// Waits until the start that runs has tried and pauses, or a moment when none runs.
    private func pause() async {
        guard model.starting != nil else { return await settle() }
        #expect(await eventually { model.starting == nil || world.isAwaited(LocationSharingModel.retryPause) })
    }

    private func failure() async -> LocationSharingModel.FailedStart.Reason? {
        _ = await eventually { model.failedStart != nil }
        #expect(model.starting == nil)
        return model.failedStart?.reason
    }

    // MARK: Lengths

    @Test func aDayEndsAtTheNextMidnightOfThePhone() throws {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = try #require(TimeZone(identifier: "Europe/Helsinki"))
        func date(_ month: Int, _ day: Int, _ hour: Int, _ minute: Int = 0) throws -> Date {
            try #require(
                calendar.date(from: DateComponents(year: 2026, month: month, day: day, hour: hour, minute: minute)))
        }
        func end(_ length: ShareLength, _ date: Date) -> Date? {
            length.end(from: date, in: calendar).map { Date(timeIntervalSince1970: Double($0)) }
        }
        #expect(end(.day, try date(12, 28, 20, 15)) == (try date(12, 29, 0)))
        #expect(end(.day, try date(12, 28, 0)) == (try date(12, 29, 0)))
        // Of 23 and of 25 hours.
        #expect(end(.day, try date(3, 29, 1)) == (try date(3, 30, 0)))
        #expect(end(.day, try date(10, 25, 1)) == (try date(10, 26, 0)))
        #expect(end(.hour, try date(12, 28, 23, 30)) == (try date(12, 29, 0, 30)))
        #expect(end(.untilStopped, try date(12, 28, 20)) == nil)
    }

    // MARK: Starting

    @Test func aShareRunsForTheChosenTimeAndIsCounted() async {
        await model.follow("group")
        #expect(model.counts.isEmpty)
        #expect(await test.share(for: .hour))
        #expect(model.own.map(\.until) == [MapWorld.start + 3600])
        #expect(await eventually { model.counts == ["group": 1] })
        #expect(await test.hasSent(1))
        world.pass(3600)
        #expect(await eventually { model.own.isEmpty && model.counts.isEmpty })
    }

    @Test func theShareIsAnnouncedWhileThePositionIsStillMeasured() async {
        let step = HeldStep()
        phone.measuring = step
        #expect(await test.share())
        #expect(await test.alice.sent.map(\.type) == [.on])
        #expect(await test.sent == 0)
        await step.open()
        #expect(await test.hasSent(1))
    }

    @Test func aPositionInHandGoesWithTheStart() async {
        phone.happen(.movedFar(test.go(to: 7)))
        #expect(await eventually { test.sender.here != nil })
        phone.measuring = HeldStep()
        #expect(await test.share())
        #expect(await test.hasSent(1))
        #expect(phone.limits.isEmpty)
        await phone.measuring?.open()
    }

    @Test func anOlderPositionIsMeasuredAnew() async {
        phone.happen(.movedFar(test.go(to: 7)))
        #expect(await eventually { test.sender.here != nil })
        world.pass(61)
        test.go(to: 8)
        #expect(await test.share())
        #expect(await test.hasSent(1))
        #expect(await test.latitudes == [8])
    }

    @Test func kannusPageComesBeforeTheSystemsQuestion() async {
        phone.access.permission = .notAsked
        model.share(with: "group", for: .hour)
        #expect(model.explaining == .init(groupID: "group", length: .hour))
        await settle()
        #expect(phone.questions == 0)
        #expect(model.starting == nil)
        #expect(!test.isShared)

        await model.goOn()
        #expect(model.explaining == nil)
        #expect(phone.questions == 1)
        #expect(await eventually { test.isShared })
        #expect(await test.share(with: "other"))
        #expect(phone.questions == 1)
    }

    @Test func nothingStartsWithoutThePermission() async {
        phone.access.permission = .notAsked
        phone.answer = .denied
        model.share(with: "group", for: .hour)
        await model.goOn()
        #expect(await failure() == .notAllowed)
        model.share(with: "group", for: .hour)
        #expect(model.explaining == nil)
        #expect(await failure() == .notAllowed)
        #expect(await test.alice.sent.isEmpty)
        #expect(await service.catchUps.isEmpty)
    }

    @Test func aStartTriesAgainUntilARelayAnswers() async {
        await service.set(isSilent: true, "group")
        model.share(with: "group", for: .untilStopped)
        await pass(38)
        #expect(model.starting == "group")
        #expect(await service.catchUps.count == 39)
        #expect(!test.isShared)
        await service.set(isSilent: false, "group")
        await pass(1)
        #expect(await eventually { model.starting == nil && test.isShared })
        #expect(model.failedStart == nil)
    }

    @Test func aStartGivesUpByItselfAfterAMinute() async {
        await service.set(isSilent: true, "group")
        model.share(with: "group", for: .untilStopped)
        await pass(59)
        #expect(model.starting == "group")
        #expect(model.failedStart == nil)
        await pass(2)
        #expect(await failure() == .noRelayAnswered)
        #expect(await service.catchUps.count == 61)
        #expect(await test.alice.sent.isEmpty)
        model.forgetFailedStart()
        #expect(model.failedStart == nil)
    }

    @Test func thePersonGivesAStartUp() async {
        await service.set(isSilent: true, "group")
        model.share(with: "group", for: .untilStopped)
        await pass(3)
        await model.giveUp()
        #expect(model.starting == nil)
        await service.set(isSilent: false, "group")
        await pass(3)
        #expect(!test.isShared)
        #expect(model.failedStart == nil)
        #expect(await test.alice.sent.isEmpty)
        #expect(await test.share())
    }

    @Test func aStartGivenUpWhileItsAnswerComesSharesNothing() async {
        let step = HeldStep()
        await service.onCatchUp { await step.pass() }
        model.share(with: "group", for: .untilStopped)
        #expect(await eventually { await step.isReached })
        await model.giveUp()
        await step.open()
        await settle()
        #expect(await test.alice.shares.own().isEmpty)
        #expect(await test.alice.sent.isEmpty)
    }

    @Test func givingAStartUpLeavesTheShareOfAnotherPhone() async throws {
        let tablet = try await MapDevice(world, "alice")
        try await tablet.shares.start(in: "group")
        await model.follow("group")
        #expect(await eventually { model.counts == ["group": 1] })
        await service.set(isSilent: true, "group")
        model.share(with: "group", for: .untilStopped)
        await settle()
        await model.giveUp()
        await settle()
        #expect(await tablet.shares.own().map(\.groupID) == ["group"])
    }

    @Test func aStartTheGroupWasNotToldOfIsNotTriedAgain() async {
        await service.set(sendEventFailure: .other("offline"))
        model.share(with: "group", for: .untilStopped)
        #expect(await failure() == .notSent)
        await pass(3)
        #expect(await service.catchUps.count == 1)
    }

    // MARK: Stopping

    @Test func aStopThatReachedEveryoneSaysNothing() async throws {
        #expect(await test.share())
        try await model.stop(in: "group")
        #expect(model.own.isEmpty)
        #expect(model.unfinished == nil)
        #expect(await test.alice.sent.map(\.type) == [.on, .off])
    }

    @Test func aStopThatIsStillToBeToldSaysSoUntilItIs() async throws {
        #expect(await test.share())
        #expect(await test.hasSent(1))
        await world.set(relaysRefuse: true)
        try await model.stop(in: "group")
        #expect(model.own.isEmpty)
        #expect(model.unfinished == .waiting)
        await settle()
        #expect(model.unfinished == .waiting)
        await world.set(relaysRefuse: false)
        await test.alice.shares.resume()
        #expect(await eventually { model.unfinished == nil })
    }

    @Test func aStopThatCouldNotBeWrittenDownSaysSo() async throws {
        #expect(await test.share())
        #expect(await test.hasSent(1))
        test.alice.store.set(failure: .other("full"))
        try await model.stop(in: "group")
        #expect(model.unfinished == .notKept)
        await settle()
        #expect(model.unfinished == .notKept)
        model.forgetUnfinished()
        #expect(model.unfinished == nil)
    }

    @Test func theBarGoesBeforeASilentRelayAnswers() async throws {
        #expect(await test.share())
        #expect(await test.hasSent(1))
        let step = HeldStep()
        await world.relay.onSend { _ in await step.pass() }
        let stopping = Task { try await model.stop(in: "group") }
        #expect(await eventually { model.own.isEmpty })
        await step.open()
        try await stopping.value
    }

    @Test func stopAllEndsEveryShareSideBySide() async {
        #expect(await test.share())
        #expect(await test.share(with: "other"))
        #expect(model.own.map(\.groupID) == ["group", "other"])
        world.pass(60)
        await model.backgroundRefresh()
        let step = HeldStep()
        let waiting = Locked(0)
        await world.relay.onSend { _ in
            waiting.change { $0 += 1 }
            await step.pass()
        }
        let stopping = Task { await model.stopAll() }
        #expect(await eventually { waiting.value == 2 })
        await step.open()
        await stopping.value
        #expect(model.own.isEmpty)
        // A later share can still start, unlike after a sign-out.
        #expect(await test.share())
    }

    @Test func aPermissionTakenAwayIsAStopAndALesserOneIsNot() async {
        #expect(await test.share())
        phone.set(permission: .whileUsing)
        await settle()
        #expect(test.isShared)
        #expect(await test.share(with: "other"))
        phone.set(permission: .denied)
        #expect(await eventually { model.own.isEmpty })
        #expect(await eventually { await test.alice.sent.map(\.type) == [.on, .on, .off, .off] })
    }

    @Test func aPermissionNotToldYetEndsNothing() async {
        #expect(await test.share())
        phone.access.permission = .notAsked
        await test.sender.update()
        #expect(test.isShared)
        phone.happen(.accessChanged)
        #expect(await eventually { model.own.isEmpty })
    }

    // MARK: What the person is told

    @Test func theNoticesSayWhatThePhoneDoesNotAllow() async {
        #expect(model.notices(in: "group").isEmpty)
        #expect(await test.share())
        func notices(_ access: LocationAccess) async -> [ShareNotice] {
            phone.access = access
            phone.happen(.accessChanged)
            _ = await eventually { test.sender.access == access }
            return model.notices(in: "group")
        }
        #expect(await notices(.init(permission: .always)) == [])
        #expect(await notices(.init(permission: .whileUsing)) == [.onlyWhileOpen(.whileUsing)])
        #expect(await notices(.init(permission: .always, refresh: .denied)) == [.onlyWhileOpen(.refreshDenied)])
        #expect(
            await notices(.init(permission: .always, isRough: true, refresh: .restricted))
                == [.onlyWhileOpen(.refreshRestricted), .rough])
        #expect(
            await notices(.init(permission: .whileUsing, refresh: .denied)) == [.onlyWhileOpen(.whileUsing)])
    }

    @Test func anOldPositionIsNamedAfterHalfAnHourWithoutARelay() async {
        #expect(await test.share())
        #expect(await test.hasSent(1))
        await world.set(relaysRefuse: true)
        world.pass(30 * 60 - 1)
        phone.happen(.leftCircle)
        #expect(await eventually { !test.sender.unsent.isEmpty })
        #expect(model.notices(in: "group").isEmpty)
        world.pass(1)
        #expect(
            model.notices(in: "group") == [.oldPosition(since: MapWorld.start, isDateRefused: false)])
        await world.set(relaysRefuse: false)
        world.pass(60)
        #expect(await eventually { model.notices(in: "group").isEmpty })
    }

    @Test func silentRelaysAreNamedAtOnceAndTheOldPositionAfterHalfAnHour() async {
        #expect(await test.share())
        #expect(await test.hasSent(1))
        await service.set(isSilent: true, "group")
        world.pass(60)
        phone.happen(.leftCircle)
        #expect(await eventually { model.notices(in: "group") == [.noRelayAnswers] })
        world.pass(29 * 60)
        #expect(
            await eventually {
                model.notices(in: "group")
                    == [.noRelayAnswers, .oldPosition(since: MapWorld.start, isDateRefused: false)]
            })
    }

    @Test func aRefusedDateIsNamed() async {
        await world.relay.onSend { _ in throw PositionDateRefused() }
        await world.secondRelay.onSend { _ in throw PositionDateRefused() }
        #expect(await test.share())
        #expect(await eventually { test.sender.unsent["group"]?.isDateRefused == true })
        #expect(model.notices(in: "group").isEmpty)
        world.pass(30 * 60)
        #expect(model.notices(in: "group") == [.oldPosition(since: nil, isDateRefused: true)])
    }
}
