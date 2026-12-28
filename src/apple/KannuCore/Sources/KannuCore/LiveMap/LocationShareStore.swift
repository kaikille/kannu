import Foundation
import Security

/// A share this device runs, with what it has to know after a restart to go on with it or to end
/// it.
public struct OwnLocationShare: Sendable, Equatable, Codable {
    struct Keys: Sendable, Equatable, Codable {
        /// The secret half of the 4840's author, and its key.
        var secret: String
        var key: String
        /// The created_at of the last position under them, sent or only tried, 0 before the first.
        var lastEventAt = 0
        /// When a relay last took one, in seconds since 1970, 0 before the first.
        var lastSentAt = 0
    }

    var groupID: String
    var share: String
    /// The share's end in seconds since 1970. Nil for one that runs until the person stops it.
    var until: Int?
    /// Nil once it has ended, and for one that another device runs.
    var current: Keys?
    /// Earlier keys whose closing event has still to go.
    var replaced: [Keys] = []
    /// The at of the last 4840, and whether one with the current keys was published at the last
    /// look.
    var at = 0
    var isAnnounced = false
    /// The group as it was when the current keys were made: its epoch, and its members with the
    /// number of devices of each.
    var epoch: UInt64 = 0
    var devices: [String: Int] = [:]
    /// Set before anything is sent. The share stays here until its 4841, while that is owed, was
    /// published and its closing events have gone out.
    var hasEnded = false
    var owesOff = false
}

/// Where a device keeps the shares it runs, by account. They hold secret keys: a real store is one
/// that only this device can read, and nothing of them is logged.
public protocol LocationShareStore: Sendable {
    /// Both throw when the store cannot be read or written.
    func load(accountID: String) throws -> [OwnLocationShare]
    /// Replaces what was kept. An empty list leaves nothing of the account.
    func save(_ shares: [OwnLocationShare], accountID: String) throws
}

/// The shares in the system's keychain, one item for each account. Tests never use it: on the Mac
/// an unsigned program that does brings up a password dialog.
public struct KeychainLocationShareStore: LocationShareStore {
    let service: String

    /// Beside the account keys, which MarmotKit keeps under `keychainService`.
    public init(keychainService: String = KannuConfiguration.keychainService) {
        service = keychainService + ".location-shares"
    }

    public func load(accountID: String) throws -> [OwnLocationShare] {
        var query = item(accountID)
        query[kSecReturnData] = true
        var found: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &found)
        if status == errSecItemNotFound { return [] }
        guard status == errSecSuccess, let data = found as? Data else { throw Self.failure(status) }
        return try Self.shares(in: data)
    }

    public func save(_ shares: [OwnLocationShare], accountID: String) throws {
        let item = item(accountID)
        guard !shares.isEmpty else {
            let status = SecItemDelete(item as CFDictionary)
            guard status == errSecSuccess || status == errSecItemNotFound else { throw Self.failure(status) }
            return
        }
        let content: [CFString: Any] = [kSecValueData: try JSONEncoder().encode(shares)]
        var status = SecItemUpdate(item as CFDictionary, content as CFDictionary)
        if status == errSecItemNotFound {
            status = SecItemAdd(item.merging(content) { $1 }.merging(Self.access) { $1 } as CFDictionary, nil)
        }
        guard status == errSecSuccess else { throw Self.failure(status) }
    }

    func item(_ accountID: String) -> [CFString: Any] {
        [kSecClass: kSecClassGenericPassword, kSecAttrService: service, kSecAttrAccount: accountID]
    }

    /// Readable while the phone is locked too, since a share sends then, and by this device alone.
    /// The Mac's login keychain has no such setting and stays on the Mac.
    static var access: [CFString: Any] {
        [kSecAttrAccessible: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]
    }

    /// Without the decoder's own error, whose text can quote what it read.
    static func shares(in data: Data) throws -> [OwnLocationShare] {
        guard let shares = try? JSONDecoder().decode([OwnLocationShare].self, from: data) else {
            throw KannuError.other("the kept location shares could not be read")
        }
        return shares
    }

    private static func failure(_ status: OSStatus) -> KannuError {
        .other("the keychain answered \(status) for the location shares")
    }
}
