import Foundation

/// Something that happened in a group, as `ChatService.groupEvents()` delivers it. Chat text,
/// the voice room's events and a location share's all arrive as `message`.
public struct GroupEvent: Sendable, Equatable {
    public enum Payload: Sendable, Equatable {
        case message(GroupMessage)
        case joined
        /// Who is in the group, or its keys, may have changed, or a stored event was left out.
        case stateChanged
        /// This device's copy of the group is over, since the account was removed or left, or the
        /// group was disbanded. The group's member list may not be readable any more, or still
        /// name everybody.
        case ended
    }

    public let accountID: String
    public let groupID: String
    public let payload: Payload

    public init(accountID: String, groupID: String, payload: Payload) {
        self.accountID = accountID
        self.groupID = groupID
        self.payload = payload
    }
}

/// A decrypted event from a group member. `kind` 9 is chat text; any other kind is one the app
/// defined and sent with `ChatService.sendGroupEvent`.
public struct GroupMessage: Sendable, Identifiable, Equatable {
    public static let chatKind: UInt64 = 9

    public let id: String
    public let senderID: String
    public let kind: UInt64
    public let content: String
    public let tags: [[String]]
    public let sentAt: Date

    public init(id: String, senderID: String, kind: UInt64, content: String, tags: [[String]], sentAt: Date) {
        self.id = id
        self.senderID = senderID
        self.kind = kind
        self.content = content
        self.tags = tags
        self.sentAt = sentAt
    }
}

/// A group's event as MarmotKit keeps it.
public struct StoredGroupEvent: Sendable, Equatable {
    public let message: GroupMessage
    /// False for one of this device's own that MarmotKit has not handed to the group yet.
    public let isPublished: Bool

    public init(message: GroupMessage, isPublished: Bool = true) {
        self.message = message
        self.isPublished = isPublished
    }
}

/// Who is in a group, and with how many devices.
public struct GroupRoster: Sendable, Equatable {
    /// The account can be there without this device, on another one. False too until the person
    /// accepts the invitation, a new one after a removal as well.
    public var isThisDeviceIn: Bool
    /// Rises with every device that comes or goes, and at other changes of the group's keys.
    public var epoch: UInt64
    /// The accounts with the number of devices of each.
    public var devices: [String: Int]
    /// An admin ended the group for everyone, which other Marmot apps can. This device is not in it
    /// then, and nothing can be sent to it.
    public var isDisbanded: Bool

    public init(
        isThisDeviceIn: Bool = false, epoch: UInt64 = 0, devices: [String: Int] = [:], isDisbanded: Bool = false
    ) {
        self.isThisDeviceIn = isThisDeviceIn
        self.epoch = epoch
        self.devices = devices
        self.isDisbanded = isDisbanded
    }
}
