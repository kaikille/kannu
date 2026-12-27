import Foundation
import KannuCore

/// The same as those of the Linux and Windows peer, but `--reach`, `--gate` and `--outage`: a peer in
/// a container reaches the Mac, and the Mac no container, and only Linux runs in the network lab.
struct Arguments {
    enum Break: String {
        case fingerprint
        case silent
    }

    var name = "peer"
    /// Holds the storage of the account, which goes with it.
    var folder = ""
    var relays: [String] = []
    var stunServers: [String] = []
    var turnServer = WebRTCCallEngine.TurnServer(addresses: [], user: "", password: "")
    var turnOnly = false
    var invited: [String] = []
    var peers = 2
    /// Of joining in the first round; the second goes the other way round.
    var order = 0
    var loopbackOnly = false
    var broken: Break?

    /// Nil for arguments that make no peer.
    init?(_ given: some Sequence<String>) {
        var rest = given.makeIterator()
        while let option = rest.next() {
            if option == "--loopback" {
                loopbackOnly = true
                continue
            }
            if option == "--turn-only" {
                turnOnly = true
                continue
            }
            guard let value = rest.next() else { return nil }
            switch option {
            case "--name": name = value
            case "--folder": folder = value
            case "--relay": relays.append(value)
            case "--stun": stunServers.append(value)
            case "--turn": turnServer.addresses.append(value)
            case "--turn-user": turnServer.user = value
            case "--turn-password": turnServer.password = value
            case "--invite": invited.append(value)
            case "--peers":
                guard let number = Int(value) else { return nil }
                peers = number
            case "--order":
                guard let number = Int(value) else { return nil }
                order = number
            case "--break":
                guard let found = Break(rawValue: value) else { return nil }
                broken = found
            default: return nil
            }
        }
        guard !folder.isEmpty, !relays.isEmpty, peers >= 2, (0..<peers).contains(order),
            invited.count == (order == 0 ? peers - 1 : 0)
        else { return nil }
    }
}

guard let arguments = Arguments(CommandLine.arguments.dropFirst()) else {
    FileHandle.standardError.write(
        Data(
            """
            kannu-peer: it needs --folder, --relay, --peers of 2 or more, an --order below that, and for \
            order 0 an --invite with the npub of each other peer

            """.utf8))
    exit(2)
}
exit(await Peer(arguments).run() ? 0 : 1)
