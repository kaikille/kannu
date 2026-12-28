import Foundation
import Testing

@testable import KannuCore

@MainActor
@Suite struct CallChoicesTests {
    static let f8 = TalkKey(code: 100)!
    static let f9 = TalkKey(code: 101)!
    static let headset = AudioDevice(id: "usb-headset", name: "Headset")
    static let builtIn = AudioDevice(id: "built-in", name: "MacBook Pro Microphone")

    /// A store of its own for each test, in a file no app reads.
    private static func store(_ name: String = #function) -> UserDefaults {
        let place = "app.kannu.tests.\(name)"
        UserDefaults().removePersistentDomain(forName: place)
        return UserDefaults(suiteName: place)!
    }

    @Test func pushToTalkAsksForAKeyFirst() {
        let model = CallChoicesModel(keys: FakeKeys())
        model.setPushToTalk(true)
        #expect(model.pickingKey == .talk && !model.isPushToTalk)
        model.cancelPicking()
        model.pick(Self.f8)
        #expect(model.key(for: .talk) == nil && !model.isPushToTalk)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        #expect(model.key(for: .talk) == Self.f8 && model.isPushToTalk && model.pickingKey == nil)
        #expect(CallChoicesModel().hasKeys == false)
    }

    /// Nothing happening at a press would be read as a key that did not arrive.
    @Test func aPressThatIsNotTakenIsSaid() {
        let model = CallChoicesModel(keys: FakeKeys())
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.pickKey(for: .mute)
        model.pick(Self.f8)
        #expect(model.isPickRefused && model.pickingKey == .mute)
        model.cancelPicking()
        #expect(!model.isPickRefused)
    }

    @Test func theBarSaysOneThingOfTheMicrophone() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        #expect(model.talkState == nil)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.set(.voice, isJoined: true)
        #expect(model.talkState == .hold(Self.f8))
        keys.press(true)
        #expect(model.talkState == .heard)
        model.switchMute()
        #expect(model.talkState == .muted)
        model.switchDeafen()
        #expect(model.talkState == .deafened)
    }

    @Test func tabWorksTheWindowAndIsNoKeyToPick() {
        #expect(TalkKey(code: 48) == nil && TalkKey(code: 48, modifiers: .shift) == nil)
        #expect(TalkKey(code: 48, modifiers: .control) != nil)
    }

    @Test func theKeyIsListenedForInARoomAlone() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        #expect(keys.keys.isEmpty)
        model.set(.voice, isJoined: true)
        #expect(keys.keys == [.talk: Self.f8])
        #expect(model.talking == .closed)
        keys.press(true)
        #expect(model.talking == .held)
        model.switchMute()
        #expect(model.talking == .closed)
        model.switchMute()
        // The guest room is entered before the voice room is out, and the key stays.
        model.set(.guest, isJoined: true)
        model.set(.voice, isJoined: false)
        #expect(keys.keys == [.talk: Self.f8] && model.isKeyHeld)
        // The room's end lets go of a key that is still down.
        model.set(.guest, isJoined: false)
        #expect(keys.keys.isEmpty && !model.isKeyHeld)
        model.set(.voice, isJoined: true)
        model.setPushToTalk(false)
        #expect(keys.keys.isEmpty && model.talking == .open)
    }

    @Test func aKeyTheSystemRefusesIsToldAndNobodyIsHeard() {
        let keys = FakeKeys()
        keys.refused = [.talk]
        let model = CallChoicesModel(keys: keys)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.set(.voice, isJoined: true)
        #expect(model.refusedKeys == [.talk] && model.talking == .closed)
        keys.refused = []
        model.pickKey(for: .talk)
        model.pick(TalkKey(code: 96)!)
        #expect(model.refusedKeys.isEmpty && keys.keys[.talk]?.name == "F5")
    }

    @Test func aReleaseThatNeverComesEndsByItself() async {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys, wait: { _ in })
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.set(.voice, isJoined: true)
        keys.press(true)
        #expect(await eventually { !model.isKeyHeld })
    }

    @Test func theKeyIsHeardByWhoPressesIt() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        let chimed = Chimed(model)
        var seen = 0
        /// The sounds since the last look.
        func heard() -> [CallChime] {
            defer { seen = chimed.all.count }
            return Array(chimed.all.dropFirst(seen))
        }
        func tap() -> [CallChime] {
            keys.press(true)
            keys.press(false)
            return heard()
        }
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.set(.voice, isJoined: true)
        keys.press(true)
        keys.press(true)
        #expect(heard() == [.keyDown])
        keys.press(false)
        keys.press(false)
        #expect(heard() == [.keyUp])
        model.setKeyDownSound(false)
        #expect(tap() == [.keyUp])
        model.setKeyUpSound(false)
        model.setKeyDownSound(true)
        #expect(tap() == [.keyDown])
        model.setKeyUpSound(true)
        model.switchMute()
        #expect(tap() == [])
        model.switchMute()
        model.switchDeafen()
        #expect(tap() == [])
        model.switchDeafen()

        // Neither switching push to talk off with the key down nor the end of the room makes one.
        keys.press(true)
        #expect(heard() == [.keyDown])
        model.setPushToTalk(false)
        #expect(heard() == [])
        model.setPushToTalk(true)
        keys.press(true)
        #expect(heard() == [.keyDown])
        model.set(.voice, isJoined: false)
        #expect(heard() == [] && !model.isKeyHeld)
    }

    @Test func theChoicesAreKeptAndForgotten() {
        let store = Self.store()
        let model = CallChoicesModel(store: store, keys: FakeKeys(), devices: FakeDevices())
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.setReleaseDelay(9000)
        model.setFindsSpeech(false)
        model.setQuietest(3)
        model.setVolume(250, of: "bob")
        model.setVolume(40, of: "carol")
        model.setVolume(100, of: "carol")
        model.use(microphone: Self.headset)
        model.setChimes(false)
        model.setKeyDownSound(false)
        model.setKeyUpSound(false)
        model.setSuppressesNoise(false)

        let next = CallChoicesModel(store: store, keys: FakeKeys(), devices: FakeDevices())
        #expect(next.isPushToTalk && next.key(for: .talk) == Self.f8 && !next.isKeyHeld)
        #expect(next.releaseDelay == 2000 && !next.findsSpeech && next.quietest == 20)
        #expect(next.volume(of: "bob") == 200 && next.volume(of: "carol") == 100)
        #expect(next.microphone.chosen == Self.headset && next.speaker.chosen == nil)
        #expect(!next.hasChimes && !next.hasKeyDownSound && !next.hasKeyUpSound && !next.suppressesNoise)
        let used = CallDevices(microphone: "usb-headset")
        #expect(next.sound.hearing().now == CallHearing(devices: used, suppressesNoise: false))
        // Without a source of keys nobody would ever be heard.
        #expect(!CallChoicesModel(store: store).isPushToTalk)

        next.forget()
        #expect(next.volume(of: "bob") == 100 && !next.isPushToTalk && next.microphone.chosen == nil)
        #expect(next.hasChimes && next.hasKeyDownSound && next.hasKeyUpSound && next.suppressesNoise)
        #expect(CallChoicesModel(store: store, keys: FakeKeys()).key(for: .talk) == nil)
    }

    @Test func whatAnOlderVersionKeptStays() throws {
        let store = Self.store()
        store.set(Data(#"{"quietest":30,"volumes":{"bob":40}}"#.utf8), forKey: "callChoices")
        let model = CallChoicesModel(store: store, keys: FakeKeys())
        #expect(model.quietest == 30 && model.volume(of: "bob") == 40)
        #expect(!model.isMuted && !model.isDeafened && model.releaseDelay == 200 && model.findsSpeech)
        #expect(model.hasChimes && model.hasKeyDownSound && model.hasKeyUpSound && model.suppressesNoise)
    }

    @Test func aKeyInUseCanBePickedForAnotherInARoom() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.pickKey(for: .deafen)
        model.pick(Self.f9)
        model.set(.voice, isJoined: true)
        keys.press(true)
        // While Kannu asks for a press no key is taken from its window, and nobody is heard.
        model.pickKey(for: .mute)
        #expect(keys.keys.isEmpty && !model.isKeyHeld && model.talking == .closed)
        model.cancelPicking()
        #expect(keys.keys == [.talk: Self.f8, .deafen: Self.f9])
        model.pickKey(for: .mute)
        model.pick(Self.f9)
        #expect(keys.keys == [.talk: Self.f8, .mute: Self.f9] && !model.isDeafened)
    }

    @Test func muteAndDeafenAreTwoButtonsOverOneMicrophone() {
        let store = Self.store()
        let model = CallChoicesModel(store: store)
        func hearing() -> CallHearing { model.sound.hearing().now }
        #expect(hearing() == CallHearing() && model.talking == .open)
        model.switchMute()
        #expect(model.isMuted && hearing() == CallHearing(isMuted: true) && model.talking == .closed)
        model.switchDeafen()
        #expect(model.isMuted && model.isDeafened && hearing() == CallHearing(isMuted: true, isSilenced: true))
        // Hearing again, the mute is as it was before.
        model.switchDeafen()
        #expect(model.isMuted && !model.isDeafened && hearing() == CallHearing(isMuted: true))
        model.switchMute()
        model.switchDeafen()
        #expect(!model.isMuted && model.isMicrophoneClosed && hearing() == CallHearing(isMuted: true, isSilenced: true))
        // Kept until the next start.
        #expect(CallChoicesModel(store: store).isDeafened)
        // Unmuting ends both.
        model.switchMute()
        #expect(hearing() == CallHearing())
        model.switchDeafen()
        model.forget()
        #expect(hearing() == CallHearing() && !CallChoicesModel(store: store).isDeafened)
    }

    @Test func theButtonsWorkWhereTheyShow() {
        let model = CallChoicesModel()
        #expect(!model.canSwitch)
        model.hasOpenChat = true
        #expect(model.canSwitch)
        model.hasOpenChat = false
        model.set(.guest, isJoined: true)
        #expect(model.canSwitch)
    }

    @Test func aKeyMutesOnceForEachPressAndInARoomAlone() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        model.pickKey(for: .mute)
        model.pick(Self.f8)
        model.pickKey(for: .deafen)
        model.pick(Self.f9)
        #expect(keys.keys.isEmpty && !model.isPushToTalk)
        model.set(.guest, isJoined: true)
        #expect(keys.keys == [.mute: Self.f8, .deafen: Self.f9])
        // Held down, a key may tell of it more than once.
        keys.press(true, .mute)
        keys.press(true, .mute)
        #expect(model.isMuted)
        keys.press(false, .mute)
        #expect(model.isMuted)
        keys.press(true, .mute)
        #expect(!model.isMuted)
        keys.press(true, .deafen)
        #expect(model.isDeafened && !model.isKeyHeld)
        model.removeKey(for: .deafen)
        #expect(keys.keys == [.mute: Self.f8])
        keys.refused = [.mute]
        model.set(.guest, isJoined: false)
        model.set(.voice, isJoined: true)
        #expect(model.refusedKeys == [.mute])
        model.set(.voice, isJoined: false)
        #expect(model.refusedKeys.isEmpty && model.isDeafened)
    }

    @Test func oneKeyDoesOneThing() {
        let model = CallChoicesModel(keys: FakeKeys())
        model.pickKey(for: .mute)
        model.pick(Self.f8)
        model.pickKey(for: .deafen)
        model.pick(Self.f8)
        #expect(model.key(for: .mute) == nil && model.key(for: .deafen) == Self.f8)
        // With another modifier it is another press, unless it is one the bare key counts with too.
        model.pickKey(for: .mute)
        model.pick(TalkKey(code: 100, modifiers: .option)!)
        #expect(model.key(for: .deafen) == Self.f8 && model.key(for: .mute) != nil)
        model.pickKey(for: .mute)
        model.pick(TalkKey(code: 100, modifiers: .shift)!)
        #expect(model.key(for: .deafen) == nil && model.key(for: .mute)?.modifiers == .shift)
        // The push-to-talk key is taken only while push to talk is off.
        model.setPushToTalk(true)
        model.pick(Self.f8)
        #expect(model.key(for: .talk) == Self.f8 && model.key(for: .mute) == nil && model.isPushToTalk)
        model.pickKey(for: .mute)
        model.pick(Self.f8)
        #expect(model.key(for: .talk) == Self.f8 && model.key(for: .mute) == nil && model.pickingKey == .mute)
        model.setPushToTalk(false)
        model.pickKey(for: .mute)
        model.pick(Self.f8)
        #expect(model.key(for: .talk) == nil && model.key(for: .mute) == Self.f8)
    }

    @Test func aDeviceThatIsGoneIsStoodInForAndComesBack() async {
        let devices = FakeDevices()
        let model = CallChoicesModel(devices: devices)
        let observing = Task { await model.observe() }
        defer { observing.cancel() }
        model.use(microphone: Self.headset)
        // Not read yet, so nothing is said to be missing.
        #expect(!model.microphone.isMissing && !model.microphone.hasNone)
        devices.show(microphones: [Self.builtIn, Self.headset])
        #expect(await eventually { model.microphone.present.count == 2 })
        #expect(model.sound.hearing().now.devices.microphone == "usb-headset")
        devices.show(microphones: [Self.builtIn])
        #expect(await eventually { model.microphone.isMissing })
        #expect(model.sound.hearing().now.devices.microphone == nil && model.microphone.chosen == Self.headset)
        devices.show(microphones: [])
        #expect(await eventually { model.microphone.hasNone })
        devices.show(microphones: [Self.headset])
        #expect(await eventually { !model.microphone.isMissing })
        #expect(model.sound.hearing().now.devices.microphone == "usb-headset")

        // The engine says that it did not open, until the person picks again.
        #expect(await eventually {
            model.sound.refused(CallDevices(microphone: "usb-headset"))
            return model.microphone.isRefused
        })
        #expect(!model.speaker.isRefused)
        model.use(microphone: nil)
        #expect(!model.microphone.isRefused && model.sound.hearing().now.devices == CallDevices())
    }

    /// `WebRTCCallEngine` tries the devices again as `tries` goes up, which takes a real one to see.
    @Test func aDeviceThatDidNotOpenIsTriedAgainOnceTheListOrThePickChanges() async {
        let speaker = AudioDevice(id: "s", name: "Speaker")
        let devices = FakeDevices()
        let model = CallChoicesModel(devices: devices)
        let observing = Task { await model.observe() }
        defer { observing.cancel() }
        devices.show(microphones: [Self.headset])
        #expect(await eventually { model.microphone.present == [Self.headset] })
        model.use(microphone: Self.headset)
        model.use(speaker: speaker)
        func isRefused() async -> Bool {
            await eventually {
                model.sound.refused(CallDevices(microphone: Self.headset.id, speaker: speaker.id))
                return model.microphone.isRefused && model.speaker.isRefused
            }
        }

        #expect(await isRefused())
        var last = model.sound.hearing().now
        model.use(microphone: Self.headset)
        #expect(model.sound.hearing().now.tries == last.tries + 1 && model.sound.hearing().now.devices == last.devices)
        last = model.sound.hearing().now
        model.use(speaker: speaker)
        #expect(model.sound.hearing().now.tries == last.tries + 1 && model.sound.hearing().now.devices == last.devices)

        #expect(await isRefused())
        last = model.sound.hearing().now
        // CoreAudio tells of a call's own device too, which is left out, so the same list comes again.
        devices.show(microphones: [Self.headset])
        devices.show(microphones: [Self.headset, Self.builtIn])
        #expect(await eventually { model.microphone.present.count == 2 })
        #expect(model.sound.hearing().now.tries == last.tries + 1 && model.sound.hearing().now.devices == last.devices)
    }

    @Test func aStartWithoutAnAccountForgetsTheChoices() async {
        let choices = CallChoicesModel()
        choices.setVolume(20, of: "bob")
        let session = SessionModel(choices: choices) { FakeChatService() }
        await session.load()
        #expect(choices.volume(of: "bob") == 100)
    }

    @Test func aKeyIsNamedByWhatStandsOnIt() {
        #expect(Self.f8.name == "F8" && Self.f8.combinations == [[], .shift, .control])
        #expect(TalkKey(code: 17, characters: "t")?.name == "T")
        let held = TalkKey(code: 49, modifiers: [.option, .control], characters: " ")
        #expect(held?.name == "⌃⌥" && held?.combinations == [[.option, .control]])
        #expect(TalkKey(code: 53) == nil && TalkKey(code: 36) == nil && TalkKey(code: 76) == nil)
        #expect(TalkKey(code: 200, characters: "\u{F70B}")?.name == "#200")
    }
}

/// The sounds a model plays from now on.
@MainActor
final class Chimed {
    private(set) var all: [CallChime] = []

    init(_ choices: CallChoicesModel) {
        choices.onChime = { self.all.append($0) }
    }
}

@MainActor
final class FakeKeys: TalkKeySource {
    private(set) var keys: [KeyUse: TalkKey] = [:]
    var refused: Set<KeyUse> = []
    private var onChange: (@MainActor (KeyUse, Bool) -> Void)?

    func listen(
        for keys: [KeyUse: TalkKey], onChange: @escaping @MainActor (KeyUse, Bool) -> Void
    ) -> Set<KeyUse> {
        self.keys = keys.filter { !refused.contains($0.key) }
        self.onChange = onChange
        return refused.intersection(keys.keys)
    }

    func stop() {
        keys = [:]
        onChange = nil
    }

    func press(_ isDown: Bool, _ use: KeyUse = .talk) { if keys[use] != nil { onChange?(use, isDown) } }
}

final class FakeDevices: AudioDeviceSource, Sendable {
    private let stream: AsyncStream<AudioDeviceList>
    private let continuation: AsyncStream<AudioDeviceList>.Continuation

    init() { (stream, continuation) = AsyncStream.makeStream(of: AudioDeviceList.self) }

    func lists() -> AsyncStream<AudioDeviceList> { stream }
    func show(microphones: [AudioDevice]) {
        continuation.yield(AudioDeviceList(microphones: microphones, speakers: [AudioDevice(id: "s", name: "Speaker")]))
    }
}

#if os(macOS)
import AppKit
import Carbon.HIToolbox

/// The Mac's own hot keys and list of devices. The key is one no keyboard sold today has, held for
/// the length of the test, and its presses are events the test sends to its own process alone.
@MainActor
@Suite(.serialized) struct SystemSoundTests {
    private static func send(_ kind: Int, _ use: KeyUse = .talk) {
        var event: EventRef?
        CreateEvent(nil, OSType(kEventClassKeyboard), UInt32(kind), 0, 0, &event)
        guard let event else { return }
        var id = SystemTalkKeySource.id(of: use)
        SetEventParameter(
            event, EventParamName(kEventParamDirectObject), EventParamType(typeEventHotKeyID),
            MemoryLayout<EventHotKeyID>.size, &id)
        SendEventToEventTarget(event, GetEventDispatcherTarget())
    }

    @Test func theSystemGivesTheKeyAndTellsOfIt() async throws {
        let source = SystemTalkKeySource()
        var told: [Bool] = []
        var mutes: [Bool] = []
        let key = try #require(TalkKey(code: 90))
        let withOption = try #require(TalkKey(code: 90, modifiers: .option))
        #expect(!key.clashes(with: withOption))
        let refused = source.listen(for: [.talk: key, .mute: withOption]) { use, isDown in
            if use == .talk { told.append(isDown) } else if use == .mute { mutes.append(isDown) }
        }
        #expect(refused.isEmpty)
        Self.send(kEventHotKeyPressed, .mute)
        Self.send(kEventHotKeyReleased, .mute)
        #expect(told.isEmpty && mutes == [true, false])
        Self.send(kEventHotKeyPressed)
        Self.send(kEventHotKeyReleased)
        #expect(told == [true, false])
        // Another session takes the screen with the key down.
        Self.send(kEventHotKeyPressed)
        NSWorkspace.shared.notificationCenter.post(name: NSWorkspace.sessionDidResignActiveNotification, object: nil)
        #expect(await eventually { told == [true, false, true, false] })
        source.stop()
        Self.send(kEventHotKeyPressed)
        #expect(told.count == 4 && mutes == [true, false, false])
    }

    @Test func theDevicesAreListedAndNoneIsOpened() async throws {
        var lists = SystemAudioDevices().lists().makeAsyncIterator()
        let list = try #require(await lists.next())
        #expect(list == SystemAudioDevices.list())
        #expect((list.microphones + list.speakers).allSatisfy { !$0.id.isEmpty && !$0.name.isEmpty })
        print("[device test] \(list.microphones.count) microphones, \(list.speakers.count) speakers")
    }
}
#endif
