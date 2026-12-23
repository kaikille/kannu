import Foundation

/// A guest room's event as it travels through a relay: a Nostr event of kind 24810 with the
/// room's id as its one tag and the encrypted signal as its content.
public struct GuestRoomEvent: Sendable, Equatable, Encodable {
    public static let kind = 24810

    public var id: String
    /// The sending device's key, which is its name in the room.
    public var pubkey: String
    public var createdAt: Int
    public var kind: Int
    public var tags: [[String]]
    public var content: String
    public var sig: String

    private enum CodingKeys: String, CodingKey {
        case id, pubkey, kind, tags, content, sig
        case createdAt = "created_at"
    }

    /// Signs `content` as an event of `key` in a room. Nil when the content is not base64,
    /// which is what lets `serialized` do without NIP-01's escapes.
    init?(content: String, roomID: String, key: GuestKey, at date: Date) {
        pubkey = key.publicKey
        createdAt = Int(date.timeIntervalSince1970)
        kind = Self.kind
        tags = [["h", roomID]]
        self.content = content
        id = ""
        sig = ""
        guard Data(hex: roomID)?.count == 32, Data(paddedBase64: content) != nil else { return nil }
        let hash = GuestRoomCrypto.sha256(serialized)
        guard let signature = key.signature(over: hash) else { return nil }
        id = hash.hex
        sig = signature.hex
    }

    /// An event as a relay's message has it. Nil when a field is missing or of another type, or
    /// the id is none.
    init?(_ json: GuestJSON) {
        let words = { (tag: GuestJSON) -> [String]? in
            guard let words = tag.array?.map(\.text), !words.contains(nil) else { return nil }
            return words.compactMap(\.self)
        }
        guard let id = try? json.field("id", \.text), GuestSignal.isKey(id), let pubkey = try? json.field("pubkey", \.text),
            let createdAt = try? json.field("created_at", \.whole), let kind = try? json.field("kind", \.whole),
            let tags = try? json.field("tags", { $0.array?.map(words) }), !tags.contains(nil),
            let content = try? json.field("content", \.text), let sig = try? json.field("sig", \.text)
        else { return nil }
        self.id = id
        self.pubkey = pubkey
        self.createdAt = createdAt
        self.kind = kind
        self.tags = tags.compactMap(\.self)
        self.content = content
        self.sig = sig
    }

    /// What NIP-01 hashes for the event's id.
    private var serialized: Data {
        Data(#"[0,"\#(pubkey)",\#(createdAt),\#(kind),[["h","\#(tags.first?.last ?? "")"]],"\#(content)"]"#.utf8)
    }

    /// Whether this is an event of the room, whole and signed by the key it names: its kind,
    /// its one tag, a time that every device reads alike, its id and its signature.
    public func isSound(inRoom roomID: String) -> Bool {
        guard kind == Self.kind, tags.map({ $0.map { Array($0.utf8) } }) == [[Array("h".utf8), Array(roomID.utf8)]],
            (-GuestJSON.maxWhole...GuestJSON.maxWhole).contains(createdAt),
            let key = Data(hex: pubkey), key.count == 32,
            let signature = Data(hex: sig), signature.count == 64, Data(paddedBase64: content) != nil
        else { return false }
        let hash = GuestRoomCrypto.sha256(serialized)
        return hash.hex == id && GuestKey.isValid(signature: signature, over: hash, publicKey: key)
    }

    /// The message that hands the event to a relay.
    var frame: String {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys, .withoutEscapingSlashes]
        let event = String(decoding: (try? encoder.encode(self)) ?? Data(), as: UTF8.self)
        return #"["EVENT",\#(event)]"#
    }
}

/// What a device says in a guest room. src/docs/design.md has the spec the page and the other
/// platforms implement.
public enum GuestSignal: Sendable, Equatable {
    case join(name: String)
    case leave
    /// `name` is the sender's own. Nil from an app built before offers and answers carried one.
    case offer(to: String, link: String, sdp: String, name: String? = nil)
    case answer(to: String, link: String, sdp: String, name: String? = nil)
    case remove(device: String)
    /// `at` is when a host decided it, in milliseconds since 1970.
    case mute(device: String, on: Bool, at: Int)
    case end

    /// Whether it is one of the signals that make a link. A host takes these up to twice as far off
    /// its clock as others, and nobody takes them from a device that has left.
    var opensLinks: Bool {
        switch self {
        case .join, .offer, .answer: true
        case .leave, .remove, .mute, .end: false
        }
    }

    static let version = 1
    static let maxNameLength = 32
    static let maxAt = GuestJSON.maxWhole

    /// A device's own name as its events carry it: on one line, then cut to 32 Unicode code
    /// points. Empty when nothing is left to see.
    public static func name(_ text: String) -> String {
        guard let line = shown(text) else { return "" }
        let cut = String(String.UnicodeScalarView(line.unicodeScalars.prefix(maxNameLength)))
        return shown(cut) == nil ? "" : cut
    }

    /// A name as the room shows it, on one line whatever its sender put in it. Nil for one with
    /// nothing to see.
    static func shown(_ name: String) -> String? {
        var line = String.UnicodeScalarView()
        for scalar in name.unicodeScalars {
            let properties = scalar.properties
            if properties.isWhitespace || properties.isBidiControl || properties.generalCategory == .control {
                if let last = line.last, last != " " { line.append(" ") }
            } else {
                line.append(scalar)
            }
        }
        if line.last == " " { line.removeLast() }
        guard line.contains(where: { $0 != " " && !$0.properties.isDefaultIgnorableCodePoint }) else { return nil }
        return String(line)
    }

    /// The signal as an event of `key` in the room. `host` goes into every event of a host.
    func sealed(in room: GuestRoom, by key: GuestKey, host: GuestHostProof?, at date: Date) -> GuestRoomEvent? {
        var wire = Wire(v: Self.version, t: "", host: host)
        switch self {
        case .join(let name):
            wire.t = "join"
            wire.name = name
        case .leave: wire.t = "leave"
        case .offer(let to, let link, let sdp, let name):
            wire.t = "offer"
            wire.to = to
            wire.link = link
            wire.sdp = sdp
            wire.name = name
        case .answer(let to, let link, let sdp, let name):
            wire.t = "answer"
            wire.to = to
            wire.link = link
            wire.sdp = sdp
            wire.name = name
        case .remove(let device):
            wire.t = "remove"
            wire.device = device
        case .mute(let device, let on, let at):
            wire.t = "mute"
            wire.device = device
            wire.on = on
            wire.at = at
        case .end: wire.t = "end"
        }
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys, .withoutEscapingSlashes]
        guard let plaintext = try? encoder.encode(wire), let device = Data(hex: key.publicKey),
            let sealed = GuestRoomCrypto.seal(plaintext, key: room.contentKey, associatedData: device)
        else { return nil }
        return GuestRoomEvent(content: sealed.base64EncodedString(), roomID: room.id, key: key, at: date)
    }

    /// Nil for an event that does not decrypt under the room's key and its sender's key, for
    /// another version and for a malformed signal. The event's id and signature are the
    /// transport's to check.
    static func open(_ event: GuestRoomEvent, in room: GuestRoom) -> (signal: GuestSignal, host: GuestHostProof?)? {
        guard let sealed = Data(paddedBase64: event.content), let device = Data(hex: event.pubkey),
            let plaintext = GuestRoomCrypto.open(sealed, key: room.contentKey, associatedData: device),
            let json = GuestJSON(plaintext), let wire = try? Wire(json), wire.v == version,
            let signal = signal(of: wire)
        else { return nil }
        return (signal, wire.host)
    }

    private static func signal(of wire: Wire) -> GuestSignal? {
        switch wire.t {
        case "join":
            guard let name = wire.name, name.unicodeScalars.count <= maxNameLength else { return nil }
            return .join(name: name)
        case "leave": return .leave
        case "offer", "answer":
            guard let to = wire.to, isKey(to), let link = wire.link, CallSignal.isID(link), let sdp = wire.sdp,
                !sdp.isEmpty, sdp.utf8.count <= CallSignal.maxDescriptionBytes
            else { return nil }
            if let name = wire.name, name.unicodeScalars.count > maxNameLength { return nil }
            if wire.t == "answer" { return .answer(to: to, link: link, sdp: sdp, name: wire.name) }
            return .offer(to: to, link: link, sdp: sdp, name: wire.name)
        case "remove":
            guard let device = wire.device, isKey(device) else { return nil }
            return .remove(device: device)
        case "mute":
            guard let device = wire.device, isKey(device), let on = wire.on, let at = wire.at,
                (0...maxAt).contains(at)
            else { return nil }
            return .mute(device: device, on: on, at: at)
        case "end": return .end
        default: return nil
        }
    }

    /// Whether the text is 32 bytes in lowercase hex, as a key and an event's id are.
    static func isKey(_ text: String) -> Bool {
        Data(hex: text)?.count == 32
    }

    fileprivate struct Wire: Encodable {
        var v: Int?
        var t: String?
        var name: String?
        var to: String?
        var device: String?
        var link: String?
        var sdp: String?
        var on: Bool?
        var at: Int?
        var host: GuestHostProof?
    }
}

extension GuestSignal.Wire {
    /// Every field is read, so that one of another type makes the event not parse also where its
    /// signal does not use it.
    fileprivate init(_ json: GuestJSON) throws {
        v = try json.field("v", \.whole)
        t = try json.field("t") { $0.text(upTo: 6) }
        name = try json.field("name", \.text)
        to = try json.field("to", \.text)
        device = try json.field("device", \.text)
        link = try json.field("link", \.text)
        sdp = try json.field("sdp", \.text)
        on = try json.field("on", \.bool)
        at = try json.field("at", \.whole)
        host = try json.field("host") { host in
            guard let key = try? host.field("key", \.text), let sig = try? host.field("sig", \.text)
            else { return nil }
            return GuestHostProof(key: key, sig: sig)
        }
    }
}

/// The two events that tell a group of a guest room, sent and read like the voice room's.
public enum GuestRoomNotice: Sendable, Equatable {
    /// A member made a room. `secret` is the room's secret key, so every member can host.
    case open(code: GuestRoomCode, secret: String)
    case closed(code: GuestRoomCode)

    public static let openKind: UInt64 = 4820
    public static let closedKind: UInt64 = 4821

    public var kind: UInt64 {
        switch self {
        case .open: Self.openKind
        case .closed: Self.closedKind
        }
    }

    public var content: String {
        let wire =
            switch self {
            case .open(let code, let secret): Wire(v: GuestSignal.version, code: code.characters, secret: secret)
            case .closed(let code): Wire(v: GuestSignal.version, code: code.characters, secret: nil)
            }
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys, .withoutEscapingSlashes]
        return String(decoding: (try? encoder.encode(wire)) ?? Data(), as: UTF8.self)
    }

    /// Nil for another kind, another version, a malformed event, and an open whose code is
    /// not the code of its secret key.
    public static func parse(kind: UInt64, content: String) -> GuestRoomNotice? {
        guard kind == openKind || kind == closedKind,
            let json = GuestJSON(content.utf8), let wire = try? Wire(json),
            wire.v == GuestSignal.version, let code = wire.code.flatMap(GuestRoomCode.init(reading:))
        else { return nil }
        if kind == closedKind { return .closed(code: code) }
        guard let secret = wire.secret, let key = GuestKey(secretHex: secret), GuestRoom.code(of: key) == code
        else { return nil }
        return .open(code: code, secret: secret)
    }

    fileprivate struct Wire: Encodable {
        var v: Int?
        var code: String?
        var secret: String?
    }
}

extension GuestRoomNotice.Wire {
    fileprivate init(_ json: GuestJSON) throws {
        v = try json.field("v", \.whole)
        code = try json.field("code", \.text)
        secret = try json.field("secret", \.text)
    }
}
