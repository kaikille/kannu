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
        guard case .offer(let to, let link, let sdp) = offer else { throw Unexpected() }
        #expect(to == guest.id)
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
        #expect(answer == .answer(to: host.id, link: "00000000000000f1", sdp: "answer:\(engineLink)"))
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
        guard case .offer(_, let link, _) = try #require(await device.sent("offer").first) else { throw Unexpected() }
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
        guard case .offer(_, let stale, _) = try #require(await second.sent("offer").first) else { throw Unexpected() }
        let dropped = try #require(await second.engine.offered.first)
        await lower.say(.offer(to: second.id, link: "00000000000000f2", sdp: "crossing"))
        let answer = try #require(await second.sent("answer").first)
        guard case .answer(let to, let answered, _) = answer else { throw Unexpected() }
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
            await stranger.say(.mute(device: device.id, on: true), host: forged)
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

        await stranger.say(.mute(device: guest.id, on: true))
        await host.say(.mute(device: device.id, on: true))
        await stranger.say(.mute(device: host.id, on: true))
        await guest.say(.mute(device: host.id, on: true), host: Self.hosted.hostProof(for: host.id))
        await device.settle()
        #expect(await device.engine.playing.isEmpty)
        #expect(device.model.isSilenced == false)
        #expect(device.model.participants.allSatisfy { !$0.isSilenced })

        await host.say(.mute(device: guest.id, on: true))
        #expect(await eventually { await device.engine.playing == [toGuest: false] })
        #expect(device.model.participants.first { $0.id == guest.id }?.isSilenced == true)
        // The link stays.
        #expect(await device.engine.closed.isEmpty)
        await host.say(.mute(device: guest.id, on: false))
        #expect(await eventually { await device.engine.playing == [toGuest: true] })
        #expect(device.model.participants.first { $0.id == guest.id }?.isSilenced == false)

        // The device, a host, does it itself, and never to a host.
        await device.model.setSilenced(true, device: guest.id)
        #expect(await device.sent("mute") == [.mute(device: guest.id, on: true)])
        #expect(await eventually { await device.engine.playing == [toGuest: false] })
        await device.model.setSilenced(true, device: host.id)
        await device.settle()
        #expect(await device.sent("mute").count == 1)
        #expect(await device.engine.playing[toHost] == nil)

        // A link to a silenced device that is opened anew plays nothing either.
        guard case .offer(_, let link, _) = try #require(await device.sent("offer").first { $0.isOffer(to: guest.id) })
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
        await host.say(.mute(device: device.id, on: true))
        #expect(await eventually { device.model.isSilenced })
        await host.say(.mute(device: device.id, on: false))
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
        await host.say(.mute(device: device.id, on: true), at: Self.now.addingTimeInterval(-61))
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
        await host.say(.mute(device: device.id, on: true), at: Self.now.addingTimeInterval(59))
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
        guard case .offer(let to, _, _) = try #require(await device.sent("offer").first) else { throw Unexpected() }
        #expect(to == guest.id)
        #expect(await device.engine.accepted.isEmpty)
        // No join, no name.
        #expect(device.model.participants.first?.name == nil)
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

        await host.model.setSilenced(true, device: guest.id)
        #expect(await eventually { guest.model.isSilenced })
        await host.model.end()
        #expect(await eventually { guest.model.room == nil })
        #expect(guest.model.ending == .ended)
        #expect(host.model.room == nil)
    }
}

private struct Unexpected: Error {}

/// One device with the room's model and its fakes.
@MainActor
private struct Device {
    let relay: FakeGuestRelay
    let engine = FakeCallEngine(canShareScreen: false)
    let model: GuestRoomModel
    /// The key of the device's first stay in the room.
    let id: String
    private let observing: Task<Void, Never>

    init(
        _ number: UInt8 = 2, role: GuestRoomModel.Role? = .host, relay: FakeGuestRelay = FakeGuestRelay(),
        connectTimeout: Duration = .seconds(30), hostlessTimeout: Duration = .seconds(30)
    ) async throws {
        self.relay = relay
        let keys = Keys(first: number)
        let ids = IDs(first: 0xa0)
        id = GuestRoomTests.key(number).publicKey
        model = GuestRoomModel(
            engine: engine, makeTransport: { FakeGuestRoomTransport(relay: relay) },
            timing: GuestRoomModel.Timing(
                maxEventAge: 60, connectTimeout: connectTimeout, hostlessTimeout: hostlessTimeout),
            now: { GuestRoomTests.now }, makeID: { ids.next() }, makeKey: { keys.next() })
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
            for case .offer(let to, _, let sdp) in await sent() where to == peer && sdp.hasPrefix(prefix) {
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
}

extension GuestSignal {
    fileprivate func isOffer(to device: String) -> Bool {
        if case .offer(let to, _, _) = self { to == device } else { false }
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
