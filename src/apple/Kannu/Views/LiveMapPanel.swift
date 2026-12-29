#if os(macOS)
import KannuCore
import SwiftUI

/// The people of a group on a map, with the list of them under it. This Mac shares no location.
struct LiveMapPanel: View {
    let sharing: LocationSharingModel
    /// Whether the panel stands in the chat's place, and closing it leads back there.
    let hasBack: Bool
    let close: () -> Void
    @State private var model: LiveMapModel
    @State private var listHeight = 0.0

    init(
        account: Account, groupID: String, service: any ChatService, sharing: LocationSharingModel, hasBack: Bool,
        close: @escaping () -> Void
    ) {
        self.sharing = sharing
        self.hasBack = hasBack
        self.close = close
        _model = State(
            initialValue: LiveMapModel(account: account, groupID: groupID, service: service, sharing: sharing))
    }

    var body: some View {
        @Bindable var model = model
        GeometryReader { panel in
            VStack(spacing: 0) {
                header
                Divider()
                PeopleMap(model: model, sharing: sharing)
                Divider()
                if model.isSharing {
                    line("Your phone shares your location with this chat.", button: "Stop") {
                        Task { await model.stop() }
                    }
                }
                if let unfinished = sharing.unfinished {
                    line(unfinished.text, button: "OK") { sharing.forgetUnfinished() }
                }
                list.frame(height: min(listHeight, panel.size.height * 0.4))
            }
        }
        .task { await model.observe() }
        .errorAlert($model.error)
    }

    private var header: some View {
        HStack {
            if hasBack {
                Button("Back", systemImage: "chevron.left", action: close).keyboardShortcut(.cancelAction)
            }
            Text("Map").font(.headline).accessibilityAddTraits(.isHeader)
            Spacer()
            if !hasBack {
                Button("Close the map", systemImage: "xmark", action: close)
                    .labelStyle(.iconOnly)
                    .buttonStyle(.borderless)
                    .help("Close the map")
            }
        }
        .padding(8)
    }

    private func line(
        _ text: LocalizedStringKey, button: LocalizedStringKey, action: @escaping () -> Void
    ) -> some View {
        HStack {
            Text(text).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 8)
            Button(button, action: action)
        }
        .padding(8)
    }

    private var list: some View {
        ScrollViewReader { list in
            ScrollView {
                VStack(spacing: 0) {
                    ForEach(model.people) { PersonRow(person: $0, model: model).id($0.id) }
                }
                .padding(.horizontal)
                .padding(.vertical, 4)
                .onGeometryChange(for: Double.self) { $0.size.height } action: { listHeight = $0 }
            }
            .onChange(of: model.picked) { _, picked in
                if let picked { withAnimation { list.scrollTo(picked) } }
            }
        }
    }
}
#endif
