import Foundation
import Observation

/// The voice rooms of one account on this device: the room it is in, its links to the other
/// devices there, and who was seen in the rooms it is not in. src/docs/design.md has the rules
/// as the spec every platform follows.
@MainActor
@Observable
public final class VoiceRoomModel {
    public struct Participant: Sendable, Identifiable, Equatable {
        public let id: CallPeer
        /// Nil when the group's member list has no name for the account.
        public var name: String?
        public var isOwnAccount: Bool
        /// Nil for a device seen in a room this device is not in.
        public var link: CallLinkState?
        /// Whether pictures of the device's screen arrive.
        public var isSharingScreen = false
        /// Whether the link was connected before in this stay, is not now, and may come back by
        /// itself: it is being opened anew, or it failed and this device still says its join for it.
        public var isConnectingAgain = false
        public var isSpeaking = false
        /// Whether the device sends no sound. A guest's page and an older app send silence, and are
        /// not told from a quiet person.
        public var isMuted = false
        /// Whether the device said that its person hears nobody.
        public var isDeafened = false
        /// How loud this device plays the person, in percent.
        public var volume = CallChoicesModel.normalVolume
        /// What names the link to the device, another for each one opened anew. Nil without one.
        public var linkID: String?

        /// What a row says of the device beside who speaks: the first of these that holds.
        public enum Mark: Sendable, Equatable {
            case connectingAgain
            case deafened
            case muted
            case link(CallLinkState)
        }

        /// Nil for a device in a room this device is not in, of which nothing tells.
        public var mark: Mark? {
            if isConnectingAgain { return .connectingAgain }
            guard let link else { return nil }
            if link == .connected, isDeafened { return .deafened }
            if link == .connected, isMuted { return .muted }
            return .link(link)
        }
    }

    public struct Timing: Sendable {
        /// A join, an offer or an answer older or newer than this by its sender's clock is
        /// not acted on.
        public var maxEventAge: TimeInterval
        /// A link that has not connected within this time has failed.
        public var connectTimeout: Duration
        /// How often a device in the room checks whether the app was paused, whether a link that
        /// failed calls for a join, and whether to say that it is there.
        public var pauseCheck: Duration
        /// Several who come, or go, within this time make one sound.
        var chimesApart = Duration.seconds(1)
        /// A device says its join again this long after a link that was connected failed, and then
        /// this long after each such join while the link is still failed.
        var joinAgainAfter: [Duration] = [.seconds(1), .seconds(10), .seconds(30), .seconds(90)]
        /// A link that was connected for this long has all those joins again when it fails.
        var linkHolds = Duration.seconds(60)
        /// How often a device in the room looks who is speaking and who is muted.
        var soundCheck = Duration.milliseconds(200)
        /// How long a person counts as speaking after the last loud look.
        var speechHolds = Duration.milliseconds(800)
        /// A link that lives and brought no sound packet for this long is a muted person's.
        var mutedAfter = Duration.seconds(1)
        /// A device in the room says so when it has sent the room nothing for this long.
        var hereEvery = Duration.seconds(300)
        /// It says so this long after a switch of its hearing, once for all the switches meanwhile.
        var hereGathers = Duration.seconds(1)
        /// Outside the room a device stays on record this long after its newest event.
        var recordHolds: TimeInterval = 720
        /// How often the record is looked through for those whose time is up.
        var recordCheck = Duration.seconds(30)

        public init(
            maxEventAge: TimeInterval = 60, connectTimeout: Duration = .seconds(30),
            pauseCheck: Duration = .seconds(5)
        ) {
            self.maxEventAge = maxEventAge
            self.connectTimeout = connectTimeout
            self.pauseCheck = pauseCheck
        }

        fileprivate var speech: SpeechWatch { SpeechWatch(holds: Int(speechHolds / soundCheck)) }
        fileprivate var sound: SoundWatch {
            SoundWatch(speechHolds: Int(speechHolds / soundCheck), mutedAfter: Int(mutedAfter / soundCheck))
        }
    }

    public let account: Account
    /// The sound of this device's calls, a guest room's too.
    public let choices: CallChoicesModel
    public private(set) var joinedGroupID: String? {
        didSet {
            choices.set(.voice, isJoined: joinedGroupID != nil)
            // Not at the start: a view makes more models than it keeps.
            choices.onDeafen = { [weak self] in self?.oweHere() }
        }
    }
    public var isJoining: Bool { joining != nil }
    /// The group whose room this device is joining.
    public var joiningGroupID: String? { joining?.groupID }
    /// Set when a room ended because the account is out of its group, until it is read.
    public var isPutOut = false
    /// Whether the person at this device speaks, as the others hear it.
    public var isSpeaking: Bool { ownSpeech.isSpeaking && !choices.isMicrophoneClosed }
    private var ownSpeech: SpeechWatch
    /// Whether this device shows its screen to the room.
    public private(set) var isSharingScreen = false
    /// The other devices in the joined room.
    public private(set) var participants: [Participant] = []
    /// How the call in the joined room is.
    public var connection: RoomConnection {
        RoomConnection(
            links: participants.compactMap(\.link),
            isConnectingAgain: participants.contains(where: \.isConnectingAgain))
    }
    /// The device whose screen is shown: the first in `participants` that shares one.
    public private(set) var shownScreen: CallPeer?
    /// By group, the devices seen joining a room this device is not in. Only a hint: a device
    /// that dropped out without leaving stays listed for `Timing.recordHolds`.
    public private(set) var seen: [String: [Participant]] = [:]
    public var error: KannuError?
    /// Runs before this device enters a room. A device is in one room at a time, so the guest
    /// rooms' model leaves its room here, one it is still joining too, and returns once its
    /// microphone is off.
    @ObservationIgnored public var beforeJoining: (@MainActor () async -> Void)?

    private struct Link: RoomLink {
        let id: String
        let engineID = UUID().uuidString
        var phase: RoomLinkPhase
        let isOwn: Bool
        var state = CallLinkState.connecting
        /// When it first was.
        var connectedAt: ContinuousClock.Instant?
        var answeredAt: Date?
        var hasConnected: Bool { connectedAt != nil }
        var screenIsOn = false
        /// Nil while it is not connected.
        var sound: SoundWatch?

        init(id: String, phase: RoomLinkPhase) {
            self.id = id
            self.phase = phase
            isOwn = phase == .offering
        }
    }

    /// A device whose link was connected in this stay.
    private struct Reached {
        /// The joins said for its failed link since a link to it last held.
        var joins = 0
        /// When the next one is due, or after the last when it is given up. Nil once it is.
        var due: ContinuousClock.Instant?
    }

    private struct Join: Equatable {
        let id = UUID()
        let groupID: String
    }

    /// The join under way. Leaving ends it: a join that finds another here, or none, stops.
    private var joining: Join?

    @ObservationIgnored private let service: any ChatService
    @ObservationIgnored private let engine: any CallEngine
    @ObservationIgnored private let engineSwitch: EngineSwitch
    @ObservationIgnored private let pauseWatch: PauseWatch
    @ObservationIgnored private let timing: Timing
    @ObservationIgnored private let now: @Sendable () -> Date
    /// Not moved when a person sets the clock.
    @ObservationIgnored private let uptime: @Sendable () -> ContinuousClock.Instant
    @ObservationIgnored private let wait: @Sendable (Duration) async throws -> Void
    @ObservationIgnored private let makeID: @Sendable () -> String
    @ObservationIgnored private var session: String?
    @ObservationIgnored private var ownSessions: Set<String> = []
    @ObservationIgnored private var links: [CallPeer: Link] = [:]
    @ObservationIgnored private var reached: [CallPeer: Reached] = [:]
    @ObservationIgnored private var comings: Comings<CallPeer>
    @ObservationIgnored private var isJoiningAgain = false
    @ObservationIgnored private var soundLooks: Task<Void, Never>?
    /// What each device in the room said last of its hearing, with the number of that `here`.
    @ObservationIgnored private var heard: [CallPeer: (isDeafened: Bool, number: Int)] = [:]
    /// The last number given in this stay, and when the device last sent the room something.
    @ObservationIgnored private var hereNumber = 0
    @ObservationIgnored private var saidAt = ContinuousClock.now
    /// Whether a `here` waits for more switches, is on its way, or has yet to go.
    @ObservationIgnored private var isGatheringHere = false
    @ObservationIgnored private var isSayingHere = false
    @ObservationIgnored private var isHereOwed = false
    /// By group, when the newest event of each device on record was sent.
    @ObservationIgnored private var hints: [String: [CallPeer: Date]] = [:]
    @ObservationIgnored private var recordLooks: Task<Void, Never>?
    /// In the joined room, when the newest event of each device was sent: the room's record, for
    /// when this device is outside it again.
    @ObservationIgnored private var heardFrom: [CallPeer: Date] = [:]
    /// The leaves on their way to the group, one after another.
    @ObservationIgnored private var sendingLeaves: Task<Void, Never>?
    /// Devices that said they left. A join of theirs that arrives late is not acted on.
    @ObservationIgnored private var gone: Set<CallPeer> = []
    @ObservationIgnored private var members: [String: [String: GroupMember]] = [:]
    /// How often each group was told to have changed. A member list read meanwhile may be the one
    /// before the change.
    @ObservationIgnored private var changes: [String: Int] = [:]
    @ObservationIgnored private var isStartingScreenShare = false
    /// The events of the groups handled so far, for the tests to wait for.
    @ObservationIgnored private(set) var eventsHandled = 0

    /// A room keeps links to this many devices of one account at most, or one member could make
    /// every device open any number.
    static let maxDevicesPerAccount = 8

    public init(
        account: Account, service: any ChatService, engine: (any CallEngine)? = nil,
        choices: CallChoicesModel = CallChoicesModel(), timing: Timing = Timing(),
        now: @escaping @Sendable () -> Date = { Date() },
        uptime: @escaping @Sendable () -> ContinuousClock.Instant = { .now },
        wait: @escaping @Sendable (Duration) async throws -> Void = { try await Task.sleep(for: $0) },
        makeID: @escaping @Sendable () -> String = CallSignal.randomID
    ) {
        self.account = account
        self.service = service
        self.choices = choices
        let engine = engine ?? WebRTCCallEngine(options: WebRTCCallEngine.Options(sound: choices.sound))
        self.engine = engine
        engineSwitch = EngineSwitch(engine)
        pauseWatch = PauseWatch(interval: timing.pauseCheck, longest: timing.maxEventAge, now: now)
        self.timing = timing
        self.now = now
        self.uptime = uptime
        self.wait = wait
        self.makeID = makeID
        ownSpeech = timing.speech
        comings = Comings(apart: timing.chimesApart)
    }

    /// Follows the groups' events and the engine until the view goes away, then leaves the room.
    public func observe() async {
        await withTaskGroup(of: Void.self) { group in
            group.addTask {
                for await event in await self.service.groupEvents() {
                    await self.handle(event)
                    await self.countEvent()
                }
            }
            group.addTask {
                for await update in await self.engine.updates() { await self.apply(update) }
            }
            group.addTask {
                for await update in await self.engine.screenUpdates() { await self.apply(update) }
            }
        }
        // In a task of its own: MarmotKit sends nothing from a cancelled one.
        await Task { await leave() }.value
    }

    private func countEvent() { eventsHandled += 1 }

    public func join(groupID: String) async {
        guard !isJoining, joinedGroupID != groupID else { return }
        let attempt = Join(groupID: groupID)
        joining = attempt
        defer { if joining == attempt { joining = nil } }
        await beforeJoining?()
        guard joining == attempt else { return }
        await leaveRoom()
        do {
            var known: Int?
            while known != changes[groupID, default: 0] {
                known = changes[groupID, default: 0]
                let list = try await memberList(of: groupID)
                guard joining == attempt else { return }
                members[groupID] = list
            }
            try await engineSwitch.start()
            guard joining == attempt else { return }
        } catch {
            CallLog.note("join failed before sending: \(error)")
            if joining == attempt { self.error = SessionModel.kannuError(error) }
            return
        }
        let sessionID = makeID()
        ownSessions.insert(sessionID)
        session = sessionID
        joinedGroupID = groupID
        heardFrom = hints[groupID] ?? [:]
        comings.start(enteredAt: now(), present: Set(heardFrom.keys))
        hints[groupID] = nil
        publish()
        saidAt = uptime()
        pauseWatch.start(looked: { [weak self] in
            await self?.joinAgain()
            self?.sayHereWhenDue()
        }) { [weak self] in await self?.joinAgain(afterPause: true) ?? true }
        soundLooks = Task { [weak self, timing] in
            while (try? await Task.sleep(for: timing.soundCheck)) != nil { await self?.lookAtSounds() }
        }
        do {
            try await send(.join, session: sessionID, toGroup: groupID)
        } catch {
            guard joining == attempt else { return }
            self.error = SessionModel.kannuError(error)
            await leaveRoom()
        }
    }

    /// Leaves the room, or ends the join under way. The microphone is off, and the group has been
    /// told or could not be, when it returns: the app waits for this before it quits, also for a
    /// leave that another call began.
    public func leave() async {
        await giveWay()
        await sendingLeaves?.value
    }

    /// Leaves the room, or ends the join under way, for another room to be entered. The microphone is
    /// off when it returns, and the group is told in the meantime: a slow relay holds up no join.
    func giveWay() async {
        joining = nil
        await leaveRoom()
    }

    private func leaveRoom() async {
        guard let groupID = joinedGroupID, let sessionID = session else { return await engineSwitch.stop() }
        let connected = links.filter { $0.value.state == .connected }.map(\.key)
        let others = heardFrom
        endRoom()
        // Those still there stay on the group's record, the connected ones as of now.
        for (peer, sentAt) in others where !connected.contains(peer) { record(peer, inGroup: groupID, sentAt: sentAt) }
        for peer in connected { record(peer, inGroup: groupID, sentAt: now()) }
        publish()
        // The send is on record before anything is waited for, so that a `leave` that comes meanwhile
        // waits for it too. It goes once the microphone is off.
        let earlier = sendingLeaves
        let (stopping, stopped) = AsyncStream.makeStream(of: Void.self)
        sendingLeaves = Task {
            await earlier?.value
            for await _ in stopping {}
            try? await send(.leave, session: sessionID, toGroup: groupID)
        }
        await engineSwitch.stop()
        stopped.finish()
    }

    // MARK: A link that is lost

    /// Says the join again: after a pause unless every link lives, else for a link that was
    /// connected and failed, once its time has come. Answers whether it did.
    @discardableResult
    private func joinAgain(afterPause: Bool = false) async -> Bool {
        guard !isJoining, !isJoiningAgain, let groupID = joinedGroupID, let session else { return false }
        guard afterPause ? links.isEmpty || !links.values.allSatisfy(\.isAlive) : !lost.isEmpty else { return false }
        isJoiningAgain = true
        defer { if self.session == session { isJoiningAgain = false } }
        if !afterPause {
            let isConnected = await service.isConnected()
            guard self.session == session else { return false }
            guard isConnected else {
                // Without a relay nobody hears a join, so none is counted.
                for peer in lost {
                    reached[peer]?.joins = 0
                    reached[peer]?.due = uptime()
                }
                publish()
                return false
            }
            guard isJoinDue() else { return false }
        }
        countJoin()
        guard (try? await send(.join, session: session, toGroup: groupID)) != nil else { return false }
        if self.session == session { pauseWatch.isAnswered() }
        return true
    }

    /// The devices whose link was connected and failed.
    private var lost: [CallPeer] { reached.keys.filter { links[$0]?.state == .failed } }

    private func isJoinDue() -> Bool {
        let time = uptime()
        let due = lost.filter { reached[$0]?.due.map { time >= $0 } == true }
        let givenUp = due.filter { reached[$0].map { $0.joins >= timing.joinAgainAfter.count } == true }
        for peer in givenUp { reached[peer]?.due = nil }
        if !givenUp.isEmpty { publish() }
        return due.count > givenUp.count
    }

    /// The join that is about to be sent reaches every device, so it counts for each that is lost.
    private func countJoin() {
        let waits = timing.joinAgainAfter
        for peer in lost {
            let joins = min((reached[peer]?.joins ?? 0) + 1, waits.count)
            reached[peer]?.joins = joins
            reached[peer]?.due = uptime() + (joins < waits.count ? waits[joins] : timing.connectTimeout)
        }
        publish()
    }

    // MARK: Who speaks and who is muted

    private func lookAtSounds() async {
        let connected = links.filter { $0.value.sound != nil }
        var hasChanged = false
        for (peer, link) in connected {
            guard let sound = await engine.sound(link: link.engineID), links[peer]?.engineID == link.engineID,
                var watch = links[peer]?.sound
            else { continue }
            let before = (watch.isSpeaking, watch.isMuted)
            watch.look(sound)
            links[peer]?.sound = watch
            if before != (watch.isSpeaking, watch.isMuted) { hasChanged = true }
        }
        // Only what goes out counts, and with no link connected nothing does.
        let own = connected.isEmpty ? nil : choices.sound.gate.reading
        var watch = ownSpeech
        watch.look(own?.isOpen == true ? own?.loudness : nil)
        // Its count of quiet looks shows nowhere.
        if watch.isSpeaking || ownSpeech.isSpeaking { ownSpeech = watch }
        if hasChanged { publish() }
    }

    // MARK: What this device says of itself

    /// Has the device tell the room of its hearing a moment from now.
    private func oweHere() {
        guard let session, !isGatheringHere else { return }
        isGatheringHere = true
        Task {
            try? await wait(timing.hereGathers)
            guard self.session == session else { return }
            isGatheringHere = false
            sayHere()
        }
    }

    /// Says so when one is owed, or when the device has long said nothing.
    private func sayHereWhenDue() {
        guard !isSayingHere, isHereOwed || uptime() - saidAt >= timing.hereEvery else { return }
        sayHere()
    }

    /// Says that the device is in the room and whether it is deafened, or once the one on its way
    /// has gone.
    private func sayHere() {
        guard let session, let groupID = joinedGroupID else { return }
        isHereOwed = isSayingHere
        guard !isSayingHere else { return }
        isSayingHere = true
        hereNumber += 1
        let here = CallSignal.here(isDeafened: choices.isDeafened, number: hereNumber)
        Task {
            var isSent = await service.isConnected()
            if isSent, self.session == session {
                isSent = (try? await send(here, session: session, toGroup: groupID)) != nil
            }
            guard self.session == session else { return }
            isSayingHere = false
            if !isSent { isHereOwed = true } else if isHereOwed { sayHere() }
        }
    }

    // MARK: Who is in the rooms this device is not in

    private func record(_ peer: CallPeer, inGroup groupID: String, sentAt: Date) {
        hints[groupID, default: [:]][peer] = max(sentAt, hints[groupID]?[peer] ?? sentAt)
        // No more of one account than a room would keep links to, the newest.
        let same = hints[groupID, default: [:]].filter { $0.key.accountID == peer.accountID }
        if same.count > Self.maxDevicesPerAccount, let oldest = same.min(by: { $0.value < $1.value }) {
            hints[groupID]?[oldest.key] = nil
        }
        guard recordLooks == nil else { return }
        recordLooks = Task { [weak self, timing] in
            while (try? await Task.sleep(for: timing.recordCheck)) != nil, self?.hints.isEmpty == false { self?.publish() }
            self?.recordLooks = nil
        }
    }

    /// Takes those off the record whose time is up.
    private func trimRecord() {
        guard !hints.isEmpty else { return }
        let oldest = now() - timing.recordHolds
        hints = hints.compactMapValues { peers in
            let left = peers.filter { $0.value >= oldest }
            return left.isEmpty ? nil : left
        }
    }

    /// For this device's ears alone, and for every device of that account, now and in later calls.
    public func setVolume(_ percent: Int, of peer: CallPeer) {
        choices.setVolume(percent, of: peer.accountID)
        for (other, link) in links where other.accountID == peer.accountID && link.state != .failed {
            Task { await engine.setVolume(choices.volume(of: other.accountID), link: link.engineID) }
        }
        publish()
    }

    public var canShareScreen: Bool { engine.canShareScreen }

    public func startScreenShare() async {
        guard joinedGroupID != nil, canShareScreen, !isSharingScreen, !isStartingScreenShare else { return }
        let stay = session
        isStartingScreenShare = true
        defer { if session == stay { isStartingScreenShare = false } }
        do {
            // The engine answers false too when the room was left while the person picked.
            let isShared = try await engine.startScreenShare()
            guard session == stay else { return }
            isSharingScreen = isShared
            CallLog.note("sharing the screen: \(isSharingScreen)")
        } catch {
            CallLog.note("sharing the screen failed: \(error)")
            if session == stay { self.error = SessionModel.kannuError(error) }
        }
    }

    public func stopScreenShare() async {
        guard isSharingScreen else { return }
        isSharingScreen = false
        await engine.stopScreenShare()
    }

    /// The pictures of a device's screen, for a view to draw. Ends when the link to it closes.
    public func screenFrames(of peer: CallPeer) async -> AsyncStream<ScreenFrame> {
        guard let link = links[peer] else { return AsyncStream { $0.finish() } }
        return await engine.screenFrames(link: link.engineID)
    }

    // MARK: Events from the group

    private func handle(_ event: GroupEvent) async {
        guard event.accountID == account.id else { return }
        let groupID = event.groupID
        switch event.payload {
        case .joined, .stateChanged:
            changes[groupID, default: 0] += 1
            guard members[groupID] != nil else { return }
            do {
                members[groupID] = try await memberList(of: groupID)
            } catch {
                CallLog.note("the group changed and its members could not be read: \(error)")
                return
            }
            await dropNonMembers(of: groupID)
        case .ended:
            await forget(groupID)
        case .message(let message):
            guard let (sessionID, signal) = CallSignal.parse(kind: message.kind, content: message.content)
            else { return }
            let peer = CallPeer(accountID: message.senderID, sessionID: sessionID)
            // MarmotKit may hand a device its own events back.
            if peer.accountID == account.id, ownSessions.contains(sessionID) { return }
            let age = now().timeIntervalSince(message.sentAt).rounded()
            CallLog.note("got \(signal.kind) from \(peer.accountID.prefix(8))/\(sessionID), \(age) s old")
            guard await isMember(peer.accountID, of: groupID) else {
                CallLog.note("dropped: \(peer.accountID.prefix(8)) is not a member")
                return
            }
            receive(signal, from: peer, inGroup: groupID, sentAt: message.sentAt)
        }
    }

    private func receive(_ signal: CallSignal, from peer: CallPeer, inGroup groupID: String, sentAt: Date) {
        if signal == .leave {
            gone.insert(peer)
            hints[groupID]?[peer] = nil
            if groupID == joinedGroupID { heardFrom[peer] = nil }
            if groupID == joinedGroupID { part(peer) }
            publish()
            return
        }
        let session = groupID == joinedGroupID ? session : nil
        let oldest = session == nil ? timing.recordHolds : timing.maxEventAge
        guard (-timing.maxEventAge...oldest).contains(now().timeIntervalSince(sentAt)), !gone.contains(peer) else {
            CallLog.note("dropped: too old, or its sender has left")
            return
        }
        guard let session else {
            record(peer, inGroup: groupID, sentAt: sentAt)
            publish()
            return
        }
        let me = CallPeer(accountID: account.id, sessionID: session)
        heardFrom[peer] = max(sentAt, heardFrom[peer] ?? sentAt)
        if signal == .join { comings.joined(peer, sentAt: sentAt) }
        switch signal {
        case .offer(let to, let link, let sdp) where to == me:
            receiveOffer(sdp, link: link, sentAt: sentAt, from: peer, me: me)
        case .answer(let to, let link, let sdp) where to == me:
            receiveAnswer(sdp, link: link, sentAt: sentAt, from: peer)
        case .here(let isDeafened, let number):
            if number > heard[peer]?.number ?? 0 { heard[peer] = (isDeafened, number) }
            publish()
        default:
            break
        }
        // A device says its join again when the app was paused and lost a link.
        if signal == .join, links[peer]?.isAlive == false { closeLink(to: peer) }
        // Any fresh event shows its sender is in the room, also when its join never arrived.
        if links[peer] == nil, hasPlace(for: peer) { startOffer(to: peer) }
    }

    /// Whether a first link to the device may be opened, with its account at the most: one of its
    /// failed links is let go for it, and none of the others.
    private func hasPlace(for peer: CallPeer) -> Bool {
        let same = links.filter { $0.key.accountID == peer.accountID }
        guard same.count >= Self.maxDevicesPerAccount else { return true }
        guard let failed = same.first(where: { $0.value.state == .failed })?.key else {
            CallLog.note("no link for \(peer.accountID.prefix(8)): too many devices of that account")
            return false
        }
        closeLink(to: failed)
        reached[failed] = nil
        heard[failed] = nil
        return true
    }

    private func startOffer(to peer: CallPeer) {
        let link = Link(id: makeID(), phase: .offering)
        open(link, to: peer)
        negotiate(link, with: peer) { engine in
            let sdp = try await engine.offer(link: link.engineID)
            return .offer(to: peer, link: link.id, sdp: sdp)
        }
    }

    private func receiveOffer(_ sdp: String, link id: String, sentAt: Date, from peer: CallPeer, me: CallPeer) {
        if let existing = links[peer] {
            if existing.stands(against: id, sentAt: sentAt, isOwnLower: me < peer) { return }
            closeLink(to: peer)
        } else if !hasPlace(for: peer) {
            return
        }
        let link = Link(id: id, phase: .answering)
        open(link, to: peer)
        negotiate(link, with: peer) { engine in
            let answer = try await engine.answer(link: link.engineID, offer: sdp)
            return .answer(to: peer, link: id, sdp: answer)
        }
    }

    private func receiveAnswer(_ sdp: String, link id: String, sentAt: Date, from peer: CallPeer) {
        guard let link = links[peer], link.awaits(answer: id) else { return }
        links[peer]?.phase = .established
        links[peer]?.answeredAt = sentAt
        Task {
            do {
                try await engine.accept(answer: sdp, link: link.engineID)
            } catch {
                fail(link)
            }
        }
    }

    private func open(_ link: Link, to peer: CallPeer) {
        links[peer] = link
        publish()
        Task {
            try? await wait(timing.connectTimeout)
            if let current = links[peer], current.engineID == link.engineID, current.connectedAt == nil { fail(link) }
        }
    }

    /// Asks the engine for the link's description and sends it, unless the link was closed or
    /// replaced while the engine gathered its candidates.
    private func negotiate(
        _ link: Link, with peer: CallPeer, _ describe: @escaping @Sendable (any CallEngine) async throws -> CallSignal
    ) {
        guard let groupID = joinedGroupID, let session else { return }
        Task {
            do {
                let signal = try await describe(engine)
                // Before the other device can send any sound.
                await engine.setVolume(choices.volume(of: peer.accountID), link: link.engineID)
                guard links[peer]?.engineID == link.engineID else { return }
                try await send(signal, session: session, toGroup: groupID)
                // The other device may have joined after this one was deafened.
                if self.session == session, choices.isDeafened { oweHere() }
                if links[peer]?.engineID == link.engineID, link.phase == .answering {
                    links[peer]?.phase = .established
                }
            } catch {
                CallLog.note("link to \(peer.accountID.prefix(8)) failed while negotiating: \(error)")
                fail(link)
            }
        }
    }

    // MARK: Links

    private func apply(_ update: CallLinkUpdate) {
        guard let (peer, link) = links.link(ofEngine: update.link), link.state != .failed
        else { return }
        CallLog.note("link to \(peer.accountID.prefix(8)) is \(update.state)")
        guard update.state != .failed else { return fail(link) }
        links[peer]?.state = update.state
        if update.state != .connected {
            links[peer]?.sound = nil
        } else if link.sound == nil {
            links[peer]?.sound = timing.sound
        }
        if update.state == .connected {
            Task {
                guard let route = await engine.route(link: update.link) else { return }
                CallLog.note("link to \(peer.accountID.prefix(8)) goes \(route.rawValue)")
            }
        }
        if update.state == .connected, link.connectedAt == nil {
            links[peer]?.connectedAt = uptime()
            reached[peer] = reached[peer] ?? Reached()
            choices.play(comings.connected(peer, at: uptime()))
        }
        publish()
    }

    private func apply(_ update: CallScreenUpdate) {
        switch update {
        case .screen(let link, let isOn):
            // Links and screens are told of in two streams: a screen's news may come after the failure.
            guard let (peer, current) = links.link(ofEngine: link),
                !isOn || current.state != .failed
            else { return }
            links[peer]?.screenIsOn = isOn
            CallLog.note("screen of \(peer.accountID.prefix(8)) is \(isOn ? "on" : "off")")
            publish()
        case .shareEnded:
            isSharingScreen = false
            CallLog.note("the share ended by itself")
        }
    }

    /// Closes this end of the link, so that it stays failed whatever the engine would still say.
    private func fail(_ link: Link) {
        guard let (peer, link) = links.link(ofEngine: link.engineID), link.state != .failed
        else { return }
        links[peer]?.state = .failed
        links[peer]?.screenIsOn = false
        links[peer]?.sound = nil
        CallLog.note("link to \(peer.accountID.prefix(8)) failed")
        if var device = reached[peer] {
            let time = uptime()
            if let since = link.connectedAt, time - since >= timing.linkHolds { device.joins = 0 }
            let waits = timing.joinAgainAfter
            device.due = device.joins < waits.count ? time + waits[device.joins] : nil
            reached[peer] = device
            if device.joins == 0, let first = waits.first, let session {
                Task {
                    try? await wait(first)
                    if self.session == session { await joinAgain() }
                }
            }
        }
        publish()
        Task { await engine.close(link: link.engineID) }
    }

    private func closeLink(to peer: CallPeer) {
        guard let link = links.removeValue(forKey: peer), link.state != .failed else { return }
        Task { await engine.close(link: link.engineID) }
    }

    /// Closes the link to a device that is in the room no more.
    private func part(_ peer: CallPeer) {
        // Before the close, which gives a sound its time when this is the last link.
        choices.play(comings.left(peer, at: uptime()))
        closeLink(to: peer)
        reached[peer] = nil
        heard[peer] = nil
    }

    private func endRoom() {
        pauseWatch.stop()
        soundLooks?.cancel()
        soundLooks = nil
        joinedGroupID = nil
        session = nil
        links = [:]
        reached = [:]
        heard = [:]
        heardFrom = [:]
        isJoiningAgain = false
        ownSpeech = timing.speech
        hereNumber = 0
        isGatheringHere = false
        isSayingHere = false
        isHereOwed = false
        isSharingScreen = false
        isStartingScreenShare = false
    }

    // MARK: Members

    private func memberList(of groupID: String) async throws -> [String: GroupMember] {
        let list = try await service.members(ofGroup: groupID, account: account)
        return Dictionary(list.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first })
    }

    private func isMember(_ accountID: String, of groupID: String) async -> Bool {
        if members[groupID]?[accountID] != nil { return true }
        guard let list = try? await memberList(of: groupID) else { return false }
        members[groupID] = list
        return list[accountID] != nil
    }

    private func dropNonMembers(of groupID: String) async {
        guard let current = members[groupID] else { return }
        guard current[account.id] != nil else { return await forget(groupID) }
        hints[groupID] = hints[groupID]?.filter { current[$0.key.accountID] != nil }
        if groupID == joinedGroupID { heardFrom = heardFrom.filter { current[$0.key.accountID] != nil } }
        if groupID == joinedGroupID {
            for peer in links.keys where current[peer.accountID] == nil { part(peer) }
        }
        publish()
    }

    /// The account is out of the group: nothing this device sends would reach it any more.
    private func forget(_ groupID: String) async {
        members[groupID] = nil
        hints[groupID] = nil
        let isHere = joinedGroupID == groupID || joining?.groupID == groupID
        if joining?.groupID == groupID { joining = nil }
        if joinedGroupID == groupID { endRoom() }
        if isHere { isPutOut = true }
        publish()
        if isHere { await engineSwitch.stop() }
    }

    // MARK: Helpers

    private func send(_ signal: CallSignal, session: String, toGroup groupID: String) async throws {
        let content = signal.content(session: session)
        do {
            try await service.sendGroupEvent(
                kind: signal.kind, content: content, tags: [], toGroup: groupID, account: account)
            if session == self.session { saidAt = uptime() }
            CallLog.note("sent \(signal.kind) as \(session), \(content.utf8.count) bytes")
        } catch {
            CallLog.note("sending \(signal.kind) failed: \(error)")
            throw error
        }
    }

    private func publish() {
        trimRecord()
        participants = links.map { peer, link in
            var participant = participant(peer, inGroup: joinedGroupID, link: link.state)
            participant.isSharingScreen = link.screenIsOn
            participant.isConnectingAgain = reached[peer].map {
                link.state == .connecting || (link.state == .failed && $0.due != nil)
            } == true
            participant.isSpeaking = link.sound?.isSpeaking == true
            participant.isMuted = link.sound?.isMuted == true
            participant.isDeafened = heard[peer]?.isDeafened == true
            participant.volume = choices.volume(of: peer.accountID)
            participant.linkID = link.engineID
            return participant
        }.sorted(by: Self.inOrder)
        shownScreen = participants.first(where: \.isSharingScreen)?.id
        var seen: [String: [Participant]] = [:]
        for (groupID, peers) in hints {
            seen[groupID] = peers.keys.map { participant($0, inGroup: groupID, link: nil) }.sorted(by: Self.inOrder)
        }
        self.seen = seen
    }

    private func participant(_ peer: CallPeer, inGroup groupID: String?, link: CallLinkState?) -> Participant {
        Participant(
            id: peer, name: groupID.flatMap { members[$0]?[peer.accountID]?.displayName },
            isOwnAccount: peer.accountID == account.id, link: link)
    }

    private static func inOrder(_ left: Participant, _ right: Participant) -> Bool {
        (left.name ?? "", left.id) < (right.name ?? "", right.id)
    }
}
