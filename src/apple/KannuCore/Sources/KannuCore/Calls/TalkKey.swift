/// What a key does, whichever program is in front.
public enum KeyUse: Int, Sendable, CaseIterable, Codable {
    /// Lets the person be heard while they hold it.
    case talk
    case mute
    case deafen
}

/// A key the person picked: a place on the keyboard, so that it stays the same key when the layout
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

    /// Nil for Escape, Return, Enter and Tab, alone or with Shift, which work the window the key is
    /// picked in. A key with Command is a program's own shortcut, so the caller passes none on.
    public init?(code: Int, modifiers: Modifiers = [], characters: String = "") {
        guard ![53, 36, 76].contains(code), code != 48 || !modifiers.isDisjoint(with: [.control, .option])
        else { return nil }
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

    /// Whether one press could be both.
    func clashes(with other: TalkKey) -> Bool {
        code == other.code && !Set(combinations).isDisjoint(with: other.combinations)
    }

    private static let names = [
        122: "F1", 120: "F2", 99: "F3", 118: "F4", 96: "F5", 97: "F6", 98: "F7", 100: "F8", 101: "F9", 109: "F10",
        103: "F11", 111: "F12", 105: "F13", 107: "F14", 113: "F15", 106: "F16", 64: "F17", 79: "F18", 80: "F19",
        90: "F20", 48: "⇥", 51: "⌫", 117: "⌦", 115: "↖", 119: "↘", 116: "⇞", 121: "⇟", 123: "←", 124: "→",
        125: "↓", 126: "↑",
    ]
}

/// Tells of the picked keys, whichever program is in front. `SystemTalkKeySource` is the real one, tests
/// use a fake.
@MainActor
public protocol TalkKeySource: AnyObject {
    /// Listens for these keys alone, in place of any before them, and says when one goes down and
    /// up. Answers those the system does not give.
    func listen(
        for keys: [KeyUse: TalkKey], onChange: @escaping @MainActor (KeyUse, Bool) -> Void
    ) -> Set<KeyUse>
    func stop()
}

#if os(macOS)
import AppKit
import Carbon.HIToolbox

/// The keys through macOS's hot keys: no permission question, and no other key ever reaches Kannu.
/// The program in front does not get them meanwhile.
public final class SystemTalkKeySource: TalkKeySource {
    static let signature: OSType = 0x4B4E_4E55  // KNNU
    /// A hot key's number is its use times this, and which of the key's combinations it is.
    private static let numbersPerUse = 8

    private var handler: EventHandlerRef?
    private var keys: [EventHotKeyRef] = []
    private var watches: [(NotificationCenter, any NSObjectProtocol)] = []
    private var onChange: (@MainActor (KeyUse, Bool) -> Void)?

    public init() {}

    public func listen(
        for keys: [KeyUse: TalkKey], onChange: @escaping @MainActor (KeyUse, Bool) -> Void
    ) -> Set<KeyUse> {
        stop()
        guard handleEvents() else { return Set(keys.keys) }
        self.onChange = onChange
        watchForLostReleases()
        return Set(keys.filter { !register($0.value, for: $0.key) }.keys)
    }

    private func register(_ key: TalkKey, for use: KeyUse) -> Bool {
        for (index, modifiers) in key.combinations.enumerated() {
            var reference: EventHotKeyRef?
            let status = RegisterEventHotKey(
                UInt32(key.code), Self.carbon(modifiers), Self.id(of: use, combination: index),
                GetEventDispatcherTarget(), 0, &reference)
            CallLog.note("asked for the key to \(use), combination \(index), status \(status)")
            if status == noErr, let reference { keys.append(reference) }
            // The key itself comes first. With a modifier beside it, it is only an extra.
            if index == 0, status != noErr { return false }
        }
        return true
    }

    static func id(of use: KeyUse, combination: Int = 0) -> EventHotKeyID {
        EventHotKeyID(signature: signature, id: UInt32(use.rawValue * numbersPerUse + combination))
    }

    private static func use(of event: EventRef) -> KeyUse? {
        var id = EventHotKeyID()
        guard
            GetEventParameter(
                event, EventParamName(kEventParamDirectObject), EventParamType(typeEventHotKeyID), nil,
                MemoryLayout<EventHotKeyID>.size, nil, &id) == noErr, id.signature == signature
        else { return nil }
        return KeyUse(rawValue: Int(id.id) / numbersPerUse)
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
                guard let event, let source, let use = SystemTalkKeySource.use(of: event)
                else { return OSStatus(eventNotHandledErr) }
                let isDown = GetEventKind(event) == UInt32(kEventHotKeyPressed)
                let address = Int(bitPattern: source)
                MainActor.assumeIsolated {
                    guard let source = UnsafeRawPointer(bitPattern: address) else { return }
                    Unmanaged<SystemTalkKeySource>.fromOpaque(source).takeUnretainedValue().onChange?(use, isDown)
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
                MainActor.assumeIsolated { KeyUse.allCases.forEach { self?.onChange?($0, false) } }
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
