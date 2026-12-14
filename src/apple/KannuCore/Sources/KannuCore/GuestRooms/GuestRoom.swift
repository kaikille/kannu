import Foundation

/// The 10 characters at the end of a guest room's link. They are the room's secret, and a
/// fingerprint of the room's key. src/docs/design.md has the spec every platform follows.
public struct GuestRoomCode: Sendable, Hashable {
    /// The 10 characters, without the hyphen.
    public let characters: String

    static let alphabet = Array("0123456789abcdefghjkmnpqrstvwxyz".utf8)

    /// Reads a code as a person typed it. Nil unless 10 characters of the alphabet remain.
    public init?(reading text: String) {
        var read: [UInt8] = []
        for character in text.lowercased().utf8 {
            switch character {
            case UInt8(ascii: "-"), UInt8(ascii: " "): continue
            case UInt8(ascii: "i"), UInt8(ascii: "l"): read.append(UInt8(ascii: "1"))
            case UInt8(ascii: "o"): read.append(UInt8(ascii: "0"))
            default:
                guard Self.alphabet.contains(character) else { return nil }
                read.append(character)
            }
        }
        guard read.count == 10 else { return nil }
        characters = String(decoding: read, as: UTF8.self)
    }

    /// The code of a room's public key, 32 bytes.
    init(publicKey: Data) {
        let derived = GuestRoomCrypto.pbkdf2(
            password: publicKey, salt: "kannu guest room code v1", rounds: 1000, count: 32)
        let bits = derived.prefix(8).reduce(UInt64(0)) { $0 << 8 | UInt64($1) }
        characters = String(
            decoding: (0..<10).map { Self.alphabet[Int(bits >> (59 - 5 * UInt64($0)) & 31)] }, as: UTF8.self)
    }

    /// As a person reads it: `k7qm2-xpd9f`.
    public var shown: String {
        "\(characters.prefix(5))-\(characters.suffix(5))"
    }
}

/// What a host puts into each of its events to show that it holds the room's key.
public struct GuestHostProof: Sendable, Equatable, Codable {
    public var key: String
    public var sig: String
}

/// A guest room as a device that has its code knows it. A host knows the room's key as well.
public struct GuestRoom: Sendable, Equatable {
    public let code: GuestRoomCode
    /// The value of the `h` tag of the room's events: 32 bytes in lowercase hex.
    public let id: String
    let contentKey: Data
    /// The room's key. Only the group's members have it.
    let key: GuestKey?

    public var isHosted: Bool { key != nil }

    /// What is handed out: the page's address, `#` and the code.
    public var link: String { Self.link(to: code) }

    public static func link(to code: GuestRoomCode) -> String {
        "\(KannuConfiguration.guestPage)/#\(code.shown)"
    }

    /// A new room with a key of its own.
    public static func make() async -> GuestRoom {
        let key = GuestKey()
        return await derived(from: code(of: key), key: key)
    }

    /// The room a code names, as a guest has it.
    public static func open(_ code: GuestRoomCode) async -> GuestRoom {
        await derived(from: code, key: nil)
    }

    /// The room of a secret key that a member announced with its code. Nil when the two do
    /// not belong together.
    public static func open(_ code: GuestRoomCode, secretHex: String) async -> GuestRoom? {
        guard let key = GuestKey(secretHex: secretHex), Self.code(of: key) == code else { return nil }
        return await derived(from: code, key: key)
    }

    static func code(of key: GuestKey) -> GuestRoomCode {
        GuestRoomCode(publicKey: Data(hex: key.publicKey) ?? Data())
    }

    init(code: GuestRoomCode, id: String, contentKey: Data, key: GuestKey?) {
        self.code = code
        self.id = id
        self.contentKey = contentKey
        self.key = key
    }

    /// The room's id and content key from its code. Slow on purpose: 600000 rounds, a few
    /// tenths of a second, so it runs on a thread of its own, off the main actor and off the
    /// threads Swift's tasks share.
    private static func derived(from code: GuestRoomCode, key: GuestKey?) async -> GuestRoom {
        await withCheckedContinuation { continuation in
            DispatchQueue.global(qos: .userInitiated).async {
                let derived = GuestRoomCrypto.pbkdf2(
                    password: Data(code.characters.utf8), salt: "kannu guest room v1", rounds: 600_000, count: 64)
                continuation.resume(
                    returning: GuestRoom(
                        code: code, id: derived.prefix(32).hex, contentKey: Data(derived.suffix(32)), key: key))
            }
        }
    }

    // MARK: Hosts

    static func hostMessage(roomID: String, device: String) -> Data? {
        guard let room = Data(hex: roomID), room.count == 32, let device = Data(hex: device), device.count == 32
        else { return nil }
        return GuestRoomCrypto.sha256(Data("kannu guest host v1".utf8) + room + device)
    }

    /// Nil for a device that does not have the room's key.
    func hostProof(for device: String) -> GuestHostProof? {
        guard let key, let message = Self.hostMessage(roomID: id, device: device),
            let signature = key.signature(over: message)
        else { return nil }
        return GuestHostProof(key: key.publicKey, sig: signature.hex)
    }

    /// Whether the proof shows that `device` holds the key this room's code was made from.
    func isHost(_ proof: GuestHostProof, device: String) -> Bool {
        guard let roomKey = Data(hex: proof.key), roomKey.count == 32, let signature = Data(hex: proof.sig),
            let message = Self.hostMessage(roomID: id, device: device),
            proof.key == key?.publicKey || GuestRoomCode(publicKey: roomKey) == code
        else { return false }
        return GuestKey.isValid(signature: signature, over: message, publicKey: roomKey)
    }
}
