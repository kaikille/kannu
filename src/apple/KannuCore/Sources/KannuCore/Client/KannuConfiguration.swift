import Foundation

public struct KannuConfiguration: Sendable, Equatable {
    /// MarmotKit keeps every account's database under this directory and locks it for one process.
    public var rootPath: String
    /// The relays a new account declares for itself, and the runtime's defaults.
    public var relays: [String]
    /// Where an invitation to an account is sent. Declared separately as its inbox list.
    public var inboxRelays: [String]
    /// Where signing in looks for an existing account's relay lists and profile.
    public var discoveryRelays: [String]
    /// The keychain service account keys are stored under. Changing it strands the keys of an
    /// existing install.
    public var keychainService: String
    /// MarmotKit refuses a relay on the device itself, and any relay without TLS. This lets
    /// `ws://127.0.0.1` and `ws://localhost` through, for a test relay on the same machine. A
    /// relay at any other address still needs `wss://` and a name, never a private address.
    public var allowsLoopbackRelays: Bool

    /// Most public relays do not carry an invitation from one account to another. Add one here
    /// only after the relay test passed on it alone; src/docs/design.md lists the ones tried.
    public static let defaultRelays = ["wss://relay.primal.net"]
    public static let defaultDiscoveryRelays = defaultRelays + [
        "wss://relay.damus.io",
        "wss://nos.lol",
        "wss://purplepag.es",
    ]
    public static let keychainService = "app.kannu"
    /// A debug build started with `-KannuTestRelay ws://127.0.0.1:7777` uses that relay alone.
    public static let testRelayArgument = "KannuTestRelay"
    /// Asked by every device at each link of a call for the address its network shows to the
    /// internet, so two devices behind different routers can try to reach each other. The
    /// server's operator, Cloudflare, sees that address and nothing of the call. Empty means
    /// calls connect only where the devices' own addresses reach each other, as at home.
    public static let defaultStunServers = ["stun:stun.cloudflare.com:3478"]
    /// The relays that carry a guest room's events, the same list in every app and on the
    /// page: a code short enough to type names no relay. src/docs/design.md has the test that
    /// picked the first three, and the Pi relay, which is the fourth.
    public static let defaultGuestRelays = [
        "wss://relay.primal.net",
        "wss://nos.lol",
        "wss://nostr.mom",
        "wss://raspi5.tailfe8ffc.ts.net",
    ]
    /// The relays that carry the live map's positions. src/docs/map.md has the test that picked them.
    public static let defaultPositionRelays = ["wss://relay.primal.net", "wss://nos.lol"]
    /// The page guests join from. A room's link is this, `/#` and the room's code.
    public static let guestPage = "kaikille.github.io/kannu"
    /// Whether a chat offers its guest room. Hidden until the web version for members is built, see
    /// src/docs/guest-rooms.md.
    public static let showsGuestRooms = false

    public init(
        rootPath: String,
        relays: [String] = KannuConfiguration.defaultRelays,
        inboxRelays: [String] = KannuConfiguration.defaultRelays,
        discoveryRelays: [String] = KannuConfiguration.defaultDiscoveryRelays,
        keychainService: String = KannuConfiguration.keychainService,
        allowsLoopbackRelays: Bool = false
    ) {
        self.rootPath = rootPath
        self.relays = relays
        self.inboxRelays = inboxRelays
        self.discoveryRelays = discoveryRelays
        self.keychainService = keychainService
        self.allowsLoopbackRelays = allowsLoopbackRelays
    }

    /// Creates the storage root under Application Support and keeps it out of backups: the
    /// databases are encrypted with keys that never leave the device, so a restored copy is
    /// unreadable.
    ///
    /// With a test relay the app uses that relay alone, and a storage root and keychain service
    /// of their own, so the accounts of the app's normal runs stay as they are.
    public static func standard(
        testRelay: String? = nil, fileManager: FileManager = .default
    ) throws -> KannuConfiguration {
        let support = try fileManager.url(
            for: .applicationSupportDirectory, in: .userDomainMask, appropriateFor: nil, create: true)
        var root = support.appendingPathComponent("Kannu", isDirectory: true)
            .appendingPathComponent(testRelay == nil ? "marmot" : "marmot-test", isDirectory: true)
        try fileManager.createDirectory(
            at: root, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try root.setResourceValues(values)
        guard let testRelay else { return KannuConfiguration(rootPath: canonicalPath(of: root)) }
        return KannuConfiguration(
            rootPath: canonicalPath(of: root), relays: [testRelay], inboxRelays: [testRelay],
            discoveryRelays: [testRelay], keychainService: keychainService(testRelay: testRelay),
            allowsLoopbackRelays: isOnThisDevice(testRelay))
    }

    /// With a test relay, guest rooms use that relay alone as well.
    public static func guestRelays(testRelay: String? = nil) -> [String] {
        testRelay.map { [$0] } ?? defaultGuestRelays
    }

    /// With a test relay, positions use that relay alone as well.
    public static func positionRelays(testRelay: String? = nil) -> [String] {
        testRelay.map { [$0] } ?? defaultPositionRelays
    }

    /// With a test relay, the keychain service is one of its own.
    public static func keychainService(testRelay: String? = nil) -> String {
        testRelay == nil ? keychainService : keychainService + ".test"
    }

    public static func isOnThisDevice(_ relay: String) -> Bool {
        ["127.0.0.1", "localhost"].contains(URL(string: relay)?.host ?? "")
    }

    /// MarmotKit refuses a root with a link anywhere in its path. An iPhone's data lives under
    /// /var, a link to /private/var that `resolvingSymlinksInPath` leaves in place.
    static func canonicalPath(of url: URL) -> String {
        guard let resolved = realpath(url.path, nil) else { return url.path }
        defer { free(resolved) }
        return String(cString: resolved)
    }
}
