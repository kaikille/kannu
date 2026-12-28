#if os(iOS)
import KannuCore
import SwiftUI

/// The people of a group on a map that fills the screen, with the list of them at its foot, or at
/// its side where the screen is low.
struct LiveMapView: View {
    let sharing: LocationSharingModel
    let canShare: Bool
    @State private var model: LiveMapModel
    @State private var isTall = false
    /// How far a finger has pulled the list up.
    @GestureState(resetTransaction: Transaction(animation: .default)) private var pulled = 0.0
    @Environment(\.dismiss) private var dismiss
    @Environment(\.verticalSizeClass) private var verticalSizeClass

    init(
        account: Account, groupID: String, service: any ChatService, sharing: LocationSharingModel, canShare: Bool
    ) {
        self.sharing = sharing
        self.canShare = canShare
        _model = State(
            initialValue: LiveMapModel(account: account, groupID: groupID, service: service, sharing: sharing))
    }

    var body: some View {
        @Bindable var model = model
        NavigationStack {
            GeometryReader { screen in
                let isLow = verticalSizeClass == .compact
                let size = screen.size
                let height = size.height * (isTall ? 0.7 : 0.4)
                let list = isLow
                    ? CGSize(width: min(size.width * 0.45, 380), height: size.height)
                    : CGSize(width: size.width, height: min(max(height + pulled, 120), size.height * 0.8))
                ZStack(alignment: isLow ? .trailing : .bottom) {
                    PeopleMap(
                        model: model, sharing: sharing,
                        // The map waits for the finger to let go.
                        covered: isLow
                            ? EdgeInsets(top: 0, leading: 0, bottom: 0, trailing: list.width)
                            : EdgeInsets(top: 0, leading: 0, bottom: height, trailing: 0),
                        controls: isLow
                            ? EdgeInsets(top: 0, leading: 0, bottom: 0, trailing: list.width)
                            : EdgeInsets(top: 0, leading: 0, bottom: list.height, trailing: 0))
                    VStack(spacing: 0) {
                        if !isLow { handle }
                        MembersList(model: model, sharing: sharing, canShare: canShare)
                    }
                    .frame(width: list.width, height: list.height)
                    .background(
                        .background, in: .rect(topLeadingRadius: isLow ? 0 : 16, topTrailingRadius: isLow ? 0 : 16)
                    )
                    .clipped()
                    .shadow(color: .black.opacity(0.15), radius: 6)
                }
            }
            .navigationTitle("Map")
            .navigationBarTitleDisplayMode(.inline)
            .toolbarBackground(.visible, for: .navigationBar)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Close the map", systemImage: "xmark") { dismiss() }
                }
            }
        }
        .sharingBar()
        .task { await model.observe() }
        .onDisappear { sharing.forgetFailedStart() }
        .sheet(item: Binding(get: { sharing.explaining }, set: { _ in })) {
            SharingExplained(request: $0, sharing: sharing)
        }
        .errorAlert($model.error)
    }

    private var handle: some View {
        Capsule()
            .fill(.tertiary)
            .frame(width: 36, height: 5)
            .frame(maxWidth: .infinity, minHeight: 44)
            .contentShape(.rect)
            .onTapGesture { withAnimation { isTall.toggle() } }
            .gesture(
                DragGesture(minimumDistance: 5, coordinateSpace: .global)
                    .updating($pulled) { drag, pulled, _ in pulled = -drag.translation.height }
                    .onEnded { drag in withAnimation { isTall = drag.predictedEndTranslation.height < 0 } }
            )
            .accessibilityElement()
            .accessibilityAddTraits(.isButton)
            .accessibilityLabel(isTall ? Text("Show more of the map") : Text("Show more of the list"))
            .accessibilityAction { isTall.toggle() }
    }
}

private struct MembersList: View {
    let model: LiveMapModel
    let sharing: LocationSharingModel
    let canShare: Bool

    var body: some View {
        ScrollViewReader { list in
            List {
                ShareSwitch(model: model, sharing: sharing, canStart: canShare)
                ForEach(model.people) { PersonRow(person: $0, model: model).id($0.id) }
            }
            .listStyle(.plain)
            .onChange(of: model.picked) { _, picked in
                if let picked { withAnimation { list.scrollTo(picked) } }
            }
        }
    }
}
#endif
