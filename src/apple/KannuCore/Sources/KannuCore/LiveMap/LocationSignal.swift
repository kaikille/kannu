import Foundation

/// The two events that tell a group of a member's location share, sent and read like the voice
/// room's. src/docs/map.md has the spec every platform implements.
struct LocationShareNotice: Sendable, Equatable {
    enum Kind: Sendable { case on, off }

    static let onKind: UInt64 = 4840
    static let offKind: UInt64 = 4841
    static let version = 1
    static let maxAt = GuestJSON.maxWhole
    /// A 4840 has some 300 bytes. A longer content is not read, since every look reads each notice
    /// that the group has stored.
    static let maxContentBytes = 1024

    var type = Kind.on
    /// The share's id, which every change of key keeps: 16 bytes in lowercase hex.
    var share = ""
    /// When it was sent, in milliseconds since 1970.
    var at = 0
    /// The public key that signs the positions, and the key that encrypts them: 32 bytes each, in
    /// lowercase hex.
    var author = ""
    var key = ""
    /// The share's end in seconds since 1970. Nil for one that runs until the person stops it.
    var until: Int?

    static func off(_ share: String) -> LocationShareNotice {
        LocationShareNotice(type: .off, share: share)
    }

    var kind: UInt64 { type == .on ? Self.onKind : Self.offKind }

    var content: String {
        let end = #""share":"\#(share)","#
        if type == .off { return "{" + end + #""v":\#(Self.version)}"# }
        let until = until.map { #""until":\#($0),"# } ?? ""
        return #"{"at":\#(at),"author":"\#(author)","key":"\#(key)","# + end + until + #""v":\#(Self.version)}"#
    }

    /// Nil for another kind, another version and a malformed or too long content.
    static func parse(kind: UInt64, content: String) -> LocationShareNotice? {
        guard kind == onKind || kind == offKind, content.utf8.count <= maxContentBytes,
            let json = GuestJSON.object(of: content.utf8), json.hasVersion, let share = json.hex("share", bytes: 16)
        else { return nil }
        if kind == offKind { return off(share) }
        guard let at = json.whole("at", in: 0...maxAt), let author = json.hex("author", bytes: 32),
            let key = json.hex("key", bytes: 32)
        else { return nil }
        guard json.member("until") != nil else {
            return LocationShareNotice(share: share, at: at, author: author, key: key)
        }
        guard let until = json.whole("until", in: 0...maxAt) else { return nil }
        return LocationShareNotice(share: share, at: at, author: author, key: key, until: until)
    }
}

/// Where a phone was.
public struct Position: Sendable, Equatable {
    static let accuracies = 0...100_000

    /// WGS 84 degrees.
    public var latitude: Double
    public var longitude: Double
    /// Whole metres. A phone that does not know it gives a negative one, which is never sent.
    public var accuracy: Int
    /// Seconds since 1970.
    public var measuredAt: Int

    public init(latitude: Double, longitude: Double, accuracy: Int, measuredAt: Int) {
        self.latitude = latitude
        self.longitude = longitude
        self.accuracy = accuracy
        self.measuredAt = measuredAt
    }

    /// False for a NaN too, which no range holds.
    var isSound: Bool {
        (-90...90).contains(latitude) && (-180...180).contains(longitude) && Self.accuracies.contains(accuracy)
    }
}

/// What a position's event holds.
enum OpenedPosition: Sendable, Equatable {
    case position(Position)
    /// The closing event, which takes the last position away.
    case end

    var position: Position? {
        if case .position(let position) = self { position } else { nil }
    }
}

/// A position as it travels through a relay: a Nostr event of kind 34830, which a relay replaces
/// with the next one of the same key, with the encrypted position as its content.
public struct PositionEvent: Sendable, Equatable {
    static let positionKind = 34830
    /// How long a relay keeps one, in seconds.
    static let lifetime = 24 * 3600
    /// How long before its event a position may have been measured, in seconds.
    static let maxMeasuredBefore = 3600
    /// Every plaintext is filled up to this, so that its size does not tell a position from an end.
    static let textBytes = 256
    static let contentLength = 380

    var id: String
    /// The share's author.
    var pubkey: String
    var createdAt: Int
    var kind: Int
    var tags: [[String]]
    var content: String
    var sig: String

    /// Encrypts and signs a position, or without one the closing event, at `createdAt` in seconds
    /// since 1970. Nil for a position that is not sound and for one measured too long before.
    /// `nonce` and `auxiliaryRand` are for a test's fixed events; nil takes fresh ones.
    init?(
        _ position: Position?, author: GuestKey, key: String, createdAt: Int, nonce: Data? = nil,
        auxiliaryRand: Data? = nil
    ) {
        guard let secret = Data(hex: key), secret.count == 32, let device = Data(hex: author.publicKey) else { return nil }
        var text = #"{"end":true,"#
        if let position {
            // The satellites' clock can run ahead of the phone's own.
            let measuredAt = min(position.measuredAt, createdAt)
            guard position.isSound, createdAt - measuredAt <= Self.maxMeasuredBefore else { return nil }
            let latitude = Self.written(position.latitude)
            let longitude = Self.written(position.longitude)
            text = #"{"acc":\#(position.accuracy),"lat":\#(latitude),"lon":\#(longitude),"ts":\#(measuredAt),"#
        }
        text += #""v":\#(LocationShareNotice.version)}"#
        text += String(repeating: " ", count: Self.textBytes - text.utf8.count)
        guard let sealed = GuestRoomCrypto.seal(Data(text.utf8), key: secret, associatedData: device, nonce: nonce)
        else { return nil }

        // Never the share's end, which would write the phone's midnight for anyone to read.
        let expiration = createdAt + Self.lifetime
        id = ""
        pubkey = author.publicKey
        self.createdAt = createdAt
        kind = Self.positionKind
        tags = Self.tags(expiringAt: expiration)
        content = sealed.base64EncodedString()
        sig = ""
        let hash = GuestRoomCrypto.sha256(serialized(expiringAt: expiration))
        guard let signature = author.signature(over: hash, auxiliaryRand: auxiliaryRand) else { return nil }
        id = hash.hex
        sig = signature.hex
    }

    /// The event `GuestRelayMessage` read, which reads an EVENT of any kind.
    init(_ event: GuestRoomEvent) {
        id = event.id
        pubkey = event.pubkey
        createdAt = event.createdAt
        kind = event.kind
        tags = event.tags
        content = event.content
        sig = event.sig
    }

    /// Degrees with a point in every language, without an exponent and without zeros at the end.
    /// From Mismeet's `JSONNumber`.
    static func written(_ degrees: Double) -> String {
        var text = String(format: "%.6f", degrees)
        while text.hasSuffix("0") { text.removeLast() }
        if text.hasSuffix(".") { text.removeLast() }
        return text == "-0" ? "0" : text
    }

    private static func tags(expiringAt expiration: Int) -> [[String]] {
        [["d", "position"], ["expiration", String(expiration)]]
    }

    /// What NIP-01 hashes for the event's id. Nothing in a position's event needs its escapes.
    private func serialized(expiringAt expiration: Int) -> Data {
        let tags = #"[["d","position"],["expiration","\#(expiration)"]]"#
        return Data(#"[0,"\#(pubkey)",\#(createdAt),\#(kind),\#(tags),"\#(content)"]"#.utf8)
    }

    /// When a relay deletes it, in seconds since 1970. Nil when the tags are not a position's.
    var expiration: Int? {
        guard tags.count == 2, tags[1].count == 2 else { return nil }
        // 15 digits stay below 2^53.
        let text = Array(tags[1][1].utf8)
        guard text.count <= 15, text.allSatisfy((UInt8(ascii: "0")...UInt8(ascii: "9")).contains),
            let expiration = Int(tags[1][1])
        else { return nil }
        // Also refuses zeros in front, which another device would hash as they stand. By their
        // bytes, since Swift calls texts equal that differ in them.
        let bytes = { (tags: [[String]]) in tags.map { $0.map { Array($0.utf8) } } }
        return bytes(tags) == bytes(Self.tags(expiringAt: expiration)) ? expiration : nil
    }

    /// Whether this is a position's event, whole and signed by the key it names: its kind, its two
    /// tags, its length, its id and its signature.
    var isSound: Bool {
        guard kind == Self.positionKind, let expiration, expiration - Self.lifetime == createdAt,
            content.utf8.count == Self.contentLength, let key = Data(hex: pubkey), key.count == 32,
            let signature = Data(hex: sig), signature.count == 64, Data(paddedBase64: content) != nil
        else { return false }
        let hash = GuestRoomCrypto.sha256(serialized(expiringAt: expiration))
        return hash.hex == id && GuestKey.isValid(signature: signature, over: hash, publicKey: key)
    }

    /// Nil for an event that does not decrypt under the share's key and for a malformed text.
    func open(key: String) -> OpenedPosition? {
        guard let sealed = Data(paddedBase64: content), let secret = Data(hex: key), let device = Data(hex: pubkey),
            let plaintext = GuestRoomCrypto.open(sealed, key: secret, associatedData: device),
            plaintext.count == Self.textBytes, let json = GuestJSON.object(of: plaintext), json.hasVersion
        else { return nil }
        if let end = json.member("end") { return end.bool == true ? .end : nil }
        guard let latitude = json.member("lat")?.number, let longitude = json.member("lon")?.number,
            let accuracy = json.whole("acc", in: Position.accuracies),
            let measuredAt = json.whole("ts", in: createdAt - Self.maxMeasuredBefore...createdAt)
        else { return nil }
        let position = Position(latitude: latitude, longitude: longitude, accuracy: accuracy, measuredAt: measuredAt)
        return position.isSound ? .position(position) : nil
    }

    /// The event as a relay takes it, its keys in alphabetical order.
    var json: String {
        let tags = tags.map { "[" + $0.map(Self.quoted).joined(separator: ",") + "]" }.joined(separator: ",")
        return #"{"content":\#(Self.quoted(content)),"created_at":\#(createdAt),"id":\#(Self.quoted(id)),"#
            + #""kind":\#(kind),"pubkey":\#(Self.quoted(pubkey)),"sig":\#(Self.quoted(sig)),"tags":[\#(tags)]}"#
    }

    /// The message that hands the event to a relay.
    var frame: String { #"["EVENT",\#(json)]"# }

    /// What asks a relay for the newest position of each author.
    static func request(_ authors: [String]) -> String {
        let listed = authors.map(quoted).joined(separator: ",")
        return ##"["REQ","kannu",{"#d":["position"],"authors":[\##(listed)],"kinds":[\##(positionKind)]}]"##
    }

    private static func quoted(_ text: String) -> String {
        let encoder = JSONEncoder()
        encoder.outputFormatting = .withoutEscapingSlashes
        return String(decoding: (try? encoder.encode(text)) ?? Data(), as: UTF8.self)
    }
}

extension GuestJSON {
    /// Nil for anything but an object, and for one with a number that a double cannot hold, which
    /// readers differ in.
    fileprivate static func object(of text: some Sequence<UInt8>) -> GuestJSON? {
        guard let json = GuestJSON(text, holdsNumbers: true), case .object = json else { return nil }
        return json
    }

    /// A field as it stands. Unlike with `field`, null is a value of its own.
    fileprivate func member(_ name: String) -> GuestJSON? {
        if case .object(let fields) = self { fields[Key(bytes: Array(name.utf8))] } else { nil }
    }

    fileprivate var number: Double? {
        if case .number(let number) = self { number } else { nil }
    }

    fileprivate func whole(_ name: String, in range: ClosedRange<Int>) -> Int? {
        member(name)?.whole.flatMap { range.contains($0) ? $0 : nil }
    }

    fileprivate func hex(_ name: String, bytes: Int) -> String? {
        member(name)?.text(upTo: 2 * bytes).flatMap { Data(hex: $0)?.count == bytes ? $0 : nil }
    }

    fileprivate var hasVersion: Bool {
        whole("v", in: LocationShareNotice.version...LocationShareNotice.version) != nil
    }
}
