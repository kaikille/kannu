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
        /// How loud this device plays the other, in percent.
        public var volume = CallChoicesModel.normalVolume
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
        /// apart. A host acts on a join, an offer and an answer up to twice as far off. It is also
        /// how long the app has to stand still for a pause, and how long the device looks after one.
        public var maxEventAge: TimeInterval
        /// A link that has not connected within this time has failed.
        public var connectTimeout: Duration
        /// A guest that has no connected link to a host for this long leaves.
        public var hostlessTimeout: Duration
        /// A host has heard who else is there once a relay took its join, or the join it said again,
        /// this long ago. The one that made the room needs it only after a pause or a lost link.
        public var hostSettling: Duration
        /// A host tells the room at most once in this time that a device it hears is out.
        public var removeInterval: Duration
        /// How often a device in the room checks whether the app was paused.
        public var pauseCheck: Duration
        /// Several who come, or go, within this time make one sound.
        var chimesApart = Duration.seconds(1)

        public init(
            maxEventAge: TimeInterval = 60, connectTimeout: Duration = .seconds(30),
            hostlessTimeout: Duration = .seconds(30), hostSettling: Duration = .seconds(30),
            removeInterval: Duration = .seconds(5), pauseCheck: Duration = .seconds(5)
        ) {
            self.maxEventAge = maxEventAge
            self.connectTimeout = connectTimeout
            self.hostlessTimeout = hostlessTimeout
            self.hostSettling = hostSettling
            self.removeInterval = removeInterval
            self.pauseCheck = pauseCheck
        }
    }

    /// A device keeps links to this many other devices.
    public static let maxLinks = 8
    /// A device opens this many new links with one other device at most in any `newLinksTime`
    /// seconds: each makes it start WebRTC anew.
    static let maxNewLinks = 8
    static let newLinksTime: TimeInterval = 30

    /// The sound of this device's calls, the voice room's too.
    public let choices: CallChoicesModel
    public private(set) var room: GuestRoom? {
        didSet { choices.set(.guest, isJoined: room != nil) }
    }
    public private(set) var role: Role?
    public var isJoining: Bool { joining != nil }
    /// Whether a host silenced this device: the others do not play its sound.
    public private(set) var isSilenced = false
    /// The other devices in the room.
    public private(set) var participants: [Participant] = []
    /// How the call in the room is.
    public var connection: RoomConnection { RoomConnection(links: participants.map(\.link)) }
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
        /// Whether this host said its decisions again to a device whose link failed and for which
        /// there was no place.
        var hasToldAgain = false

        /// Whether the link carries sound or is being opened. One that lost its packets does not count.
        var isAlive: Bool { state == .connected || (state == .connecting && !hasConnected) }
    }

    /// The join under way. Leaving ends it: a join that finds another here, or none, stops.
    private var joining: UUID?
    /// The hosts this device knows in the room now: each from any event taken from it until it
    /// leaves or a link to it that had connected fails.
    private var otherHosts: Set<String> = []
    /// Whether this device made the room in this stay, or has listened to it for long enough to
    /// have heard who is there. Neither outlasts a pause, a lost host or the loss of its last link.
    private var isSettled = false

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
    @ObservationIgnored private let wait: @Sendable (Duration) async throws -> Void
    @ObservationIgnored private let now: @Sendable () -> Date
    /// Not moved when a person sets the clock.
    @ObservationIgnored private let uptime: @Sendable () -> ContinuousClock.Instant
    @ObservationIgnored private let makeID: @Sendable () -> String
    @ObservationIgnored private let makeKey: @Sendable () -> GuestKey
    @ObservationIgnored private var transport: (any GuestRoomTransport)?
    @ObservationIgnored private var key: GuestKey?
    @ObservationIgnored private var proof: GuestHostProof?
    @ObservationIgnored private var ownKeys: Set<String> = []
    @ObservationIgnored private var ownName = ""
    @ObservationIgnored private var links: [String: Link] = [:]
    @ObservationIgnored private var comings: Comings<String>
    /// By device, for this stay: a guest room shows no account, and a key lasts no longer.
    @ObservationIgnored private var volumes: [String: Int] = [:]
    @ObservationIgnored private var names: [String: String] = [:]
    /// Devices that proved to be hosts, also when they have left since.
    @ObservationIgnored private var hosts: Set<String> = []
    /// Devices that said they left. A join of theirs that arrives late is not acted on.
    @ObservationIgnored private var gone: Set<String> = []
    /// Devices a host put out. Nothing of theirs is acted on, and a host tells the room of each
    /// again when it hears one.
    @ObservationIgnored private var removed: Set<String> = []
    /// The newest decision taken for each device, this one among them.
    @ObservationIgnored private var decisions: [String: Decision] = [:]
    /// The devices this host told the room are out in the last `removeInterval`, with whether it
    /// has heard one since.
    @ObservationIgnored private var heardSince: [String: Bool] = [:]
    /// Devices this host said its decisions to, at the first event it took from them. One may
    /// send its join again and again.
    @ObservationIgnored private var told: Set<String> = []
    /// When this device opened its newest links with each device, the ones closed since among them.
    @ObservationIgnored private var opened: [String: [Date]] = [:]
    /// Whether the join of this stay was handed to the transport.
    @ObservationIgnored private var hasSentJoin = false
    @ObservationIgnored private var hostWatch: Task<Void, Never>?
    /// The time a host listens. Nil while no relay has taken this device's join, or the join it
    /// has to say again.
    @ObservationIgnored private var settling: Task<Void, Never>?

    public init(
        engine: (any CallEngine)? = nil, choices: CallChoicesModel = CallChoicesModel(),
        relays: [String] = KannuConfiguration.defaultGuestRelays,
        makeTransport: (@Sendable () -> any GuestRoomTransport)? = nil,
        timing: Timing = Timing(),
        now: @escaping @Sendable () -> Date = { Date() },
        uptime: @escaping @Sendable () -> ContinuousClock.Instant = { .now },
        wait: @escaping @Sendable (Duration) async throws -> Void = { try await Task.sleep(for: $0) },
        makeID: @escaping @Sendable () -> String = CallSignal.randomID,
        makeKey: @escaping @Sendable () -> GuestKey = { GuestKey() }
    ) {
        self.choices = choices
        let engine = engine ?? WebRTCCallEngine(options: WebRTCCallEngine.Options(screen: nil, sound: choices.sound))
        self.engine = engine
        engineSwitch = EngineSwitch(engine)
        pauseWatch = PauseWatch(interval: timing.pauseCheck, longest: timing.maxEventAge, now: now)
        self.makeTransport = makeTransport ?? { RelayGuestRoomTransport(relays: relays) }
        self.timing = timing
        self.now = now
        self.uptime = uptime
        self.wait = wait
        self.makeID = makeID
        self.makeKey = makeKey
        comings = Comings(apart: timing.chimesApart)
    }

    /// The key this device has in the room it is in.
    public var deviceKey: String? { key?.publicKey }

    /// Follows the engine until its task is cancelled. Leaving the room is the caller's.
    public func observe() async {
        for await update in await engine.updates() { apply(update) }
    }

    /// Enters a room under a new key. A host needs the room's key; `name` is cut to what an
    /// event may carry. The device has joined once one relay took its join. `isMaker` says that
    /// this stay begins with this device making the room, so that nobody can be in it yet.
    public func join(_ room: GuestRoom, as role: Role, name: String, isMaker: Bool = false) async {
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
        comings.start(enteredAt: now(), present: [])
        publish()
        pauseWatch.start(paused: { [weak self] in self?.listenAfterPause() }) { [weak self] in
            await self?.rejoin() ?? true
        }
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
            return
        }
        settle(as: key, in: timing.hostSettling)
        if isMaker, self.key == key { isSettled = true }
    }

    /// Begins the time a host listens before it takes itself for the only one there.
    private func settle(as key: GuestKey, in time: Duration) {
        guard self.key == key else { return }
        unsettle()
        settling = Task { [weak self, wait] in
            guard (try? await wait(time)) != nil, !Task.isCancelled else { return }
            self?.isSettled = true
        }
    }

    /// Hosts may have joined during the pause, and right after it a dead link still reads as
    /// connected. So nothing is settled until the looks after it are over. While a join has to be
    /// said again, the time counts from that one alone.
    private func listenAfterPause() {
        guard let key, settling != nil else { return }
        settle(as: key, in: .seconds(timing.maxEventAge))
    }

    /// Until a relay takes the join said again, the device cannot know who is there.
    private func unsettle() {
        settling?.cancel()
        settling = nil
        isSettled = false
    }

    /// Whether leaving now ends the room for everyone in it: this device is a host, knows no
    /// other host there and is settled, which one still joining is not.
    public var leavingEndsRoom: Bool { role == .host && isSettled && otherHosts.isEmpty }

    private var farewell: GuestSignal { leavingEndsRoom ? .end : .leave }

    /// Leaves the room, or ends the join under way. When `leavingEndsRoom` it ends the room
    /// instead, and the answer is true, unless `mayEnd` is false. The microphone is off when it
    /// returns.
    @discardableResult
    public func leave(mayEnd: Bool = true) async -> Bool {
        let farewell = mayEnd ? farewell : .leave
        joining = nil
        await depart(saying: farewell, ending: nil)
        return farewell == .end
    }

    /// Ends the room for every device in it. Only a host can.
    public func end() async {
        guard role == .host else { return }
        await depart(saying: .end, ending: nil)
    }

    /// Puts a guest out: every device closes its link to it. Only a host can, and never
    /// against a host.
    public func remove(_ device: String) async {
        guard role == .host, device != key?.publicKey, !hosts.contains(device) else { return }
        drop(device)
        if let key { holdRemoves(of: device, as: key) }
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
        guard !ownKeys.contains(sender) else { return }
        let isKnownHost = hosts.contains(sender)
        let opened = await Self.away { () -> (signal: GuestSignal, proves: Bool)? in
            guard let (signal, proof) = GuestSignal.open(event, in: room) else { return nil }
            return (signal, !isKnownHost && proof.map { room.isHost($0, device: sender) } == true)
        }
        // The device may have left while the event was read.
        guard let (signal, proves) = opened, self.key == key else { return }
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
            otherHosts.remove(sender)
            names[sender] = nil
            choices.play(comings.left(sender, at: uptime()))
            closeLink(to: sender)
            publish()
            return
        }
        guard abs(age) <= (role == .host && signal.opensLinks ? 2 : 1) * timing.maxEventAge else {
            CallLog.note("guest room: dropped, too old")
            return
        }
        if role == .host, !isHost, gone.contains(sender) || removed.contains(sender) {
            // It goes on where no host lists it, heard by those who joined since.
            drop(sender)
            sayRemoved(sender, as: key)
            return
        }
        guard !removed.contains(sender), !signal.opensLinks || !gone.contains(sender) else { return }
        if isHost, !gone.contains(sender) { otherHosts.insert(sender) }
        // A device says its join again when the app was paused and lost a link. It may have missed
        // decisions meanwhile.
        if case .join = signal, let link = links[sender], !link.isAlive, mayOpenLink(with: sender) {
            if hasPlace(for: sender) {
                closeLink(to: sender)
                told.remove(sender)
            } else if !link.hasToldAgain {
                links[sender]?.hasToldAgain = true
                told.remove(sender)
            }
        }
        if role == .host, told.insert(sender).inserted {
            for (device, decision) in decisions {
                say(.mute(device: device, on: decision.on, at: decision.at), as: key)
            }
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
            learn(name, of: sender)
            comings.joined(sender, sentAt: Date(timeIntervalSince1970: Double(event.createdAt)))
        case .offer(let to, let link, let sdp, let name):
            learn(name, of: sender)
            if to == key.publicKey { receiveOffer(sdp, link: link, from: sender, me: key.publicKey) }
        case .answer(let to, let link, let sdp, let name):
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

    /// Whether the room has a place for a new link to the device, in place of any it has. One
    /// whose link failed keeps that link while there is none, so that a host can still silence it
    /// or put it out.
    private func hasPlace(for peer: String) -> Bool {
        links.count(where: { $0.key != peer && $0.value.state != .failed }) < Self.maxLinks
    }

    /// Whether one more link with the device may be opened now, however many of those before are
    /// still open.
    private func mayOpenLink(with peer: String) -> Bool {
        let now = now()
        opened = opened.compactMapValues { times in
            let recent = times.filter { abs(now.timeIntervalSince($0)) < Self.newLinksTime }
            return recent.isEmpty ? nil : recent
        }
        return opened[peer, default: []].count < Self.maxNewLinks
    }

    /// Takes the name a join, an offer or an answer carried. One with nothing to see counts as none.
    private func learn(_ name: String?, of sender: String) {
        guard let name = name.flatMap(GuestSignal.shown), links[sender] != nil || hasPlace(for: sender)
        else { return }
        names[sender] = name
        publish()
    }

    private func drop(_ device: String) {
        removed.insert(device)
        names[device] = nil
        decisions[device] = nil
        choices.play(comings.left(device, at: uptime()))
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

    /// Tells the room something nobody here asked for just now, so a relay that does not take it is
    /// no fault to show.
    private func say(_ signal: GuestSignal, as key: GuestKey) {
        Task {
            guard self.key == key else { return }
            try? await send(signal)
        }
    }

    /// Tells the room that a device is out, unless it did so just now: the events that come until
    /// `removeInterval` has passed are answered together, at its end.
    private func sayRemoved(_ device: String, as key: GuestKey) {
        guard heardSince[device] == nil else {
            heardSince[device] = true
            return
        }
        holdRemoves(of: device, as: key)
        say(.remove(device: device), as: key)
    }

    private func holdRemoves(of device: String, as key: GuestKey) {
        heardSince[device] = false
        Task { [weak self, timing, wait] in
            guard (try? await wait(timing.removeInterval)) != nil, let self, self.key == key else { return }
            if self.heardSince.removeValue(forKey: device) == true { self.sayRemoved(device, as: key) }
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

    /// For this device's ears alone and for this stay. A silenced guest stays silent at any volume.
    public func setVolume(_ percent: Int, of device: String) {
        guard let link = links[device] else { return }
        volumes[device] = min(max(percent, CallChoicesModel.volumes.lowerBound), CallChoicesModel.volumes.upperBound)
        if link.state != .failed { Task { await engine.setVolume(volume(of: device), link: link.engineID) } }
        publish()
    }

    private func volume(of device: String) -> Int { volumes[device] ?? CallChoicesModel.normalVolume }

    private func startOffer(to peer: String) {
        guard hasPlace(for: peer), mayOpenLink(with: peer) else { return }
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
        }
        guard hasPlace(for: peer), mayOpenLink(with: peer) else { return }
        closeLink(to: peer)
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
        opened[peer, default: []].append(now())
        publish()
        Task {
            try? await wait(timing.connectTimeout)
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
                await engine.setVolume(volume(of: peer), link: link.engineID)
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
        guard let (peer, link) = links.first(where: { $0.value.engineID == update.link }), link.state != .failed
        else { return }
        CallLog.note("guest room: link to \(peer.prefix(8)) is \(update.state)")
        guard update.state != .failed else { return fail(link) }
        links[peer]?.state = update.state
        if update.state == .connected {
            links[peer]?.hasConnected = true
            choices.play(comings.connected(peer, at: uptime()))
        }
        publish()
    }

    /// Closes this end of the link, so that it stays failed whatever the engine would still say.
    private func fail(_ link: Link) {
        guard let (peer, link) = links.first(where: { $0.value.engineID == link.engineID }), link.state != .failed
        else { return }
        links[peer]?.state = .failed
        // A link that never connected says nothing about its host: two devices in one room may have
        // no way to each other. One that had may have failed on this side, with the host still
        // there, so this device says its join again. So it does when none is left that had: then
        // its own network may have been gone, and a host may have joined meanwhile.
        if role == .host, link.hasConnected {
            let wasHost = otherHosts.remove(peer) != nil
            if wasHost || !links.values.contains(where: { $0.hasConnected && $0.state != .failed }) {
                unsettle()
                pauseWatch.look()
            }
        }
        CallLog.note("guest room: link to \(peer.prefix(8)) failed")
        publish()
        Task { await engine.close(link: link.engineID) }
    }

    private func closeLink(to peer: String) {
        guard let link = links.removeValue(forKey: peer), link.state != .failed else { return }
        Task { await engine.close(link: link.engineID) }
    }

    /// Leaves the room, saying `signal` to it first when there is one and the room may have heard
    /// of this device.
    private func depart(saying signal: GuestSignal?, ending: Ending?) async {
        guard let room else { return await engineSwitch.stop() }
        let signal = hasSentJoin ? signal : nil
        let leaving = (key: key, proof: proof, date: now())
        let transport = self.transport
        self.room = nil
        role = nil
        key = nil
        ownName = ""
        proof = nil
        self.transport = nil
        links = [:]
        volumes = [:]
        names = [:]
        hosts = []
        gone = []
        removed = []
        heardSince = [:]
        decisions = [:]
        told = []
        opened = [:]
        otherHosts = []
        unsettle()
        hasSentJoin = false
        isSilenced = false
        hostWatch?.cancel()
        hostWatch = nil
        pauseWatch.stop()
        publish()
        if let ending {
            joining = nil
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

    /// Says the join again after a pause, unless every link lives, or after a host or the last link
    /// was lost, and answers whether it did.
    private func rejoin() async -> Bool {
        guard let key, !isJoining else { return false }
        // The links to the other hosts die of a pause, and hosts may have joined during it.
        if links.isEmpty || !links.values.allSatisfy(\.isAlive) { unsettle() }
        guard settling == nil, (try? await send(.join(name: ownName))) != nil else { return false }
        settle(as: key, in: timing.hostSettling)
        return true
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
        if case .join = signal { hasSentJoin = true }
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
                isSilenced: decisions[peer]?.on == true, volume: volume(of: peer))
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
            hostWatch = Task { [weak self, timing, wait] in
                guard (try? await wait(timing.hostlessTimeout)) != nil, let self, self.key == key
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
