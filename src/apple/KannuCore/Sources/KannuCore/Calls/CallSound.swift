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

/// What the person chose for the sound of their calls, as the call engines read it, and what the
/// engines say back. The voice room's engine and the guest room's share one: a device is in one
/// room at a time. `CallChoicesModel` sets it.
public final class CallSound: Sendable {
    public let gate = TalkGate()

    private struct State {
        var devices = CallDevices()
        var follower: AsyncStream<CallDevices>.Continuation?
        var refused: AsyncStream<CallDevices>.Continuation?
    }

    private let state = Mutex(State())

    public init() {}

    public func use(_ devices: CallDevices) {
        state.withLock {
            guard $0.devices != devices else { return }
            $0.devices = devices
            $0.follower?.yield(devices)
        }
    }

    /// The devices to use now, and each change after, for the engine that runs. An engine that
    /// starts takes the place of one that ended.
    func devices() -> (now: CallDevices, changes: AsyncStream<CallDevices>) {
        let (stream, continuation) = AsyncStream.makeStream(of: CallDevices.self, bufferingPolicy: .bufferingNewest(1))
        let now = state.withLock {
            $0.follower?.finish()
            $0.follower = continuation
            return $0.devices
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
