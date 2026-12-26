import Foundation
import Testing

@testable import KannuCore

@MainActor
@Suite struct CallChoicesTests {
    static let f8 = TalkKey(code: 100)!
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
        #expect(model.isPickingKey && !model.isPushToTalk)
        model.cancelPicking()
        model.pick(Self.f8)
        #expect(model.key == nil && !model.isPushToTalk)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        #expect(model.key == Self.f8 && model.isPushToTalk && !model.isPickingKey)
        #expect(CallChoicesModel().hasPushToTalk == false)
    }

    @Test func theKeyIsListenedForInARoomAlone() {
        let keys = FakeKeys()
        let model = CallChoicesModel(keys: keys)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        #expect(keys.key == nil)
        model.set(.voice, isJoined: true)
        #expect(keys.key == Self.f8)
        #expect(model.talking(isMuted: false) == .closed)
        keys.press(true)
        #expect(model.talking(isMuted: false) == .held)
        #expect(model.talking(isMuted: true) == .closed)
        // The guest room is entered before the voice room is out, and the key stays.
        model.set(.guest, isJoined: true)
        model.set(.voice, isJoined: false)
        #expect(keys.key == Self.f8 && model.isKeyHeld)
        // The room's end lets go of a key that is still down.
        model.set(.guest, isJoined: false)
        #expect(keys.key == nil && !model.isKeyHeld)
        model.set(.voice, isJoined: true)
        model.setPushToTalk(false)
        #expect(keys.key == nil && model.talking(isMuted: false) == .open)
    }

    @Test func aKeyTheSystemRefusesIsToldAndNobodyIsHeard() {
        let keys = FakeKeys()
        keys.refuses = true
        let model = CallChoicesModel(keys: keys)
        model.setPushToTalk(true)
        model.pick(Self.f8)
        model.set(.voice, isJoined: true)
        #expect(model.isKeyRefused && model.talking(isMuted: false) == .closed)
        keys.refuses = false
        model.pickKey()
        model.pick(TalkKey(code: 96)!)
        #expect(!model.isKeyRefused && keys.key?.name == "F5")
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

        let next = CallChoicesModel(store: store, keys: FakeKeys(), devices: FakeDevices())
        #expect(next.isPushToTalk && next.key == Self.f8 && !next.isKeyHeld)
        #expect(next.releaseDelay == 2000 && !next.findsSpeech && next.quietest == 20)
        #expect(next.volume(of: "bob") == 200 && next.volume(of: "carol") == 100)
        #expect(next.microphone.chosen == Self.headset && next.speaker.chosen == nil)
        #expect(next.sound.devices().now == CallDevices(microphone: "usb-headset"))
        // Without a source of keys nobody would ever be heard.
        #expect(!CallChoicesModel(store: store).isPushToTalk)

        next.forget()
        #expect(next.volume(of: "bob") == 100 && !next.isPushToTalk && next.microphone.chosen == nil)
        #expect(CallChoicesModel(store: store, keys: FakeKeys()).key == nil)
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
        #expect(model.sound.devices().now.microphone == "usb-headset")
        devices.show(microphones: [Self.builtIn])
        #expect(await eventually { model.microphone.isMissing })
        #expect(model.sound.devices().now.microphone == nil && model.microphone.chosen == Self.headset)
        devices.show(microphones: [])
        #expect(await eventually { model.microphone.hasNone })
        devices.show(microphones: [Self.headset])
        #expect(await eventually { !model.microphone.isMissing })
        #expect(model.sound.devices().now.microphone == "usb-headset")

        // The engine says that it did not open, until the person picks again.
        #expect(await eventually {
            model.sound.refused(CallDevices(microphone: "usb-headset"))
            return model.microphone.isRefused
        })
        #expect(!model.speaker.isRefused)
        model.use(microphone: nil)
        #expect(!model.microphone.isRefused && model.sound.devices().now == CallDevices())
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

@MainActor
final class FakeKeys: TalkKeySource {
    private(set) var key: TalkKey?
    var refuses = false
    private var onChange: (@MainActor (Bool) -> Void)?

    func listen(for key: TalkKey, onChange: @escaping @MainActor (Bool) -> Void) -> Bool {
        guard !refuses else { return false }
        self.key = key
        self.onChange = onChange
        return true
    }

    func stop() {
        key = nil
        onChange = nil
    }

    func press(_ isDown: Bool) { onChange?(isDown) }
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
    private static func send(_ kind: Int) {
        var event: EventRef?
        CreateEvent(nil, OSType(kEventClassKeyboard), UInt32(kind), 0, 0, &event)
        if let event { SendEventToEventTarget(event, GetEventDispatcherTarget()) }
    }

    @Test func theSystemGivesTheKeyAndTellsOfIt() async throws {
        let source = SystemTalkKeySource()
        var told: [Bool] = []
        #expect(source.listen(for: try #require(TalkKey(code: 90))) { told.append($0) })
        Self.send(kEventHotKeyPressed)
        Self.send(kEventHotKeyReleased)
        #expect(told == [true, false])
        // Another session takes the screen with the key down.
        Self.send(kEventHotKeyPressed)
        NSWorkspace.shared.notificationCenter.post(name: NSWorkspace.sessionDidResignActiveNotification, object: nil)
        #expect(await eventually { told == [true, false, true, false] })
        source.stop()
        Self.send(kEventHotKeyPressed)
        #expect(told.count == 4)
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
