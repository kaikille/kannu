import KannuCore
import SwiftUI

extension MapPerson {
    var displayName: String { isOwn ? String(localized: "You") : name }

    /// How old their position is and until when they share.
    var line: String {
        guard isSharing else { return String(localized: "Does not share") }
        guard position != nil else {
            return isSilent ? String(localized: "No position for a day") : String(localized: "No position yet")
        }
        guard let until else { return ageText }
        return String(localized: "\(ageText), until \(Date.shareEnd(until))")
    }

    private var ageText: String {
        switch age {
        case ..<60: String(localized: "Just now")
        case ..<3600: String(localized: "\(age / 60) min ago")
        default: String(localized: "\(age / 3600) h ago")
        }
    }
}

extension Date {
    /// The time of a share's end or of a position, with the day when it is a day or more away.
    static func shareEnd(_ seconds: Int) -> String {
        let date = Date(timeIntervalSince1970: TimeInterval(seconds))
        let isNear = abs(date.timeIntervalSinceNow) < 24 * 3600
        return date.formatted(date: isNear ? .omitted : .abbreviated, time: .shortened)
    }
}

extension Double {
    /// Metres as a person reads them.
    var asDistance: String {
        let isShort = self < 1000
        let value = isShort ? Measurement(value: self, unit: UnitLength.meters)
            : Measurement(value: self / 1000, unit: UnitLength.kilometers)
        let digits = isShort || self >= 10_000 ? 0 : 1
        return value.formatted(
            .measurement(
                width: .abbreviated, usage: .asProvided, numberFormatStyle: .number.precision(.fractionLength(0...digits))))
    }
}

#if os(iOS)
extension Text {
    static func shareEnd(_ until: Int?) -> Text {
        if let until { Text("Until \(Date.shareEnd(until))") } else { Text("Until you stop") }
    }
}

extension ShareLength {
    var text: LocalizedStringKey {
        switch self {
        case .hour: "1 hour"
        case .day: "Until the end of the day"
        case .untilStopped: "Until I stop"
        }
    }
}

extension ShareNotice {
    var text: LocalizedStringKey {
        switch self {
        case .onlyWhileOpen(.whileUsing):
            "Others see you move only while Kannu is open. To share while it is closed too, let Kannu use your location always, in Settings."
        case .onlyWhileOpen(.refreshDenied):
            "Others see you move only while Kannu is open. To share while it is closed too, turn on Background App Refresh in Settings, for Kannu and for the whole phone. Low Power Mode turns it off too."
        case .onlyWhileOpen(.refreshRestricted): "Others see you move only while Kannu is open."
        case .rough:
            "Others see only roughly where you are. For the exact place, turn on Precise Location for Kannu in Settings."
        case .noRelayAnswers:
            "No relay of this group answers. The others get no new position until one does."
        case .oldPosition(let since?, isDateRefused: false):
            "The others see your position of \(Date.shareEnd(since)). No relay has taken a newer one."
        case .oldPosition(let since?, isDateRefused: true):
            "The others see your position of \(Date.shareEnd(since)). A relay refused a newer one for its time. Check the phone's date and time."
        case .oldPosition(nil, isDateRefused: false): "The others have no position of yours. No relay has taken one."
        case .oldPosition(nil, isDateRefused: true):
            "The others have no position of yours. A relay refused it for its time. Check the phone's date and time."
        }
    }

    /// Whether a setting of Kannu's own page changes it.
    var isInSettings: Bool {
        switch self {
        case .onlyWhileOpen(let reason): reason != .refreshRestricted
        case .rough: true
        case .noRelayAnswers, .oldPosition: false
        }
    }
}

extension LocationSharingModel.FailedStart.Reason {
    var text: LocalizedStringKey {
        switch self {
        case .notAllowed: "Kannu may not use your location. Allow it in Settings, then share again."
        case .noRelayAnswered: "Could not start sharing. No relay of this group answers. Try again."
        case .notSent: "Could not start sharing. Try again."
        }
    }
}

extension LocationSharingModel.Unfinished {
    var text: LocalizedStringKey {
        switch self {
        case .waiting:
            "Sharing has stopped. Your last position can stay readable to the group for up to a day."
        case .notKept:
            "Sharing has stopped. Kannu could not write that down, so sharing may start again if Kannu is closed before the phone has free space."
        }
    }
}
#else
extension LocationSharingModel.Unfinished {
    /// A computer stops only what a phone runs.
    var text: LocalizedStringKey {
        switch self {
        case .waiting:
            "Your phone may not have heard of the stop yet, and may go on sharing until it does. Kannu goes on trying. Your last position can stay readable to the group for up to a day."
        case .notKept:
            "Your phone may not have heard of the stop yet, and this computer could not save it. Leave Kannu open, or stop sharing on your phone."
        }
    }
}
#endif
