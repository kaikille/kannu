import Foundation
import Observation

/// One device in a guest room: the room it is in and its links to the other devices there. A
/// device is the key it made when it joined. The app is always a host; the guest is what the
/// page is, and here so that the rules can be run from both sides. src/docs/design.md has the
/// rules as the spec every platform follows; where it says nothing, `VoiceRoomModel`'s hold.
@MainActor
@Observable
public final class GuestRoomModel {
    public enum Role: Sendable {
        /// A device of a member of the group: it holds the room's key.
        case host
        case guest
    }

    public struct Participant: Sendable, Identifiable, Equatable {
        /// The device's key.
        public let id: String
        /// The device's own claim. Nil while no join, offer or answer of its with a name has arrived.
        public var name: String?
        /// Whether the device showed that it holds the room's key, as only members do.
        public var isHost: Bool
        public var link: CallLinkState
        /// Whether a host silenced the device.
        public var isSilenced: Bool
    }

    /// Why the device is out of a room it did not leave by itself.
    public enum Ending: Sendable, Equatable {
        /// A host ended the room.
        case ended
        /// A host put this device out.
        case removed
        /// A guest heard no host for the time the rules give it.
        case over
    }

    public struct Timing: Sendable {
        /// An event older or newer than this by its sender's clock is not acted on, a leave
        /// apart.
        public var maxEventAge: TimeInterval
        /// A link that has not connected within this time has failed.
        public var connectTimeout: Duration
        /// A guest that has no connected link to a host for this long leaves.
        public var hostlessTimeout: Duration
        /// How often a device in the room checks whether the app was paused.
        public var pauseCheck: Duration

        public init(
            maxEventAge: TimeInterval = 60, connectTimeout: Duration = .seconds(30),
            hostlessTimeout: Duration = .seconds(30), pauseCheck: Duration = .seconds(5)
        ) {
            self.maxEventAge = maxEventAge
            self.connectTimeout = connectTimeout
            self.hostlessTimeout = hostlessTimeout
            self.pauseCheck = pauseCheck
        }
    }

    /// A device keeps links to this many other devices.
    public static let maxLinks = 8

    public private(set) var room: GuestRoom?
    public private(set) var role: Role?
    public var isJoining: Bool { joining != nil }
    public private(set) var isMuted = false
    /// Whether a host silenced this device: the others do not play its sound.
    public private(set) var isSilenced = false
    /// The other devices in the room.
    public private(set) var participants: [Participant] = []
    /// Set when the room was left for another reason than `leave` or `end` here, until the
    /// next join.
    public private(set) var ending: Ending?
    public var error: KannuError?
    /// Called with the room and the reason whenever `ending` is set.
    @ObservationIgnored public var onEnding: ((GuestRoom, Ending) -> Void)?

    private struct Link {
        enum Phase { case offering, answering, established }

        let id: String
        /// What the engine calls it. Never taken from an event.
        let engineID = UUID().uuidString
        var phase: Phase
        var state = CallLinkState.connecting
        var hasConnected = false

        /// Whether the link carries sound or is being opened. One that lost its packets does not count.
        var isAlive: Bool { state == .connected || (state == .connecting && !hasConnected) }
    }

    /// The join under way. Leaving ends it: a join that finds another here, or none, stops.
    private var joining: UUID?

    /// What a host decided about a device: silenced or heard, and when, in milliseconds since
    /// 1970.
    private struct Decision {
        let on: Bool
        let at: Int
    }

    @ObservationIgnored private let engine: any CallEngine
    @ObservationIgnored private let engineSwitch: EngineSwitch
    @ObservationIgnored private let pauseWatch: PauseWatch
    @ObservationIgnored private let makeTransport: @Sendable () -> any GuestRoomTransport
    @ObservationIgnored private let timing: Timing
    @ObservationIgnored private let now: @Sendable () -> Date
    @ObservationIgnored private let makeID: @Sendable () -> String
    @ObservationIgnored private let makeKey: @Sendable () -> GuestKey
    @ObservationIgnored private var transport: (any GuestRoomTransport)?
    @ObservationIgnored private var key: GuestKey?
    @ObservationIgnored private var proof: GuestHostProof?
    @ObservationIgnored private var ownKeys: Set<String> = []
    @ObservationIgnored private var ownName = ""
    @ObservationIgnored private var links: [String: Link] = [:]
    @ObservationIgnored private var names: [String: String] = [:]
    @ObservationIgnored private var hosts: Set<String> = []
    /// Devices that said they left. A join of theirs that arrives late is not acted on.
    @ObservationIgnored private var gone: Set<String> = []
    /// Devices a host put out. Nothing of theirs is acted on.
    @ObservationIgnored private var removed: Set<String> = []
    /// The newest decision taken for each device, this one among them.
    @ObservationIgnored private var decisions: [String: Decision] = [:]
    /// Devices this host said its decisions to when they joined. One may send its join again and
    /// again.
    @ObservationIgnored private var told: Set<String> = []
    @ObservationIgnored private var hostWatch: Task<Void, Never>?

    public init(
        engine: any CallEngine = WebRTCCallEngine(options: WebRTCCallEngine.Options(screen: nil)),
        relays: [String] = KannuConfiguration.defaultGuestRelays,
        makeTransport: (@Sendable () -> any GuestRoomTransport)? = nil,
        timing: Timing = Timing(),
        now: @escaping @Sendable () -> Date = { Date() },
        makeID: @escaping @Sendable () -> String = CallSignal.randomID,
        makeKey: @escaping @Sendable () -> GuestKey = { GuestKey() }
    ) {
        self.engine = engine
        engineSwitch = EngineSwitch(engine)
        pauseWatch = PauseWatch(interval: timing.pauseCheck, longest: timing.maxEventAge, now: now)
        self.makeTransport = makeTransport ?? { RelayGuestRoomTransport(relays: relays) }
        self.timing = timing
        self.now = now
        self.makeID = makeID
        self.makeKey = makeKey
    }

    /// The key this device has in the room it is in.
    public var deviceKey: String? { key?.publicKey }

    /// Follows the engine until its task is cancelled. Leaving the room is the caller's.
    public func observe() async {
        for await update in await engine.updates() { apply(update) }
    }

    /// Enters a room under a new key. A host needs the room's key; `name` is cut to what an
    /// event may carry. The device has joined once one relay took its join.
    public func join(_ room: GuestRoom, as role: Role, name: String) async {
        guard !isJoining, self.room?.id != room.id, role == .guest || room.isHosted else { return }
        let farewell = farewell
        let attempt = UUID()
        joining = attempt
        defer { if joining == attempt { joining = nil } }
        await depart(saying: farewell, ending: nil)
        guard joining == attempt else { return }
        ending = nil
        do {
            try await engineSwitch.start()
        } catch {
            CallLog.note("guest room: join failed before sending: \(error)")
            if joining == attempt { self.error = SessionModel.kannuError(error) }
            return
        }
        let key = makeKey()
        let proof = role == .host ? await Self.away { room.hostProof(for: key.publicKey) } : nil
        guard joining == attempt else { return }
        let transport = makeTransport()
        ownKeys.insert(key.publicKey)
        ownName = GuestSignal.name(name)
        self.key = key
        self.room = room
        self.role = role
        self.transport = transport
        self.proof = proof
        publish()
        pauseWatch.start { [weak self] in await self?.rejoin() ?? true }
        let events = await transport.open(roomID: room.id)
        // Leaving closed the transport, maybe before it opened.
        guard joining == attempt else { return await transport.close() }
        Task { [weak self] in
            for await event in events { await self?.receive(event, as: key) }
        }
        do {
            try await send(.join(name: ownName))
        } catch {
            guard joining == attempt else { return }
            await depart(saying: nil, ending: nil)
            guard joining == attempt else { return }
            self.error = SessionModel.kannuError(error)
        }
    }

    /// Whether leaving now ends the room for everyone in it: this device is a host and knows no
    /// other host there. One still joining has not heard who is there, and only leaves.
    public var leavingEndsRoom: Bool {
        room != nil && !isJoining && role == .host && !participants.contains { $0.isHost && $0.link != .failed }
    }

    private var farewell: GuestSignal { leavingEndsRoom ? .end : .leave }

    /// Leaves the room, or ends the join under way. A host that knows no other host there ends the
    /// room instead, and the answer is true. The microphone is off when it returns.
    @discardableResult
    public func leave() async -> Bool {
        let farewell = farewell
        joining = nil
        await depart(saying: farewell, ending: nil)
        return farewell == .end
    }

    /// Ends the room for every device in it. Only a host can.
    public func end() async {
        guard role == .host else { return }
        await depart(saying: .end, ending: nil)
    }

    public func setMuted(_ muted: Bool) async {
        guard room != nil else { return }
        isMuted = muted
        await engine.setMuted(muted)
    }

    /// Puts a guest out: every device closes its link to it. Only a host can, and never
    /// against a host.
    public func remove(_ device: String) async {
        guard role == .host, device != key?.publicKey, !hosts.contains(device) else { return }
        drop(device)
        await command(.remove(device: device))
    }

    /// Stops every device playing a guest's sound, or lets it be heard again. Only a host
    /// can, and never against a host.
    public func setSilenced(_ isSilenced: Bool, device: String) async {
        guard role == .host, device != key?.publicKey, !hosts.contains(device) else { return }
        var at = Int((now().timeIntervalSince1970 * 1000).rounded())
        // It replaces the decision held, also when another host's clock is ahead of this one.
        if let held = decisions[device] { at = min(max(at, held.at + 1), GuestSignal.maxAt) }
        guard take(Decision(on: isSilenced, at: at), for: device) else { return }
        syncPlaying(device)
        await command(.mute(device: device, on: isSilenced, at: at))
    }

    private func command(_ signal: GuestSignal) async {
        do {
            try await send(signal)
        } catch {
            self.error = SessionModel.kannuError(error)
        }
    }

    // MARK: Events from the room

    private func receive(_ event: GuestRoomEvent, as key: GuestKey) async {
        // The stream of an earlier stay may still deliver.
        guard let room, self.key == key, event.tags == [["h", room.id]] else { return }
        let sender = event.pubkey
        // A relay hands a device its own events back.
        guard !ownKeys.contains(sender), !removed.contains(sender) else { return }
        let isKnownHost = hosts.contains(sender)
        let opened = await Self.away { () -> (signal: GuestSignal, proves: Bool)? in
            guard let (signal, proof) = GuestSignal.open(event, in: room) else { return nil }
            return (signal, !isKnownHost && proof.map { room.isHost($0, device: sender) } == true)
        }
        // The device may have left, or put the sender out, while the event was read.
        guard let (signal, proves) = opened, self.key == key, !removed.contains(sender) else { return }
        if proves {
            hosts.insert(sender)
            // Taken before this device knew that no decision stands against the sender.
            if decisions.removeValue(forKey: sender) != nil { syncPlaying(sender) }
            publish()
        }
        let isHost = hosts.contains(sender)
        let age = now().timeIntervalSince1970 - Double(event.createdAt)
        CallLog.note("guest room: got \(signal.name) from \(sender.prefix(8)), \(age.rounded()) s old, host: \(isHost)")

        if signal == .leave {
            gone.insert(sender)
            names[sender] = nil
            closeLink(to: sender)
            publish()
            return
        }
        guard abs(age) <= timing.maxEventAge else {
            CallLog.note("guest room: dropped, too old")
            return
        }
        switch signal {
        case .end:
            guard isHost else { return }
            await depart(saying: nil, ending: .ended)
            return
        case .remove(let device):
            guard isHost, !names(device, aHostAs: key) else { return }
            if device == key.publicKey {
                await depart(saying: nil, ending: .removed)
                return
            }
            drop(device)
        case .mute(let device, let on, let at):
            guard isHost, !names(device, aHostAs: key) else { return }
            guard take(Decision(on: on, at: at), for: device) else {
                CallLog.note("guest room: dropped, an older decision")
                return
            }
            if device == key.publicKey {
                isSilenced = on
            } else {
                syncPlaying(device)
            }
        case .join(let name):
            guard !gone.contains(sender), hasRoom(for: sender) else { return }
            names[sender] = name
            // A device says its join again when the app was paused and lost a link. It may have
            // missed decisions meanwhile.
            if links[sender]?.isAlive == false {
                closeLink(to: sender)
                told.remove(sender)
            }
            publish()
            if role == .host, told.insert(sender).inserted { sayDecisions(to: sender, as: key) }
        case .offer(let to, let link, let sdp, let name):
            guard !gone.contains(sender) else { return }
            learn(name, of: sender)
            if to == key.publicKey { receiveOffer(sdp, link: link, from: sender, me: key.publicKey) }
        case .answer(let to, let link, let sdp, let name):
            guard !gone.contains(sender) else { return }
            learn(name, of: sender)
            if to == key.publicKey { receiveAnswer(sdp, link: link, from: sender) }
        case .leave:
            return
        }
        // Any fresh event shows its sender is in the room, also when its join never arrived.
        if links[sender] == nil, !gone.contains(sender) { startOffer(to: sender) }
    }

    /// Whether a remove or a mute names a host, which no device acts on.
    private func names(_ device: String, aHostAs key: GuestKey) -> Bool {
        hosts.contains(device) || (device == key.publicKey && role == .host)
    }

    /// Whether a link to the device exists or one more may be opened.
    private func hasRoom(for peer: String) -> Bool {
        links[peer] != nil || links.values.count(where: { $0.state != .failed }) < Self.maxLinks
    }

    /// Takes the name an offer or an answer carried, for a device whose join never arrived. An empty
    /// one counts as none.
    private func learn(_ name: String?, of sender: String) {
        guard let name, !name.isEmpty, hasRoom(for: sender) else { return }
        names[sender] = name
        publish()
    }

    private func drop(_ device: String) {
        removed.insert(device)
        names[device] = nil
        decisions[device] = nil
        closeLink(to: device)
        publish()
    }

    /// Holds a decision, unless the one held for the device is newer. Of two made at the same
    /// moment, silenced stands.
    private func take(_ decision: Decision, for device: String) -> Bool {
        if let held = decisions[device] {
            guard decision.at > held.at || (decision.at == held.at && (decision.on || !held.on)) else { return false }
        }
        decisions[device] = decision
        return true
    }

    /// Says the decisions held for the device that joined and for those this one has a link to
    /// again, each with the moment it was made.
    private func sayDecisions(to joiner: String, as key: GuestKey) {
        for (device, decision) in decisions where device == joiner || links[device] != nil {
            Task {
                guard self.key == key else { return }
                try? await send(.mute(device: device, on: decision.on, at: decision.at))
            }
        }
    }

    /// Has the engine play the device's sound as the decision held when the task runs says, so
    /// the newest of several stands.
    private func syncPlaying(_ device: String) {
        Task {
            guard let link = links[device] else { return }
            await engine.setPlaying(decisions[device]?.on != true, link: link.engineID)
        }
        publish()
    }

    private func startOffer(to peer: String) {
        guard hasRoom(for: peer) else { return }
        let link = Link(id: makeID(), phase: .offering)
        let name = ownName
        open(link, to: peer)
        negotiate(link, with: peer) { engine in
            let sdp = try await engine.offer(link: link.engineID)
            return .offer(to: peer, link: link.id, sdp: sdp, name: name)
        }
    }

    private func receiveOffer(_ sdp: String, link id: String, from peer: String, me: String) {
        if let existing = links[peer] {
            if existing.id == id { return }
            // Both devices offered. The offer of the lower key stands while it can still be answered.
            if existing.phase == .offering, existing.state != .failed, me.utf8.lexicographicallyPrecedes(peer.utf8) {
                return
            }
            closeLink(to: peer)
        }
        guard hasRoom(for: peer) else { return }
        let link = Link(id: id, phase: .answering)
        let name = ownName
        open(link, to: peer)
        negotiate(link, with: peer) { engine in
            let answer = try await engine.answer(link: link.engineID, offer: sdp)
            return .answer(to: peer, link: id, sdp: answer, name: name)
        }
    }

    private func receiveAnswer(_ sdp: String, link id: String, from peer: String) {
        guard let link = links[peer], link.id == id, link.phase == .offering else { return }
        links[peer]?.phase = .established
        Task {
            do {
                try await engine.accept(answer: sdp, link: link.engineID)
            } catch {
                fail(link)
            }
        }
    }

    private func open(_ link: Link, to peer: String) {
        links[peer] = link
        publish()
        Task {
            try? await Task.sleep(for: timing.connectTimeout)
            if let current = links[peer], current.engineID == link.engineID, !current.hasConnected { fail(link) }
        }
    }

    /// Asks the engine for the link's description and sends it, unless the link was closed or
    /// replaced while the engine gathered its candidates.
    private func negotiate(
        _ link: Link, with peer: String, _ describe: @escaping @Sendable (any CallEngine) async throws -> GuestSignal
    ) {
        Task {
            do {
                let signal = try await describe(engine)
                guard links[peer]?.engineID == link.engineID else { return }
                if decisions[peer]?.on == true { await engine.setPlaying(false, link: link.engineID) }
                try await send(signal)
                if links[peer]?.engineID == link.engineID, link.phase == .answering {
                    links[peer]?.phase = .established
                }
            } catch {
                CallLog.note("guest room: link to \(peer.prefix(8)) failed while negotiating: \(error)")
                fail(link)
            }
        }
    }

    // MARK: Links

    private func apply(_ update: CallLinkUpdate) {
        guard let peer = links.first(where: { $0.value.engineID == update.link })?.key else { return }
        links[peer]?.state = update.state
        CallLog.note("guest room: link to \(peer.prefix(8)) is \(update.state)")
        if update.state == .connected { links[peer]?.hasConnected = true }
        publish()
    }

    private func fail(_ link: Link) {
        guard let peer = links.first(where: { $0.value.engineID == link.engineID })?.key else { return }
        links[peer]?.state = .failed
        CallLog.note("guest room: link to \(peer.prefix(8)) failed")
        publish()
        Task { await engine.close(link: link.engineID) }
    }

    private func closeLink(to peer: String) {
        guard let link = links.removeValue(forKey: peer) else { return }
        Task { await engine.close(link: link.engineID) }
    }

    /// Leaves the room, saying `signal` to it first when there is one.
    private func depart(saying signal: GuestSignal?, ending: Ending?) async {
        guard let room else { return await engineSwitch.stop() }
        let leaving = (key: key, proof: proof, date: now())
        let transport = self.transport
        self.room = nil
        role = nil
        key = nil
        ownName = ""
        proof = nil
        self.transport = nil
        links = [:]
        names = [:]
        hosts = []
        gone = []
        removed = []
        decisions = [:]
        told = []
        isMuted = false
        isSilenced = false
        hostWatch?.cancel()
        hostWatch = nil
        pauseWatch.stop()
        publish()
        if let ending {
            self.ending = ending
            onEnding?(room, ending)
        }
        await engineSwitch.stop()
        if let signal, let key = leaving.key,
            let last = await Self.away({
                signal.sealed(in: room, by: key, host: leaving.proof, at: leaving.date)
            })
        {
            try? await transport?.send(last)
        }
        await transport?.close()
    }

    /// Says the join again after a pause, unless every link lives, and answers whether it did.
    private func rejoin() async -> Bool {
        guard room != nil, !isJoining, links.isEmpty || !links.values.allSatisfy(\.isAlive) else { return false }
        return (try? await send(.join(name: ownName))) != nil
    }

    // MARK: Helpers

    /// Signing and checking run off the main actor: each takes milliseconds in a debug build.
    private static func away<Value: Sendable>(_ work: @escaping @Sendable () -> Value) async -> Value {
        await Task.detached(operation: work).value
    }

    private func send(_ signal: GuestSignal) async throws {
        guard let transport, let room, let key else { throw KannuError.notReady }
        let proof = proof
        let date = now()
        guard let event = await Self.away({ signal.sealed(in: room, by: key, host: proof, at: date) }) else {
            throw KannuError.notReady
        }
        // The device left while the event was signed.
        guard self.key == key else { return }
        do {
            try await transport.send(event)
            CallLog.note("guest room: sent \(signal.name), \(event.frame.utf8.count) bytes")
        } catch {
            CallLog.note("guest room: sending \(signal.name) failed: \(error)")
            throw error
        }
    }

    private func publish() {
        participants = links.map { peer, link in
            Participant(
                id: peer, name: names[peer], isHost: hosts.contains(peer), link: link.state,
                isSilenced: decisions[peer]?.on == true)
        }.sorted { ($0.name ?? "", $0.id) < ($1.name ?? "", $1.id) }
        watchHosts()
    }

    /// A guest counts the time it has no connected link to a host, from its join or from the
    /// loss of its last such link, and leaves when that reaches the time the rules give.
    private func watchHosts() {
        guard role == .guest, let key else { return }
        if links.contains(where: { hosts.contains($0.key) && $0.value.state == .connected }) {
            hostWatch?.cancel()
            hostWatch = nil
        } else if hostWatch == nil {
            hostWatch = Task { [weak self, timing] in
                guard (try? await Task.sleep(for: timing.hostlessTimeout)) != nil, let self, self.key == key
                else { return }
                self.hostWatch = nil
                await self.depart(saying: .leave, ending: .over)
            }
        }
    }
}

extension GuestSignal {
    fileprivate var name: String {
        switch self {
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
