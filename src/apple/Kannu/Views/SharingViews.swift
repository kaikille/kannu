import KannuCore
import SwiftUI

extension EnvironmentValues {
    /// The chats of the list, for the title of the one a share runs in.
    @Entry var chats: [Chat] = []
}

extension View {
    /// The bar of the shares that run on this phone, at the foot of a screen. Every screen, sheet
    /// and cover has it.
    func sharingBar() -> some View {
        #if os(iOS)
        modifier(SharingBarAtFoot())
        #else
        self
        #endif
    }

    /// Makes a button's label on the iPhone at least 44 points each way, the padding of a bordered one
    /// counted.
    func fingerSized(isBordered: Bool = false) -> some View {
        #if os(iOS)
        frame(minWidth: isBordered ? 24 : 44, minHeight: isBordered ? 32 : 44).contentShape(.rect)
        #else
        self
        #endif
    }
}

#if os(iOS)
private struct SharingBarAtFoot: ViewModifier {
    @Environment(LocationSharingModel.self) private var sharing: LocationSharingModel?

    func body(content: Content) -> some View {
        VStack(spacing: 0) {
            content
            if let sharing, !sharing.own.isEmpty || sharing.unfinished != nil { SharingBar(sharing: sharing) }
        }
    }
}

/// With which groups this phone shares and until when, each with Stop.
private struct SharingBar: View {
    let sharing: LocationSharingModel
    @ScaledMetric private var rowHeight = 52.0

    /// Rows that show at once. Half of the next one tells that there are more.
    private static let mostRows = 3

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Divider()
            if let unfinished = sharing.unfinished {
                HStack {
                    Text(unfinished.text).font(.footnote)
                    Spacer(minLength: 8)
                    Button { sharing.forgetUnfinished() } label: { Text("OK").fingerSized() }
                }
                .padding(.horizontal)
            }
            if sharing.own.count > Self.mostRows {
                ScrollView { shares }.frame(height: rowHeight * (Double(Self.mostRows) + 0.5))
            } else {
                shares
            }
        }
        .background(.bar, ignoresSafeAreaEdges: [.bottom, .horizontal])
    }

    private var shares: some View {
        VStack(spacing: 0) {
            ForEach(sharing.own, id: \.groupID) { share in
                ShareLine(share: share, sharing: sharing)
                    .padding(.horizontal)
                    .frame(minHeight: rowHeight)
            }
        }
    }
}

/// One share of this phone: with whom, until when, and Stop.
struct ShareLine: View {
    let share: LocationShares.Own
    let sharing: LocationSharingModel
    @Environment(\.chats) private var chats

    var body: some View {
        HStack {
            Label {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Sharing your location with \(title)").lineLimit(2)
                    Text.shareEnd(share.until)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
            } icon: {
                Image(systemName: "location.fill")
            }
            .font(.subheadline)
            .accessibilityElement(children: .combine)
            Spacer(minLength: 8)
            Button(role: .destructive) {
                // It fails only for a group where no share is known.
                Task { try? await sharing.stop(in: share.groupID) }
            } label: {
                Text("Stop").fingerSized(isBordered: true)
            }
            .buttonStyle(.bordered)
            .accessibilityLabel(Text("Stop sharing your location with \(title)"))
        }
    }

    private var title: Text {
        chats.first { $0.id == share.groupID }?.title.text ?? Text("Unnamed group")
    }
}

/// The shares of this phone in the profile.
struct SharesSection: View {
    @Environment(LocationSharingModel.self) private var sharing: LocationSharingModel?

    var body: some View {
        if let sharing, !sharing.own.isEmpty {
            Section("Your location") {
                ForEach(sharing.own, id: \.groupID) { ShareLine(share: $0, sharing: sharing) }
                Button("Stop all", role: .destructive) { Task { await sharing.stopAll() } }
            }
        }
    }
}

/// The switch of a group's share, and what the person has to know of it.
struct ShareSwitch: View {
    let model: LiveMapModel
    let sharing: LocationSharingModel
    let canStart: Bool
    @State private var asksLength = false

    private var own: LocationShares.Own? { sharing.own.first { $0.groupID == model.groupID } }
    private var isStarting: Bool { sharing.starting == model.groupID }
    private var isOn: Bool { isStarting || own != nil || model.isSharing }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Toggle("Share my location", isOn: Binding(get: { isOn }, set: turn))
                .disabled(!isOn && (!canStart || sharing.starting != nil))
                .confirmationDialog("For how long?", isPresented: $asksLength, titleVisibility: .visible) {
                    ForEach(ShareLength.allCases, id: \.self) { length in
                        Button(length.text) { sharing.share(with: model.groupID, for: length) }
                            .disabled(!canStart)
                    }
                }
            if isStarting {
                HStack {
                    ProgressView()
                    Text("Waiting for the group's relay").font(.footnote)
                    Spacer(minLength: 8)
                    Button { Task { await sharing.giveUp() } } label: { Text("Give up").fingerSized(isBordered: true) }
                        .buttonStyle(.bordered)
                }
            } else if let own {
                note(Text.shareEnd(own.until))
                ForEach(sharing.notices(in: model.groupID), id: \.self) { notice in
                    note(Text(notice.text))
                    if notice.isInSettings { settingsButton }
                }
            } else if model.isSharing {
                note(Text("Another device of yours shares your location here."))
            } else if let failed = sharing.failedStart, failed.groupID == model.groupID {
                note(Text(failed.reason.text))
                if failed.reason == .notAllowed { settingsButton }
            }
        }
    }

    private func turn(on: Bool) {
        if on { asksLength = true } else { Task { await model.stop() } }
    }

    private func note(_ text: Text) -> some View {
        text
            .font(.footnote)
            .foregroundStyle(.secondary)
            .fixedSize(horizontal: false, vertical: true)
    }

    private var settingsButton: some View {
        Button { SystemSettings.open() } label: { Text(SystemSettings.title).fingerSized(isBordered: true) }
            .buttonStyle(.bordered)
    }
}

/// Kannu's own page before the system asks for the location. It has one button, which leads to that
/// question, as Apple asks of such a page.
struct SharingExplained: View {
    let request: LocationSharingModel.Request
    let sharing: LocationSharingModel
    @Environment(\.chats) private var chats

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                Text("Share your location")
                    .font(.title.bold())
                    .accessibilityAddTraits(.isHeader)
                point("person.2", "Only the members of \(title) see where you are, from now until sharing ends.")
                point(
                    "moon",
                    "It goes on while Kannu is closed, if you let Kannu use your location always. After the phone restarts, it may wait until you open Kannu."
                )
                point(
                    "stop.circle",
                    "Stop in Kannu ends it at once. Taking the permission away in the phone's settings ends it only when Kannu next runs."
                )
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding()
            .padding(.top)
        }
        .safeAreaInset(edge: .bottom) {
            Button {
                Task { await sharing.goOn() }
            } label: {
                Text("Continue").frame(maxWidth: .infinity)
            }
            .buttonStyle(.borderedProminent)
            .controlSize(.large)
            .padding()
            .background(.bar)
        }
        .sharingBar()
        .interactiveDismissDisabled()
    }

    private func point(_ symbol: String, _ text: LocalizedStringKey) -> some View {
        Label {
            Text(text)
        } icon: {
            Image(systemName: symbol).foregroundStyle(.tint)
        }
    }

    private var title: Text {
        chats.first { $0.id == request.groupID }?.title.text ?? Text("Unnamed group")
    }
}
#endif
