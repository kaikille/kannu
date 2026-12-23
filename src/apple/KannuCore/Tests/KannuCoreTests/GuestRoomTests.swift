import Foundation
import Testing

@testable import KannuCore

/// A guest room's rules, against a fake engine and a relay in memory. The device under test
/// has the key made from 2; the other devices are played by the test. Of their keys the one
/// made from 1 ranks lowest, then 2, then 3.
///
/// One test at a time: signing and checking an event takes milliseconds in a debug build, and
/// other suites race timeouts of 30 milliseconds on the main actor these tests share.
@MainActor
@Suite(.serialized) struct GuestRoomTests {
    nonisolated static let hosted = GuestRoomCryptoTests.hosted
    nonisolated static let visited = GuestRoomCryptoTests.visited
    nonisolated static let now = GuestRoomCryptoTests.now
    /// `now` as a mute has it, in milliseconds.
    nonisolated static let nowMs = 1_800_000_000_000

    nonisolated static func key(_ number: UInt8) -> GuestKey {
        GuestKey(secretHex: String(repeating: "0", count: 62) + String(format: "%02x", number))!
    }

    @Test func theKeysRankAsTheTestsAssume() {
        let keys = (1...3).map { Self.key($0).publicKey }
        #expect(keys[0].utf8.lexicographicallyPrecedes(keys[1].utf8))
        #expect(keys[1].utf8.lexicographicallyPrecedes(keys[2].utf8))
    }

    @Test func aDeviceInTheRoomOffersToTheOneThatJoins() async throws {
        let device = try await Device()
        #expect(await device.sent() == [.join(name: "Device")])
        #expect(await device.engine.startCount == 1)
        #expect(device.model.role == .host)
        // The relay hands the device its own join back, which starts nothing.
        await device.settle()
        #expect(await device.engine.offered.isEmpty)

        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Random"))
        let offer = try #require(await device.sent("offer").first)
        guard case .offer(let to, let link, let sdp, let name) = offer else { throw Unexpected() }
        #expect(to == guest.id)
        // For a device that joins after this one and so never gets its join.
        #expect(name == "Device")
        let engineLink = try #require(await device.engine.offered.first)
        #expect(sdp == "offer:\(engineLink)")
        #expect(device.model.participants.map(\.link) == [.connecting])
        #expect(device.model.participants.first?.name == "Random")
        #expect(device.model.participants.first?.isHost == false)

        await guest.say(.answer(to: device.id, link: link, sdp: "the guest's answer"))
        #expect(await eventually { await device.engine.accepted.count == 1 })
        #expect(await device.engine.accepted.first?.answer == "the guest's answer")
        await device.engine.emit(.connected, on: engineLink)
        #expect(await eventually { device.model.participants.map(\.link) == [.connected] })

        // Every event of a host carries the proof that it holds the room's key.
        for event in await device.relay.events where event.pubkey == device.id {
            let proof = try #require(GuestSignal.open(event, in: Self.visited)?.host)
            #expect(Self.visited.isHost(proof, device: device.id))
        }
    }

    @Test func theDeviceThatJoinsAnswersAnOffer() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.offer(to: device.id, link: "00000000000000f1", sdp: "the host's offer"))
        let answer = try #require(await device.sent("answer").first)
        let engineLink = try #require(await device.engine.answered.first?.link)
        #expect(
            answer == .answer(to: host.id, link: "00000000000000f1", sdp: "answer:\(engineLink)", name: "Device"))
        #expect(await device.engine.answered.first?.offer == "the host's offer")
        #expect(await device.engine.offered.isEmpty)
        #expect(device.model.participants.map(\.isHost) == [true])
        // A guest's events carry no proof.
        for event in await device.relay.events where event.pubkey == device.id {
            #expect(GuestSignal.open(event, in: Self.visited)?.host == nil)
        }

        // An offer for another device is not this device's to answer.
        await host.say(.offer(to: Self.key(3).publicKey, link: "00000000000000f2", sdp: "for another"))
        await device.settle()
        #expect(await device.engine.answered.count == 1)
    }

    @Test func whenBothOfferTheOfferOfTheLowerKeyStands() async throws {
        // The device ranks below the other: its offer stands and the other's is dropped.
        let device = try await Device()
        let higher = Other(3, at: device.relay)
        await higher.say(.join(name: "Higher"))
        guard case .offer(_, let link, _, _) = try #require(await device.sent("offer").first) else { throw Unexpected() }
        await higher.say(.offer(to: device.id, link: "00000000000000f1", sdp: "crossing"))
        await device.settle()
        #expect(await device.engine.answered.isEmpty)
        #expect(await device.engine.closed.isEmpty)
        await higher.say(.answer(to: device.id, link: link, sdp: "the answer"))
        #expect(await eventually { await device.engine.accepted.count == 1 })

        // The device ranks above the other: it drops its own offer and answers.
        let second = try await Device()
        let lower = Other(1, at: second.relay)
        await lower.say(.join(name: "Lower"))
        guard case .offer(_, let stale, _, _) = try #require(await second.sent("offer").first) else { throw Unexpected() }
        let dropped = try #require(await second.engine.offered.first)
        await lower.say(.offer(to: second.id, link: "00000000000000f2", sdp: "crossing"))
        let answer = try #require(await second.sent("answer").first)
        guard case .answer(let to, let answered, _, _) = answer else { throw Unexpected() }
        #expect(to == lower.id)
        #expect(answered == "00000000000000f2")
        #expect(await second.engine.closed == [dropped])
        #expect(second.model.participants.count == 1)

        // An answer to the offer it dropped changes nothing.
        await lower.say(.answer(to: second.id, link: stale, sdp: "late"))
        await second.settle()
        #expect(await second.engine.accepted.isEmpty)
    }

    @Test func aHostIsTheDeviceThatProvesIt() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.join(name: "Alice"))
        #expect(await eventually { device.model.participants.map(\.isHost) == [true] })

        // No proof, a proof made for another device, a true signature by another key, and
        // the room's key named over that signature.
        let stranger = Other(3, at: device.relay)
        let otherKey = GuestKey()
        let message = try #require(GuestRoom.hostMessage(roomID: Self.hosted.id, device: stranger.id))
        let signature = try #require(otherKey.signature(over: message)).hex
        let forgeries: [GuestHostProof?] = [
            nil, Self.hosted.hostProof(for: host.id), GuestHostProof(key: otherKey.publicKey, sig: signature),
            GuestHostProof(key: Self.hosted.key!.publicKey, sig: signature),
        ]
        for forged in forgeries {
            await stranger.say(.join(name: "Alice"), host: forged)
            await stranger.say(.mute(device: device.id, on: true, at: Self.nowMs), host: forged)
            await stranger.say(.remove(device: device.id), host: forged)
            await stranger.say(.end, host: forged)
        }
        await device.settle()
        #expect(device.model.room != nil)
        #expect(device.model.isSilenced == false)
        #expect(device.model.ending == nil)
        #expect(device.model.participants.first { $0.id == stranger.id }?.isHost == false)
        #expect(device.model.participants.first { $0.id == host.id }?.isHost == true)
    }

    @Test func aHostPutsAGuestOutAndNobodyElseDoes() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        let stranger = Other(4, at: device.relay)
        let host = Other(1, at: device.relay, host: true)
        await guest.say(.join(name: "Guest"))
        await stranger.say(.join(name: "Stranger"))
        await host.say(.join(name: "Host"))
        #expect(await eventually { device.model.participants.count == 3 })
        let toGuest = try #require(await device.engineLink(to: guest.id))

        // A guest removes nobody, and nobody removes a host.
        await stranger.say(.remove(device: guest.id))
        await host.say(.remove(device: device.id))
        await stranger.say(.remove(device: host.id))
        await device.settle()
        #expect(device.model.participants.count == 3)
        #expect(device.model.room != nil)
        #expect(await device.engine.closed.isEmpty)

        await host.say(.remove(device: guest.id))
        #expect(await eventually { await device.engine.closed == [toGuest] })
        #expect(device.model.participants.map(\.id).contains(guest.id) == false)

        // Nothing the removed device sends is acted on from then on.
        await guest.say(.join(name: "Guest"))
        await guest.say(.offer(to: device.id, link: "00000000000000f1", sdp: "again"))
        await device.settle()
        #expect(await device.engine.answered.isEmpty)
        #expect(await device.engine.offered.count == 3)
        #expect(device.model.participants.count == 2)

        // The device, a host, puts the other guest out itself.
        let toStranger = try #require(await device.engineLink(to: stranger.id))
        await device.model.remove(stranger.id)
        #expect(await device.sent("remove") == [.remove(device: stranger.id)])
        #expect(await eventually { await device.engine.closed.contains(toStranger) })
        #expect(device.model.participants.map(\.id) == [host.id])
        // Never a host.
        await device.model.remove(host.id)
        #expect(await device.sent("remove").count == 1)
        #expect(device.model.participants.map(\.id) == [host.id])
    }

    @Test func aRemovedDeviceLeavesAndSaysSo() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.join(name: "Host"))
        #expect(await eventually { await device.engine.offered.count == 1 })
        await host.say(.remove(device: device.id))
        #expect(await eventually { device.model.room == nil })
        #expect(device.model.ending == .removed)
        #expect(device.model.participants.isEmpty)
        #expect(await eventually { await device.engine.stopCount == 1 })
        #expect(await device.count("leave") == 0)
        #expect(await eventually { await device.relay.subscriberCount == 0 })

        // It may join anew, as another device.
        await device.model.join(Self.visited, as: .guest, name: "Device")
        #expect(device.model.room != nil)
        #expect(device.model.ending == nil)
    }

    @Test func aHostSilencesAGuestAndNobodyElseDoes() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        let stranger = Other(4, at: device.relay)
        let host = Other(1, at: device.relay, host: true)
        await guest.say(.join(name: "Guest"))
        await stranger.say(.join(name: "Stranger"))
        await host.say(.join(name: "Host"))
        let toGuest = try #require(await device.engineLink(to: guest.id))
        let toHost = try #require(await device.engineLink(to: host.id))

        await stranger.say(.mute(device: guest.id, on: true, at: Self.nowMs))
        await host.say(.mute(device: device.id, on: true, at: Self.nowMs))
        await stranger.say(.mute(device: host.id, on: true, at: Self.nowMs))
        await guest.say(.mute(device: host.id, on: true, at: Self.nowMs), host: Self.hosted.hostProof(for: host.id))
        await device.settle()
        #expect(await device.engine.playing.isEmpty)
        #expect(device.model.isSilenced == false)
        #expect(device.model.participants.allSatisfy { !$0.isSilenced })

        await host.say(.mute(device: guest.id, on: true, at: Self.nowMs - 2))
        #expect(await eventually { await device.engine.playing == [toGuest: false] })
        #expect(device.model.participants.first { $0.id == guest.id }?.isSilenced == true)
        // The link stays.
        #expect(await device.engine.closed.isEmpty)
        await host.say(.mute(device: guest.id, on: false, at: Self.nowMs - 1))
        #expect(await eventually { await device.engine.playing == [toGuest: true] })
        #expect(device.model.participants.first { $0.id == guest.id }?.isSilenced == false)

        // The device, a host, does it itself, and never to a host.
        await device.model.setSilenced(true, device: guest.id)
        #expect(await device.sent("mute") == [.mute(device: guest.id, on: true, at: Self.nowMs)])
        #expect(await eventually { await device.engine.playing == [toGuest: false] })
        await device.model.setSilenced(true, device: host.id)
        await device.settle()
        #expect(await device.sent("mute").count == 1)
        #expect(await device.engine.playing[toHost] == nil)

        // A link to a silenced device that is opened anew plays nothing either.
        guard case .offer(_, let link, _, _) = try #require(await device.sent("offer").first { $0.isOffer(to: guest.id) })
        else { throw Unexpected() }
        await guest.say(.answer(to: device.id, link: link, sdp: "the answer"))
        #expect(await eventually { await device.engine.accepted.count == 1 })
        await guest.say(.offer(to: device.id, link: "00000000000000f1", sdp: "anew"))
        #expect(await eventually { await device.engine.answered.count == 1 })
        let anew = try #require(await device.engine.answered.first?.link)
        #expect(await eventually { await device.engine.playing[anew] == false })
    }

    @Test func aSilencedGuestIsToldSo() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.mute(device: device.id, on: true, at: Self.nowMs))
        #expect(await eventually { device.model.isSilenced })
        await host.say(.mute(device: device.id, on: false, at: Self.nowMs + 1))
        #expect(await eventually { !device.model.isSilenced })
        // A guest silences and removes nobody.
        await device.model.setSilenced(true, device: Self.key(3).publicKey)
        await device.model.remove(Self.key(3).publicKey)
        await device.model.end()
        await device.settle()
        #expect(await device.count("mute") == 0)
        #expect(await device.count("remove") == 0)
        #expect(await device.count("end") == 0)
        #expect(device.model.room != nil)
    }

    @Test func aHostEndsTheRoomAndNobodyElseDoes() async throws {
        let device = try await Device(role: .guest)
        let stranger = Other(3, at: device.relay)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.join(name: "Host"))
        await stranger.say(.end)
        await device.settle()
        #expect(device.model.room != nil)

        await host.say(.end)
        #expect(await eventually { device.model.room == nil })
        #expect(device.model.ending == .ended)
        #expect(await eventually { await device.engine.stopCount == 1 })
        #expect(await device.count("leave") == 0)
        // It takes no further event of the room.
        #expect(await eventually { await device.relay.subscriberCount == 0 })
        await host.say(.offer(to: device.id, link: "00000000000000f1", sdp: "after the end"))
        await device.settle()
        #expect(await device.engine.answered.isEmpty)
    }

    @Test func theLastHostEndsTheRoomWhenItLeaves() async throws {
        // Alone with a guest, the host's leave is an end.
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.count == 1 })
        #expect(await device.model.leave())
        #expect(await device.sent().last == .end)
        #expect(await device.count("leave") == 0)
        #expect(device.model.room == nil)
        #expect(device.model.ending == nil)
        #expect(await device.engine.stopCount == 1)

        // With another host in the room it only leaves.
        let second = try await Device()
        let host = Other(1, at: second.relay, host: true)
        await host.say(.join(name: "Host"))
        #expect(await eventually { second.model.participants.map(\.isHost) == [true] })
        #expect(await second.model.leave() == false)
        #expect(await second.sent().last == .leave)
        #expect(await second.count("end") == 0)

        // A host whose link failed is not in the room for this.
        let third = try await Device(connectTimeout: .milliseconds(30))
        let lost = Other(1, at: third.relay, host: true)
        await lost.say(.join(name: "Host"))
        #expect(await eventually { third.model.participants.map(\.link) == [.failed] })
        #expect(await third.model.leave())
        #expect(await third.sent().last == .end)

        // Ending says end whoever is there, and a guest only ever leaves.
        let fourth = try await Device()
        await Other(1, at: fourth.relay, host: true).say(.join(name: "Host"))
        #expect(await eventually { fourth.model.participants.count == 1 })
        await fourth.model.end()
        #expect(await fourth.sent().last == .end)
        let fifth = try await Device(role: .guest)
        #expect(await fifth.model.leave() == false)
        #expect(await fifth.sent().last == .leave)
    }

    @Test func aHostKnowsWhetherItsLeaveEndsTheRoom() async throws {
        let device = try await Device(role: nil)
        #expect(device.model.leavingEndsRoom == false)
        await device.relay.set(holds: true)
        let joining = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.waiting == 1 })
        #expect(device.model.leavingEndsRoom == false)
        await device.relay.set(holds: false)
        await joining.value
        #expect(device.model.leavingEndsRoom)

        // A guest changes nothing, another host does while its link has not failed.
        await Other(3, at: device.relay).say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.count == 1 })
        #expect(device.model.leavingEndsRoom)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.join(name: "Host"))
        let link = try #require(await device.engineLink(to: host.id))
        #expect(device.model.leavingEndsRoom == false)
        await device.engine.emit(.failed, on: link)
        #expect(await eventually { device.model.leavingEndsRoom })
        await device.engine.emit(.connected, on: link)
        #expect(await eventually { device.model.leavingEndsRoom == false })
        await host.say(.leave)
        #expect(await eventually { device.model.leavingEndsRoom })

        let guest = try await Device(role: .guest)
        #expect(guest.model.leavingEndsRoom == false)
    }

    @Test func leavingEndsAJoinUnderWayAndNotTheRoom() async throws {
        let device = try await Device(role: nil)
        await device.engine.set(holdsStarts: true)
        let first = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.engine.waitingStarts == 1 })
        let early = Task { await device.model.leave() }
        #expect(await eventually { device.model.isJoining == false })
        await device.engine.set(holdsStarts: false)
        await first.value
        #expect(await early.value == false)
        #expect(device.model.room == nil)
        #expect(await device.engine.isOn == false)
        #expect(await device.relay.events.isEmpty)

        // No relay took the join yet: the device leaves, and ends no room it has not entered.
        await device.relay.set(holds: true)
        let second = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.waiting == 1 })
        #expect(await device.engine.isOn)
        let late = Task { await device.model.leave() }
        #expect(await eventually { await device.relay.waiting == 2 })
        #expect(await device.engine.isOn == false)
        #expect(device.model.room == nil)
        await device.relay.set(holds: false)
        await second.value
        #expect(await late.value == false)
        let signals = await device.relay.events.compactMap { GuestSignal.open($0, in: Self.visited)?.signal }
        #expect(signals.contains(.leave))
        #expect(signals.contains(.end) == false)
        #expect(await eventually { await device.relay.subscriberCount == 0 })

        // Nor is a join the relays refuse after that a fault to show.
        await device.relay.set(holds: true)
        let third = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.waiting == 1 })
        let last = Task { await device.model.leave() }
        #expect(await eventually { await device.relay.waiting == 2 })
        await device.relay.set(refuses: true)
        await device.relay.set(holds: false)
        await third.value
        _ = await last.value
        #expect(device.model.error == nil)
    }

    @Test func aJoinThatFailsAfterItWasLeftLeavesTheNextRoomAlone() async throws {
        let device = try await Device(role: nil)
        // The relay holds the first join and its leave, and takes the second join.
        await device.relay.hold(1..<3)
        let first = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.waiting == 1 })
        let leaving = Task { await device.model.leave() }
        #expect(await eventually { await device.relay.waiting == 2 })
        let next = await GuestRoom.make()
        await device.model.join(next, as: .host, name: "Device")
        await device.relay.set(refuses: true)
        await device.relay.set(holds: false)
        await first.value
        _ = await leaving.value
        #expect(device.model.room == next)
        #expect(await device.engine.isOn)
        #expect(device.model.error == nil)
    }

    @Test func aTransportThatOpensAfterTheRoomWasLeftIsClosed() async throws {
        let device = try await Device(role: nil)
        await device.relay.set(holdsOpening: true)
        let joining = Task { await device.model.join(Self.hosted, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.opening == 1 })
        await device.model.leave()
        await device.relay.set(holdsOpening: false)
        await joining.value
        #expect(await device.relay.subscriberCount == 0)
        let signals = await device.relay.events.compactMap { GuestSignal.open($0, in: Self.visited)?.signal }
        #expect(signals.contains { if case .join = $0 { true } else { false } } == false)
    }

    @Test func leavingEndsAMoveToAnotherRoom() async throws {
        let device = try await Device()
        let other = await GuestRoom.make()
        // The move waits for the relay to take the first room's end.
        await device.relay.set(holds: true)
        let moving = Task { await device.model.join(other, as: .host, name: "Device") }
        #expect(await eventually { await device.relay.waiting == 1 })
        await device.model.leave()
        await device.relay.set(holds: false)
        await moving.value
        #expect(device.model.room == nil)
        #expect(await device.engine.isOn == false)
        #expect(await device.engine.startCount == 1)
    }

    @Test func aDeviceThatWasPausedSaysItsJoinAgain() async throws {
        let device = try await Device(pauseCheck: .milliseconds(10))
        await device.clock.pass(60)
        await device.settle()
        #expect(await device.count("join") == 1)

        // Right after a pause the relays may not be connected yet.
        await device.relay.set(refuses: true)
        await device.clock.pass(61)
        await device.settle()
        #expect(device.model.room != nil)
        #expect(device.model.error == nil)
        await device.relay.set(refuses: false)
        #expect(await eventually { await device.count("join") == 2 })
        await device.settle()
        #expect(await device.sent("join") == [.join(name: "Device"), .join(name: "Device")])

        // While every link lives it says nothing.
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"), at: device.clock.now)
        let link = try #require(await device.engineLink(to: guest.id))
        await device.engine.emit(.connected, on: link)
        #expect(await eventually { device.model.participants.map(\.link) == [.connected] })
        await device.clock.pass(61)
        await device.settle()
        #expect(await device.count("join") == 2)
        await device.engine.emit(.failed, on: link)
        #expect(await eventually { await device.count("join") == 3 })

        // A new link that lives does not make up for a dead one.
        let second = Other(4, at: device.relay)
        await second.say(.join(name: "Second"), at: device.clock.now)
        let new = try #require(await device.engineLink(to: second.id))
        await device.engine.emit(.connected, on: new)
        #expect(await eventually { Set(device.model.participants.map(\.link)) == [.failed, .connected] })
        await device.clock.pass(61)
        #expect(await eventually { await device.count("join") == 4 })

        await device.model.leave()
        device.clock.advance(by: 61)
        await device.settle()
        #expect(await device.count("join") == 4)
    }

    @Test func aSecondJoinReplacesOnlyADeadLink() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        let link = try #require(await device.engineLink(to: guest.id))
        await device.engine.emit(.connected, on: link)
        #expect(await eventually { device.model.participants.map(\.link) == [.connected] })
        // An event is taken once, so a second join is another event.
        await guest.say(.join(name: "Guest"), at: Self.now.addingTimeInterval(1))
        await device.settle()
        #expect(await device.engine.offered == [link])

        await device.engine.emit(.failed, on: link)
        #expect(await eventually { device.model.participants.map(\.link) == [.failed] })
        await guest.say(.join(name: "Guest"), at: Self.now.addingTimeInterval(2))
        #expect(await eventually { await device.engine.offered.count == 2 })
        #expect(await eventually { await device.engine.closed == [link] })
        #expect(device.model.participants.map(\.link) == [.connecting])
        #expect(device.model.participants.map(\.name) == ["Guest"])

        // Nor does one that lost its packets count, before WebRTC gives it up.
        let second = try #require(await device.engine.offered.last)
        await device.engine.emit(.connected, on: second)
        await device.engine.emit(.connecting, on: second)
        await device.settle()
        await guest.say(.join(name: "Guest"), at: Self.now.addingTimeInterval(3))
        #expect(await eventually { await device.engine.offered.count == 3 })
        #expect(await eventually { await device.engine.closed == [link, second] })
    }

    @Test func aGuestLeavesWhenNoHostIsThere() async throws {
        // Nobody answers under the code of a room that has ended or not begun.
        let device = try await Device(role: .guest, hostlessTimeout: .milliseconds(800))
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        let toGuest = try #require(await device.engineLink(to: guest.id))
        await device.engine.emit(.connected, on: toGuest)
        #expect(await eventually { device.model.room == nil })
        #expect(device.model.ending == .over)
        #expect(await eventually { await device.sent().last == .leave })
        #expect(await eventually { await device.engine.stopCount == 1 })
    }

    @Test func aGuestStaysWhileAHostIsConnectedAndCountsFromItsLoss() async throws {
        let device = try await Device(role: .guest, hostlessTimeout: .milliseconds(500))
        let host = Other(1, at: device.relay, host: true)
        await host.say(.join(name: "Host"))
        let toHost = try #require(await device.engineLink(to: host.id))
        await device.engine.emit(.connected, on: toHost)
        #expect(await eventually { device.model.participants.map(\.link) == [.connected] })
        try await Task.sleep(for: .milliseconds(800))
        #expect(device.model.room != nil)

        let lostAt = ContinuousClock.now
        await host.say(.leave)
        #expect(await eventually { device.model.room == nil })
        #expect(ContinuousClock.now - lostAt >= .milliseconds(500))
        #expect(device.model.ending == .over)
    }

    @Test func aDeviceKeepsLinksToEightOthers() async throws {
        let device = try await Device(connectTimeout: .seconds(30))
        let others = (10..<18).map { Other(UInt8($0), at: device.relay) }
        for other in others { await other.say(.join(name: "Guest")) }
        #expect(await eventually { await device.engine.offered.count == 8 })
        #expect(device.model.participants.count == 8)

        let ninth = Other(30, at: device.relay)
        await ninth.say(.join(name: "Ninth"))
        await ninth.say(.offer(to: device.id, link: "00000000000000f1", sdp: "one too many"))
        await device.settle()
        #expect(await device.engine.offered.count == 8)
        #expect(await device.engine.answered.isEmpty)
        #expect(device.model.participants.count == 8)

        // A place comes free when a device leaves.
        await others[0].say(.leave)
        await ninth.say(.join(name: "Ninth"), at: Self.now.addingTimeInterval(1))
        #expect(await eventually { await device.engine.offered.count == 9 })
        #expect(device.model.participants.contains { $0.id == ninth.id })
    }

    @Test func eventsBeyondSixtySecondsStartNothing() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        let guest = Other(3, at: device.relay)
        await host.say(.join(name: "Host"), at: Self.now.addingTimeInterval(-61))
        await guest.say(.join(name: "Guest"), at: Self.now.addingTimeInterval(61))
        await host.say(.offer(to: device.id, link: "00000000000000f1", sdp: "old"), at: Self.now.addingTimeInterval(-61))
        // However new its decision is.
        await host.say(
            .mute(device: device.id, on: true, at: Self.nowMs + 3_600_000), at: Self.now.addingTimeInterval(-61))
        await host.say(.remove(device: device.id), at: Self.now.addingTimeInterval(61))
        await host.say(.end, at: Self.now.addingTimeInterval(-61))
        await device.settle()
        #expect(await device.engine.offered.isEmpty)
        #expect(await device.engine.answered.isEmpty)
        #expect(device.model.participants.isEmpty)
        #expect(device.model.isSilenced == false)
        #expect(device.model.room != nil)

        await host.say(.join(name: "Host"), at: Self.now.addingTimeInterval(-59))
        #expect(await eventually { await device.engine.offered.count == 1 })
        // The 60 seconds count from the event's time, never from its decision's, and the decision
        // of the old event is not held against this one.
        await host.say(
            .mute(device: device.id, on: true, at: Self.nowMs - 3_600_000), at: Self.now.addingTimeInterval(59))
        #expect(await eventually { device.model.isSilenced })
    }

    @Test func aDeviceThatLeavesIsDroppedAndItsLateJoinIgnored() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        let engineLink = try #require(await device.engineLink(to: guest.id))

        // A leave counts however old it is.
        await guest.say(.leave, at: Self.now.addingTimeInterval(-3600))
        #expect(await eventually { await device.engine.closed == [engineLink] })
        #expect(device.model.participants.isEmpty)

        // Relays keep no order: the join may arrive after the leave.
        await guest.say(.join(name: "Guest"), at: Self.now.addingTimeInterval(1))
        await guest.say(.offer(to: device.id, link: "00000000000000f1", sdp: "late"))
        await device.settle()
        #expect(await device.engine.offered.count == 1)
        #expect(await device.engine.answered.isEmpty)
    }

    @Test func anyFreshEventShowsItsSenderIsInTheRoom() async throws {
        // The other's join never arrived, its answer to a third device did.
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.answer(to: Self.key(1).publicKey, link: "00000000000000f1", sdp: "for another"))
        guard case .offer(let to, _, _, _) = try #require(await device.sent("offer").first) else { throw Unexpected() }
        #expect(to == guest.id)
        #expect(await device.engine.accepted.isEmpty)
        // No join, no name.
        #expect(device.model.participants.first?.name == nil)
    }

    /// An event's time is whatever its sender wrote.
    @Test func anEventOfAnyTimeIsReadWithoutACrash() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        for time in [Int.min, Int.max] { await guest.say(.join(name: "Guest"), createdAt: time) }
        await device.settle()
        #expect(await device.relay.events.count == 3)
        #expect(await device.engine.offered.isEmpty)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { await device.engine.offered.count == 1 })
    }

    @Test func whatDoesNotDecryptOrParseIsIgnored() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        // The room's id under another room's key, as someone without the code would write it.
        let elsewhere = GuestRoomCryptoTests.elsewhere
        let sealed = try #require(GuestSignal.join(name: "Guest").sealed(in: elsewhere, by: guest.key, host: nil, at: Self.now))
        let event = try #require(
            GuestRoomEvent(content: sealed.content, roomID: Self.hosted.id, key: guest.key, at: Self.now))
        try await device.relay.carry(event)
        // An event whose signature does not hold never reaches the device.
        var unsigned = try #require(GuestSignal.join(name: "Guest").sealed(in: Self.visited, by: guest.key, host: nil, at: Self.now))
        unsigned.sig = String(repeating: "0", count: 128)
        try await device.relay.carry(unsigned)
        await device.settle()
        #expect(await device.engine.offered.isEmpty)
        #expect(device.model.participants.isEmpty)
    }

    @Test func aLinkThatDoesNotConnectInTimeFails() async throws {
        let device = try await Device(connectTimeout: .milliseconds(30))
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.map(\.link) == [.failed] })
        #expect(await eventually { await device.engine.closed.count == 1 })

        // The other offering anew replaces the failed link.
        await guest.say(.offer(to: device.id, link: "00000000000000f1", sdp: "again"))
        #expect(await eventually { await device.engine.answered.count == 1 })
        let engineLink = try #require(await device.engine.answered.first?.link)
        await device.engine.emit(.connected, on: engineLink)
        #expect(await eventually { device.model.participants.map(\.link) == [.connected] })
    }

    @Test func nobodyJoinsWithoutARelayOrTheMicrophone() async throws {
        let device = try await Device(role: nil)
        await device.relay.set(refuses: true)
        await device.model.join(Self.hosted, as: .host, name: "Device")
        #expect(device.model.room == nil)
        #expect(device.model.error == .guestRelaysUnreachable)
        #expect(await device.engine.stopCount == 1)
        #expect(await eventually { await device.relay.subscriberCount == 0 })

        let second = try await Device(role: nil)
        await second.engine.set(startFailure: .microphoneDenied)
        await second.model.join(Self.hosted, as: .host, name: "Device")
        #expect(second.model.room == nil)
        #expect(second.model.error == .microphoneDenied)
        #expect(await second.relay.events.isEmpty)

        // Without the room's key a device is no host.
        let third = try await Device(role: nil)
        await third.model.join(Self.visited, as: .host, name: "Device")
        #expect(third.model.room == nil)
        #expect(await third.engine.startCount == 0)
    }

    @Test func leavingSaysSoAndJoiningAgainIsANewDevice() async throws {
        let device = try await Device(role: .guest)
        await device.model.setMuted(true)
        #expect(device.model.isMuted)
        #expect(await device.engine.isMuted)
        await device.model.leave()
        #expect(device.model.room == nil)
        #expect(device.model.isMuted == false)
        #expect(await device.sent() == [.join(name: "Device"), .leave])
        #expect(await device.engine.stopCount == 1)

        await device.model.join(Self.visited, as: .guest, name: String(repeating: "x", count: 40))
        let keys = Set(await device.relay.events.map(\.pubkey))
        #expect(keys.count == 2)
        #expect(device.model.deviceKey != device.id)
        // A name is cut to what an event may carry.
        let last = try #require(await device.relay.events.last)
        #expect(GuestSignal.open(last, in: Self.visited)?.signal == .join(name: String(repeating: "x", count: 32)))
    }

    /// A host and a guest, each with the model, on one relay.
    @Test func aHostAndAGuestMeetAndTheHostEndsTheRoom() async throws {
        let relay = FakeGuestRelay()
        let host = try await Device(1, relay: relay)
        let guest = try await Device(3, role: .guest, relay: relay)
        // The host, already in the room, offers; the guest answers.
        #expect(await eventually { await host.engine.offered.count == 1 })
        #expect(await eventually { await guest.engine.answered.count == 1 })
        #expect(await eventually { await host.engine.accepted.count == 1 })
        #expect(await guest.engine.offered.isEmpty)
        #expect(host.model.participants.map(\.name) == ["Device"])
        #expect(host.model.participants.map(\.isHost) == [false])
        #expect(guest.model.participants.map(\.isHost) == [true])
        // The host's join was sent before the guest listened: its name came with its offer.
        #expect(guest.model.participants.map(\.name) == ["Device"])

        await host.model.setSilenced(true, device: guest.id)
        #expect(await eventually { guest.model.isSilenced })
        await host.model.end()
        #expect(await eventually { guest.model.room == nil })
        #expect(guest.model.ending == .ended)
        #expect(host.model.room == nil)
    }

    @Test func aDeviceTakesANameFromAnOfferAsFromAJoin() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        await host.say(.offer(to: device.id, link: "00000000000000f1", sdp: "the host's offer", name: "Alice"))
        #expect(await eventually { device.model.participants.map(\.name) == ["Alice"] })

        // An app built before names in offers sends none, which takes no name away.
        await host.say(.offer(to: device.id, link: "00000000000000f2", sdp: "anew"))
        #expect(await eventually { await device.engine.answered.count == 2 })
        #expect(device.model.participants.map(\.name) == ["Alice"])
        await host.say(.offer(to: Self.key(3).publicKey, link: "00000000000000f4", sdp: "for another", name: ""))
        await device.settle()
        #expect(device.model.participants.map(\.name) == ["Alice"])
        // The latest join or offer gives the name, an offer to another device too.
        await host.say(.offer(to: Self.key(3).publicKey, link: "00000000000000f3", sdp: "for another", name: "Alicia"))
        #expect(await eventually { device.model.participants.map(\.name) == ["Alicia"] })
        await host.say(.join(name: "Alice"))
        #expect(await eventually { device.model.participants.map(\.name) == ["Alice"] })
        #expect(await device.engine.answered.count == 2)
    }

    @Test func aDeviceTakesANameFromAnAnswerAsFromAnOffer() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        // An answer to another device too.
        await host.say(.answer(to: Self.key(4).publicKey, link: "00000000000000f1", sdp: "for another", name: "Alice"))
        #expect(await eventually { device.model.participants.map(\.name) == ["Alice"] })

        // One without a name takes none away.
        guard case .offer(_, let link, _, _)? = await device.sent("offer").first else { throw Unexpected() }
        await host.say(.answer(to: device.id, link: link, sdp: "the answer"))
        #expect(await eventually { await device.engine.accepted.count == 1 })
        #expect(device.model.participants.map(\.name) == ["Alice"])
        await host.say(.offer(to: Self.key(4).publicKey, link: "00000000000000f2", sdp: "for another", name: "Alicia"))
        #expect(await eventually { device.model.participants.map(\.name) == ["Alicia"] })
    }

    /// The host still gathers its offer when the newcomer, whose key is the lower one, hears the
    /// host repeat a mute and offers itself. The host answers and sends no offer.
    @Test func aNewcomerThatOffersFirstLearnsTheHostsNameFromItsAnswer() async throws {
        let relay = FakeGuestRelay()
        let host = try await Device(2, relay: relay)
        let guest = try await Device(3, role: .guest, relay: relay)
        #expect(await eventually { await host.engine.accepted.count == 1 })
        await host.model.setSilenced(true, device: guest.id)

        await host.engine.set(holdsOffers: true)
        let late = try await Device(1, role: .guest, relay: relay)
        #expect(await eventually { late.model.participants.first { $0.id == host.id }?.name == "Device" })
        #expect(await host.count("answer") == 1)
        await host.engine.set(holdsOffers: false)
        await host.settle()
        #expect(await host.sent("offer").contains { $0.isOffer(to: late.id) } == false)
    }

    @Test func theNewestDecisionStandsInWhateverOrderItArrives() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        let host = Other(1, at: device.relay, host: true)
        let second = Other(4, at: device.relay, host: true)
        await guest.say(.join(name: "Guest"))
        let toGuest = try #require(await device.engineLink(to: guest.id))
        let isSilenced = { device.model.participants.first { $0.id == guest.id }?.isSilenced }

        // The lift arrives before the older mute, which another host decided.
        await second.say(.mute(device: guest.id, on: false, at: Self.nowMs + 1))
        await host.say(.mute(device: guest.id, on: true, at: Self.nowMs))
        await device.settle()
        #expect(isSilenced() == false)
        #expect(await device.engine.playing[toGuest] != false)

        // Of two at the same moment silenced stands, whichever comes first.
        await host.say(.mute(device: guest.id, on: true, at: Self.nowMs + 1))
        #expect(await eventually { await device.engine.playing[toGuest] == false })
        #expect(isSilenced() == true)
        await second.say(.mute(device: guest.id, on: false, at: Self.nowMs + 1))
        await device.settle()
        #expect(isSilenced() == true)
        #expect(await device.engine.playing[toGuest] == false)

        await second.say(.mute(device: guest.id, on: false, at: Self.nowMs + 2))
        #expect(await eventually { await device.engine.playing[toGuest] == true })
        #expect(isSilenced() == false)
    }

    @Test func aGuestShowsTheNewestDecisionAboutItself() async throws {
        let device = try await Device(role: .guest)
        let host = Other(1, at: device.relay, host: true)
        let second = Other(4, at: device.relay, host: true)
        await second.say(.mute(device: device.id, on: false, at: Self.nowMs + 1))
        await host.say(.mute(device: device.id, on: true, at: Self.nowMs))
        await device.settle()
        #expect(device.model.isSilenced == false)
        await host.say(.mute(device: device.id, on: true, at: Self.nowMs + 1))
        #expect(await eventually { device.model.isSilenced })
        await second.say(.mute(device: device.id, on: false, at: Self.nowMs + 1))
        await device.settle()
        #expect(device.model.isSilenced)
    }

    /// Three devices, each with the model, on one relay.
    @Test func aDeviceThatJoinsAfterAMuteLearnsOfIt() async throws {
        let relay = FakeGuestRelay()
        let host = try await Device(1, relay: relay)
        let guest = try await Device(3, role: .guest, relay: relay)
        #expect(await eventually { await host.engine.accepted.count == 1 })
        await host.model.setSilenced(true, device: guest.id)
        #expect(await eventually { guest.model.isSilenced })

        let late = try await Device(2, role: .guest, relay: relay)
        #expect(await eventually { late.model.participants.first { $0.id == guest.id }?.isSilenced == true })
        #expect(late.model.participants.first { $0.id == host.id }?.isSilenced == false)
        let answered = { () async -> String? in
            for case .answer(guest.id, _, let sdp, _) in await late.sent("answer") {
                return String(sdp.dropFirst("answer:".count))
            }
            return nil
        }
        #expect(await eventually { await answered() != nil })
        let toGuest = try #require(await answered())
        #expect(await late.engine.playing == [toGuest: false])
        #expect(guest.model.isSilenced)
    }

    @Test func aHostSaysItsDecisionsAgainToADeviceThatJoins() async throws {
        let device = try await Device()
        let host = Other(1, at: device.relay, host: true)
        let silenced = Other(3, at: device.relay)
        let heard = Other(4, at: device.relay)
        let removed = Other(5, at: device.relay)
        let left = Other(6, at: device.relay)
        let late = Other(7, at: device.relay)
        let never = Other(8, at: device.relay)
        await host.say(.join(name: "Host"))
        for guest in [silenced, heard, removed, left] { await guest.say(.join(name: "Guest")) }
        #expect(await eventually { device.model.participants.count == 5 })

        // Another host's decisions of an hour ago, which this one holds as its own.
        let decisions: [GuestSignal] = [
            .mute(device: silenced.id, on: true, at: Self.nowMs - 3_600_000),
            .mute(device: heard.id, on: false, at: Self.nowMs - 3_599_000),
            .mute(device: late.id, on: true, at: Self.nowMs - 3_598_000),
        ]
        for decision in decisions { await host.say(decision) }
        for guest in [removed, left, never] { await host.say(.mute(device: guest.id, on: true, at: Self.nowMs)) }
        await host.say(.remove(device: removed.id))
        await left.say(.leave)
        #expect(await eventually { device.model.participants.count == 3 })
        #expect(await device.count("mute") == 0)

        // Of the devices in the room, the one that joins included, each with the moment it was
        // decided: with a later one it would pass for a newer decision.
        await late.say(.join(name: "Late"))
        #expect(await eventually { await device.count("mute") == 3 })
        await device.settle()
        let said = await device.sent("mute")
        #expect(said.count == 3)
        for decision in decisions { #expect(said.contains(decision)) }
        // Each is an event of now: one of an hour ago would be dropped as too old.
        for event in await device.relay.events where event.pubkey == device.id {
            #expect(event.createdAt == 1_800_000_000)
        }
        // Once for each device, however often it says that it joins.
        await late.say(.join(name: "Late"))
        await device.settle()
        #expect(await device.count("mute") == 3)
        let toLate = try #require(await device.engineLink(to: late.id))
        #expect(await device.engine.playing[toLate] == false)

        // A guest says nobody's decisions.
        let visitor = try await Device(role: .guest)
        let other = Other(3, at: visitor.relay)
        await Other(1, at: visitor.relay, host: true).say(.mute(device: other.id, on: true, at: Self.nowMs))
        await other.say(.join(name: "Guest"))
        #expect(await eventually { visitor.model.participants.first { $0.id == other.id }?.isSilenced == true })
        await visitor.settle()
        #expect(await visitor.count("mute") == 0)
    }

    @Test func aHostSaysItsDecisionsAgainToADeviceThatComesBack() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        let paused = Other(4, at: device.relay)
        for other in [guest, paused] { await other.say(.join(name: "Guest")) }
        let link = try #require(await device.engineLink(to: paused.id))
        #expect(await eventually { device.model.participants.count == 2 })
        let state = { device.model.participants.first { $0.id == paused.id }?.link }
        await device.engine.emit(.connected, on: link)
        #expect(await eventually { state() == .connected })
        await device.model.setSilenced(true, device: guest.id)
        let decision = try #require(await device.sent("mute").first)

        // While its link lives it hears the decision once, by the mute itself or at its join.
        await paused.say(.join(name: "Guest"))
        await device.settle()
        #expect(await device.sent("mute") == [decision])

        // One that comes back after a pause may have missed it.
        await device.engine.emit(.failed, on: link)
        #expect(await eventually { state() == .failed })
        await paused.say(.join(name: "Guest"))
        #expect(await eventually { await device.count("mute") == 2 })
        await paused.say(.join(name: "Guest"))
        await device.settle()
        #expect(await device.sent("mute") == [decision, decision])
    }

    /// The host's clock is 20 seconds behind, so that another host's lift, whose clock is 50
    /// ahead, is too far off for it alone.
    @Test func aHostThatMissedALiftSilencesNobodyAgain() async throws {
        let relay = FakeGuestRelay()
        let host = try await Device(1, relay: relay, now: Self.now.addingTimeInterval(-20))
        let guest = try await Device(3, role: .guest, relay: relay)
        let second = Other(4, at: relay, host: true)
        #expect(await eventually { await host.engine.accepted.count == 1 })
        await host.model.setSilenced(true, device: guest.id)
        #expect(await eventually { guest.model.isSilenced })
        let lift = GuestSignal.mute(device: guest.id, on: false, at: Self.nowMs)
        await second.say(lift, at: Self.now.addingTimeInterval(50))
        #expect(await eventually { !guest.model.isSilenced })
        #expect(host.model.participants.first { $0.id == guest.id }?.isSilenced == true)

        // Both hosts say what they hold to a device that joins, the one that missed the lift first.
        let late = try await Device(2, role: .guest, relay: relay)
        let atLate = { late.model.participants.first { $0.id == guest.id }?.isSilenced }
        #expect(await eventually { atLate() == true })
        #expect(await host.count("mute") == 2)
        await guest.settle()
        #expect(guest.model.isSilenced == false)
        await second.say(lift)
        #expect(await eventually { atLate() == false })
        #expect(await eventually { host.model.participants.first { $0.id == guest.id }?.isSilenced == false })
    }

    @Test func aHostsOwnDecisionReplacesTheOneItHolds() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        let host = Other(1, at: device.relay, host: true)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.count == 1 })
        let isSilenced = { device.model.participants.first { $0.id == guest.id }?.isSilenced }

        // Later than the one it holds by this device's clock.
        await host.say(.mute(device: guest.id, on: false, at: Self.nowMs - 5000))
        await device.settle()
        await device.model.setSilenced(true, device: guest.id)
        #expect(await device.sent("mute") == [.mute(device: guest.id, on: true, at: Self.nowMs)])
        // In the same millisecond.
        await device.model.setSilenced(false, device: guest.id)
        #expect(await device.sent("mute").last == .mute(device: guest.id, on: false, at: Self.nowMs + 1))
        #expect(isSilenced() == false)

        // Another host's clock is a minute ahead.
        await host.say(.mute(device: guest.id, on: true, at: Self.nowMs + 60_000))
        #expect(await eventually { isSilenced() == true })
        await device.model.setSilenced(false, device: guest.id)
        #expect(await device.sent("mute").last == .mute(device: guest.id, on: false, at: Self.nowMs + 60_001))
        #expect(isSilenced() == false)

        // Nothing comes after the last moment a mute can carry, so there silenced stands for everyone.
        let last = 9_007_199_254_740_991
        await host.say(.mute(device: guest.id, on: false, at: last))
        await device.settle()
        await device.model.setSilenced(true, device: guest.id)
        #expect(await device.sent("mute").last == .mute(device: guest.id, on: true, at: last))
        await device.model.setSilenced(false, device: guest.id)
        #expect(await device.count("mute") == 4)
        #expect(isSilenced() == true)
    }

    @Test func ofTwoQuickDecisionsTheOlderIsNeverPlayed() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        _ = try #require(await device.engineLink(to: guest.id))
        // Both are taken before the engine hears of the first.
        let model = device.model
        let decisions = [true, false].map { on in Task { await model.setSilenced(on, device: guest.id) } }
        for decision in decisions { await decision.value }
        #expect(await eventually { await device.engine.toldToPlay.count == 2 })
        #expect(await device.engine.toldToPlay == [true, true])
        #expect(device.model.participants.map(\.isSilenced) == [false])
    }

    @Test func aDecisionEndsWhenItsDeviceProvesToBeAHost() async throws {
        let device = try await Device()
        let host = Other(1, at: device.relay, host: true)
        let second = Other(3, at: device.relay, host: true)
        await second.say(.join(name: "Second"), host: nil)
        let toSecond = try #require(await device.engineLink(to: second.id))
        await host.say(.mute(device: second.id, on: true, at: Self.nowMs))
        #expect(await eventually { await device.engine.playing[toSecond] == false })
        let shown = { device.model.participants.first { $0.id == second.id } }
        #expect(shown()?.isSilenced == true)
        #expect(shown()?.isHost == false)

        await second.say(.answer(to: host.id, link: "00000000000000f1", sdp: "for another"))
        #expect(await eventually { await device.engine.playing[toSecond] == true })
        #expect(shown()?.isSilenced == false)
        #expect(shown()?.isHost == true)
        // No device that joins later hears of it.
        await Other(4, at: device.relay).say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.count == 3 })
        await device.settle()
        #expect(await device.count("mute") == 0)
    }

    @Test func aRoomsDecisionsAndNamesEndWithTheStay() async throws {
        let device = try await Device()
        let guest = Other(3, at: device.relay)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.count == 1 })
        await device.model.setSilenced(true, device: guest.id)
        #expect(device.model.participants.map(\.isSilenced) == [true])
        let second = Other(4, at: device.relay)
        await second.say(.join(name: "Second"))
        #expect(await eventually { device.model.participants.count == 2 })
        await device.model.leave()

        await device.model.join(Self.hosted, as: .host, name: String(repeating: "x", count: 40))
        let stay = try #require(device.model.deviceKey)
        await guest.say(.join(name: "Guest"))
        #expect(await eventually { device.model.participants.map(\.isSilenced) == [false] })
        let said = { () async -> [GuestSignal] in
            await device.relay.events.filter { $0.pubkey == stay }
                .compactMap { GuestSignal.open($0, in: Self.visited)?.signal }
        }
        #expect(await eventually { await said().contains { $0.isOffer(to: guest.id) } })
        await device.settle()
        let signals = await said()
        #expect(signals.count == 2)
        guard case .offer(_, _, _, let name) = try #require(signals.last) else { throw Unexpected() }
        #expect(name == String(repeating: "x", count: 32))

        // A device that heard the decisions of the earlier stay hears those of this one.
        await device.model.setSilenced(true, device: guest.id)
        await second.say(.join(name: "Second"))
        let mute = GuestSignal.mute(device: guest.id, on: true, at: Self.nowMs)
        #expect(await eventually { await said().count { $0 == mute } == 2 })
    }
}

private struct Unexpected: Error {}

/// One device with the room's model and its fakes.
@MainActor
private struct Device {
    let relay: FakeGuestRelay
    let engine = FakeCallEngine(canShareScreen: false)
    let clock: TestClock
    let model: GuestRoomModel
    /// The key of the device's first stay in the room.
    let id: String
    private let observing: Task<Void, Never>

    init(
        _ number: UInt8 = 2, role: GuestRoomModel.Role? = .host, relay: FakeGuestRelay = FakeGuestRelay(),
        now: Date = GuestRoomTests.now, connectTimeout: Duration = .seconds(30),
        hostlessTimeout: Duration = .seconds(30), pauseCheck: Duration = .seconds(5)
    ) async throws {
        self.relay = relay
        let clock = TestClock(now)
        self.clock = clock
        let keys = Keys(first: number)
        let ids = IDs(first: 0xa0)
        id = GuestRoomTests.key(number).publicKey
        model = GuestRoomModel(
            engine: engine, makeTransport: { FakeGuestRoomTransport(relay: relay) },
            timing: GuestRoomModel.Timing(
                maxEventAge: 60, connectTimeout: connectTimeout, hostlessTimeout: hostlessTimeout,
                pauseCheck: pauseCheck),
            now: { clock.now }, makeID: { ids.next() }, makeKey: { keys.next() })
        let model = self.model
        observing = Task { await model.observe() }
        let engine = self.engine
        guard await eventually({ await engine.openFeeds == 1 }) else { throw Unexpected() }
        if let role {
            await model.join(role == .host ? GuestRoomTests.hosted : GuestRoomTests.visited, as: role, name: "Device")
            guard model.room != nil, model.deviceKey == id else { throw Unexpected() }
        }
    }

    /// What this device sent in its first stay, in order: every signal, or those of one type.
    func sent(_ type: String? = nil) async -> [GuestSignal] {
        let relay = self.relay
        let id = self.id
        let read: @Sendable () async -> [GuestSignal] = {
            await relay.events.filter { $0.pubkey == id }
                .compactMap { GuestSignal.open($0, in: GuestRoomTests.visited)?.signal }
                .filter { type == nil || Self.type(of: $0) == type }
        }
        if type != nil { _ = await eventually { await !read().isEmpty } }
        return await read()
    }

    /// How many signals of a type this device has sent so far.
    func count(_ type: String) async -> Int {
        await sent().count { Self.type(of: $0) == type }
    }

    /// The engine's name for the link this device offered to another, once it has.
    func engineLink(to peer: String) async -> String? {
        let prefix = "offer:"
        let find: () async -> String? = {
            for case .offer(let to, _, let sdp, _) in await sent() where to == peer && sdp.hasPrefix(prefix) {
                return String(sdp.dropFirst(prefix.count))
            }
            return nil
        }
        guard await eventually({ await find() != nil }) else { return nil }
        return await find()
    }

    /// Lets everything already delivered be handled, before a test claims nothing happened.
    func settle() async {
        try? await Task.sleep(for: .milliseconds(40))
    }

    nonisolated private static func type(of signal: GuestSignal) -> String {
        switch signal {
        case .join: "join"
        case .leave: "leave"
        case .offer: "offer"
        case .answer: "answer"
        case .remove: "remove"
        case .mute: "mute"
        case .end: "end"
        }
    }
}

/// A device the test plays: it says what the test tells it to.
private struct Other {
    let key: GuestKey
    let relay: FakeGuestRelay
    let proof: GuestHostProof?
    var id: String { key.publicKey }

    init(_ number: UInt8, at relay: FakeGuestRelay, host: Bool = false) {
        key = GuestRoomTests.key(number)
        self.relay = relay
        proof = host ? GuestRoomTests.hosted.hostProof(for: key.publicKey) : nil
    }

    func say(_ signal: GuestSignal, at date: Date = GuestRoomTests.now) async {
        await say(signal, host: proof, at: date)
    }

    func say(_ signal: GuestSignal, host: GuestHostProof?, at date: Date = GuestRoomTests.now) async {
        let key = self.key
        // Off the main actor, where signing would hold up the suites that share it.
        let sealed = await Task.detached { signal.sealed(in: GuestRoomTests.visited, by: key, host: host, at: date) }
            .value
        guard let event = sealed else { return }
        try? await relay.carry(event)
    }

    /// With a time that no Date gives exactly.
    func say(_ signal: GuestSignal, createdAt: Int) async {
        guard var event = signal.sealed(in: GuestRoomTests.visited, by: key, host: proof, at: GuestRoomTests.now)
        else { return }
        let hash = GuestRoomCrypto.sha256(
            Data(#"[0,"\#(event.pubkey)",\#(createdAt),24810,[["h","\#(GuestRoomTests.visited.id)"]],"\#(event.content)"]"#.utf8))
        event.createdAt = createdAt
        event.id = hash.hex
        event.sig = key.signature(over: hash)?.hex ?? ""
        try? await relay.carry(event)
    }
}

extension GuestSignal {
    fileprivate func isOffer(to device: String) -> Bool {
        if case .offer(let to, _, _, _) = self { to == device } else { false }
    }
}

/// Links in a known order.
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

/// The device's key at its first join is the numbered one. Later joins get random keys.
private final class Keys: @unchecked Sendable {
    private let lock = NSLock()
    private var first: UInt8?

    init(first: UInt8) { self.first = first }

    func next() -> GuestKey {
        lock.withLock {
            defer { first = nil }
            return first.map(GuestRoomTests.key) ?? GuestKey()
        }
    }
}
