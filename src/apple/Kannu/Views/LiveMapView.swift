#if os(iOS)
import KannuCore
import MapKit
import SwiftUI

/// The map's button in a chat's header, which says how many share there, and the map it opens.
struct LiveMapButton: ViewModifier {
    let conversation: ConversationModel
    let service: any ChatService
    @Environment(LocationSharingModel.self) private var sharing: LocationSharingModel?
    @State private var showsMap = false

    private var isMember: Bool { conversation.conversation?.isInvitation == false }

    func body(content: Content) -> some View {
        content
            .toolbar {
                if let sharing {
                    ToolbarItem(placement: .topBarTrailing) { button(sharing.counts[conversation.groupID] ?? 0) }
                }
            }
            .task(id: isMember && sharing != nil) {
                if isMember { await sharing?.follow(conversation.groupID) }
            }
            .fullScreenCover(isPresented: $showsMap) {
                if let sharing {
                    LiveMapView(
                        account: conversation.account, groupID: conversation.groupID, service: service, sharing: sharing,
                        canShare: conversation.canJoinRoom)
                }
            }
    }

    private func button(_ count: Int) -> some View {
        Button {
            showsMap = true
        } label: {
            HStack(spacing: 4) {
                Image(systemName: count > 0 ? "map.fill" : "map")
                if count > 0 { Text(count, format: .number) }
            }
        }
        .disabled(!isMember)
        .accessibilityLabel(count > 0 ? Text("Map, \(count) sharing their location") : Text("Map"))
    }
}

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

/// The ground with the people on it, drawn by Kannu, and the map's own buttons and lines.
private struct PeopleMap: View {
    let model: LiveMapModel
    let sharing: LocationSharingModel
    /// What the list covers once it rests, and what it covers now.
    let covered: EdgeInsets
    let controls: EdgeInsets
    @State private var viewport = MapViewport()
    @AppStorage("mapServerExplained") private var isServerExplained = false

    /// No picture is asked for before there is a place to show.
    private var isPlaced: Bool { model.aim != .everyone(nil) }

    var body: some View {
        ZStack {
            if isPlaced {
                MapCanvas(
                    aim: model.aim, viewport: viewport,
                    covered: UIEdgeInsets(
                        top: covered.top, left: covered.leading, bottom: covered.bottom, right: covered.trailing),
                    wasMoved: { model.wasMoved() }
                )
                .overlay { MarksOnMap(model: model, here: sharing.sender.here, viewport: viewport) }
                .clipped()
            }
            VStack(alignment: .leading, spacing: 8) {
                if !isServerExplained { explanation }
                if isPlaced, viewport.isFailing {
                    Text("The map did not load. Kannu goes on trying.")
                        .font(.footnote)
                        .padding(8)
                        .background(.regularMaterial, in: .rect(cornerRadius: 8))
                }
                Spacer(minLength: 0)
                if !isPlaced {
                    emptiness.frame(maxWidth: .infinity)
                    Spacer(minLength: 0)
                }
                HStack(alignment: .bottom) {
                    if isPlaced { MapScaleBar(viewport: viewport) }
                    Spacer()
                    buttons
                }
                if isPlaced { credit }
            }
            .padding(8)
            .padding(controls)
        }
    }

    @ViewBuilder private var emptiness: some View {
        if !model.isLoaded {
            ProgressView()
        } else {
            Text(
                model.people.contains { $0.isSharing }
                    ? "No position has come yet." : "Nobody shares their location with this chat now."
            )
            .foregroundStyle(.secondary)
            .multilineTextAlignment(.center)
        }
    }

    private var explanation: some View {
        HStack {
            Text("The map comes from OpenFreeMap's server, which sees the area you look at.").font(.footnote)
            Spacer(minLength: 8)
            Button { isServerExplained = true } label: { Text("OK").fingerSized() }
        }
        .padding(.horizontal, 12)
        .background(.regularMaterial, in: .rect(cornerRadius: 8))
    }

    private var buttons: some View {
        VStack(spacing: 8) {
            button("Show everyone", "person.2") { model.showEveryone() }
                .disabled(!model.people.contains { $0.position != nil })
            button("Go to my position", "location") { model.showMyself() }
                .disabled(sharing.sender.here == nil)
        }
    }

    private func button(_ title: LocalizedStringKey, _ symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.title3)
                .frame(width: 48, height: 48)
                .background(.regularMaterial, in: .circle)
                .contentShape(.circle)
        }
        .accessibilityLabel(title)
    }

    /// Asked for by the licences of the map, so it never goes away.
    private var credit: some View {
        Text(
            "[OpenFreeMap](https://openfreemap.org) [© OpenMapTiles](https://www.openmaptiles.org/) Data from [OpenStreetMap](https://www.openstreetmap.org/copyright)"
        )
        .font(.caption2)
        .padding(.horizontal, 6)
        .padding(.vertical, 2)
        .background(.regularMaterial, in: .rect(cornerRadius: 4))
    }
}

private struct MapScaleBar: View {
    let viewport: MapViewport

    var body: some View {
        if let scale = viewport.metresPerPoint().flatMap({ MapScale(metresPerPoint: $0, maxWidth: 100) }) {
            VStack(alignment: .leading, spacing: 2) {
                Text(verbatim: Double(scale.metres).asDistance).font(.caption2)
                Rectangle().frame(width: scale.width, height: 3)
            }
            .padding(4)
            .background(.regularMaterial, in: .rect(cornerRadius: 4))
            .accessibilityHidden(true)
        }
    }
}

/// The people where they are, with the picked one's circle. A screen reader gets them from the list.
private struct MarksOnMap: View {
    let model: LiveMapModel
    let here: Position?
    let viewport: MapViewport

    var body: some View {
        ZStack {
            circle
            if let here, !model.people.contains(where: { $0.isOwn && $0.position != nil }),
                let point = viewport.point(of: here), viewport.shows(point)
            {
                Dot().frame(width: 16, height: 16).position(point).allowsHitTesting(false)
            }
            ForEach(model.people) { person in
                if let point = person.position.flatMap(viewport.point), viewport.shows(point) {
                    PersonMark(name: person.displayName, isPicked: model.picked == person.id) {
                        model.pick(model.picked == person.id ? nil : person.id)
                    }
                    .position(point)
                    .zIndex(model.picked == person.id ? 1 : 0)
                }
            }
        }
        .accessibilityHidden(true)
    }

    /// How exact the picked position is.
    @ViewBuilder private var circle: some View {
        if let position = model.people.first(where: { $0.id == model.picked })?.position,
            let point = viewport.point(of: position), let metres = viewport.metresPerPoint(at: position), metres > 0
        {
            let reach = Double(position.accuracy) / metres
            let edge = Path(
                ellipseIn: CGRect(x: point.x - reach, y: point.y - reach, width: 2 * reach, height: 2 * reach))
            Canvas { context, _ in
                context.fill(edge, with: .color(.accentColor.opacity(0.2)))
                context.stroke(edge, with: .color(.accentColor))
            }
            .allowsHitTesting(false)
        }
    }
}

private struct Dot: View {
    var body: some View {
        Circle().fill(.tint).stroke(.white, lineWidth: 2)
    }
}

/// A person's dot with the name under it. The dot stands on the place.
private struct PersonMark: View {
    let name: String
    let isPicked: Bool
    let pick: () -> Void

    var body: some View {
        Button(action: pick) {
            Dot()
                .frame(width: 20, height: 20)
                .frame(width: 44, height: 44)
                .contentShape(.circle)
                .overlay(alignment: .bottom) {
                    Text(verbatim: name)
                        .font(isPicked ? .caption.bold() : .caption)
                        .lineLimit(1)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(.regularMaterial, in: .rect(cornerRadius: 4))
                        .frame(width: 160)
                        .alignmentGuide(.bottom) { $0[.top] + 8 }
                }
        }
        .buttonStyle(.plain)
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

private struct PersonRow: View {
    let person: MapPerson
    let model: LiveMapModel

    private var isPicked: Bool { model.picked == person.id }

    var body: some View {
        if let position = person.position {
            VStack(alignment: .leading, spacing: 8) {
                Button {
                    model.pick(isPicked ? nil : person.id)
                } label: {
                    summary.contentShape(.rect)
                }
                .buttonStyle(.plain)
                .accessibilityAddTraits(isPicked ? .isSelected : [])
                if isPicked {
                    Text("Accurate to \(Double(position.accuracy).asDistance)")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                    if !person.isOwn {
                        Button {
                            Self.showDirections(to: position)
                        } label: {
                            Label("Directions", systemImage: "arrow.triangle.turn.up.right.diamond")
                                .fingerSized(isBordered: true)
                        }
                        .buttonStyle(.bordered)
                    }
                }
            }
        } else {
            summary
        }
    }

    private var summary: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text(verbatim: person.displayName)
                    .foregroundStyle(person.isSharing ? .primary : .secondary)
                Text(verbatim: person.line)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            Spacer(minLength: 8)
            if let distance = model.distance(to: person) {
                Text(verbatim: distance.asDistance)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
        }
        .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
        .accessibilityElement(children: .combine)
    }

    /// The maps app gets the position alone, with no name.
    private static func showDirections(to position: Position) {
        MKMapItem(placemark: MKPlacemark(coordinate: CLLocationCoordinate2D(position)))
            .openInMaps(launchOptions: [MKLaunchOptionsDirectionsModeKey: MKLaunchOptionsDirectionsModeDefault])
    }
}
#endif
