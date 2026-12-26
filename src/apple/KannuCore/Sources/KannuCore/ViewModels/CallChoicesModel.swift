import Foundation
import Observation

/// Whether the others hear this device, as a view shows it.
public enum Talking: Sendable, Equatable {
    /// Without a key.
    case open
    /// As long as the push-to-talk key is held.
    case held
    /// Muted, or the push-to-talk key is up.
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

    /// What is kept between starts.
    private struct Kept: Codable, Equatable {
        var isPushToTalk = false
        var key: TalkKey?
        var releaseDelay = 200
        var findsSpeech = true
        var quietest = 50
        /// By account, without those at the normal volume.
        var volumes: [String: Int] = [:]
        var microphone: AudioDevice?
        var speaker: AudioDevice?
    }

    /// What the call engines read.
    @ObservationIgnored public let sound = CallSound()

    public private(set) var microphone = Side()
    public private(set) var speaker = Side()
    /// Whether push to talk waits for a press to take as its key.
    public private(set) var isPickingKey = false
    public private(set) var isKeyHeld = false
    /// Whether the system did not give Kannu the key.
    public private(set) var isKeyRefused = false
    private var kept = Kept()
    private var rooms: Set<Room> = []

    @ObservationIgnored private let store: UserDefaults?
    @ObservationIgnored private let keys: (any TalkKeySource)?
    @ObservationIgnored private let devices: (any AudioDeviceSource)?
    @ObservationIgnored private let wait: @Sendable (Duration) async throws -> Void
    @ObservationIgnored private var hold: Task<Void, Never>?
    private static let place = "callChoices"

    /// Without a store the choices last until the app quits. Without `keys` there is no push to
    /// talk, and without `devices` nothing to pick, as on the iPhone.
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
        if keys == nil || kept.key == nil { kept.isPushToTalk = false }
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

    public var hasPushToTalk: Bool { keys != nil }
    public var isPushToTalk: Bool { kept.isPushToTalk }
    public var key: TalkKey? { kept.key }
    public var releaseDelay: Int { kept.releaseDelay }
    public var findsSpeech: Bool { kept.findsSpeech }
    public var quietest: Int { kept.quietest }

    public func talking(isMuted: Bool) -> Talking {
        if isMuted || (isPushToTalk && !isKeyHeld) { return .closed }
        return isPushToTalk ? .held : .open
    }

    /// Without a key, push to talk first asks for one and is on once it has it.
    public func setPushToTalk(_ isOn: Bool) {
        guard hasPushToTalk else { return }
        guard !isOn || key != nil else { return isPickingKey = true }
        isPickingKey = false
        change { $0.isPushToTalk = isOn }
    }

    public func pickKey() {
        guard hasPushToTalk else { return }
        isPickingKey = true
    }

    public func cancelPicking() { isPickingKey = false }

    public func pick(_ key: TalkKey) {
        guard isPickingKey else { return }
        isPickingKey = false
        change {
            $0.key = key
            $0.isPushToTalk = true
        }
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

    /// For the rooms, as this device enters one and is out of it. The key is listened for in
    /// between alone.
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
        microphone.choose(device)
        change { $0.microphone = device }
    }

    public func use(speaker device: AudioDevice?) {
        speaker.choose(device)
        change { $0.speaker = device }
    }

    /// Goes back to how it all was at first: the volumes name people, and a headset its owner.
    public func forget() {
        store?.removeObject(forKey: Self.place)
        kept = Kept()
        isPickingKey = false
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
        if kept.isPushToTalk != before.isPushToTalk || kept.key != before.key { listen() }
    }

    private func apply() {
        sound.use(CallDevices(microphone: microphone.used, speaker: speaker.used))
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
        keyChanged(false)
        isKeyRefused = false
        guard isPushToTalk, !rooms.isEmpty, let key, let keys else { return }
        isKeyRefused = !keys.listen(for: key) { [weak self] in self?.keyChanged($0) }
    }

    private func keyChanged(_ isHeld: Bool) {
        guard isHeld != isKeyHeld else { return }
        isKeyHeld = isHeld
        sound.gate.setHeld(isHeld)
        hold?.cancel()
        hold = isHeld ? Task { [weak self, wait] in
            guard (try? await wait(Self.longestHold)) != nil, !Task.isCancelled else { return }
            self?.keyChanged(false)
        } : nil
    }
}

extension ClosedRange<Int> {
    fileprivate func nearest(to value: Int) -> Int { Swift.min(Swift.max(value, lowerBound), upperBound) }
}
