import Foundation
import KannuTesting
import Testing

@testable import KannuCore

/// Guest rooms over real relays and real WebRTC. Part of `RelayIntegrationTests`, so they run
/// only with KANNU_RELAY_TESTS=1 and one after another. KANNU_TEST_RELAYS names the relays for
/// the room's events as it does for the group's; without it the room uses
/// `KannuConfiguration.defaultGuestRelays`. The engines have no audio device and link over
/// loopback.
extension RelayIntegrationTests {
    private static var guestRelays: [String] {
        ProcessInfo.processInfo.environment["KANNU_TEST_RELAYS"] == nil
            ? KannuConfiguration.defaultGuestRelays : TestRoots.relays
    }

    @MainActor
    private static func roomModel(_ engine: WebRTCCallEngine) -> GuestRoomModel {
        let relays = guestRelays
        return GuestRoomModel(engine: engine, makeTransport: { RelayGuestRoomTransport(relays: relays) })
    }

    @Test(.timeLimit(.minutes(3)))
    func aHostAndAGuestTalkInAGuestRoom() async throws {
        let log = StageLog()
        let hosted = await GuestRoom.make()
        let visited = await GuestRoom.open(hosted.code)
        #expect(visited.id == hosted.id)

        // A third device that only listens: what a relay hands everyone who has the code.
        let listener = RelayGuestRoomTransport(relays: Self.guestRelays)
        let heard = Heard(await listener.open(roomID: hosted.id), room: visited)

        let hostEngine = WebRTCCallEngine(options: WebRTCCallEngineTests.options)
        let guestEngine = WebRTCCallEngine(options: WebRTCCallEngineTests.options)
        let (host, guest) = await MainActor.run { (Self.roomModel(hostEngine), Self.roomModel(guestEngine)) }
        let observing = [Task { await host.observe() }, Task { await guest.observe() }]
        defer { observing.forEach { $0.cancel() } }

        await host.join(hosted, as: .host, name: "Host")
        #expect(await host.room == hosted)
        log.stage("a relay took the host's join")
        await guest.join(visited, as: .guest, name: "Guest")
        #expect(await guest.room == visited)
        try await waitUntil("both devices report the link connected") {
            let atHost = await host.participants.map(\.link)
            let atGuest = await guest.participants.map(\.link)
            return atHost == [.connected] && atGuest == [.connected]
        }
        log.stage("offer and answer crossed the relay and both devices report the link connected")
        #expect(await host.participants.map(\.name) == ["Guest"])
        #expect(await host.participants.map(\.isHost) == [false])
        #expect(await guest.participants.map(\.isHost) == [true])
        #expect(await guest.participants.map(\.name) == ["Host"])

        let hostLink = try #require(await hostEngine.openLinks.first)
        let guestLink = try #require(await guestEngine.openLinks.first)
        try await waitUntil("audio packets arrive at both devices") {
            let atHost = await hostEngine.audioCounters(link: hostLink)?.packetsReceived ?? 0
            let atGuest = await guestEngine.audioCounters(link: guestLink)?.packetsReceived ?? 0
            return atHost > 20 && atGuest > 20
        }
        log.stage("audio packets arrive at both devices")
        try await waitUntil("the listener heard the join, the offer and the answer") {
            let names = await heard.names.count
            return await Set(heard.sizes.keys).isSuperset(of: ["join", "offer", "answer"]) && names == 2
        }
        log.stage("events as sent, in bytes of the message to the relay: \(await heard.summary)")

        let hostKey = try #require(await host.deviceKey)
        let guestKey = try #require(await guest.deviceKey)
        // A relay that keeps events may hand the guest the host's join too, which proves no name
        // in an offer or an answer.
        #expect(await heard.names == [hostKey: ["Host"], guestKey: ["Guest"]])
        await host.setSilenced(true, device: guestKey)
        try await waitUntil("the guest hears that it is silenced") { await guest.isSilenced }
        #expect(await hostEngine.isPlaying(link: hostLink) == false)
        #expect(await host.participants.map(\.isSilenced) == [true])
        await host.setSilenced(false, device: guestKey)
        try await waitUntil("the guest hears that it is heard again") { await !guest.isSilenced }
        #expect(await hostEngine.isPlaying(link: hostLink) == true)
        log.stage("the host silenced the guest and let it be heard again")

        await host.remove(guestKey)
        try await waitUntil("the removed guest has left") { await guest.room == nil }
        #expect(await guest.ending == .removed)
        #expect(await host.participants.isEmpty)
        log.stage("the host removed the guest")

        // A removed guest can join anew, as another device.
        await guest.join(visited, as: .guest, name: "Guest again")
        try await waitUntil("the guest that joined anew is linked") {
            let atHost = await host.participants.map(\.link)
            let atGuest = await guest.participants.map(\.link)
            return atHost == [.connected] && atGuest == [.connected]
        }
        #expect(await guest.deviceKey != guestKey)
        log.stage("the guest joined anew and linked")

        await host.end()
        try await waitUntil("the guest's room has ended") { await guest.room == nil }
        #expect(await guest.ending == .ended)
        #expect(await host.room == nil)
        log.stage("the host ended the room")
        await listener.close()
    }

    /// Two accounts in a group, as `twoAccountsChatInAGroup` makes them: one tells the group of
    /// a guest room, the other's app sees it open and joins as a host, then one closes it.
    @Test(.timeLimit(.minutes(5)))
    func aGroupLearnsOfAGuestRoomAndOfItsEnd() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        let alice = try KannuClient(configuration: roots.configuration("alice"), secretStore: MemorySecretStore())
        let bob = try KannuClient(configuration: roots.configuration("bob"), secretStore: MemorySecretStore())
        do {
            try await guestRoom(alice: alice, bob: bob)
        } catch {
            try? await alice.close()
            try? await bob.close()
            throw error
        }
        try await alice.close()
        try await bob.close()
    }

    private func guestRoom(alice: KannuClient, bob: KannuClient) async throws {
        let log = StageLog()
        try await alice.start()
        try await bob.start()
        let aliceAccount = try await alice.createAccount()
        let bobAccount = try await bob.createAccount()
        try await waitUntil("both accounts are published") {
            let aliceReady = try await alice.setupState(of: aliceAccount) == .networkReady
            let bobReady = try await bob.setupState(of: bobAccount) == .networkReady
            return aliceReady && bobReady
        }
        let bobChats = Latest(try await bob.chats(of: bobAccount))
        let creation = try await alice.createGroup(named: "Kannu guest room test", members: [], account: aliceAccount)
        let groupID = try #require(creation.groupID)
        let invitee = try await alice.resolveMember(bobAccount.npub)
        _ = try await alice.invite([invitee], toGroup: groupID, account: aliceAccount)
        try await waitUntil("Bob sees the invitation") {
            await bobChats.value?.contains { $0.id == groupID && $0.isInvitation } == true
        }
        try await bob.acceptInvitation(toGroup: groupID, account: bobAccount)
        let aliceView = Latest(try await alice.conversation(inGroup: groupID, account: aliceAccount))
        let bobView = Latest(try await bob.conversation(inGroup: groupID, account: bobAccount))
        try await waitUntil("both may send") {
            let aliceMay = await aliceView.value?.canSend == true
            let bobMay = await bobView.value?.canSend == true
            return aliceMay && bobMay
        }
        log.stage("two accounts are in one group")

        let aliceEngine = WebRTCCallEngine(options: WebRTCCallEngineTests.options)
        let bobEngine = WebRTCCallEngine(options: WebRTCCallEngineTests.options)
        let (aliceRooms, bobRooms) = await MainActor.run {
            (
                GuestRoomsModel(account: aliceAccount, service: alice, room: Self.roomModel(aliceEngine)),
                GuestRoomsModel(account: bobAccount, service: bob, room: Self.roomModel(bobEngine))
            )
        }
        let observing = [Task { await aliceRooms.observe() }, Task { await bobRooms.observe() }]
        defer { observing.forEach { $0.cancel() } }
        try await Task.sleep(for: .seconds(1))

        await aliceRooms.make(inGroup: groupID)
        #expect(await aliceRooms.error == nil)
        #expect(await aliceRooms.joinedGroupID == groupID)
        let room = try #require(await aliceRooms.room.room)
        let code = room.code
        let listener = RelayGuestRoomTransport(relays: Self.guestRelays)
        let heard = Heard(await listener.open(roomID: room.id), room: room)
        log.stage("Alice made a guest room and MarmotKit took kind 4820")
        try await waitUntil("Bob's app shows the group's guest room as open") {
            await bobRooms.open[groupID]?.code == code
        }
        log.stage("Bob's app shows the room open, with the link \(await bobRooms.open[groupID]?.link ?? "")")

        await bobRooms.join(groupID: groupID)
        #expect(await bobRooms.joinedGroupID == groupID)
        try await waitUntil("the two hosts are linked") {
            let atAlice = await aliceRooms.room.participants.map(\.link)
            let atBob = await bobRooms.room.participants.map(\.link)
            return atAlice == [.connected] && atBob == [.connected]
        }
        #expect(await aliceRooms.room.participants.map(\.isHost) == [true])
        #expect(await bobRooms.room.participants.map(\.isHost) == [true])
        #expect(await aliceRooms.room.participants.first?.name == bobAccount.displayName)
        #expect(await bobRooms.room.participants.first?.name == aliceAccount.displayName)
        let aliceKey = try #require(await aliceRooms.room.deviceKey)
        let bobKey = try #require(await bobRooms.room.deviceKey)
        try await waitUntil("the listener heard an offer or an answer of both") { await heard.names.count == 2 }
        #expect(await heard.names == [aliceKey: [aliceAccount.displayName], bobKey: [bobAccount.displayName]])
        log.stage("Bob joined as a host and the two devices linked")

        await bobRooms.end()
        #expect(await bobRooms.error == nil)
        try await waitUntil("Alice's device has left the ended room") { await aliceRooms.room.room == nil }
        try await waitUntil("Alice's app shows no open guest room") { await aliceRooms.open[groupID] == nil }
        #expect(await bobRooms.open[groupID] == nil)
        #expect(await aliceRooms.room.ending == .ended)
        log.stage("Bob ended the room, MarmotKit took kind 4821 and Alice's app shows it closed")
        // Neither event shows in the chat.
        #expect(await bobView.value?.messages.contains {
            if case .text(let text) = $0.content { text.contains("\"code\"") } else { false }
        } != true)
        await listener.close()
    }
}

/// What a listening device received, by the signal's type: the size of each event as the
/// message that hands it to a relay.
private actor Heard {
    private(set) var sizes: [String: [Int]] = [:]
    /// By device, the names its offers and answers carried, nil for one without.
    private(set) var names: [String: Set<String?>] = [:]

    init(_ events: AsyncStream<GuestRoomEvent>, room: GuestRoom) {
        Task { await self.read(events, room: room) }
    }

    private func read(_ events: AsyncStream<GuestRoomEvent>, room: GuestRoom) {
        Task {
            for await event in events {
                guard let signal = GuestSignal.open(event, in: room)?.signal else { continue }
                self.note(Self.type(of: signal), event.frame.utf8.count)
                switch signal {
                case .offer(_, _, _, let name), .answer(_, _, _, let name):
                    self.names[event.pubkey, default: []].insert(name)
                default: break
                }
            }
        }
    }

    private func note(_ type: String, _ size: Int) { sizes[type, default: []].append(size) }

    var summary: String {
        sizes.sorted { $0.key < $1.key }.map { "\($0.key) \($0.value)" }.joined(separator: ", ")
    }

    private static func type(of signal: GuestSignal) -> String {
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
