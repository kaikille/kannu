import KannuCore
import SwiftUI

extension KannuError {
    var text: LocalizedStringKey {
        switch self {
        case .storageBusy: "Another copy of Kannu is using the same storage. Close it and try again."
        case .invalidMemberReference: "That is not a public key. Paste an npub."
        case .invalidSecretKey: "That is not a secret key. It starts with nsec1."
        case .accountAlreadyOnDevice: "This key is already on this device."
        case .notReady: "Kannu is still catching up. Try again in a moment."
        case .microphoneDenied:
            #if os(macOS)
            "Kannu may not use the microphone. Allow it in System Settings under Privacy & Security, Microphone, then join again."
            #else
            "Kannu may not use the microphone. Allow it in Settings, then join again."
            #endif
        case .screenRecordingDenied:
            "Kannu may not record the screen. Allow it in the system's privacy settings, then share again."
        case .guestRelaysUnreachable:
            "No relay took the guest room's events. Check the connection and try again."
        case .groupRelaysUnreachable: "No relay of this group answers. Try again."
        case .other(let details): "Something went wrong: \(details)"
        }
    }
}

extension ChatTitle {
    var text: Text {
        switch self {
        case .named(let name): Text(verbatim: name)
        case .unnamedGroup(let memberCount?): Text("Group of \(memberCount)")
        case .unnamedGroup(nil): Text("Unnamed group")
        case .unavailable: Text("Chat unavailable")
        }
    }
}

extension ChatMessage.Content {
    var text: Text {
        switch self {
        case .text(let text): Text(verbatim: text)
        case .deleted: Text("This message was deleted.")
        case .system(let event): event.text
        }
    }
}

extension ChatMessage.SystemEvent {
    var text: Text {
        switch (kind, actorName, subjectName) {
        case (.memberAdded, let actor?, let subject?): Text("\(actor) added \(subject).")
        case (.memberAdded, _, let subject?): Text("\(subject) joined.")
        case (.memberRemoved, let actor?, let subject?): Text("\(actor) removed \(subject).")
        case (.memberRemoved, _, let subject?): Text("\(subject) was removed.")
        case (.memberLeft, let actor?, _), (.memberLeft, _, let actor?): Text("\(actor) left.")
        case (.groupRenamed, _, _):
            if let groupName { Text("The group is now called \(groupName).") } else { Text("The group was renamed.") }
        default: Text("The group changed.")
        }
    }
}

extension MemberOutcome.Status {
    var text: LocalizedStringKey {
        switch self {
        case .added: "Added."
        case .notReachable: "Has not set up Kannu or another Marmot app yet."
        case .needsAppUpdate: "Needs to update their app first."
        case .noInboxRelay: "Has no relay that takes invitations."
        case .lookupIncomplete: "Could not be looked up right now. Try again."
        }
    }
}

extension MemberEntry.Problem {
    var text: LocalizedStringKey {
        switch self {
        case .notAKey: "That is not a public key. Paste an npub."
        case .isYourself: "That is your own key."
        case .alreadyListed: "That key is already on the list."
        }
    }
}

extension VoiceRoomModel.Participant {
    var displayName: String {
        if isOwnAccount { return String(localized: "You, on another device") }
        return name ?? String(localized: "A member")
    }
}

extension GuestRoomsModel.Notice {
    var text: LocalizedStringKey {
        switch self {
        case .ended: "The guest room was ended."
        case .removed: "A host removed you from the guest room."
        case .noLongerMember: "You are no longer in the group, so you left its guest room."
        }
    }
}

extension GuestRoomModel.Participant {
    var displayName: String {
        if let name, !name.isEmpty { return name }
        return isHost ? String(localized: "A member") : String(localized: "A guest")
    }
}

extension TalkKey {
    var displayName: String { code == Self.space ? name + String(localized: "Space") : name }
}

extension CallLinkState {
    var text: LocalizedStringKey {
        switch self {
        case .connecting: "Connecting"
        case .connected: "Connected"
        case .failed: "Could not connect"
        }
    }

    var symbol: String {
        switch self {
        case .connecting: "ellipsis"
        case .connected: "checkmark"
        case .failed: "exclamationmark.triangle"
        }
    }
}

extension RoomConnection {
    var text: LocalizedStringKey {
        switch self {
        case .alone: "nobody else is here yet"
        case .connecting: "connecting"
        case .connected: "connected"
        case .connectingAgain: "connecting again"
        case .incomplete: "not connected to everyone"
        }
    }
}

extension Text {
    /// Who is in a voice room, in one sentence.
    static func inTheRoom(_ names: [String]) -> Text {
        Text("In the room: \(names.formatted(.list(type: .and)))")
    }
}

extension CallChoicesModel.Side {
    /// What is wrong with this side of a call, the microphone or the speaker: none is connected, or
    /// the pick is gone or does not open. Nil while all is well.
    func problem(isMicrophone: Bool) -> LocalizedStringKey? {
        if hasNone {
            return isMicrophone
                ? "No microphone is connected, so nobody in a call hears you."
                : "No speaker is connected, so you hear nobody in a call."
        }
        guard let name = chosen?.name else { return nil }
        if isMissing {
            return isMicrophone
                ? "\(name) is not connected. The system's default microphone is used until it is back."
                : "\(name) is not connected. The system's default speaker is used until it is back."
        }
        if isRefused {
            return isMicrophone
                ? "\(name) does not open. The system's default microphone is used instead."
                : "\(name) does not open. The system's default speaker is used instead."
        }
        return nil
    }
}

extension AccountSetupState {
    var text: LocalizedStringKey {
        switch self {
        case .recoveryRequired: "Kannu could not publish your account to the relays. Check the connection and restart Kannu."
        default: "Publishing your account to the relays. Others can invite you once this is done."
        }
    }
}

extension SignInProgress.StepKind {
    var text: LocalizedStringKey {
        switch self {
        case .profile: "Profile"
        case .follows: "Follow list"
        case .relays: "Relays"
        case .inboxRelays: "Inbox relays"
        case .deviceNotice: "Chats on this device"
        case .keyPackage: "Key for invitations"
        }
    }
}

extension SignInProgress.Problem {
    var text: LocalizedStringKey {
        switch self {
        case .missing: "Nothing was found on the relays."
        case .unreachable: "A relay did not answer."
        case .refused: "A relay refused."
        case .invalid: "What was found cannot be used."
        case .other: "The check did not finish."
        }
    }
}

extension SignInProgress.Action {
    var text: LocalizedStringKey {
        switch self {
        case .retry: "Try again"
        case .continueWithout: "Continue without"
        case .useRecommendedRelays: "Use Kannu's relays"
        case .continueAnyway: "Continue"
        }
    }

    func command(for step: SignInProgress.StepKind) -> SignInCommand {
        switch self {
        case .retry: .retry(step)
        case .continueWithout: .continueWithout(step)
        case .useRecommendedRelays: .useRecommendedRelays(step)
        case .continueAnyway: .acknowledgeDeviceNotice
        }
    }
}

extension View {
    func errorAlert(_ error: Binding<KannuError?>) -> some View {
        alert(
            "Kannu", isPresented: Binding(get: { error.wrappedValue != nil }, set: { if !$0 { error.wrappedValue = nil } }),
            presenting: error.wrappedValue
        ) { error in
            if error == .microphoneDenied || error == .screenRecordingDenied { Button(SystemSettings.title) { SystemSettings.open() } }
            Button("OK") {}
        } message: { error in
            Text(error.text)
        }
    }
}

enum SystemSettings {
    static var title: LocalizedStringKey {
        #if os(macOS)
        "Open System Settings"
        #else
        "Open Settings"
        #endif
    }

    /// On the iPhone, at the app's own page. Apple documents no address of the Mac's microphone page.
    @MainActor static func open() {
        #if os(macOS)
        guard let app = NSWorkspace.shared.urlForApplication(withBundleIdentifier: "com.apple.systempreferences")
        else { return }
        NSWorkspace.shared.openApplication(at: app, configuration: NSWorkspace.OpenConfiguration())
        #else
        guard let url = URL(string: UIApplication.openSettingsURLString) else { return }
        UIApplication.shared.open(url)
        #endif
    }
}

enum Clipboard {
    static func copy(_ text: String) {
        #if os(macOS)
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(text, forType: .string)
        #else
        UIPasteboard.general.string = text
        #endif
    }
}
