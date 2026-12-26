/// The push-to-talk key: a place on the keyboard, so that it stays the same key when the layout
/// changes, and the modifiers held with it.
public struct TalkKey: Sendable, Equatable, Codable {
    public struct Modifiers: OptionSet, Sendable, Hashable, Codable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }

        public static let control = Modifiers(rawValue: 1)
        public static let option = Modifiers(rawValue: 2)
        public static let shift = Modifiers(rawValue: 4)
    }

    public static let space = 49

    /// The key's number, as macOS gives it.
    public let code: Int
    public let modifiers: Modifiers
    /// What stands on the key, with the signs of its modifiers before it. Nothing for the space bar.
    public let name: String

    /// Nil for Escape, Return and Enter, which work the window the key is picked in. A key with
    /// Command is a program's own shortcut, so the caller passes none on.
    public init?(code: Int, modifiers: Modifiers = [], characters: String = "") {
        guard ![53, 36, 76].contains(code) else { return nil }
        self.code = code
        self.modifiers = modifiers
        let signs = [(Modifiers.control, "⌃"), (.option, "⌥"), (.shift, "⇧")]
            .filter { modifiers.contains($0.0) }.map(\.1).joined()
        let printed = characters.uppercased().filter { !$0.isWhitespace && $0.isASCII || $0.isLetter }
        name = signs + (code == Self.space ? "" : Self.names[code] ?? (printed.isEmpty ? "#\(code)" : printed))
    }

    /// What Kannu asks macOS for. A key alone counts with Shift or Control held beside it too, as
    /// a player holds them.
    public var combinations: [Modifiers] { modifiers.isEmpty ? [[], .shift, .control] : [modifiers] }

    private static let names = [
        122: "F1", 120: "F2", 99: "F3", 118: "F4", 96: "F5", 97: "F6", 98: "F7", 100: "F8", 101: "F9", 109: "F10",
        103: "F11", 111: "F12", 105: "F13", 107: "F14", 113: "F15", 106: "F16", 64: "F17", 79: "F18", 80: "F19",
        90: "F20", 48: "⇥", 51: "⌫", 117: "⌦", 115: "↖", 119: "↘", 116: "⇞", 121: "⇟", 123: "←", 124: "→",
        125: "↓", 126: "↑",
    ]
}

/// Tells of one key, whichever program is in front. `SystemTalkKeySource` is the real one, tests
/// use a fake.
@MainActor
public protocol TalkKeySource: AnyObject {
    /// Listens for this key alone, in place of any before it, and says when it goes down and up.
    /// False when the system does not give the key.
    func listen(for key: TalkKey, onChange: @escaping @MainActor (Bool) -> Void) -> Bool
    func stop()
}

#if os(macOS)
import AppKit
import Carbon.HIToolbox

/// The key through macOS's hot keys: no permission question, and no other key ever reaches Kannu.
/// The program in front does not get the key meanwhile.
public final class SystemTalkKeySource: TalkKeySource {
    private static let signature: OSType = 0x4B4E_4E55  // KNNU

    private var handler: EventHandlerRef?
    private var keys: [EventHotKeyRef] = []
    private var watches: [(NotificationCenter, any NSObjectProtocol)] = []
    private var onChange: (@MainActor (Bool) -> Void)?

    public init() {}

    public func listen(for key: TalkKey, onChange: @escaping @MainActor (Bool) -> Void) -> Bool {
        stop()
        guard handleEvents() else { return false }
        for (index, modifiers) in key.combinations.enumerated() {
            var reference: EventHotKeyRef?
            let status = RegisterEventHotKey(
                UInt32(key.code), Self.carbon(modifiers), EventHotKeyID(signature: Self.signature, id: UInt32(index)),
                GetEventDispatcherTarget(), 0, &reference)
            CallLog.note("push to talk: asked for the key, combination \(index), status \(status)")
            if status == noErr, let reference { keys.append(reference) }
            // The key itself comes first. With a modifier beside it, it is only an extra.
            if index == 0, status != noErr {
                stop()
                return false
            }
        }
        self.onChange = onChange
        watchForLostReleases()
        return true
    }

    public func stop() {
        keys.forEach { UnregisterEventHotKey($0) }
        keys = []
        if let handler { RemoveEventHandler(handler) }
        handler = nil
        watches.forEach { $0.removeObserver($1) }
        watches = []
        onChange = nil
    }

    private func handleEvents() -> Bool {
        let kinds = [kEventHotKeyPressed, kEventHotKeyReleased].map {
            EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32($0))
        }
        // macOS calls this on the main thread, from the app's event loop.
        let status = InstallEventHandler(
            GetEventDispatcherTarget(),
            { _, event, source in
                guard let event, let source else { return OSStatus(eventNotHandledErr) }
                let isDown = GetEventKind(event) == UInt32(kEventHotKeyPressed)
                let address = Int(bitPattern: source)
                MainActor.assumeIsolated {
                    guard let source = UnsafeRawPointer(bitPattern: address) else { return }
                    Unmanaged<SystemTalkKeySource>.fromOpaque(source).takeUnretainedValue().onChange?(isDown)
                }
                return noErr
            }, kinds.count, kinds, Unmanaged.passUnretained(self).toOpaque(), &handler)
        return status == noErr
    }

    /// The release may never come once the screen locks or another person's session takes it.
    private func watchForLostReleases() {
        let workspace = NSWorkspace.shared.notificationCenter
        let losses: [(NotificationCenter, Notification.Name)] = [
            (workspace, NSWorkspace.sessionDidResignActiveNotification), (workspace, NSWorkspace.willSleepNotification),
            (workspace, NSWorkspace.screensDidSleepNotification),
            (DistributedNotificationCenter.default(), Notification.Name("com.apple.screenIsLocked")),
        ]
        watches = losses.map { center, name in
            let watch = center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.onChange?(false) }
            }
            return (center, watch)
        }
    }

    private static func carbon(_ modifiers: TalkKey.Modifiers) -> UInt32 {
        var flags = 0
        if modifiers.contains(.control) { flags |= controlKey }
        if modifiers.contains(.option) { flags |= optionKey }
        if modifiers.contains(.shift) { flags |= shiftKey }
        return UInt32(flags)
    }
}

extension TalkKey {
    /// The key of a press, for a view in which the person picks one.
    public init?(_ event: NSEvent) {
        let held = event.modifierFlags
        guard event.type == .keyDown, !held.contains(.command) else { return nil }
        var modifiers: Modifiers = []
        if held.contains(.control) { modifiers.insert(.control) }
        if held.contains(.option) { modifiers.insert(.option) }
        if held.contains(.shift) { modifiers.insert(.shift) }
        self.init(
            code: Int(event.keyCode), modifiers: modifiers,
            characters: event.characters(byApplyingModifiers: []) ?? "")
    }
}
#endif
