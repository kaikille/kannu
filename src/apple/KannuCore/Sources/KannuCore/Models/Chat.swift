import Foundation

public enum ChatTitle: Sendable, Equatable {
    case named(String)
    case unnamedGroup(memberCount: Int?)
    case unavailable
}

public struct Chat: Sendable, Identifiable, Equatable {
    public struct Preview: Sendable, Equatable {
        public var senderName: String?
        public var isOwn: Bool
        public var content: ChatMessage.Content
        public var sentAt: Date

        public init(senderName: String?, isOwn: Bool, content: ChatMessage.Content, sentAt: Date) {
            self.senderName = senderName
            self.isOwn = isOwn
            self.content = content
            self.sentAt = sentAt
        }
    }

    /// The MLS group id in hex.
    public let id: String
    public var title: ChatTitle
    /// True until the invited account accepts or declines.
    public var isInvitation: Bool
    public var preview: Preview?
    /// What was written in the chat and not sent.
    public var draft: String?
    public var unreadCount: Int
    public var lastActivity: Date

    public init(
        id: String, title: ChatTitle, isInvitation: Bool, preview: Preview?, draft: String? = nil,
        unreadCount: Int, lastActivity: Date
    ) {
        self.id = id
        self.title = title
        self.isInvitation = isInvitation
        self.preview = preview
        self.draft = draft
        self.unreadCount = unreadCount
        self.lastActivity = lastActivity
    }
}

public struct ChatMessage: Sendable, Identifiable, Equatable {
    public enum Content: Sendable, Equatable {
        case text(String)
        case system(SystemEvent)
        case deleted
    }

    public struct SystemEvent: Sendable, Equatable {
        public enum Kind: Sendable, Equatable {
            case memberAdded
            case memberRemoved
            case memberLeft
            case groupRenamed
            case other
        }

        public var kind: Kind
        public var actorName: String?
        public var subjectName: String?
        public var groupName: String?

        public init(kind: Kind, actorName: String?, subjectName: String?, groupName: String?) {
            self.kind = kind
            self.actorName = actorName
            self.subjectName = subjectName
            self.groupName = groupName
        }
    }

    public enum Delivery: Sendable, Equatable {
        /// Accepted on this device, not yet stored by a relay.
        case pending
        /// A relay stored it. Says nothing about who has read it.
        case sent
        /// No relay is known to have taken it.
        case failed
        /// The group went on without it, whether or not a relay took it, so the others cannot read
        /// it. MarmotKit does not let it be removed.
        case lost
    }

    public let id: String
    public var senderID: String
    public var senderName: String
    public var isOwn: Bool
    public var content: Content
    public var sentAt: Date
    /// Nil for messages other people sent.
    public var delivery: Delivery?

    var isSystem: Bool { if case .system = content { true } else { false } }

    public init(
        id: String, senderID: String, senderName: String, isOwn: Bool, content: Content, sentAt: Date,
        delivery: Delivery?
    ) {
        self.id = id
        self.senderID = senderID
        self.senderName = senderName
        self.isOwn = isOwn
        self.content = content
        self.sentAt = sentAt
        self.delivery = delivery
    }
}

/// One open chat as MarmotKit prepared it: every update replaces the whole value.
public struct Conversation: Sendable, Equatable {
    public var title: ChatTitle
    public var memberCount: Int?
    public var messages: [ChatMessage]
    /// The rows MarmotKit counts as unread from the newest text of another member on, oldest first.
    /// Some may be ones no view draws.
    public var counted: [ChatMessage.ID]
    /// Whether there are rows from before `messages`, which may all be ones no view draws.
    public var hasOlder: Bool
    /// Why some of the older messages may be missing.
    public var failure: KannuError?
    public var isInvitation: Bool
    /// False until MarmotKit has caught up with the group, and after leaving it.
    public var canSend: Bool
    public var canInvite: Bool

    public init(
        title: ChatTitle, memberCount: Int?, messages: [ChatMessage], counted: [ChatMessage.ID] = [],
        hasOlder: Bool = false, failure: KannuError? = nil, isInvitation: Bool, canSend: Bool, canInvite: Bool
    ) {
        self.title = title
        self.memberCount = memberCount
        self.messages = messages
        self.counted = counted
        self.hasOlder = hasOlder
        self.failure = failure
        self.isInvitation = isInvitation
        self.canSend = canSend
        self.canInvite = canInvite
    }

    /// The conversation from this message on, or all of it when the message is not there.
    public func starting(at first: ChatMessage.ID?) -> Conversation {
        guard let start = messages.firstIndex(where: { $0.id == first }) else { return self }
        var shown = self
        shown.messages.removeFirst(start)
        return shown
    }

    /// The messages that are the first of their day for a reader with this calendar. The group's
    /// own events begin none: their time is when this device saw them, not their place in the chat.
    /// A message that failed on an earlier day stands below those of a later one, and begins none either.
    public func dayStarts(in calendar: Calendar) -> Set<ChatMessage.ID> {
        var starts: Set<ChatMessage.ID> = []
        var latest = Date.distantPast
        for message in messages where !message.isSystem {
            let day = calendar.startOfDay(for: message.sentAt)
            guard day > latest else { continue }
            latest = day
            starts.insert(message.id)
        }
        return starts
    }
}

/// Where the view of an open chat stands. At the end of the chat it follows new messages, and
/// further up they move nothing.
public struct ChatPlace: Sendable, Equatable {
    public private(set) var isAtEnd = true
    /// Whether the end itself is on the screen, which it is not while the view has still to follow
    /// a chat that grew.
    public private(set) var showsEnd = false

    public init() {}

    /// Call when the view or the chat changed. `bottom` is how far down the view reaches, and
    /// `end` how far it can.
    public mutating func viewMoved(from old: Double, to bottom: Double, end: Double) {
        showsEnd = bottom >= end - 1
        // A chat that grows under a view that stays has not been scrolled away from its end.
        guard bottom != old else { return }
        isAtEnd = bottom >= end - 8
    }
}
