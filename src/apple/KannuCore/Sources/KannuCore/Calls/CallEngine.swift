import Foundation

public enum CallLinkState: Sendable, Equatable {
    case connecting
    case connected
    case failed
}

/// Which way a link's sound and pictures go.
public enum LinkRoute: String, Sendable {
    /// From one device to the other.
    case direct
    /// Through a TURN server, this device's or the other's.
    case turn
    /// The same, with this device's way to its server over TCP.
    case turnOverTCP = "turn over tcp"
}

/// How a call is, over all the other devices in its room.
public enum RoomConnection: Sendable, Equatable {
    /// There is no other device.
    case alone
    /// A link is being opened for the first time.
    case connecting
    /// Every link is connected.
    case connected
    /// A link that was connected is lost and may come back by itself.
    case connectingAgain
    /// A link has failed for good.
    case incomplete

    /// By the first of the spec's rows that is true of any of the other devices.
    init(links: [CallLinkState], isConnectingAgain: Bool = false) {
        if isConnectingAgain {
            self = .connectingAgain
        } else if links.contains(.connecting) {
            self = .connecting
        } else if links.contains(.failed) {
            self = .incomplete
        } else {
            self = links.isEmpty ? .alone : .connected
        }
    }
}

public struct CallLinkUpdate: Sendable, Equatable {
    public let link: String
    public let state: CallLinkState

    public init(link: String, state: CallLinkState) {
        self.link = link
        self.state = state
    }
}

/// What arrived on a link so far.
public struct LinkSound: Sendable, Equatable {
    /// The sound packets.
    public var packets: Int
    /// What shows that the other device is there: checks of the connection, reports and a screen's
    /// packets too. It goes on while that device is muted and stops with the network.
    public var signs: Int
    /// How loud the newest sound was, as its sender wrote it into the packet, whatever volume it is
    /// played at: decibels below the loudest there is, 127 for silence. Nil before the first.
    public var loudness: Int?

    public init(packets: Int, signs: Int, loudness: Int?) {
        self.packets = packets
        self.signs = signs
        self.loudness = loudness
    }
}

public enum CallScreenUpdate: Sendable, Equatable {
    /// Pictures of the other device's screen began to arrive on a link, or stopped.
    case screen(link: String, isOn: Bool)
    /// This device's own share ended without `stopScreenShare`: the person stopped it in the
    /// system, or what was shared went away.
    case shareEnded
}

/// The media side of a voice room: one direct link per other device. `VoiceRoomModel` decides
/// which links exist and carries the session descriptions; the engine knows nothing of groups
/// or members. Whether the person is muted or deafened it reads from their `CallSound`.
/// `WebRTCCallEngine` is the real one, tests use a fake.
public protocol CallEngine: Sendable {
    /// Asks for the microphone and starts capturing. Throws `KannuError.microphoneDenied`.
    func start() async throws
    /// Closes every link, ends this device's share and releases the microphone.
    func stop() async
    /// Stops playing what a link receives, or plays it again. The link stays as it is.
    func setPlaying(_ plays: Bool, link: String) async
    /// How loud a link is played, in percent, 100 at first.
    func setVolume(_ percent: Int, link: String) async
    /// What tells who speaks and who is muted, read several times a second. Nil for no such link.
    func sound(link: String) async -> LinkSound?
    /// Which way a link goes. Nil for one that is not connected.
    func route(link: String) async -> LinkRoute?

    /// Opens a link and returns its offer, complete with this device's network candidates.
    func offer(link: String) async throws -> String
    /// Opens a link from the other device's offer and returns the answer, complete as above.
    func answer(link: String, offer: String) async throws -> String
    func accept(answer: String, link: String) async throws
    func close(link: String) async

    /// Every change of a link's state, for one reader.
    func updates() async -> AsyncStream<CallLinkUpdate>

    /// Whether this device can show its screen to the others.
    var canShareScreen: Bool { get }
    /// Lets the person pick what to share, then sends it on every link, those opened later
    /// too. False when they picked nothing.
    func startScreenShare() async throws -> Bool
    func stopScreenShare() async
    /// Whose screen is on and the end of this device's own share, for one reader.
    func screenUpdates() async -> AsyncStream<CallScreenUpdate>
    /// The pictures of the screen a link carries, the newest only for a reader that falls
    /// behind. Ends when the link closes.
    func screenFrames(link: String) async -> AsyncStream<ScreenFrame>
}
