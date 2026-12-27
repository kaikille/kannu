import Foundation
import Synchronization
import Testing

@testable import KannuCore

/// The voice room's rules, against a fake engine and a fake group. Alice ranks below Bob and
/// Bob below Carol, as their account names do.
@MainActor
@Suite struct VoiceRoomTests {
    static let group = "group"
    static let bob = CallPeer(accountID: "bob", sessionID: "00000000000000b0")
    static let carol = CallPeer(accountID: "carol", sessionID: "00000000000000c0")

    @Test func aDeviceInTheRoomOffersToTheOneThatJoins() async throws {
        let room = try await Room(joined: true)
        #expect(await room.service.sentEvents.map(\.kind) == [CallSignal.joinKind])
        #expect(await room.engine.startCount == 1)

        await room.receive(.join, from: Self.bob)
        let offer = try #require(await room.sent(CallSignal.offerKind))
        guard case .offer(let to, let link, let sdp) = offer.signal else { throw Unexpected() }
        #expect(to == Self.bob)
        #expect(offer.session == room.me.sessionID)
        let engineLink = try #require(await room.engine.offered.first)
        #expect(sdp == "offer:\(engineLink)")
        #expect(room.model.participants.map(\.link) == [.connecting])
        #expect(room.model.participants.first?.name == "Bob")

        await room.receive(.answer(to: room.me, link: link, sdp: "bob's answer"), from: Self.bob)
        #expect(await eventually { await room.engine.accepted.count == 1 })
        #expect(await room.engine.accepted.first?.answer == "bob's answer")
        #expect(await room.engine.accepted.first?.link == engineLink)

        await room.engine.emit(.connected, on: engineLink)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
    }

    /// A volume goes by account: it holds for each device of it, and for one that comes later.
    @Test func aPersonsVolumeReachesEveryLinkToThem() async throws {
        let room = try await Room(joined: true)
        room.model.choices.setVolume(60, of: "bob")
        await room.receive(.join, from: Self.bob)
        let link = try #require(await room.engineLink(to: Self.bob))
        #expect(await eventually { await room.engine.volumes[link] == 60 })
        #expect(room.model.participants.map(\.volume) == [60])

        room.model.setVolume(300, of: Self.bob)
        #expect(await eventually { await room.engine.volumes[link] == 200 })
        #expect(room.model.participants.map(\.volume) == [200])

        let phone = CallPeer(accountID: "bob", sessionID: "00000000000000b9")
        await room.receive(.join, from: phone)
        let other = try #require(await room.engineLink(to: phone))
        #expect(await eventually { await room.engine.volumes[other] == 200 })
        let carol = CallPeer(accountID: "carol", sessionID: "00000000000000c9")
        await room.receive(.join, from: carol)
        let third = try #require(await room.engineLink(to: carol))
        #expect(await eventually { await room.engine.volumes[third] == 100 })
    }

    @Test func theDeviceThatJoinsAnswersAnOffer() async throws {
        let room = try await Room(joined: true)
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "bob's offer"), from: Self.bob)
        let answer = try #require(await room.sent(CallSignal.answerKind))
        let engineLink = try #require(await room.engine.answered.first?.link)
        #expect(answer.signal == .answer(to: Self.bob, link: "00000000000000f1", sdp: "answer:\(engineLink)"))
        #expect(await room.engine.answered.first?.offer == "bob's offer")
        #expect(await room.engine.offered.isEmpty)

        // A relay may deliver the same event twice.
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "bob's offer"), from: Self.bob)
        await room.settle()
        #expect(await room.engine.answered.count == 1)
    }

    @Test func anOlderOfferThatComesAfterTheAnswerReplacesNoLinkThatLives() async throws {
        // Bob gave his offer up and answered Alice's, and the relay hands her the answer first.
        let alice = try await Room(joined: true)
        await alice.receive(.join, from: Self.bob)
        guard case .offer(_, let id, _) = try #require(await alice.sent(CallSignal.offerKind)).signal
        else { throw Unexpected() }
        let link = try #require(await alice.engineLink(to: Self.bob))
        await alice.receive(.answer(to: alice.me, link: id, sdp: "bob's answer"), from: Self.bob)
        await alice.receive(.offer(to: alice.me, link: "00000000000000f1", sdp: "given up"), from: Self.bob)
        await alice.settle()
        await alice.engine.emit(.connected, on: link)
        #expect(await eventually { alice.model.participants.map(\.link) == [.connected] })
        await alice.receive(.offer(to: alice.me, link: "00000000000000f2", sdp: "given up"), from: Self.bob)
        await alice.settle()
        #expect(await alice.engine.answered.isEmpty)
        #expect(await alice.engine.closed.isEmpty)

        // Once her link lost its packets, his offer is for a new one.
        await alice.engine.emit(.connecting, on: link)
        #expect(await eventually { alice.model.participants.map(\.link) == [.connecting] })
        await alice.receive(.offer(to: alice.me, link: "00000000000000f3", sdp: "again"), from: Self.bob)
        #expect(await eventually { await alice.engine.answered.count == 1 })
        #expect(await eventually { await alice.engine.closed == [link] })
    }

    @Test func anOfferSentAfterTheAnswerReplacesALinkThatStillReadsAsConnected() async throws {
        // Alice's computer slept, and Bob lost his end of the link meanwhile.
        let alice = try await Room(joined: true)
        await alice.receive(.join, from: Self.bob)
        guard case .offer(_, let id, _) = try #require(await alice.sent(CallSignal.offerKind)).signal
        else { throw Unexpected() }
        let link = try #require(await alice.engineLink(to: Self.bob))
        await alice.receive(.answer(to: alice.me, link: id, sdp: "bob's answer"), from: Self.bob)
        await alice.engine.emit(.connected, on: link)
        #expect(await eventually { alice.model.participants.map(\.link) == [.connected] })
        await alice.settle()
        alice.clock.advance(by: 70)
        await alice.receive(.offer(to: alice.me, link: "00000000000000f1", sdp: "anew"), from: Self.bob)
        #expect(await eventually { await alice.engine.answered.map(\.offer) == ["anew"] })
        #expect(await eventually { await alice.engine.closed == [link] })
    }

    @Test func whenBothOfferTheLowerDevicesOfferStands() async throws {
        // Alice ranks below Bob: her offer stands and his is dropped.
        let alice = try await Room(joined: true)
        await alice.receive(.join, from: Self.bob)
        let offer = try #require(await alice.sent(CallSignal.offerKind))
        await alice.receive(.offer(to: alice.me, link: "00000000000000f1", sdp: "bob's offer"), from: Self.bob)
        await alice.settle()
        #expect(await alice.engine.answered.isEmpty)
        #expect(await alice.engine.closed.isEmpty)
        guard case .offer(_, let link, _) = offer.signal else { throw Unexpected() }
        await alice.receive(.answer(to: alice.me, link: link, sdp: "bob's answer"), from: Self.bob)
        #expect(await eventually { await alice.engine.accepted.count == 1 })

        // Carol ranks above Bob: she drops her own offer and answers his.
        let carol = try await Room(account: "carol", joined: true)
        await carol.receive(.join, from: Self.bob)
        _ = try #require(await carol.sent(CallSignal.offerKind))
        let dropped = try #require(await carol.engine.offered.first)
        await carol.receive(.offer(to: carol.me, link: "00000000000000f2", sdp: "bob's offer"), from: Self.bob)
        let answer = try #require(await carol.sent(CallSignal.answerKind))
        guard case .answer(let to, let answered, _) = answer.signal else { throw Unexpected() }
        #expect(to == Self.bob)
        #expect(answered == "00000000000000f2")
        #expect(await carol.engine.closed == [dropped])
        #expect(carol.model.participants.count == 1)

        // Bob's answer to the offer Carol dropped changes nothing.
        guard case .offer(_, let stale, _) = try #require(await carol.sent(CallSignal.offerKind)).signal
        else { throw Unexpected() }
        await carol.receive(.answer(to: carol.me, link: stale, sdp: "late"), from: Self.bob)
        await carol.settle()
        #expect(await carol.engine.accepted.isEmpty)
    }

    @Test func staleEventsStartNothing() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob, sentAt: room.now.addingTimeInterval(-2 * 3600))
        await room.receive(.join, from: Self.carol, sentAt: room.now.addingTimeInterval(2 * 3600))
        await room.receive(
            .offer(to: room.me, link: "00000000000000f1", sdp: "old"), from: Self.bob,
            sentAt: room.now.addingTimeInterval(-61))
        await room.settle()
        #expect(await room.engine.offered.isEmpty)
        #expect(await room.engine.answered.isEmpty)
        #expect(room.model.participants.isEmpty)

        // A device that was offline hears hours later that a room was joined.
        let outside = try await Room(joined: false)
        await outside.receive(.join, from: Self.bob, sentAt: outside.now.addingTimeInterval(-2 * 3600))
        await outside.settle()
        #expect(outside.model.seen.isEmpty)

        await room.receive(.join, from: Self.bob, sentAt: room.now.addingTimeInterval(-59))
        #expect(await eventually { await room.engine.offered.count == 1 })
    }

    /// MarmotKit gives an event's time as a UInt64 of seconds.
    @Test func anEventOfAnyTimeIsReadWithoutACrash() async throws {
        let room = try await Room(joined: true)
        for seconds in [Double(Int.min), Double(Int.max), Double(UInt64.max)] {
            await room.receive(.join, from: Self.bob, sentAt: Date(timeIntervalSince1970: seconds))
        }
        await room.settle()
        #expect(await room.engine.offered.isEmpty)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 1 })
    }

    @Test func aDeviceThatLeavesIsDroppedAndItsLateJoinIgnored() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 1 })
        let engineLink = try #require(await room.engine.offered.first)

        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { await room.engine.closed == [engineLink] })
        #expect(room.model.participants.isEmpty)

        // Relays keep no order: the join may arrive after the leave.
        await room.receive(.join, from: Self.bob)
        await room.settle()
        #expect(await room.engine.offered.count == 1)

        // The same account joining again does so as a new session.
        await room.receive(.join, from: CallPeer(accountID: "bob", sessionID: "00000000000000b1"))
        #expect(await eventually { await room.engine.offered.count == 2 })
    }

    @Test func eventsFromOutsideTheGroupAreIgnored() async throws {
        let room = try await Room(joined: true)
        let mallory = CallPeer(accountID: "mallory", sessionID: "00000000000000e0")
        await room.receive(.join, from: mallory)
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "mallory's offer"), from: mallory)
        await room.settle()
        #expect(await room.engine.offered.isEmpty)
        #expect(await room.engine.answered.isEmpty)
        #expect(room.model.participants.isEmpty)

        let outside = try await Room(joined: false)
        await outside.receive(.join, from: mallory)
        await outside.settle()
        #expect(outside.model.seen.isEmpty)
    }

    @Test func aMemberRemovedFromTheGroupLosesItsLink() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        await room.receive(.join, from: Self.carol)
        #expect(await eventually { await room.engine.offered.count == 2 })
        #expect(room.model.participants.map(\.id) == [Self.bob, Self.carol])

        await room.service.set(members: ["alice", "carol"], ofGroup: Self.group)
        await room.push(.stateChanged)
        #expect(await eventually { room.model.participants.map(\.id) == [Self.carol] })
        #expect(await eventually { await room.engine.closed.count == 1 })

        // Removed itself, the device ends its call and sends nothing more to the group.
        await room.service.set(members: ["carol"], ofGroup: Self.group)
        await room.push(.stateChanged)
        #expect(await eventually { room.model.joinedGroupID == nil })
        #expect(await eventually { await room.engine.stopCount == 1 })
        #expect(await room.service.sentEvents.contains { $0.kind == CallSignal.leaveKind } == false)
    }

    @Test func aMemberListThatCannotBeReadChangesNothing() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 1 })
        await room.service.set(failure: .other("offline"))
        await room.push(.stateChanged)
        await room.settle()
        #expect(room.model.joinedGroupID == Self.group)
        #expect(room.model.participants.map(\.id) == [Self.bob])
        #expect(await room.engine.closed.isEmpty)
        #expect(await room.engine.isOn)
    }

    @Test func aDeviceWhoseGroupIsOverEndsItsCall() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.participants.count == 1 })
        await room.push(.ended, group: "other")
        await room.settle()
        #expect(room.model.joinedGroupID == Self.group)

        // The members cannot be asked for any more.
        await room.service.set(failure: .other("no such group"))
        await room.push(.ended)
        #expect(await eventually { room.model.joinedGroupID == nil })
        #expect(await eventually { await room.engine.stopCount == 1 })
        #expect(room.model.participants.isEmpty)
        #expect(room.model.error == nil)
        #expect(await room.service.sentEvents.contains { $0.kind == CallSignal.leaveKind } == false)

        // Outside the room, nobody is shown in it any more.
        let outside = try await Room(joined: false)
        await outside.receive(.join, from: Self.bob)
        #expect(await eventually { outside.model.seen[Self.group]?.count == 1 })
        await outside.service.set(failure: .other("no such group"))
        await outside.push(.ended)
        #expect(await eventually { outside.model.seen.isEmpty })
        #expect(await outside.engine.stopCount == 0)
        // Nor by an event that comes late.
        await outside.receive(.join, from: Self.bob)
        await outside.settle()
        #expect(outside.model.seen.isEmpty)
    }

    @Test func aJoinEndsWithItsGroup() async throws {
        // Asking for the members, for the microphone, and sending.
        for step in 0..<3 {
            let room = try await Room(joined: false)
            await room.service.set(holdsMembers: step == 0)
            await room.engine.set(holdsStarts: step == 1)
            await room.service.set(holdsEvents: step == 2)
            let joining = Task { await room.model.join(groupID: Self.group) }
            #expect(
                await eventually {
                    switch step {
                    case 0: await room.service.waitingMembers == 1
                    case 1: await room.engine.waitingStarts == 1
                    default: await room.service.waitingEvents == [CallSignal.joinKind]
                    }
                }, "\(step)")
            await room.push(.ended, group: "other")
            await room.settle()
            #expect(room.model.isJoining)
            await room.push(.ended)
            #expect(await eventually { room.model.isJoining == false })
            await room.service.set(holdsMembers: false)
            await room.engine.set(holdsStarts: false)
            await room.service.set(holdsEvents: false)
            await joining.value
            #expect(room.model.joinedGroupID == nil)
            #expect(await eventually { await room.engine.isOn == false })
            #expect(await room.service.sentEvents.map(\.kind) == (step == 2 ? [CallSignal.joinKind] : []))
            #expect(room.model.error == nil)
        }
    }

    @Test func aMemberRemovedWhileTheListIsReadIsNone() async throws {
        let room = try await Room(joined: false)
        await room.service.set(holdsMembers: true)
        let joining = Task { await room.model.join(groupID: Self.group) }
        #expect(await eventually { await room.service.waitingMembers == 1 })
        await room.service.set(members: ["alice", "carol"], ofGroup: Self.group)
        await room.push(.stateChanged)
        await room.settle()
        await room.service.set(holdsMembers: false)
        await joining.value
        #expect(room.model.joinedGroupID == Self.group)
        await room.receive(.join, from: Self.bob)
        await room.receive(.join, from: Self.carol)
        #expect(await eventually { room.model.participants.map(\.id) == [Self.carol] })
        await room.settle()
        #expect(await room.engine.offered.count == 1)
    }

    @Test func aDeviceWhoseWindowClosesSaysThatItLeaves() async throws {
        let room = try await Room(joined: true)
        await room.stopObserving()
        #expect(await room.service.sentEvents.map(\.kind) == [CallSignal.joinKind, CallSignal.leaveKind])
        #expect(room.model.joinedGroupID == nil)
        #expect(await room.engine.isOn == false)
    }

    @Test func twoDevicesOfOneAccountLinkLikeAnyTwoDevices() async throws {
        let room = try await Room(joined: true)
        // MarmotKit handing the device its own join back starts nothing.
        await room.receive(.join, from: room.me)
        await room.settle()
        #expect(await room.engine.offered.isEmpty)

        let phone = CallPeer(accountID: "alice", sessionID: "00000000000000a9")
        await room.receive(.join, from: phone)
        let offer = try #require(await room.sent(CallSignal.offerKind))
        guard case .offer(let to, _, _) = offer.signal else { throw Unexpected() }
        #expect(to == phone)
        #expect(room.model.participants.map(\.isOwnAccount) == [true])

        // An offer for the phone is not this device's to answer.
        await room.receive(.offer(to: phone, link: "00000000000000f1", sdp: "for the phone"), from: Self.bob)
        await room.settle()
        #expect(await room.engine.answered.isEmpty)
    }

    @Test func anAnswerCountsOnlyFromTheDeviceThatWasOffered() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        guard case .offer(_, let link, _) = try #require(await room.sent(CallSignal.offerKind)).signal
        else { throw Unexpected() }

        await room.receive(.answer(to: room.me, link: link, sdp: "carol's answer"), from: Self.carol)
        await room.receive(
            .answer(to: room.me, link: link, sdp: "another session"),
            from: CallPeer(accountID: "bob", sessionID: "00000000000000b7"))
        await room.settle()
        #expect(await room.engine.accepted.isEmpty)

        await room.receive(.answer(to: room.me, link: link, sdp: "bob's answer"), from: Self.bob)
        #expect(await eventually { await room.engine.accepted.map(\.answer) == ["bob's answer"] })
    }

    @Test func anyFreshEventShowsItsSenderIsInTheRoom() async throws {
        // Bob's join never arrived, his answer to Carol did.
        let room = try await Room(joined: true)
        await room.receive(.answer(to: Self.carol, link: "00000000000000f1", sdp: "for carol"), from: Self.bob)
        let offer = try #require(await room.sent(CallSignal.offerKind))
        guard case .offer(let to, _, _) = offer.signal else { throw Unexpected() }
        #expect(to == Self.bob)
        #expect(await room.engine.accepted.isEmpty)
    }

    @Test func aLinkThatDoesNotConnectInTimeFails() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        await room.clock.advance(by: 30, inWaitOf: .seconds(30))
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        #expect(await eventually { await room.engine.closed.count == 1 })

        // Bob offering anew replaces the failed link.
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "again"), from: Self.bob)
        #expect(await eventually { await room.engine.answered.count == 1 })
        let engineLink = try #require(await room.engine.answered.first?.link)
        await room.engine.emit(.connected, on: engineLink)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        await room.clock.advance(by: 30, inWaitOf: .seconds(30))
        #expect(await eventually { !room.clock.waits(for: .seconds(30)) })
        await room.settle()
        #expect(room.model.participants.map(\.link) == [.connected])
    }

    @Test func outsideTheRoomADeviceSeesWhoJoinsAndLeaves() async throws {
        let room = try await Room(joined: false)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.seen[Self.group]?.map(\.id) == [Self.bob] })
        #expect(room.model.seen[Self.group]?.first?.name == "Bob")
        #expect(room.model.seen[Self.group]?.first?.link == nil)
        #expect(await room.engine.offered.isEmpty)
        #expect(await room.service.sentEvents.isEmpty)

        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { room.model.seen.isEmpty })
    }

    @Test func leavingSaysSoAndReleasesTheEngine() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 1 })
        await room.engine.emit(.connected, on: try #require(await room.engine.offered.first))
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })

        room.model.choices.switchMute()
        await room.model.leave()
        #expect(room.model.joinedGroupID == nil)
        #expect(room.model.participants.isEmpty)
        // The mute holds for the next room.
        #expect(room.model.choices.isMuted)
        #expect(await room.engine.stopCount == 1)
        let leave = try #require(await room.sent(CallSignal.leaveKind))
        #expect(leave.session == room.me.sessionID)
        // Whoever was connected is still in the room after this device left it.
        #expect(room.model.seen[Self.group]?.map(\.id) == [Self.bob])

        // Joining again is a new session.
        await room.model.join(groupID: Self.group)
        let joins = await room.service.sentEvents.filter { $0.kind == CallSignal.joinKind }
        #expect(joins.count == 2)
        #expect(joins.first?.content != joins.last?.content)
    }

    @Test func aDeviceThatWasPausedSaysItsJoinAgain() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        // As long as an event stays fresh is no pause.
        await room.clock.pass(60)
        await room.settle()
        #expect(await room.joins().count == 1)

        await room.clock.pass(61)
        #expect(await eventually { await room.joins().count == 2 })
        await room.settle()
        #expect(await room.joins() == [room.me.sessionID, room.me.sessionID])
        #expect(room.model.joinedGroupID == Self.group)

        // Out of the room nothing is said.
        await room.model.leave()
        room.clock.advance(by: 61)
        await room.settle()
        #expect(await room.joins().count == 2)
    }

    @Test func aPausedDeviceSaysNothingWhileEveryLinkLives() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.receive(.join, from: Self.bob)
        await room.receive(.join, from: Self.carol)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        let toCarol = try #require(await room.engineLink(to: Self.carol))
        await room.engine.emit(.connected, on: toBob)
        await room.engine.emit(.connected, on: toCarol)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected, .connected] })
        await room.clock.pass(61)
        await room.settle()
        #expect(await room.joins().count == 1)

        // WebRTC notices after a while that a link died, and the first to go counts.
        await room.engine.emit(.connecting, on: toCarol)
        #expect(await eventually { await room.joins().count == 2 })
        await room.engine.emit(.failed, on: toBob)
        await room.settle()
        #expect(await room.joins().count == 2)
    }

    @Test func aPausedDeviceSaysItsJoinAlsoWithANewLink() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.receive(.join, from: Self.bob)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        await room.engine.emit(.connected, on: toBob)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        await room.clock.pass(61)
        // Carol joined at the end of the pause, and her link is opened before Bob's is seen dead.
        await room.receive(.join, from: Self.carol)
        let toCarol = try #require(await room.engineLink(to: Self.carol))
        await room.engine.emit(.connected, on: toCarol)
        await room.settle()
        #expect(await room.joins().count == 1)
        await room.engine.emit(.failed, on: toBob)
        #expect(await eventually { await room.joins().count == 2 })
        #expect(Set(room.model.participants.map(\.link)) == [.failed, .connected])
        #expect(await room.engine.closed == [toBob])
    }

    @Test func aLinkLostLongAfterAPauseWaitsItsOwnTime() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.receive(.join, from: Self.bob)
        let link = try #require(await room.engineLink(to: Self.bob))
        await room.engine.emit(.connected, on: link)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        for seconds in [61.0, 31, 31] { await room.clock.pass(seconds) }
        await room.engine.emit(.failed, on: link)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        await room.settle()
        #expect(await room.joins().count == 1)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.joins().count == 2 })
    }

    @Test func aJoinAfterAPauseIsTriedUntilItIsSent() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.service.set(failure: .other("offline"))
        await room.clock.pass(61)
        await room.settle()
        #expect(room.model.joinedGroupID == Self.group)
        #expect(room.model.error == nil)
        #expect(await room.joins().count == 1)
        await room.service.set(failure: nil)
        #expect(await eventually { await room.joins().count == 2 })
    }

    @Test func aSecondJoinReplacesOnlyADeadLink() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        let link = try #require(await room.engineLink(to: Self.bob))
        await room.receive(.join, from: Self.bob)
        await room.engine.emit(.connected, on: link)
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        await room.receive(.join, from: Self.bob)
        await room.settle()
        #expect(await room.engine.offered == [link])

        await room.engine.emit(.failed, on: link)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        // Another event of the device does not reopen it.
        await room.receive(.answer(to: Self.carol, link: "00000000000000f1", sdp: "for carol"), from: Self.bob)
        await room.settle()
        #expect(await room.engine.offered.count == 1)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 2 })
        #expect(await eventually { await room.engine.closed == [link] })
        #expect(room.model.participants.map(\.link) == [.connecting])

        // Nor does one that lost its packets count, before WebRTC gives it up.
        let second = try #require(await room.engine.offered.last)
        await room.engine.emit(.connected, on: second)
        await room.engine.emit(.connecting, on: second)
        await room.settle()
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 3 })
        #expect(await eventually { await room.engine.closed == [link, second] })
    }

    @Test func leavingEndsAJoinUnderWay() async throws {
        // Asking for the members, then for the microphone.
        let room = try await Room(joined: false)
        await room.service.set(holdsMembers: true)
        let first = Task { await room.model.join(groupID: Self.group) }
        #expect(await eventually { room.model.isJoining })
        await room.model.leave()
        #expect(room.model.isJoining == false)
        await room.service.set(holdsMembers: false)
        await first.value
        #expect(room.model.joinedGroupID == nil)
        #expect(await room.engine.startCount == 0)

        await room.engine.set(holdsStarts: true)
        let second = Task { await room.model.join(groupID: Self.group) }
        #expect(await eventually { await room.engine.waitingStarts == 1 })
        let leaving = Task { await room.model.leave() }
        #expect(await eventually { room.model.isJoining == false })
        await room.engine.set(holdsStarts: false)
        await second.value
        await leaving.value
        #expect(room.model.joinedGroupID == nil)
        #expect(await room.engine.startCount == 1)
        #expect(await room.engine.isOn == false)
        #expect(await room.service.sentEvents.isEmpty)
    }

    @Test func aJoinThatFailsAfterTheRoomWasLeftSaysNothing() async throws {
        let room = try await Room(joined: false)
        await room.service.set(holdsEvents: true)
        let joining = Task { await room.model.join(groupID: Self.group) }
        #expect(await eventually { await room.service.waitingEvents == [CallSignal.joinKind] })
        let leaving = Task { await room.model.leave() }
        #expect(await eventually { await room.service.waitingEvents.count == 2 })
        #expect(await room.engine.isOn == false)
        await room.service.set(failure: .other("offline"))
        await room.service.set(holdsEvents: false)
        await joining.value
        await leaving.value
        #expect(room.model.error == nil)
        #expect(room.model.joinedGroupID == nil)
    }

    @Test func withoutTheMicrophoneNobodyJoins() async throws {
        let room = try await Room(joined: false)
        await room.engine.set(startFailure: .microphoneDenied)
        await room.model.join(groupID: Self.group)
        #expect(room.model.joinedGroupID == nil)
        #expect(room.model.error == .microphoneDenied)
        #expect(await room.service.sentEvents.isEmpty)
    }

    @Test func aJoinThatCannotBeSentLeavesTheRoom() async throws {
        let room = try await Room(joined: false)
        await room.service.set(members: ["alice", "bob"], ofGroup: Self.group)
        await room.service.set(failure: .other("offline"))
        await room.model.join(groupID: Self.group)
        #expect(room.model.joinedGroupID == nil)
        #expect(room.model.error == .other("offline"))
    }

    @Test func aDeviceSharesItsScreenUntilItStopsOrLeaves() async throws {
        let room = try await Room(joined: true)
        #expect(room.model.canShareScreen)
        await room.model.startScreenShare()
        #expect(room.model.isSharingScreen)
        #expect(await room.engine.isSharingScreen)

        await room.model.stopScreenShare()
        #expect(room.model.isSharingScreen == false)
        #expect(await room.engine.shareStops == 1)
        await room.model.stopScreenShare()
        #expect(await room.engine.shareStops == 1)

        // Leaving ends the share with the call.
        await room.model.startScreenShare()
        #expect(room.model.isSharingScreen)
        await room.model.leave()
        #expect(room.model.isSharingScreen == false)
        #expect(await room.engine.isSharingScreen == false)
    }

    @Test func nothingIsSharedOutsideARoomOrFromADeviceThatCannot() async throws {
        let outside = try await Room(joined: false)
        await outside.model.startScreenShare()
        #expect(outside.model.isSharingScreen == false)
        #expect(await outside.engine.shareStarts == 0)

        let phone = try await Room(joined: true, canShareScreen: false)
        #expect(phone.model.canShareScreen == false)
        await phone.model.startScreenShare()
        #expect(phone.model.isSharingScreen == false)
        #expect(await phone.engine.shareStarts == 0)
    }

    @Test func pickingNothingSharesNothingAndARefusalIsShown() async throws {
        let room = try await Room(joined: true)
        await room.engine.set(picks: false)
        await room.model.startScreenShare()
        #expect(room.model.isSharingScreen == false)
        #expect(room.model.error == nil)

        await room.engine.set(shareFailure: .screenRecordingDenied)
        await room.model.startScreenShare()
        #expect(room.model.isSharingScreen == false)
        #expect(room.model.error == .screenRecordingDenied)
    }

    @Test func aShareThatEndsByItselfIsOver() async throws {
        let room = try await Room(joined: true)
        await room.model.startScreenShare()
        await room.engine.emit(.shareEnded)
        #expect(await eventually { room.model.isSharingScreen == false })
        #expect(await room.engine.shareStops == 0)

        await room.model.startScreenShare()
        #expect(room.model.isSharingScreen)
    }

    @Test func theFirstSharingDeviceInTheListIsShown() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        await room.receive(.join, from: Self.carol)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        let toCarol = try #require(await room.engineLink(to: Self.carol))
        #expect(room.model.participants.map(\.isSharingScreen) == [false, false])
        #expect(room.model.shownScreen == nil)

        await room.engine.emit(.screen(link: toCarol, isOn: true))
        #expect(await eventually { room.model.shownScreen == Self.carol })
        #expect(room.model.participants.map(\.isSharingScreen) == [false, true])

        await room.engine.emit(.screen(link: toBob, isOn: true))
        #expect(await eventually { room.model.shownScreen == Self.bob })
        #expect(room.model.participants.map(\.isSharingScreen) == [true, true])

        await room.engine.emit(.screen(link: toBob, isOn: false))
        #expect(await eventually { room.model.shownScreen == Self.carol })

        // A screen of a link the room does not have changes nothing.
        await room.engine.emit(.screen(link: "no such link", isOn: true))
        await room.settle()
        #expect(room.model.participants.map(\.isSharingScreen) == [false, true])

        await room.receive(.leave, from: Self.carol)
        #expect(await eventually { room.model.shownScreen == nil })
        #expect(room.model.participants.map(\.id) == [Self.bob])
    }

    @Test func aLinkThatFailsShowsNoScreen() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        await room.engine.emit(.screen(link: toBob, isOn: true))
        #expect(await eventually { room.model.shownScreen == Self.bob })

        guard case .offer(_, let link, _)? = await room.sent(CallSignal.offerKind)?.signal else { throw Unexpected() }
        await room.engine.set(acceptFailure: .other("no such answer"))
        await room.receive(.answer(to: room.me, link: link, sdp: "bob's answer"), from: Self.bob)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        #expect(room.model.shownScreen == nil)
        #expect(room.model.participants.map(\.isSharingScreen) == [false])

        // The news of its screen may come after the failure.
        await room.engine.emit(.screen(link: toBob, isOn: true))
        await room.settle()
        #expect(room.model.shownScreen == nil)
        #expect(room.model.participants.map(\.isSharingScreen) == [false])
    }

    @Test func aFailedLinkIsClosedAndStaysFailed() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        let link = try #require(await room.engineLink(to: Self.bob))
        await room.engine.emit(.connected, on: link)
        await room.engine.emit(.screen(link: link, isOn: true))
        #expect(await eventually { room.model.shownScreen == Self.bob })
        await room.engine.emit(.failed, on: link)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        #expect(room.model.shownScreen == nil)
        #expect(await eventually { await room.engine.closed == [link] })
        await room.engine.emit(.connected, on: link)
        await room.engine.emit(.failed, on: link)
        await room.settle()
        #expect(room.model.participants.map(\.link) == [.failed])
        #expect(await room.engine.closed == [link])
    }

    @Test func aViewGetsThePicturesOfADevicesScreen() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        let toBob = try #require(await room.engineLink(to: Self.bob))

        var pictures = await room.model.screenFrames(of: Self.bob).makeAsyncIterator()
        await room.engine.emit(.generated(step: 0, width: 32, height: 16), on: toBob)
        let picture = await pictures.next()
        #expect(picture?.width == 32)
        #expect(picture?.height == 16)

        // A device this one has no link to has no pictures.
        var none = await room.model.screenFrames(of: Self.carol).makeAsyncIterator()
        #expect(await none.next() == nil)
    }

    // MARK: A link that is lost

    /// Bob's link was connected and fails.
    private func losing(_ room: Room) async throws {
        await room.engine.emit(.failed, on: try await room.connect(Self.bob))
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
    }

    @Test func aLinkThatWasConnectedAndFailsComesBackByItself() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        let link = try await room.connect(Self.bob)
        #expect(room.again == [false])
        await room.engine.emit(.failed, on: link)
        #expect(await eventually { room.again == [true] })
        await room.settle()
        #expect(await room.joins().count == 1)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.joins().count == 2 })
        #expect(await room.joins() == [room.me.sessionID, room.me.sessionID])

        // Bob offers anew, as every app does at a second join when its own end is dead.
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "again"), from: Self.bob)
        #expect(await eventually { await room.engine.answered.count == 1 })
        #expect(room.model.participants.map(\.link) == [.connecting] && room.again == [true])
        await room.engine.emit(.connected, on: try #require(await room.engine.answered.first?.link))
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        #expect(room.again == [false])
        for _ in 0..<6 { await room.clock.pass(50) }
        await room.settle()
        #expect(await room.joins().count == 2)
    }

    @Test func theFirstJoinForALostLinkWaitsForNoLook() async throws {
        let room = try await Room(joined: true, pauseCheck: .seconds(60))
        await room.engine.emit(.failed, on: try await room.connect(Self.bob))
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.joins().count == 2 })
    }

    @Test func linksThatFailTogetherCostOneJoin() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        let toBob = try await room.connect(Self.bob)
        let toCarol = try await room.connect(Self.carol)
        await room.engine.emit(.failed, on: toBob)
        await room.engine.emit(.failed, on: toCarol)
        #expect(await eventually { room.again == [true, true] })
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.joins().count == 2 })
        await room.clock.pass(9)
        await room.settle()
        #expect(await room.joins().count == 2)
    }

    @Test func aDeviceThatNeverAnswersEndsTheJoins() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        try await losing(room)
        // Each time just too short, and then what is left of it.
        for (said, times) in [[1.0], [9, 1], [29, 1], [59, 30, 1]].enumerated() {
            for time in times {
                await room.settle()
                #expect(await room.joins().count == said + 1)
                #expect(room.again == [true])
                await room.clock.pass(time)
            }
            #expect(await eventually { await room.joins().count == said + 2 })
        }
        await room.clock.pass(29)
        await room.settle()
        #expect(room.again == [true])
        await room.clock.pass(1)
        #expect(await eventually { room.again == [false] })
        #expect(room.model.participants.map(\.link) == [.failed])
        for _ in 0..<8 { await room.clock.pass(50) }
        await room.settle()
        #expect(await room.joins().count == 5)

        // Its own join still brings the link back.
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 2 })
    }

    @Test func onlyALinkThatHeldHasAllItsJoinsAgain() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        var link = try await room.connect(Self.bob)
        func joinsUntilGivenUp() async -> Int {
            let before = await room.joins().count
            await room.engine.emit(.failed, on: link)
            #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
            for _ in 0..<6 { await room.clock.pass(50) }
            #expect(await eventually { room.again == [false] })
            return await room.joins().count - before
        }
        func comesBack(_ time: Int) async throws {
            await room.receive(.offer(to: room.me, link: "00000000000000f\(time)", sdp: "again"), from: Self.bob)
            #expect(await eventually { await room.engine.answered.count == time })
            link = try #require(await room.engine.answered.last?.link)
            await room.engine.emit(.connected, on: link)
            #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        }
        #expect(await joinsUntilGivenUp() == 4)
        try await comesBack(1)
        await room.clock.pass(59)
        #expect(await joinsUntilGivenUp() == 0)
        try await comesBack(2)
        await room.clock.pass(60)
        #expect(await joinsUntilGivenUp() == 4)
    }

    @Test func theCallSaysHowItIsOverAllConnections() async throws {
        let room = try await Room(joined: true)
        #expect(room.model.connection == .alone)
        let toBob = try await room.connect(Self.bob)
        #expect(room.model.connection == .connected)
        await room.receive(.join, from: Self.carol)
        let toCarol = try #require(await room.engineLink(to: Self.carol))
        #expect(await eventually { room.model.connection == .connecting })
        // One that never was connected is not tried again.
        await room.engine.emit(.failed, on: toCarol)
        #expect(await eventually { room.model.connection == .incomplete })
        await room.engine.emit(.failed, on: toBob)
        #expect(await eventually { room.model.connection == .connectingAgain })
        await room.receive(.leave, from: Self.bob)
        await room.receive(.leave, from: Self.carol)
        #expect(await eventually { room.model.connection == .alone })
        // Of the links of several devices, the first row that holds for any of them is said.
        #expect(RoomConnection(links: [.failed, .connecting]) == .connecting)
        #expect(RoomConnection(links: [.connecting], isConnectingAgain: true) == .connectingAgain)
    }

    @Test func aLinkThatNeverConnectedCallsForNoJoin() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.receive(.join, from: Self.bob)
        await room.clock.advance(by: 30, inWaitOf: .seconds(30))
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        #expect(room.again == [false])
        for time in [1.0, 50, 50] { await room.clock.pass(time) }
        await room.settle()
        #expect(await room.joins().count == 1)
    }

    @Test func withoutARelayTheJoinWaitsUntilOneIsBack() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        await room.service.set(hasRelay: false)
        try await losing(room)
        for _ in 0..<8 { await room.clock.pass(50) }
        await room.settle()
        #expect(await room.joins().count == 1)
        #expect(room.again == [true])
        await room.service.set(hasRelay: true)
        #expect(await eventually { await room.joins().count == 2 })
        for _ in 0..<8 { await room.clock.pass(50) }
        #expect(await eventually { room.again == [false] })
        #expect(await room.joins().count == 5)

        // The joins may have gone nowhere before Marmot noticed that the relays were gone.
        await room.service.set(hasRelay: false)
        #expect(await eventually { room.again == [true] })
        #expect(await room.joins().count == 5)
        await room.service.set(hasRelay: true)
        #expect(await eventually { await room.joins().count == 6 })
    }

    @Test func nobodyIsCalledAgainAfterALeave() async throws {
        for step in 0..<3 {
            let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
            try await losing(room)
            switch step {
            case 0: await room.receive(.leave, from: Self.bob)
            case 1:
                await room.service.set(members: ["alice", "carol"], ofGroup: Self.group)
                await room.push(.stateChanged)
            default: await room.model.leave()
            }
            #expect(await eventually { room.model.participants.isEmpty })
            room.clock.advance(by: 50)
            await room.settle()
            #expect(await room.joins().count == 1, "\(step)")
        }
    }

    @Test func theJoinAfterAPauseIsOneOfThoseForALostLink() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        let link = try await room.connect(Self.bob)
        await room.clock.pass(61)
        await room.engine.emit(.failed, on: link)
        #expect(await eventually { await room.joins().count == 2 })
        await room.clock.pass(9)
        await room.settle()
        #expect(await room.joins().count == 2)
        for _ in 0..<8 { await room.clock.pass(50) }
        #expect(await eventually { room.again == [false] })
        #expect(await room.joins().count == 5)
    }

    @Test func aJoinForALostLinkIsTheOneAfterThePauseToo() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(200))
        let link = try await room.connect(Self.bob)
        await room.clock.pass(61)
        // Both come between two looks: the failure, and the second after it.
        await room.engine.emit(.failed, on: link)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.joins().count == 2 })
        for _ in 0..<3 { await room.clock.pass(0) }
        #expect(await room.joins().count == 2)
    }

    /// Two rooms on one group: each says its join, each offers, and one link is left.
    @Test func bothEndsOfALostLinkComeBackAsOne() async throws {
        let ends = [try await Room(joined: false), try await Room(account: "bob", joined: false)]
        let clock = ends[0].clock
        let hub = FakeGroupHub(now: { clock.now })
        for end in ends {
            await end.service.set(hub: hub)
            await hub.add(end.service, for: end.me.accountID)
            await end.model.join(groupID: Self.group)
        }
        /// The engines' names for the link that both ends hold now. Either end may have offered it.
        func shared(after old: [String] = []) async -> [String]? {
            let offered = [await ends[0].engine.accepted.last, await ends[1].engine.accepted.last]
            let answered = [await ends[0].engine.answered.last, await ends[1].engine.answered.last]
            for (one, other) in [(0, 1), (1, 0)] {
                guard let offer = offered[one], let answer = answered[other], answer.offer == "offer:\(offer.link)",
                    offer.answer == "answer:\(answer.link)"
                else { continue }
                let link = one == 0 ? [offer.link, answer.link] : [answer.link, offer.link]
                if link != old { return link }
            }
            return nil
        }
        #expect(await eventually { await shared() != nil })
        let first = try #require(await shared())
        for (end, link) in zip(ends, first) { await end.engine.emit(.connected, on: link) }
        #expect(await eventually { ends.allSatisfy { $0.model.participants.map(\.link) == [.connected] } })

        for (end, link) in zip(ends, first) { await end.engine.emit(.failed, on: link) }
        #expect(await eventually { ends.allSatisfy { $0.again == [true] } })
        for end in ends { await end.clock.advance(by: 1, inWaitOf: .seconds(1)) }
        #expect(await eventually {
            guard await shared(after: first) != nil else { return false }
            return ends.allSatisfy { $0.model.participants.map(\.link) == [.connecting] }
        })
        await ends[0].settle()
        let second = try #require(await shared(after: first))
        for (end, link) in zip(ends, second) { await end.engine.emit(.connected, on: link) }
        #expect(await eventually { ends.allSatisfy { $0.model.participants.map(\.link) == [.connected] } })
        #expect(ends.allSatisfy { $0.again == [false] })
    }

    // MARK: The sounds of who comes and goes

    @Test func aChimeSaysWhoComesAndWhoGoes() async throws {
        let room = try await Room(joined: false)
        // Events carry whole seconds: one who joins in the same second as this device comes too.
        room.clock.advance(by: 0.5)
        await room.model.join(groupID: Self.group)
        await room.receive(.join, from: Self.bob, sentAt: room.now - 0.5)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        await room.settle()
        // Not before they can be heard.
        #expect(room.chimes == [])
        await room.engine.emit(.connected, on: toBob)
        #expect(await eventually { room.chimes == [.came] })
        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { room.chimes == [.came, .went] })
        // One who never was heard goes without.
        room.clock.advance(by: 1)
        await room.receive(.join, from: Self.carol)
        _ = try #require(await room.engineLink(to: Self.carol))
        await room.receive(.leave, from: Self.carol)
        #expect(await eventually { room.model.participants.isEmpty })
        #expect(room.chimes == [.came, .went])
    }

    @Test func whoIsThereAlreadyComesWithoutAChime() async throws {
        let room = try await Room(joined: false)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.seen[Self.group]?.map(\.id) == [Self.bob] })
        await room.model.join(groupID: Self.group)
        // Carol's join was sent before this device's own, and reached it late.
        await room.receive(.join, from: Self.carol, sentAt: room.now - 5)
        // Bob says his again, and one that offers was in the room first.
        await room.receive(.join, from: Self.bob)
        let third = CallPeer(accountID: "carol", sessionID: "00000000000000c1")
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "an offer"), from: third)
        for peer in [Self.bob, Self.carol] {
            await room.engine.emit(.connected, on: try #require(await room.engineLink(to: peer)))
        }
        #expect(await eventually { await room.engine.answered.count == 1 })
        await room.engine.emit(.connected, on: try #require(await room.engine.answered.first?.link))
        #expect(await eventually { room.model.participants.map(\.link) == [.connected, .connected, .connected] })
        #expect(room.chimes == [])
        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { room.chimes == [.went] })
    }

    @Test func aConnectionThatComesBackMakesNoChime() async throws {
        let room = try await Room(joined: true)
        let toBob = try await room.connect(Self.bob)
        #expect(room.chimes == [.came])
        room.clock.advance(by: 5)
        await room.engine.emit(.failed, on: toBob)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 2 })
        await room.engine.emit(.connected, on: try #require(await room.engine.offered.last))
        #expect(await eventually { room.model.participants.map(\.link) == [.connected] })
        #expect(room.chimes == [.came])
    }

    @Test func severalAtOnceMakeOneChime() async throws {
        let room = try await Room(joined: true)
        _ = try await room.connect(Self.bob)
        _ = try await room.connect(Self.carol)
        #expect(room.chimes == [.came])
        // Those who are out of the group go as well.
        await room.service.set(members: ["alice"], ofGroup: Self.group)
        await room.push(.stateChanged)
        #expect(await eventually { room.model.participants.isEmpty })
        #expect(room.chimes == [.came, .went])
        await room.service.set(members: ["alice", "bob", "carol"], ofGroup: Self.group)
        await room.push(.stateChanged)
        room.clock.advance(by: 1)
        _ = try await room.connect(CallPeer(accountID: "bob", sessionID: "00000000000000b1"))
        #expect(room.chimes == [.came, .went, .came])
    }

    @Test func ownComingAndGoingAndSwitchedOffChimesMakeNone() async throws {
        let room = try await Room(joined: true)
        let choices = room.model.choices
        choices.setChimes(false)
        _ = try await room.connect(Self.bob)
        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { room.model.participants.isEmpty })
        // None while deafened.
        choices.setChimes(true)
        choices.switchDeafen()
        room.clock.advance(by: 1)
        _ = try await room.connect(Self.carol)
        await room.receive(.leave, from: Self.carol)
        #expect(await eventually { room.model.participants.isEmpty })
        #expect(room.chimes == [])

        // A muted person hears who comes. The device's own going and coming make none.
        choices.switchDeafen()
        choices.switchMute()
        room.clock.advance(by: 1)
        _ = try await room.connect(CallPeer(accountID: "bob", sessionID: "00000000000000b1"))
        #expect(room.chimes == [.came])
        await room.model.leave()
        await room.model.join(groupID: Self.group)
        await room.settle()
        #expect(room.chimes == [.came])
    }

    // MARK: Who speaks and who is muted

    @Test func aLoudSoundShowsWhoIsSpeaking() async throws {
        let room = try await Room(joined: true)
        let toBob = try await room.connect(Self.bob)
        let toCarol = try await room.connect(Self.carol)
        await room.engine.set(loudness: 45, link: toBob)
        await room.engine.set(loudness: 46, link: toCarol)
        #expect(await eventually { room.speaking == [true, false] })
        await room.engine.set(loudness: 127, link: toBob)
        await room.engine.set(loudness: 0, link: toCarol)
        #expect(await eventually { room.speaking == [false, true] })
        // Its loudness stands still when no sound comes any more.
        await room.engine.set(hasPackets: false, link: toCarol)
        #expect(await eventually { room.speaking == [false, false] })
    }

    @Test func onlyAConnectedLinkShowsSpeech() async throws {
        let room = try await Room(joined: true)
        await room.receive(.join, from: Self.bob)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        await room.engine.set(loudness: 20, link: toBob)
        await room.settle()
        #expect(await room.engine.soundLooks == 0)
        await room.engine.emit(.connected, on: toBob)
        #expect(await eventually { room.speaking == [true] })
        // It lost its packets, and may go on by itself.
        await room.engine.emit(.connecting, on: toBob)
        #expect(await eventually { room.speaking == [false] })
        await room.engine.emit(.connected, on: toBob)
        #expect(await eventually { room.speaking == [true] })

        // Nothing listens outside a room.
        await room.model.leave()
        let looks = await room.engine.soundLooks
        await room.settle()
        #expect(await room.engine.soundLooks <= looks + 1)
    }

    @Test func aLinkThatLivesWithoutSoundIsAMutedPersons() async throws {
        let room = try await Room(joined: true)
        let toBob = try await room.connect(Self.bob)
        let toCarol = try await room.connect(Self.carol)
        await room.settle()
        // Digital silence is what a guest's muted page sends, and some microphones too.
        #expect(room.muted == [false, false])
        await room.engine.set(hasPackets: false, link: toBob)
        await room.engine.set(hasPackets: false, hasSigns: false, link: toCarol)
        #expect(await eventually { room.muted == [true, false] })
        await room.settle()
        #expect(room.muted == [true, false])
        await room.engine.set(hasPackets: true, link: toBob)
        #expect(await eventually { room.muted == [false, false] })
        await room.engine.set(hasPackets: false, link: toBob)
        #expect(await eventually { room.muted == [true, false] })
        await room.engine.emit(.connecting, on: toBob)
        #expect(await eventually { room.muted == [false, false] })
    }

    @Test func speechHoldsBetweenWords() {
        var speech = SpeechWatch(holds: 4)
        #expect(!speech.isSpeaking)
        let shown = [20, 60, nil, 60, 60, 60, 45, 46].map { loudness in
            speech.look(loudness)
            return speech.isSpeaking
        }
        #expect(shown == [true, true, true, true, false, false, true, true])
    }

    @Test func aMuteTakesASecondWithoutSoundAndASignAmongTheLooks() {
        // After how many looks without sound the person is shown as muted. A sign arrives at the
        // looks named.
        func shownAt(_ signs: Set<Int>) -> Int? {
            var watch = SoundWatch(speechHolds: 4, mutedAfter: 5)
            var sound = LinkSound(packets: 7, signs: 7, loudness: 60)
            watch.look(sound)
            return (1...20).first { look in
                if signs.contains(look) { sound.signs += 1 }
                watch.look(sound)
                return watch.isMuted
            }
        }
        #expect(shownAt([1, 2, 3, 4, 5, 6, 7]) == 6)
        #expect(shownAt([2]) == 6)
        // A sign from before the sound stopped.
        #expect(shownAt([1]) == nil)
        #expect(shownAt([]) == nil)
        // A network that comes back: the sound may follow before the next look.
        #expect(shownAt([9]) == 10)

        var watch = SoundWatch(speechHolds: 4, mutedAfter: 5)
        var sound = LinkSound(packets: 7, signs: 7, loudness: 60)
        func look(_ times: Int, hasSigns: Bool) {
            for _ in 0..<times {
                if hasSigns { sound.signs += 1 }
                watch.look(sound)
            }
        }
        look(8, hasSigns: true)
        #expect(watch.isMuted)
        sound.packets += 1
        watch.look(sound)
        #expect(!watch.isMuted)
        // Neither the signs nor the looks of that mute count for the next gap.
        look(8, hasSigns: false)
        #expect(!watch.isMuted)
        sound.packets += 1
        watch.look(sound)
        look(4, hasSigns: true)
        #expect(!watch.isMuted)
    }

    @Test func thisDeviceShowsItsOwnSpeechWhileItIsHeard() async throws {
        let room = try await Room(joined: true)
        let choices = room.model.choices
        choices.setFindsSpeech(false)
        choices.setQuietest(100)
        let microphone = Mutex<Float?>(3000)
        let gate = choices.sound.gate
        let recording = Task.detached {
            while (try? await Task.sleep(for: .milliseconds(5))) != nil {
                guard let sample = microphone.withLock({ $0 }) else { continue }
                var piece = [Float](repeating: sample, count: 480)
                piece.withUnsafeMutableBufferPointer { gate.process($0, rate: 48000) }
            }
        }
        defer { recording.cancel() }
        #expect(await eventually { gate.reading != nil })
        await room.settle()
        // Nobody hears it.
        #expect(!room.model.isSpeaking)
        _ = try await room.connect(Self.bob)
        #expect(await eventually { room.model.isSpeaking })
        choices.switchDeafen()
        #expect(!room.model.isSpeaking && !choices.isMuted)
        choices.switchDeafen()
        #expect(await eventually { room.model.isSpeaking })
        microphone.withLock { $0 = 0 }
        #expect(await eventually { !room.model.isSpeaking })
        // Loud, and not sent.
        choices.setQuietest(20)
        microphone.withLock { $0 = 3000 }
        #expect(await eventually { gate.reading?.loudness == 21 })
        #expect(await eventually { gate.reading?.isOpen == false && !room.model.isSpeaking })
        choices.setQuietest(100)
        #expect(await eventually { room.model.isSpeaking })
        // A microphone that is gone gives nothing more, and no word of it either.
        microphone.withLock { $0 = nil }
        #expect(await eventually { gate.reading == nil && !room.model.isSpeaking })
        microphone.withLock { $0 = 3000 }
        #expect(await eventually { room.model.isSpeaking })
        await room.model.leave()
        #expect(!room.model.isSpeaking)
    }

    // MARK: Who is deafened, and who is there

    @Test func aDeafenedDeviceTellsTheRoomOnceForQuickSwitches() async throws {
        let room = try await Room(joined: true)
        let choices = room.model.choices
        for _ in 0..<5 { choices.switchDeafen() }
        await room.settle()
        #expect(await room.told().isEmpty)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told() == [.here(isDeafened: true, number: 1)] })
        // Unmuting ends the deafening. A mute alone is seen in the sound, and nothing is said of it.
        choices.switchMute()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        let both = [CallSignal.here(isDeafened: true, number: 1), .here(isDeafened: false, number: 2)]
        #expect(await eventually { await room.told() == both })
        choices.switchMute()
        await room.settle()
        #expect(!room.clock.waits(for: .seconds(1)))
        #expect(await room.told() == both)
    }

    @Test func aSwitchWhileTheLastOneIsStillBeingToldIsToldAfterIt() async throws {
        let room = try await Room(joined: true)
        await room.service.set(holdsEvents: true)
        room.model.choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.service.waitingEvents == [CallSignal.hereKind] })
        room.model.choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        await room.settle()
        #expect(await room.service.waitingEvents.count == 1)
        await room.service.set(holdsEvents: false)
        #expect(await eventually {
            await room.told() == [.here(isDeafened: true, number: 1), .here(isDeafened: false, number: 2)]
        })
    }

    @Test func aSwitchCutOffByLeavingStopsNothingInTheNextStay() async throws {
        let room = try await Room(joined: true)
        room.model.choices.switchDeafen()
        await room.model.leave()
        await room.model.join(groupID: Self.group)
        room.clock.advance(by: 1)
        await room.settle()
        #expect(await room.told().isEmpty)
        // With numbers of its own.
        _ = try await room.connect(Self.bob)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told() == [.here(isDeafened: true, number: 1)] })
    }

    @Test func aStayBeginsWithNothingOfTheLastOne() async throws {
        let room = try await Room(joined: true)
        let choices = room.model.choices
        _ = try await room.connect(Self.bob)
        await room.receive(.here(isDeafened: true, number: 5), from: Self.bob)
        #expect(await eventually { room.model.participants.map(\.isDeafened) == [true] })
        choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told() == [.here(isDeafened: true, number: 1)] })
        // Marmot still has the next one when the person leaves and comes back.
        await room.service.set(holdsEvents: true)
        choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.service.waitingEvents == [CallSignal.hereKind] })
        let model = room.model
        let leaving = Task { await model.leave() }
        #expect(await eventually { model.joinedGroupID == nil })
        let joining = Task { await model.join(groupID: Self.group) }
        #expect(await eventually { model.joinedGroupID == Self.group })
        await room.service.set(holdsEvents: false)
        await leaving.value
        await joining.value

        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.participants.map(\.link) == [.connecting] })
        #expect(room.model.participants.map(\.isDeafened) == [false] && room.again == [false])
        choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told().count == 3 })
        #expect(await room.told().last == .here(isDeafened: true, number: 1))
    }

    @Test func whoComesLaterHearsOfTheDeafening() async throws {
        let room = try await Room(joined: false)
        room.model.choices.switchDeafen()
        await room.model.join(groupID: Self.group)
        room.clock.advance(by: 1)
        await room.settle()
        // Nobody is there to tell.
        #expect(await room.told().isEmpty)
        _ = try await room.connect(Self.bob)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told() == [.here(isDeafened: true, number: 1)] })
        // One that was in the room first and offers.
        await room.receive(.offer(to: room.me, link: "00000000000000f1", sdp: "carol's offer"), from: Self.carol)
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told().count == 2 })
        room.model.choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        #expect(await eventually { await room.told().last == .here(isDeafened: false, number: 3) })
        // Whoever hears has nothing to tell.
        _ = try await room.connect(CallPeer(accountID: "bob", sessionID: "00000000000000b1"))
        await room.settle()
        #expect(!room.clock.waits(for: .seconds(1)))
    }

    @Test func nothingIsSaidBeforeTheJoinHasGoneOut() async throws {
        let room = try await Room(joined: false, pauseCheck: .milliseconds(10))
        room.clock.advance(by: 400)
        await room.service.set(holdsEvents: true)
        let model = room.model
        let joining = Task { await model.join(groupID: Self.group) }
        #expect(await eventually { await room.service.waitingEvents == [CallSignal.joinKind] })
        await room.settle()
        #expect(await room.service.waitingEvents == [CallSignal.joinKind])
        await room.service.set(holdsEvents: false)
        await joining.value
        #expect(await room.told().isEmpty)
    }

    @Test func aQuietDeviceSaysEveryFiveMinutesThatItIsThere() async throws {
        let room = try await Room(joined: true, pauseCheck: .milliseconds(10))
        _ = try await room.connect(Self.bob)
        for time in [50.0, 50, 50, 50, 50, 49] { await room.clock.pass(time) }
        await room.settle()
        #expect(await room.told().isEmpty)
        await room.clock.pass(1)
        #expect(await eventually { await room.told() == [.here(isDeafened: false, number: 1)] })
        // Whatever it sends counts.
        for _ in 0..<5 { await room.clock.pass(50) }
        _ = try await room.connect(Self.carol)
        for _ in 0..<5 { await room.clock.pass(50) }
        await room.settle()
        #expect(await room.told().count == 1)
        // One that Marmot refuses, or that has no relay to go to, is tried again.
        await room.service.set(failure: .other("offline"))
        await room.clock.pass(50)
        await room.settle()
        #expect(await room.told().count == 1)
        await room.service.set(failure: nil)
        #expect(await eventually { await room.told().count == 2 })
        await room.service.set(hasRelay: false)
        room.model.choices.switchDeafen()
        await room.clock.advance(by: 1, inWaitOf: .seconds(1))
        await room.settle()
        #expect(await room.told().count == 2)
        await room.service.set(hasRelay: true)
        #expect(await eventually { await room.told().count == 3 })
        await room.settle()
        #expect(await room.told().count == 3)
        guard case .here(isDeafened: true, _)? = await room.told().last else { throw Unexpected() }
    }

    @Test func whoSaysTheyAreDeafenedIsShownSo() async throws {
        let room = try await Room(joined: true)
        func deafened() -> [Bool] { room.model.participants.map(\.isDeafened) }
        _ = try await room.connect(Self.bob)
        _ = try await room.connect(Self.carol)
        await room.receive(.here(isDeafened: true, number: 2), from: Self.bob)
        #expect(await eventually { deafened() == [true, false] })
        // One that a relay delivers late or twice says nothing new.
        await room.receive(.here(isDeafened: false, number: 1), from: Self.bob)
        await room.receive(.here(isDeafened: false, number: 2), from: Self.bob)
        await room.receive(.here(isDeafened: false, number: 3), from: Self.bob, sentAt: room.now - 61)
        await room.settle()
        #expect(deafened() == [true, false])
        await room.receive(.here(isDeafened: false, number: 3), from: Self.bob)
        #expect(await eventually { deafened() == [false, false] })
        // Gone with a member taken out, who may be let in again.
        await room.receive(.here(isDeafened: true, number: 4), from: Self.bob)
        #expect(await eventually { deafened() == [true, false] })
        await room.service.set(members: ["alice", "carol"], ofGroup: Self.group)
        await room.push(.stateChanged)
        #expect(await eventually { deafened() == [false] })
        await room.service.set(members: ["alice", "bob", "carol"], ofGroup: Self.group)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { deafened() == [false, false] })
        // The new link to them is a first one.
        #expect(room.again == [false, false])
    }

    @Test func aHereFromAnUnknownDeviceOpensALinkAndLeavesAFailedOneAlone() async throws {
        let room = try await Room(joined: true)
        await room.receive(.here(isDeafened: false, number: 7), from: Self.bob)
        let toBob = try #require(await room.engineLink(to: Self.bob))
        await room.engine.emit(.connected, on: toBob)
        await room.engine.emit(.failed, on: toBob)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        await room.receive(.here(isDeafened: false, number: 8), from: Self.bob)
        await room.settle()
        #expect(await room.engine.offered.count == 1)
        #expect(room.model.participants.map(\.link) == [.failed])
    }

    @Test func theRecordOfARoomHoldsTwelveMinutes() async throws {
        let room = try await Room(joined: false)
        func seen() -> [CallPeer] { room.model.seen[Self.group]?.map(\.id) ?? [] }
        await room.receive(.join, from: Self.bob, sentAt: room.now - 720)
        await room.receive(.offer(to: Self.bob, link: "00000000000000f1", sdp: "to another"), from: Self.carol)
        #expect(await eventually { seen() == [Self.bob, Self.carol] })
        let another = CallPeer(accountID: "bob", sessionID: "00000000000000b1")
        await room.receive(.join, from: another, sentAt: room.now - 721)
        await room.receive(.join, from: another, sentAt: room.now + 61)
        await room.settle()
        #expect(seen() == [Self.bob, Self.carol])
        room.clock.advance(by: 1)
        #expect(await eventually { seen() == [Self.carol] })
        // What it says later keeps it there, and an older event that comes late does not.
        room.clock.advance(by: 600)
        await room.receive(.here(isDeafened: true, number: 1), from: Self.carol)
        await room.receive(.here(isDeafened: false, number: 2), from: Self.carol, sentAt: room.now - 600)
        await room.settle()
        room.clock.advance(by: 720)
        await room.settle()
        #expect(seen() == [Self.carol])
        room.clock.advance(by: 1)
        #expect(await eventually { seen().isEmpty })
        // The looks at the record begin again with the next one on it.
        await room.settle()
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { seen() == [Self.bob] })
        room.clock.advance(by: 721)
        #expect(await eventually { seen().isEmpty })
    }

    @Test func aHereWithoutItsFieldsIsNone() {
        func read(_ fields: String) -> CallSignal? {
            CallSignal.parse(kind: CallSignal.hereKind, content: "{\(fields)\"session\":\"00000000000000a0\",\"v\":1}")?
                .signal
        }
        #expect(read(#""deafened":false,"n":1.0,"later":[],"#) == .here(isDeafened: false, number: 1))
        for fields in [
            "", #""deafened":true,"#, #""n":1,"#, #""deafened":1,"n":1,"#, #""deafened":"true","n":1,"#,
            #""deafened":null,"n":1,"#, #""deafened":true,"n":0,"#, #""deafened":true,"n":-1,"#,
            #""deafened":true,"n":1.5,"#, #""deafened":true,"n":"1","#, #""deafened":true,"n":1e999,"#,
            #""deafened":true,"n":9007199254740992,"#,
        ] { #expect(read(fields) == nil, "\(fields)") }
        #expect(
            CallSignal.here(isDeafened: true, number: 3).content(session: "00000000000000a0")
                == #"{"deafened":true,"n":3,"session":"00000000000000a0","v":1}"#)
        // The kinds beside the room's are none of its events, whatever they hold.
        let peer = CallPeer(accountID: "bob", sessionID: "00000000000000b0")
        let content = CallSignal.answer(to: peer, link: "00000000000000f1", sdp: "v=0").content(session: peer.sessionID)
        #expect(CallSignal.parse(kind: CallSignal.answerKind, content: content) != nil)
        for kind in [CallSignal.joinKind - 1, CallSignal.hereKind + 1] {
            #expect(CallSignal.parse(kind: kind, content: content) == nil)
        }
    }

    @Test func signalsSurviveTheirWireFormat() throws {
        let signals: [CallSignal] = [
            .join, .leave, .offer(to: Self.bob, link: "00000000000000f1", sdp: "v=0\r\na=x\r\n"),
            .answer(to: Self.carol, link: "00000000000000f2", sdp: "v=0\r\n"),
            .here(isDeafened: true, number: 1), .here(isDeafened: false, number: 9_007_199_254_740_991),
        ]
        for signal in signals {
            let parsed = try #require(
                CallSignal.parse(kind: signal.kind, content: signal.content(session: "00000000000000a0")))
            #expect(parsed.session == "00000000000000a0")
            #expect(parsed.signal == signal)
        }
        #expect(
            CallSignal.join.content(session: "00000000000000a0") == #"{"session":"00000000000000a0","v":1}"#)
        #expect(CallSignal.isID(CallSignal.randomID()))

        let join = CallSignal.joinKind
        #expect(CallSignal.parse(kind: 9, content: #"{"session":"00000000000000a0","v":1}"#) == nil)
        #expect(CallSignal.parse(kind: join, content: #"{"session":"00000000000000a0","v":2}"#) == nil)
        #expect(CallSignal.parse(kind: join, content: #"{"session":"00000000000000A0","v":1}"#) == nil)
        #expect(CallSignal.parse(kind: join, content: #"{"session":"a0","v":1}"#) == nil)
        #expect(CallSignal.parse(kind: join, content: "not json") == nil)
        #expect(
            CallSignal.parse(kind: CallSignal.offerKind, content: #"{"session":"00000000000000a0","v":1}"#) == nil)
        // One of another type makes it none, also where the signal has no use for it.
        #expect(CallSignal.parse(kind: join, content: #"{"session":"00000000000000a0","to":1,"v":1}"#) == nil)
        #expect(CallSignal.parse(kind: join, content: #"{"new":1.5,"session":"00000000000000a0","v":1.0}"#) != nil)
        #expect(CallPeer(accountID: "a", sessionID: "f") < CallPeer(accountID: "b", sessionID: "0"))
        #expect(CallPeer(accountID: "a", sessionID: "0") < CallPeer(accountID: "a", sessionID: "f"))
    }

    // MARK: Leaving

    /// A slow relay holds up no other room, and a leave on its way is waited for before the app quits.
    @Test func anotherRoomIsEnteredWhileTheLeaveIsOnItsWay() async throws {
        let room = try await Room(joined: true)
        await room.service.set(members: ["alice"], ofGroup: "other")
        await room.service.set(holdsEvents: true)
        let joining = Task { await room.model.join(groupID: "other") }
        #expect(await eventually { room.model.joinedGroupID == "other" })

        let quitting = Task { await room.stopObserving() }
        #expect(await eventually { room.model.joinedGroupID == nil })
        let done = Mutex(false)
        let watching = Task {
            await quitting.value
            done.withLock { $0 = true }
        }
        await room.settle()
        #expect(!done.withLock { $0 })
        await room.service.set(holdsEvents: false)
        await watching.value
        await joining.value
        let left = await room.service.sentEvents.filter { $0.kind == CallSignal.leaveKind }.map(\.groupID)
        #expect(left.sorted() == ["other", Self.group].sorted())
    }

    /// A quit that follows a press on Leave finds the room already left, and waits all the same.
    @Test func quittingRightAfterALeaveWaitsForIt() async throws {
        let room = try await Room(joined: true)
        await room.engine.set(holdsStops: true)
        let leaving = Task { await room.model.leave() }
        #expect(await eventually { await room.engine.waitingStops == 1 })
        let done = Mutex(false)
        let quitting = Task {
            await room.stopObserving()
            done.withLock { $0 = true }
        }
        await room.settle()
        #expect(!done.withLock { $0 })
        await room.engine.set(holdsStops: false)
        await quitting.value
        await leaving.value
        #expect(await room.service.sentEvents.map(\.kind) == [CallSignal.joinKind, CallSignal.leaveKind])
    }

    /// Who was in the room stays listed after this device leaves, connected to it or not.
    @Test func thoseInTheRoomStayListedAfterLeaving() async throws {
        let room = try await Room(joined: false)
        await room.receive(.join, from: Self.carol)
        #expect(await eventually { room.model.seen[Self.group]?.map(\.id) == [Self.carol] })
        await room.model.join(groupID: Self.group)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.participants.map(\.id) == [Self.bob] })
        await room.model.leave()
        #expect(Set(room.model.seen[Self.group]?.map(\.id) ?? []) == [Self.bob, Self.carol])
    }

    // MARK: Links that come to nothing

    @Test func anOfferWhoseDeviceLeftMeanwhileIsNotSent() async throws {
        let room = try await Room(joined: true)
        await room.engine.set(holdsOffers: true)
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { await room.engine.offered.count == 1 })
        await room.receive(.leave, from: Self.bob)
        #expect(await eventually { room.model.participants.isEmpty })
        await room.engine.set(holdsOffers: false)
        await room.settle()
        #expect(await room.service.sentEvents.allSatisfy { $0.kind != CallSignal.offerKind })
    }

    @Test func anOfferThatCannotBeMadeFailsTheLink() async throws {
        let room = try await Room(joined: true)
        await room.engine.set(offerFailure: .other("no"))
        await room.receive(.join, from: Self.bob)
        #expect(await eventually { room.model.participants.map(\.link) == [.failed] })
        #expect(await eventually { await room.engine.closed.count == 1 })
    }

    /// One account cannot make a device open any number of links.
    @Test func anAccountGetsLinksToSoManyDevicesOnly() async throws {
        let room = try await Room(joined: true)
        let devices = (0...VoiceRoomModel.maxDevicesPerAccount).map {
            CallPeer(accountID: "bob", sessionID: String(format: "%016x", 0xb00 + $0))
        }
        for device in devices { await room.receive(.join, from: device) }
        await room.settle()
        #expect(room.model.participants.count == VoiceRoomModel.maxDevicesPerAccount)
        // Another account has its own.
        await room.receive(.join, from: Self.carol)
        #expect(await eventually { room.model.participants.count == VoiceRoomModel.maxDevicesPerAccount + 1 })
    }

    @Test func aShareThatBeginsAfterTheRoomWasLeftIsNotShown() async throws {
        let room = try await Room(joined: true)
        await room.engine.set(holdsShares: true)
        let sharing = Task { await room.model.startScreenShare() }
        #expect(await eventually { await room.engine.shareStarts == 1 })
        await room.model.leave()
        await room.engine.set(holdsShares: false)
        await sharing.value
        #expect(!room.model.isSharingScreen && room.model.error == nil)
    }

    @Test func beingPutOutOfTheGroupIsSaid() async throws {
        let room = try await Room(joined: true)
        #expect(!room.model.isPutOut)
        await room.push(.ended)
        #expect(await eventually { room.model.joinedGroupID == nil })
        #expect(room.model.isPutOut)
    }

    /// What a row says of a device, the first that holds.
    @Test func aRowsMarkIsTheFirstThatHolds() {
        var person = VoiceRoomModel.Participant(id: Self.bob, name: nil, isOwnAccount: false, link: nil)
        person.isMuted = true
        #expect(person.mark == nil)
        person.link = .connecting
        #expect(person.mark == .link(.connecting))
        person.link = .connected
        #expect(person.mark == .muted)
        person.isDeafened = true
        #expect(person.mark == .deafened)
        person.isConnectingAgain = true
        #expect(person.mark == .connectingAgain)
    }
}

/// `CallSignal` and an event of the group.
@Suite struct CallSignalBoundTests {
    @Test func anEventOfTheGroupIsBoundedBeforeItIsCompared() {
        let slow = GuestJSONTests.slow
        let offer = { (account: String) in
            #"{"link":"00000000000000f1","sdp":"v=0","session":"00000000000000a0","to":{"account":"\#(account)","session":"00000000000000b0"},"v":1}"#
        }
        for (kind, content, isRead) in [
            (CallSignal.offerKind, offer(String(repeating: "a", count: 64)), true),
            (CallSignal.offerKind, offer(String(repeating: "a", count: 65)), false),
            (CallSignal.offerKind, offer(slow), false),
            (CallSignal.joinKind, #"{"session":"\#(slow)","v":1}"#, false),
            (CallSignal.joinKind, #"{"session":"00000000000000a0","v":1,"\#(slow)":1}"#, true),
        ] {
            let (read, isQuick) = GuestJSONTests.timed { CallSignal.parse(kind: kind, content: content) }
            #expect((read != nil) == isRead && isQuick, "\(content.prefix(20))")
        }
    }
}

private struct Unexpected: Error {}

/// One account's voice room model with its fakes. Events are delivered as the account's own
/// MarmotKit would deliver them.
@MainActor
private struct Room {
    let service = FakeChatService()
    let engine: FakeCallEngine
    let model: VoiceRoomModel
    let me: CallPeer
    let clock = TestClock(Date(timeIntervalSince1970: 1_800_000_000))
    var now: Date { clock.now }
    private let chimed: Chimed
    /// The sounds played so far.
    var chimes: [CallChime] { chimed.all }
    private let observing: Task<Void, Never>

    init(
        account: String = "alice", joined: Bool, canShareScreen: Bool = true,
        pauseCheck: Duration = .seconds(5)
    ) async throws {
        engine = FakeCallEngine(canShareScreen: canShareScreen)
        let clock = self.clock
        let ids = IDs(first: account == "alice" ? 0xa0 : 0xc5)
        me = CallPeer(accountID: account, sessionID: String(format: "%016x", account == "alice" ? 0xa0 : 0xc5))
        var timing = VoiceRoomModel.Timing(maxEventAge: 60, pauseCheck: pauseCheck)
        timing.soundCheck = .milliseconds(5)
        timing.recordCheck = .milliseconds(5)
        timing.speechHolds = .milliseconds(20)
        timing.mutedAfter = .milliseconds(25)
        await service.set(hasRelay: true)
        await service.set(members: ["alice", "bob", "carol"], ofGroup: VoiceRoomTests.group)
        model = VoiceRoomModel(
            account: .test(account), service: service, engine: engine,
            timing: timing, now: { clock.now }, uptime: { clock.uptime }, wait: { try await clock.wait($0) }, makeID: { ids.next() })
        chimed = Chimed(model.choices)
        let model = self.model
        observing = Task { await model.observe() }
        let service = self.service
        let engine = self.engine
        guard await eventually({
            let events = await service.openEventFeeds
            let links = await engine.openFeeds
            let screens = await engine.openScreenFeeds
            return events == 1 && links == 1 && screens == 1
        }) else { throw Unexpected() }
        if joined {
            await model.join(groupID: VoiceRoomTests.group)
            guard model.joinedGroupID == VoiceRoomTests.group else { throw Unexpected() }
        }
    }

    func receive(_ signal: CallSignal, from peer: CallPeer, sentAt: Date? = nil) async {
        let message = GroupMessage(
            id: UUID().uuidString, senderID: peer.accountID, kind: signal.kind,
            content: signal.content(session: peer.sessionID), tags: [], sentAt: sentAt ?? now)
        await service.push(
            event: GroupEvent(accountID: me.accountID, groupID: VoiceRoomTests.group, payload: .message(message)))
    }

    func push(_ payload: GroupEvent.Payload, group: String = VoiceRoomTests.group) async {
        await service.push(event: GroupEvent(accountID: me.accountID, groupID: group, payload: payload))
    }

    /// What closing the app's window does.
    func stopObserving() async {
        observing.cancel()
        await observing.value
    }

    /// The first event of a kind this device sent, once it has sent one.
    func sent(_ kind: UInt64) async -> (session: String, signal: CallSignal)? {
        let service = self.service
        guard await eventually({ await service.sentEvents.contains { $0.kind == kind } }),
            let event = await service.sentEvents.first(where: { $0.kind == kind })
        else { return nil }
        return CallSignal.parse(kind: event.kind, content: event.content)
    }

    /// The session of each join this device sent.
    func joins() async -> [String] {
        await all(CallSignal.joinKind).map(\.session)
    }

    private func all(_ kind: UInt64) async -> [(session: String, signal: CallSignal)] {
        await service.sentEvents.filter { $0.kind == kind }
            .compactMap { CallSignal.parse(kind: $0.kind, content: $0.content) }
    }

    /// The engine's name for the link this device offered to another, once it has.
    func engineLink(to peer: CallPeer) async -> String? {
        let service = self.service
        let prefix = "offer:"
        let find: @Sendable () async -> String? = {
            for event in await service.sentEvents {
                if case .offer(let to, _, let sdp)? = CallSignal.parse(kind: event.kind, content: event.content)?.signal,
                    to == peer, sdp.hasPrefix(prefix)
                {
                    return String(sdp.dropFirst(prefix.count))
                }
            }
            return nil
        }
        guard await eventually({ await find() != nil }) else { return nil }
        return await find()
    }

    /// Links to a device that joins, and gives the engine's name for the link.
    func connect(_ peer: CallPeer) async throws -> String {
        await receive(.join, from: peer)
        guard let link = await engineLink(to: peer) else { throw Unexpected() }
        await engine.emit(.connected, on: link)
        let model = self.model
        guard await eventually({ model.participants.first { $0.id == peer }?.link == .connected }) else {
            throw Unexpected()
        }
        return link
    }

    /// Of each other device, whether its link may come back by itself, and what its sound shows.
    var again: [Bool] { model.participants.map(\.isConnectingAgain) }
    var speaking: [Bool] { model.participants.map(\.isSpeaking) }
    var muted: [Bool] { model.participants.map(\.isMuted) }

    /// Each `here` this device sent.
    func told() async -> [CallSignal] {
        await all(CallSignal.hereKind).map(\.signal)
    }

    /// Lets everything already delivered be handled, before a test claims nothing happened: the
    /// events of the group are waited for, and then what they set off is given a moment.
    func settle() async {
        let (service, model) = (self.service, self.model)
        _ = await eventually { model.eventsHandled >= (await service.pushedEvents) }
        try? await Task.sleep(for: .milliseconds(40))
    }
}

/// Sessions and links in a known order: the first is the device's session.
private final class IDs: @unchecked Sendable {
    private let lock = NSLock()
    private var value: UInt64

    init(first: UInt64) { value = first }

    func next() -> String {
        lock.withLock {
            defer { value += 1 }
            return String(format: "%016llx", value)
        }
    }
}
