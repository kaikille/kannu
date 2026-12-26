import Foundation

/// A microphone or a speaker of the system.
public struct AudioDevice: Sendable, Hashable, Codable, Identifiable {
    /// The system's own stable name for it.
    public let id: String
    /// What the system calls it for people.
    public var name: String

    public init(id: String, name: String) {
        self.id = id
        self.name = name
    }
}

public struct AudioDeviceList: Sendable, Equatable {
    public var microphones: [AudioDevice]
    public var speakers: [AudioDevice]

    public init(microphones: [AudioDevice] = [], speakers: [AudioDevice] = []) {
        self.microphones = microphones
        self.speakers = speakers
    }
}

/// Lists the system's devices without opening any. `SystemAudioDevices` is the real one, tests
/// use a fake.
public protocol AudioDeviceSource: Sendable {
    /// The devices there are now, and again at every change.
    func lists() -> AsyncStream<AudioDeviceList>
}

#if os(macOS)
import CoreAudio

/// The Mac's devices, as CoreAudio lists them. An iPhone picks its own through its audio session.
public struct SystemAudioDevices: AudioDeviceSource {
    public init() {}

    public func lists() -> AsyncStream<AudioDeviceList> {
        AsyncStream(bufferingPolicy: .bufferingNewest(1)) { continuation in
            let queue = DispatchQueue(label: "app.kannu.audio-devices")
            nonisolated(unsafe) let tell: AudioObjectPropertyListenerBlock = { _, _ in continuation.yield(Self.list()) }
            var address = Self.address(kAudioHardwarePropertyDevices)
            AudioObjectAddPropertyListenerBlock(AudioObjectID(kAudioObjectSystemObject), &address, queue, tell)
            continuation.onTermination = { _ in
                var address = Self.address(kAudioHardwarePropertyDevices)
                AudioObjectRemovePropertyListenerBlock(
                    AudioObjectID(kAudioObjectSystemObject), &address, queue, tell)
            }
            queue.async { continuation.yield(Self.list()) }
        }
    }

    static func list() -> AudioDeviceList {
        var list = AudioDeviceList()
        for device in devices() {
            guard let id = text(kAudioDevicePropertyDeviceUID, of: device),
                let name = text(kAudioObjectPropertyName, of: device), !isMadeForACall(id)
            else { continue }
            if serves(device, kAudioObjectPropertyScopeInput) {
                list.microphones.append(AudioDevice(id: id, name: name))
            }
            if serves(device, kAudioObjectPropertyScopeOutput) {
                list.speakers.append(AudioDevice(id: id, name: name))
            }
        }
        return list
    }

    /// While a microphone is open with echo cancellation, macOS lists a device it joined out of
    /// the microphone and the speaker for that.
    private static func isMadeForACall(_ id: String) -> Bool {
        id.hasPrefix("VPAUAggregateAudioDevice") || id.hasPrefix("CADefaultDeviceAggregate")
    }

    private static func address(
        _ selector: AudioObjectPropertySelector, _ scope: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal
    ) -> AudioObjectPropertyAddress {
        AudioObjectPropertyAddress(mSelector: selector, mScope: scope, mElement: kAudioObjectPropertyElementMain)
    }

    private static func devices() -> [AudioObjectID] {
        let system = AudioObjectID(kAudioObjectSystemObject)
        var address = address(kAudioHardwarePropertyDevices)
        var size: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(system, &address, 0, nil, &size) == noErr else { return [] }
        var devices = [AudioObjectID](repeating: 0, count: Int(size) / MemoryLayout<AudioObjectID>.size)
        guard AudioObjectGetPropertyData(system, &address, 0, nil, &size, &devices) == noErr else { return [] }
        return Array(devices.prefix(Int(size) / MemoryLayout<AudioObjectID>.size))
    }

    private static func text(_ selector: AudioObjectPropertySelector, of device: AudioObjectID) -> String? {
        var address = address(selector)
        var value: Unmanaged<CFString>?
        var size = UInt32(MemoryLayout<Unmanaged<CFString>?>.size)
        guard AudioObjectGetPropertyData(device, &address, 0, nil, &size, &value) == noErr else { return nil }
        return value?.takeRetainedValue() as String?
    }

    /// Whether macOS would take the device for its default, as WebRTC asks too: another program's
    /// own device, such as the one Teams installs, is none a person can pick.
    private static func serves(_ device: AudioObjectID, _ scope: AudioObjectPropertyScope) -> Bool {
        var address = address(kAudioDevicePropertyDeviceCanBeDefaultDevice, scope)
        var can: UInt32 = 0
        var size = UInt32(MemoryLayout<UInt32>.size)
        return AudioObjectGetPropertyData(device, &address, 0, nil, &size, &can) == noErr && can != 0
    }
}
#endif
