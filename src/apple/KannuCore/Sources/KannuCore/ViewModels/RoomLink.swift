import Foundation

/// What the voice room and a guest room keep of a link to another device alike, and the rules on it
/// that are the same in both.
protocol RoomLink {
    /// What the two devices call the link in their events. The offering device picked it.
    var id: String { get }
    /// What the engine calls it. Never taken from an event, so no member can aim at another member's
    /// link.
    var engineID: String { get }
    var phase: RoomLinkPhase { get }
    var state: CallLinkState { get }
    /// Whether it was connected at some time.
    var hasConnected: Bool { get }
}

enum RoomLinkPhase { case offering, answering, established }

extension RoomLink {
    /// Whether the link carries sound or is being opened. One that lost its packets does not count.
    var isAlive: Bool { state == .connected || (state == .connecting && !hasConnected) }

    /// Whether the link stays when the other device's offer under `offer` arrives: it is that offer
    /// once more, or both devices offered, and the offer of the lower one stands while it can still be
    /// answered.
    func stands(against offer: String, isOwnLower: Bool) -> Bool {
        id == offer || (phase == .offering && state != .failed && isOwnLower)
    }

    /// Whether an answer under `answer` is the one the link waits for.
    func awaits(answer: String) -> Bool { id == answer && phase == .offering }
}

extension Dictionary where Value: RoomLink {
    /// The device and its link that the engine calls by this name.
    func link(ofEngine engineID: String) -> (key: Key, value: Value)? {
        first { $0.value.engineID == engineID }
    }
}
