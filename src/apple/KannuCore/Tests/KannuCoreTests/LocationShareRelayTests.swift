import Foundation
import KannuTesting
import Testing

@testable import KannuCore

/// The live map over a real group and real connections, with places nobody is at. It runs with
/// KANNU_MAP_TESTS=1 too, on a relay of this device alone, such as strfry. That relay has to answer
/// Marmot's NIP-77 comparisons, if only with a refusal: on nostr-rs-relay, which leaves them
/// unanswered, Marmot lists the group as catching up for minutes and no share starts.
extension RelayIntegrationTests {
    private static var runsMapTests: Bool {
        TestRoots.relaysAreOnThisDevice && ProcessInfo.processInfo.environment["KANNU_MAP_TESTS"] == "1"
    }

    @Test(.enabled(if: runsMapTests), .timeLimit(.minutes(5)))
    func aShareReachesTheOtherMemberAndEnds() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        var farRelays: [FarRelay] = []
        for relay in TestRoots.relays { farRelays.append(try await FarRelay(relay)) }
        defer { withExtendedLifetime(farRelays) {} }
        let relays = farRelays.map(\.url)
        let alice = try KannuClient(
            configuration: roots.configuration("alice", relays: relays), secretStore: MemorySecretStore())
        let bob = try KannuClient(
            configuration: roots.configuration("bob", relays: relays), secretStore: MemorySecretStore())
        do {
            try await share(alice: alice, bob: bob)
        } catch {
            try? await alice.close()
            try? await bob.close()
            throw error
        }
        try await alice.close()
        try await bob.close()
    }

    private func share(alice: KannuClient, bob: KannuClient) async throws {
        let log = StageLog()
        var accounts: [Account] = []
        for client in [alice, bob] {
            try await client.start()
            let account = try await client.createAccount()
            try await waitUntil("an account is published") {
                try await client.setupState(of: account) == .networkReady
            }
            accounts.append(account)
        }
        let (aliceAccount, bobAccount) = (accounts[0], accounts[1])
        let bobChats = Latest(try await bob.chats(of: bobAccount))
        let creation = try await alice.createGroup(named: "Kannu map test", members: [], account: aliceAccount)
        let groupID = try #require(creation.groupID)
        let invitee = try await alice.resolveMember(bobAccount.npub)
        let outcomes = try await alice.invite([invitee], toGroup: groupID, account: aliceAccount)
        #expect(outcomes.map(\.status) == [.added])
        try await waitUntil("Bob sees the invitation") {
            await bobChats.value?.contains { $0.id == groupID && $0.isInvitation } == true
        }
        // An invitation that is not accepted yet leaves this device out.
        #expect(try await !bob.roster(ofGroup: groupID, account: bobAccount).isThisDeviceIn)
        try await bob.acceptInvitation(toGroup: groupID, account: bobAccount)
        log.stage("Bob is in the group")

        let store = FakeLocationShareStore()
        let sharing = try await LocationShares(
            account: aliceAccount, service: alice, transport: RelayPositionTransport(relays: TestRoots.relays),
            store: store)
        let watching = try await LocationShares(
            account: bobAccount, service: bob, transport: RelayPositionTransport(relays: TestRoots.relays),
            store: FakeLocationShareStore())
        try await watching.follow(groupID)
        try await watching.openMap(of: groupID)

        var refusals = 0
        try await waitUntil("a relay's answer lets the share start", seconds: 90) {
            do {
                try await sharing.start(in: groupID)
                return true
            } catch KannuError.groupRelaysUnreachable {
                refusals += 1
                if refusals == 1 { log.stage("the start got no answer") }
                return false
            }
        }
        log.stage("the share started after \(refusals) refusals")

        let place = Position(
            latitude: 1.5, longitude: 2.5, accuracy: 5, measuredAt: Int(Date().timeIntervalSince1970))
        try await waitUntil("a position is sent") { await sharing.send(place)[groupID] == .sent }
        try await waitUntil("Bob sees where Alice is") {
            await watching.sharers(in: groupID).first?.position?.latitude == 1.5
        }
        #expect(await watching.sharers(in: groupID).map(\.accountID) == [aliceAccount.id])
        log.stage("Bob saw the position")

        try await waitUntil("the group is told of the end") { try await sharing.stop(in: groupID) == .told }
        try await waitUntil("Alice is gone from Bob's map") { await watching.sharers(in: groupID).isEmpty }
        #expect(store.kept.isEmpty)
        log.stage("the end arrived")
        await sharing.close()
        await watching.close()
    }
}
