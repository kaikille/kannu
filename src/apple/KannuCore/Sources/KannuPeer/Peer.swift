import Foundation
import KannuCore
import KannuTesting
import Synchronization

struct Failure: Error {
    /// `relay`, `invite`, `signalling`, `connection` or `sound`.
    var reason: String
    var detail: String
    /// Whether another peer found it and said so.
    var isTold = false
}

/// One person in a call. src/docs/call-tests.md says what one run does. The steps, the texts between
/// the peers and the result are the same in src/linux/core/tests/call_peer.cpp.
@MainActor
final class Peer {
    private struct RoundResult: Encodable {
        struct Link: Encodable {
            var packetsPerSecond: Double
            var energy: Double
            var route: String?
        }
        var offered: Int
        var connectedAfter: Double
        var links: [Link]
    }

    private struct Result: Encodable {
        var name: String
        var platform = "mac"
        var passed: Bool
        var failure: String?
        var foundHere: Bool?
        /// From the join to a link that failed.
        var failedAfter: Double?
        var rounds: [RoundResult]
    }

    private let arguments: Arguments
    private let log: Log
    private let choices = CallChoicesModel()
    private var texts = Texts()
    private var stage = "relay"
    private var rounds: [RoundResult] = []
    private var failedAfter: Double?
    /// The devices met in an earlier round.
    private var met: Set<CallPeer> = []
    private var client: KannuClient?
    private var group: (id: String, account: Account)?
    private var engine: WebRTCCallEngine!
    private var watched: WatchedEngine!
    private var room: VoiceRoomModel!
    private var following: [Task<Void, Never>] = []

    private var others: Int { arguments.peers - 1 }

    init(_ arguments: Arguments) {
        self.arguments = arguments
        log = Log(name: arguments.name)
    }

    /// Whether the run passed.
    func run() async -> Bool {
        var failure: Failure?
        do {
            try await call()
        } catch let found as Failure {
            failure = found
        } catch {
            failure = Failure(reason: stage, detail: "\(error)")
        }
        if let failure {
            log.note("failed at \(failure.reason): \(failure.detail)")
            if !failure.isTold { await tell("failed \(failure.reason)") }
        }
        await room?.leave()
        following.forEach { $0.cancel() }
        try? await client?.close()
        let result = Result(
            name: arguments.name, passed: failure == nil, failure: failure?.reason,
            foundHere: failure.map { !$0.isTold }, failedAfter: failedAfter, rounds: rounds)
        let encoder = JSONEncoder()
        encoder.outputFormatting = .sortedKeys
        if let json = try? encoder.encode(result) { say(line: String(decoding: json, as: UTF8.self)) }
        return failure == nil
    }

    private func say(line: String) { FileHandle.standardOutput.write(Data((line + "\n").utf8)) }

    // MARK: Waiting

    /// Waits for something seen. The failure names the stage the run is at.
    private func wait(_ what: String, seconds: Int = 60, _ condition: () async throws -> Bool) async throws {
        let deadline = ContinuousClock.now + .seconds(seconds)
        while try await !condition() {
            if let told = texts.failure {
                throw Failure(reason: told, detail: "another peer said so while this one waited for \(what)", isTold: true)
            }
            guard ContinuousClock.now < deadline else { throw Failure(reason: stage, detail: "no \(what) in time") }
            try await Task.sleep(for: .milliseconds(50))
        }
        log.note(what)
    }

    private func say(_ text: String) async throws {
        guard let client, let group else { return }
        try await client.sendText(Texts.mark + text, toGroup: group.id, account: group.account)
    }

    private func waitForAll(_ text: String) async throws {
        try await wait("\"\(text)\" from every other peer") { texts.heard(text) == others }
    }

    private func meet(_ text: String) async throws {
        try await say(text)
        try await waitForAll(text)
    }

    /// The last text of a run, which has to go out before this peer does.
    private func tell(_ text: String) async {
        do {
            try await say(text)
        } catch {
            return log.note("could not tell the others: \(error)")
        }
        let deadline = ContinuousClock.now + .seconds(5)
        while !texts.isSent(text), ContinuousClock.now < deadline { try? await Task.sleep(for: .milliseconds(50)) }
    }

    // MARK: The run

    private func call() async throws {
        let log = log
        CallLog.follow { log.note($0) }

        let root = URL(fileURLWithPath: arguments.folder).appendingPathComponent(arguments.name).path
        try FileManager.default.createDirectory(
            atPath: root, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        // MarmotKit refuses a root with a link in its path, as macOS' temporary folders have.
        guard let resolved = realpath(root, nil) else { throw Failure(reason: stage, detail: "no storage") }
        defer { free(resolved) }
        let client = try KannuClient(
            configuration: KannuConfiguration(
                rootPath: String(cString: resolved), relays: arguments.relays, inboxRelays: arguments.relays,
                discoveryRelays: arguments.relays,
                allowsLoopbackRelays: arguments.relays.allSatisfy(KannuConfiguration.isOnThisDevice)),
            secretStore: MemorySecretStore())
        self.client = client
        try await client.start()
        let account = try await client.createAccount()
        try await wait("a published account") { try await client.setupState(of: account) == .networkReady }
        say(line: "npub \(account.npub)")

        stage = "invite"
        let groupID =
            arguments.order == 0
            ? try await makeGroup(client, account) : try await acceptInvitation(client, account)
        group = (groupID, account)
        let conversation = try await client.conversation(inGroup: groupID, account: account)
        following.append(
            Task {
                do {
                    for try await next in conversation { texts.take(next) }
                } catch {
                    log.note("the chat failed: \(error)")
                }
            })
        try await wait("a group that takes texts") { texts.canSend }
        try await wait("every peer in the group") {
            try await client.members(ofGroup: groupID, account: account).count == arguments.peers
        }

        let hum = Hum()
        var options = WebRTCCallEngine.Options(
            stunServers: arguments.stunServers, audio: .made { hum.fill($0) },
            loopbackOnly: arguments.loopbackOnly, screen: nil, sound: choices.sound)
        if !arguments.turnServer.addresses.isEmpty { options.turnServer = arguments.turnServer }
        options.turnOnly = arguments.turnOnly
        engine = WebRTCCallEngine(options: options)
        watched = WatchedEngine(engine, changesFingerprint: arguments.broken == .fingerprint)
        let room = VoiceRoomModel(account: account, service: client, engine: watched, choices: choices)
        self.room = room
        following.append(Task { await room.observe() })
        if arguments.broken == .silent { choices.switchMute() }
        try await meet("hello")

        for round in 1...2 { try await hold(round, groupID: groupID) }
        await tell("done")
        try await waitForAll("done")
    }

    private func makeGroup(_ client: KannuClient, _ account: Account) async throws -> String {
        let creation = try await client.createGroup(named: "Kannu call test", members: [], account: account)
        guard let groupID = creation.groupID else { throw Failure(reason: stage, detail: "no group was made") }
        var members: [Member] = []
        for npub in arguments.invited { members.append(try await client.resolveMember(npub)) }
        for outcome in try await client.invite(members, toGroup: groupID, account: account)
        where outcome.status != .added {
            throw Failure(reason: stage, detail: "a peer could not be added: \(outcome.status)")
        }
        log.note("every peer is invited")
        return groupID
    }

    private func acceptInvitation(_ client: KannuClient, _ account: Account) async throws -> String {
        let chats = try await client.chats(of: account)
        let found = Mutex<String?>(nil)
        let looking = Task {
            for try await list in chats {
                if let id = list.first(where: \.isInvitation)?.id { found.withLock { $0 = id } }
            }
        }
        defer { looking.cancel() }
        try await wait("an invitation", seconds: 180) { found.withLock { $0 } != nil }
        guard let groupID = found.withLock({ $0 }) else { throw Failure(reason: stage, detail: "no invitation") }
        try await client.acceptInvitation(toGroup: groupID, account: account)
        return groupID
    }

    private func hold(_ round: Int, groupID: String) async throws {
        let place = round == 1 ? arguments.order : others - arguments.order

        stage = "signalling"
        try await wait("the peers before this one in the room, round \(round)") {
            (room.seen[groupID] ?? []).count { !met.contains($0.id) } >= place
        }
        let joined = ContinuousClock.now
        await room.join(groupID: groupID)
        if let error = room.error { throw Failure(reason: stage, detail: "the join failed: \(error)") }
        try await connect(round, since: joined)
        var result = RoundResult(
            offered: watched.descriptions.values.count(where: \.isOffered),
            connectedAfter: (ContinuousClock.now - joined) / .seconds(1), links: [])
        met.formUnion(room.participants.map(\.id))

        stage = "sound"
        result.links = try await listen()
        rounds.append(result)
        try await meet("heard \(round)")
        if round == 1 { try await arguments.order == others ? muteAndUnmute() : hearTheMute() }

        stage = "signalling"
        try await meet("leaving \(round)")
        await room.leave()
        try await meet("left \(round)")
    }

    private func connect(_ round: Int, since joined: ContinuousClock.Instant) async throws {
        do {
            // A room gives a link 30 seconds, from an offer that may come late.
            try await wait("a connected link to every other peer, round \(round)", seconds: 90) {
                let links = room.participants.map(\.link)
                if links.contains(.failed) {
                    failedAfter = (ContinuousClock.now - joined) / .seconds(1)
                    throw Failure(reason: "connection", detail: "a link failed")
                }
                return links.count == others && links.allSatisfy { $0 == .connected }
            }
        } catch let failure as Failure where !failure.isTold {
            let complete = watched.descriptions.values.count(where: \.isComplete)
            throw Failure(reason: complete >= others ? "connection" : "signalling", detail: failure.detail)
        }
    }

    /// Those whose two descriptions are there. An offer that the other device's own one replaced leaves
    /// a link that the engine still finishes before the room closes it, and nothing is heard on that.
    private func openLinks() async -> [String] {
        let open = await engine.openLinks
        let descriptions = watched.descriptions
        return open.filter { descriptions[$0]?.isComplete == true }
    }

    /// Counts 10 seconds of sound on each link: 50 packets go out each second.
    private func listen() async throws -> [RoundResult.Link] {
        let counted = 500
        var links: [String] = []
        try await wait("the open link to every other peer") {
            links = await openLinks()
            return links.count == others
        }
        try await wait("the first sound on every link", seconds: 20) {
            for link in links where await counters(link).packetsReceived < 50 { return false }
            return true
        }
        var starts: [String: (at: ContinuousClock.Instant, counters: WebRTCCallEngine.AudioCounters)] = [:]
        for link in links { starts[link] = (.now, await counters(link)) }
        var done: [String: RoundResult.Link] = [:]
        try await wait("10 seconds of sound on every link", seconds: 20) {
            for link in links where done[link] == nil {
                let now = await counters(link)
                guard let start = starts[link] else { continue }
                let packets = now.packetsReceived - start.counters.packetsReceived
                guard packets >= counted else { continue }
                done[link] = RoundResult.Link(
                    packetsPerSecond: Double(packets) / ((ContinuousClock.now - start.at) / .seconds(1)),
                    energy: now.energyPlayed - start.counters.energyPlayed,
                    route: await engine.route(link: link)?.rawValue)
            }
            return done.count == links.count
        }
        for link in done.values {
            let text = String(
                format: "%.1f packets a second, energy %.6f, %@", link.packetsPerSecond, link.energy, link.route ?? "no route")
            log.note(text)
            guard (45...55).contains(link.packetsPerSecond) else {
                throw Failure(reason: stage, detail: "not about 50 packets a second: \(text)")
            }
            guard link.energy > 0 else { throw Failure(reason: stage, detail: "only silence: \(text)") }
        }
        return Array(done.values)
    }

    private func counters(_ link: String) async -> WebRTCCallEngine.AudioCounters {
        await engine.audioCounters(link: link) ?? WebRTCCallEngine.AudioCounters()
    }

    private func muteAndUnmute() async throws {
        choices.switchMute()
        try await waitForAll("muted")
        choices.switchMute()
        try await waitForAll("unmuted")
    }

    private func hearTheMute() async throws {
        try await wait("one peer shown as muted") { room.participants.count(where: \.isMuted) == 1 }
        try await say("muted")
        try await wait("no peer shown as muted") { !room.participants.contains(where: \.isMuted) }
        try await say("unmuted")
    }
}

/// The texts of the group, by which the peers wait for each other.
struct Texts {
    static let mark = "kannu-peer "

    private(set) var canSend = false
    private var heard: [String: Set<String>] = [:]
    private var sent: Set<String> = []

    mutating func take(_ conversation: Conversation) {
        canSend = conversation.canSend
        for message in conversation.messages {
            guard case .text(let text) = message.content, text.hasPrefix(Self.mark) else { continue }
            let said = String(text.dropFirst(Self.mark.count))
            if !message.isOwn {
                heard[said, default: []].insert(message.senderID)
            } else if message.delivery == .sent {
                sent.insert(said)
            }
        }
    }

    func heard(_ text: String) -> Int { heard[text]?.count ?? 0 }
    func isSent(_ text: String) -> Bool { sent.contains(text) }

    /// The reason another peer gave for giving up.
    var failure: String? {
        heard.keys.first { $0.hasPrefix("failed ") }.map { String($0.dropFirst("failed ".count)) }
    }
}

/// A low tone in place of the microphone.
final class Hum: Sendable {
    private let at = Mutex(0)

    func fill(_ samples: UnsafeMutableBufferPointer<Int16>) {
        let start = at.withLock { now in
            defer { now = (now + samples.count) % 48000 }
            return now
        }
        for index in samples.indices {
            samples[index] = Int16(3000 * sin(Double(start + index) * 200 * 2 * .pi / 48000))
        }
    }
}

/// On the error output. No line has an address.
struct Log: Sendable {
    let name: String
    private let start = ContinuousClock.now

    init(name: String) { self.name = name }

    func note(_ line: String) {
        let seconds = (ContinuousClock.now - start) / .seconds(1)
        FileHandle.standardError.write(Data(String(format: "[%@ +%.1fs] %@\n", name, seconds, line).utf8))
    }
}
