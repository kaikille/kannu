import Foundation

/// One device in a group's voice room. MarmotKit authenticates the account of an event's sender
/// and nothing about its device, so the session is the device's own claim: a random value it
/// picks at every join. Only a device of that account can use it.
public struct CallPeer: Sendable, Hashable, Comparable {
    public let accountID: String
    public let sessionID: String

    public init(accountID: String, sessionID: String) {
        self.accountID = accountID
        self.sessionID = sessionID
    }

    /// Byte order, account first, so every platform ranks two peers the same way.
    public static func < (left: CallPeer, right: CallPeer) -> Bool {
        if left.accountID != right.accountID {
            return left.accountID.utf8.lexicographicallyPrecedes(right.accountID.utf8)
        }
        return left.sessionID.utf8.lexicographicallyPrecedes(right.sessionID.utf8)
    }
}

/// The voice room's events as they travel in the group. src/docs/design.md has the spec the
/// other platforms implement.
public enum CallSignal: Sendable, Equatable {
    case join
    case leave
    case offer(to: CallPeer, link: String, sdp: String)
    case answer(to: CallPeer, link: String, sdp: String)
    /// The device is in the room, and whether its person hears nobody. The highest number of a
    /// stay is the newest, whatever order they arrive in.
    case here(isDeafened: Bool, number: Int)

    public static let joinKind: UInt64 = 4810
    public static let leaveKind: UInt64 = 4811
    public static let offerKind: UInt64 = 4812
    public static let answerKind: UInt64 = 4813
    public static let hereKind: UInt64 = 4814

    static let version = 1
    static let maxDescriptionBytes = 32_768

    public var kind: UInt64 {
        switch self {
        case .join: Self.joinKind
        case .leave: Self.leaveKind
        case .offer: Self.offerKind
        case .answer: Self.answerKind
        case .here: Self.hereKind
        }
    }

    /// A new session or link identifier: 8 random bytes in lowercase hex.
    public static func randomID() -> String {
        var generator = SystemRandomNumberGenerator()
        return String(format: "%016llx", generator.next() as UInt64)
    }

    static func isID(_ text: String) -> Bool {
        text.utf8.count == 16 && text.utf8.allSatisfy { (48...57).contains($0) || (97...102).contains($0) }
    }

    public func content(session: String) -> String {
        var wire = Wire(v: Self.version, session: session)
        switch self {
        case .join, .leave: break
        case .offer(let to, let link, let sdp), .answer(let to, let link, let sdp):
            wire.to = Wire.Target(account: to.accountID, session: to.sessionID)
            wire.link = link
            wire.sdp = sdp
        case .here(let isDeafened, let number):
            wire.deafened = isDeafened
            wire.n = number
        }
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys, .withoutEscapingSlashes]
        return String(decoding: (try? encoder.encode(wire)) ?? Data(), as: UTF8.self)
    }

    /// Nil for another kind, another version or a malformed event.
    public static func parse(kind: UInt64, content: String) -> (session: String, signal: CallSignal)? {
        guard (joinKind...hereKind).contains(kind),
            let json = GuestJSON(content.utf8), let wire = try? Wire(json),
            wire.v == version, let session = wire.session, isID(session)
        else { return nil }
        switch kind {
        case joinKind: return (session, .join)
        case leaveKind: return (session, .leave)
        case hereKind:
            // The upper limit of a whole number is GuestJSON's.
            guard let isDeafened = wire.deafened, let number = wire.n, number >= 1 else { return nil }
            return (session, .here(isDeafened: isDeafened, number: number))
        default:
            guard let to = wire.to, !to.account.isEmpty, isID(to.session), let link = wire.link, isID(link),
                let sdp = wire.sdp, !sdp.isEmpty, sdp.utf8.count <= maxDescriptionBytes
            else { return nil }
            let target = CallPeer(accountID: to.account, sessionID: to.session)
            return (session, kind == offerKind ? .offer(to: target, link: link, sdp: sdp) : .answer(to: target, link: link, sdp: sdp))
        }
    }

    fileprivate struct Wire: Encodable {
        struct Target: Encodable {
            var account: String
            var session: String
        }

        var v: Int?
        var session: String?
        var to: Target?
        var link: String?
        var sdp: String?
        var deafened: Bool?
        var n: Int?
    }
}

extension CallSignal.Wire {
    fileprivate init(_ json: GuestJSON) throws {
        v = try json.field("v", \.whole)
        session = try json.field("session", \.text)
        to = try json.field("to") { to in
            // An account is 64 hex digits, and is compared as text with this device's own.
            guard let account = try? to.field("account", { $0.text(upTo: 64) }),
                let session = try? to.field("session", \.text)
            else { return nil }
            return Target(account: account, session: session)
        }
        link = try json.field("link", \.text)
        sdp = try json.field("sdp", \.text)
        deafened = try json.field("deafened", \.bool)
        n = try json.field("n", \.whole)
    }
}
