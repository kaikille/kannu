import Synchronization

/// The devices a call uses, by the system's names for them. Nil stands for the system's default.
public struct CallDevices: Sendable, Equatable {
    public var microphone: String?
    public var speaker: String?

    public init(microphone: String? = nil, speaker: String? = nil) {
        self.microphone = microphone
        self.speaker = speaker
    }
}

/// What the engine that runs follows as the person changes it.
struct CallHearing: Equatable {
    var devices = CallDevices()
    /// Goes up to have the engine try the same devices again.
    var tries = 0
    /// Whether the microphone is closed and nothing goes out, by a mute or by deafening.
    var isMuted = false
    /// Whether nobody is played, whatever a link's own switch says.
    var isSilenced = false
    /// Whether steady noise is taken out of what the microphone records.
    var suppressesNoise = true
}

/// What the person chose for the sound of their calls, as the call engines read it, and what the
/// engines say back. The voice room's engine and the guest room's share one: a device is in one
/// room at a time. `CallChoicesModel` sets it.
public final class CallSound: Sendable {
    public let gate = TalkGate()
    /// The sounds of the app's own, which the engine that runs adds to what it plays.
    let chimes = ChimePlayer()

    private struct State {
        var hearing = CallHearing()
        var follower: AsyncStream<CallHearing>.Continuation?
        var refused: AsyncStream<CallDevices>.Continuation?
    }

    private let state = Mutex(State())

    public init() {}

    func use(_ hearing: CallHearing) {
        gate.setMuted(hearing.isMuted)
        state.withLock {
            guard $0.hearing != hearing else { return }
            $0.hearing = hearing
            $0.follower?.yield(hearing)
        }
    }

    /// What to use now, and the newest after each change, for the engine that runs. An engine that
    /// starts takes the place of one that ended.
    func hearing() -> (now: CallHearing, changes: AsyncStream<CallHearing>) {
        let (stream, continuation) = AsyncStream.makeStream(of: CallHearing.self, bufferingPolicy: .bufferingNewest(1))
        let now = state.withLock {
            $0.follower?.finish()
            $0.follower = continuation
            return $0.hearing
        }
        return (now, stream)
    }

    /// The engine's word on the devices it was last told: those among them that did not open, so
    /// that the call runs the system's default instead.
    func refused(_ devices: CallDevices) {
        state.withLock { _ = $0.refused?.yield(devices) }
    }

    /// For one reader.
    func refusals() -> AsyncStream<CallDevices> {
        let (stream, continuation) = AsyncStream.makeStream(of: CallDevices.self, bufferingPolicy: .bufferingNewest(1))
        state.withLock {
            $0.refused?.finish()
            $0.refused = continuation
        }
        return stream
    }
}
