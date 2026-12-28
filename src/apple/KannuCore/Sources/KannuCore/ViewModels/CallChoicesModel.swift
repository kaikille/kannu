import Foundation
import Observation

/// Whether the others hear this device, as a view shows it.
public enum Talking: Sendable, Equatable {
    /// Without a key.
    case open
    /// As long as the push-to-talk key is held.
    case held
    /// Muted, deafened, or the push-to-talk key is up.
    case closed
}

/// What the person chose for the sound of their calls on this device: one for the app, for the
/// voice room and guest rooms alike, kept between starts. Nothing of it is told to anyone.
/// src/docs/design.md has the rules under "Voice as in Discord" and "The Mac and iPhone build".
@MainActor
@Observable
public final class CallChoicesModel {
    public enum Room: Sendable { case voice, guest }

    /// The microphone or the speaker.
    public struct Side: Sendable, Equatable {
        /// The devices there are.
        public fileprivate(set) var present: [AudioDevice] = []
        /// The pick. Nil is the system's default.
        public fileprivate(set) var chosen: AudioDevice?
        /// Whether the pick is gone, so that the system's default stands in for it.
        public fileprivate(set) var isMissing = false
        /// Whether there is no device at all. False until the devices were first read.
        public fileprivate(set) var hasNone = false
        /// Whether a call runs the system's default because the pick did not open.
        public fileprivate(set) var isRefused = false

        fileprivate var used: String? { isMissing ? nil : chosen?.id }

        private var isRead = false

        /// Whether the list has a device that did not open tried again. That stops the sound of the call
        /// for a moment, so the same list once more does not.
        fileprivate func isTriedAgain(with list: [AudioDevice]) -> Bool { isRefused && present != list }

        fileprivate mutating func settle(_ list: [AudioDevice]) {
            isRead = true
            present = list
            settle()
        }

        fileprivate mutating func choose(_ device: AudioDevice?) {
            chosen = device
            isRefused = false
            settle()
        }

        private mutating func settle() {
            guard isRead else { return }
            let found = present.first { $0.id == chosen?.id }
            isMissing = chosen != nil && found == nil
            hasNone = present.isEmpty
            if isMissing { isRefused = false }
            if let found { chosen = found }
        }
    }

    public nonisolated static let normalVolume = 100
    public nonisolated static let volumes = 0...200
    /// In decibels below the loudest there is. At the upper end everything goes out.
    public nonisolated static let quietestRange = 20...100
    /// In milliseconds.
    public nonisolated static let releaseDelays = 0...2000
    /// A key counts as let go after this long, should its release be lost.
    static let longestHold = Duration.seconds(300)
    /// Whether this build has the switch for noise suppression: on the iPhone a debug build alone, until
    /// someone has tried it on a phone.
    #if os(iOS) && !DEBUG
    public nonisolated static let hasNoiseSwitch = false
    #else
    public nonisolated static let hasNoiseSwitch = true
    #endif

    /// What is kept between starts.
    fileprivate struct Kept: Codable, Equatable {
        /// Whether the person closed their microphone.
        var isMuted = false
        /// Whether they hear nobody and nobody hears them, whatever `isMuted` says.
        var isDeafened = false
        var isPushToTalk = false
        var keys: [KeyUse: TalkKey] = [:]
        var releaseDelay = 200
        var findsSpeech = true
        var quietest = 50
        var suppressesNoise = true
        /// Whether a sound says that someone came or went, and that the push-to-talk key went down
        /// and came up.
        var hasChimes = true
        var hasKeyDownSound = true
        var hasKeyUpSound = true
        /// By account, without those at the normal volume.
        var volumes: [String: Int] = [:]
        var microphone: AudioDevice?
        var speaker: AudioDevice?
    }

    /// What the call engines read.
    @ObservationIgnored public let sound = CallSound()

    public private(set) var microphone = Side()
    public private(set) var speaker = Side()
    /// What the next press is taken for. Meanwhile no key does what it was picked for, so that the
    /// press of one in use reaches Kannu's window too.
    public private(set) var pickingKey: KeyUse? {
        didSet { if pickingKey != oldValue { listen() } }
    }
    /// Whether the key just pressed was not taken: the push-to-talk key, while push to talk is on.
    public private(set) var isPickRefused = false
    /// Whether the push-to-talk key is held.
    public var isKeyHeld: Bool { down.contains(.talk) }
    /// The keys that are down: holding one that mutes or deafens does nothing more.
    private var down: Set<KeyUse> = []
    /// What the system did not give Kannu the key for.
    public private(set) var refusedKeys: Set<KeyUse> = []
    /// Whether a chat is open, whose buttons mute and deafen before a join.
    public var hasOpenChat = false
    private var kept = Kept()
    private var rooms: Set<Room> = []
    /// How often a device that did not open was to be tried again.
    @ObservationIgnored private var tries = 0

    @ObservationIgnored private let store: UserDefaults?
    @ObservationIgnored private let keys: (any TalkKeySource)?
    @ObservationIgnored private let devices: (any AudioDeviceSource)?
    @ObservationIgnored private let wait: @Sendable (Duration) async throws -> Void
    @ObservationIgnored private var hold: Task<Void, Never>?
    /// Called when the person deafened themselves or hears again.
    @ObservationIgnored var onDeafen: (@MainActor () -> Void)?
    /// Called with each sound that is played.
    @ObservationIgnored var onChime: (@MainActor (CallChime) -> Void)?
    private static let place = "callChoices"

    /// Without a store the choices last until the app quits. Without `keys` there is no push to
    /// talk and no key that mutes or deafens, and without `devices` nothing to pick, as on the iPhone.
    public init(
        store: UserDefaults? = nil, keys: (any TalkKeySource)? = nil, devices: (any AudioDeviceSource)? = nil,
        wait: @escaping @Sendable (Duration) async throws -> Void = { try await Task.sleep(for: $0) }
    ) {
        self.store = store
        self.keys = keys
        self.devices = devices
        self.wait = wait
        if let data = store?.data(forKey: Self.place), let kept = try? JSONDecoder().decode(Kept.self, from: data) {
            self.kept = kept
            self.kept.releaseDelay = Self.releaseDelays.nearest(to: kept.releaseDelay)
            self.kept.quietest = Self.quietestRange.nearest(to: kept.quietest)
        }
        // Without its key nobody would ever be heard.
        if keys == nil || kept.keys[.talk] == nil { kept.isPushToTalk = false }
        microphone.chosen = kept.microphone
        speaker.chosen = kept.speaker
        apply()
    }

    /// Follows the system's devices until its task is cancelled.
    public func observe() async {
        await withTaskGroup(of: Void.self) { group in
            group.addTask {
                for await list in await self.deviceLists() { await self.settle(list) }
            }
            group.addTask {
                for await refused in self.sound.refusals() { await self.settle(refused: refused) }
            }
        }
    }

    // MARK: What goes out

    public var isMuted: Bool { kept.isMuted }
    public var isDeafened: Bool { kept.isDeafened }
    public var isMicrophoneClosed: Bool { isMuted || isDeafened }
    /// Whether the shortcuts of Kannu's own window mute and deafen: where buttons show it.
    public var canSwitch: Bool { hasOpenChat || !rooms.isEmpty }

    /// Unmuting ends a deafening too: who wants to be heard wants to hear the answer.
    public func switchMute() {
        change {
            $0.isMuted = !($0.isMuted || $0.isDeafened)
            if !$0.isMuted { $0.isDeafened = false }
        }
    }

    public func switchDeafen() {
        change { $0.isDeafened.toggle() }
    }

    public var hasKeys: Bool { keys != nil }
    public var isPushToTalk: Bool { kept.isPushToTalk }
    public func key(for use: KeyUse) -> TalkKey? { kept.keys[use] }
    public var releaseDelay: Int { kept.releaseDelay }
    public var findsSpeech: Bool { kept.findsSpeech }
    public var quietest: Int { kept.quietest }
    public var suppressesNoise: Bool { kept.suppressesNoise }
    public var hasChimes: Bool { kept.hasChimes }
    public var hasKeyDownSound: Bool { kept.hasKeyDownSound }
    public var hasKeyUpSound: Bool { kept.hasKeyUpSound }

    /// What a room's bar says of the microphone beyond its problems.
    public enum TalkState: Sendable, Equatable {
        case deafened
        /// The system did not give the push-to-talk key.
        case keyRefused
        case muted
        /// The key is held.
        case heard
        case hold(TalkKey)
    }

    /// Nil where there is nothing to say: no push to talk, or no microphone, which is said as such.
    public var talkState: TalkState? {
        if isDeafened { return .deafened }
        guard isPushToTalk, !microphone.hasNone else { return nil }
        if refusedKeys.contains(.talk) { return .keyRefused }
        if isMuted { return .muted }
        if talking == .held { return .heard }
        return kept.keys[.talk].map(TalkState.hold)
    }

    public var talking: Talking {
        if isMicrophoneClosed || (isPushToTalk && !isKeyHeld) { return .closed }
        return isPushToTalk ? .held : .open
    }

    /// Without a key, push to talk first asks for one and is on once it has it.
    public func setPushToTalk(_ isOn: Bool) {
        guard hasKeys else { return }
        guard !isOn || kept.keys[.talk] != nil else { return pickingKey = .talk }
        cancelPicking()
        change { $0.isPushToTalk = isOn }
    }

    public func pickKey(for use: KeyUse) {
        guard hasKeys else { return }
        isPickRefused = false
        pickingKey = use
    }

    public func cancelPicking() {
        pickingKey = nil
        isPickRefused = false
    }

    /// One key does one thing: it leaves what it did before. Only the push-to-talk key is not taken
    /// while push to talk is on, since without it nothing would keep the microphone closed.
    public func pick(_ key: TalkKey) {
        guard let use = pickingKey else { return }
        let others = kept.keys.filter { $0.key != use && $0.value.clashes(with: key) }.keys
        guard !isPushToTalk || !others.contains(.talk) else { return isPickRefused = true }
        cancelPicking()
        change {
            for other in others { $0.keys[other] = nil }
            $0.keys[use] = key
            if use == .talk { $0.isPushToTalk = true }
        }
    }

    /// For the keys that mute and deafen.
    public func removeKey(for use: KeyUse) {
        guard use != .talk else { return }
        change { $0.keys[use] = nil }
    }

    public func setReleaseDelay(_ milliseconds: Int) {
        change { $0.releaseDelay = Self.releaseDelays.nearest(to: milliseconds) }
    }

    public func setFindsSpeech(_ finds: Bool) {
        change { $0.findsSpeech = finds }
    }

    public func setQuietest(_ quietest: Int) {
        change { $0.quietest = Self.quietestRange.nearest(to: quietest) }
    }

    public func setSuppressesNoise(_ suppresses: Bool) {
        change { $0.suppressesNoise = suppresses }
    }

    // MARK: Sounds

    public func setChimes(_ areOn: Bool) {
        change { $0.hasChimes = areOn }
    }

    public func setKeyDownSound(_ isOn: Bool) {
        change { $0.hasKeyDownSound = isOn }
    }

    public func setKeyUpSound(_ isOn: Bool) {
        change { $0.hasKeyUpSound = isOn }
    }

    /// Plays one of the call's sounds, unless the choices say not to: none to a deafened person, and
    /// none of the key while the microphone is closed.
    func play(_ chime: CallChime?) {
        guard let chime, !isDeafened else { return }
        let isWanted =
            switch chime {
            case .came, .went: hasChimes
            case .keyDown: isPushToTalk && !isMuted && hasKeyDownSound
            case .keyUp: isPushToTalk && !isMuted && hasKeyUpSound
            }
        guard isWanted else { return }
        sound.chimes.play(chime)
        onChime?(chime)
    }

    /// For the rooms, as this device enters one and is out of it. The keys are listened for
    /// in between alone.
    func set(_ room: Room, isJoined: Bool) {
        let wasInRoom = !rooms.isEmpty
        if isJoined { rooms.insert(room) } else { rooms.remove(room) }
        if rooms.isEmpty == wasInRoom { listen() }
    }

    // MARK: Volumes

    public func volume(of accountID: String) -> Int { kept.volumes[accountID] ?? Self.normalVolume }

    public func setVolume(_ percent: Int, of accountID: String) {
        let percent = Self.volumes.nearest(to: percent)
        change { $0.volumes[accountID] = percent == Self.normalVolume ? nil : percent }
    }

    // MARK: Devices

    public var hasDevices: Bool { devices != nil }

    /// Nil for the system's default.
    public func use(microphone device: AudioDevice?) {
        if microphone.isRefused { tries += 1 }
        microphone.choose(device)
        change { $0.microphone = device }
        apply()
    }

    public func use(speaker device: AudioDevice?) {
        if speaker.isRefused { tries += 1 }
        speaker.choose(device)
        change { $0.speaker = device }
        apply()
    }

    /// Goes back to how it all was at first: the volumes name people, and a headset its owner.
    public func forget() {
        store?.removeObject(forKey: Self.place)
        kept = Kept()
        cancelPicking()
        microphone.choose(nil)
        speaker.choose(nil)
        apply()
        listen()
    }

    // MARK: Helpers

    private func deviceLists() -> AsyncStream<AudioDeviceList> {
        devices?.lists() ?? AsyncStream { $0.finish() }
    }

    private func settle(_ list: AudioDeviceList) {
        if microphone.isTriedAgain(with: list.microphones) || speaker.isTriedAgain(with: list.speakers) { tries += 1 }
        microphone.settle(list.microphones)
        speaker.settle(list.speakers)
        apply()
    }

    private func settle(refused: CallDevices) {
        microphone.isRefused = refused.microphone != nil && refused.microphone == microphone.used
        speaker.isRefused = refused.speaker != nil && refused.speaker == speaker.used
    }

    private func change(_ make: (inout Kept) -> Void) {
        let before = kept
        make(&kept)
        guard kept != before else { return }
        if let data = try? JSONEncoder().encode(kept) { store?.set(data, forKey: Self.place) }
        apply()
        if kept.isPushToTalk != before.isPushToTalk || kept.keys != before.keys { listen() }
        if kept.isDeafened != before.isDeafened { onDeafen?() }
    }

    private func apply() {
        sound.use(
            CallHearing(
                devices: CallDevices(microphone: microphone.used, speaker: speaker.used), tries: tries,
                isMuted: isMicrophoneClosed, isSilenced: isDeafened,
                // Without the switch nobody could turn it on again.
                suppressesNoise: kept.suppressesNoise || !Self.hasNoiseSwitch))
        if isPushToTalk {
            sound.gate.send(.whileHeld(releaseDelay: releaseDelay))
        } else if findsSpeech {
            sound.gate.send(.speech)
        } else {
            sound.gate.send(quietest >= Self.quietestRange.upperBound ? .everything : .loud(quietest))
        }
    }

    private func listen() {
        keys?.stop()
        for use in down { keyChanged(use, isDown: false) }
        refusedKeys = []
        guard !rooms.isEmpty, pickingKey == nil, let keys else { return }
        let wanted = kept.keys.filter { $0.key != .talk || isPushToTalk }
        guard !wanted.isEmpty else { return }
        refusedKeys = keys.listen(for: wanted) { [weak self] in self?.keyChanged($0, isDown: $1) }
    }

    private func keyChanged(_ use: KeyUse, isDown: Bool) {
        guard isDown ? down.insert(use).inserted : down.remove(use) != nil else { return }
        switch use {
        case .talk: holdKey(isDown)
        case .mute: if isDown { switchMute() }
        case .deafen: if isDown { switchDeafen() }
        }
    }

    private func holdKey(_ isHeld: Bool) {
        sound.gate.setHeld(isHeld)
        // The end of the last room lets go of the key too, and makes no sound.
        if !rooms.isEmpty { play(isHeld ? .keyDown : .keyUp) }
        hold?.cancel()
        hold = isHeld ? Task { [weak self, wait] in
            guard (try? await wait(Self.longestHold)) != nil, !Task.isCancelled else { return }
            self?.keyChanged(.talk, isDown: false)
        } : nil
    }
}

extension CallChoicesModel.Kept {
    /// What an older version of the app kept lacks the newer choices, and keeps the others.
    init(from decoder: any Decoder) throws {
        self.init()
        let kept = try decoder.container(keyedBy: CodingKeys.self)
        func read<Value: Decodable>(_ value: inout Value, _ key: CodingKeys) throws {
            value = try kept.decodeIfPresent(Value.self, forKey: key) ?? value
        }
        try read(&isMuted, .isMuted)
        try read(&isDeafened, .isDeafened)
        try read(&isPushToTalk, .isPushToTalk)
        try read(&keys, .keys)
        try read(&releaseDelay, .releaseDelay)
        try read(&findsSpeech, .findsSpeech)
        try read(&quietest, .quietest)
        try read(&suppressesNoise, .suppressesNoise)
        try read(&hasChimes, .hasChimes)
        try read(&hasKeyDownSound, .hasKeyDownSound)
        try read(&hasKeyUpSound, .hasKeyUpSound)
        try read(&volumes, .volumes)
        try read(&microphone, .microphone)
        try read(&speaker, .speaker)
    }
}

extension ClosedRange<Int> {
    fileprivate func nearest(to value: Int) -> Int { Swift.min(Swift.max(value, lowerBound), upperBound) }
}
