import KannuCore
#if os(iOS)
import MapKit
#endif
import SwiftUI

/// The ground with the people on it, drawn by Kannu, and the map's own buttons and lines.
struct PeopleMap: View {
    let model: LiveMapModel
    let sharing: LocationSharingModel
    /// What the list covers once it rests, and what it covers now.
    var covered = EdgeInsets()
    var controls = EdgeInsets()
    /// What the lines and the buttons on the map take of its edges, nil until they have a size.
    @State private var overlaid: EdgeInsets?
    @State private var viewport = MapViewport()
    @AppStorage("mapServerExplained") private var isServerExplained = false

    /// No picture is asked for before there is a place to show.
    private var isPlaced: Bool { model.aim != .everyone(nil) }

    var body: some View {
        ZStack {
            if isPlaced {
                MapCanvas(
                    aim: model.aim, viewport: viewport, covered: overlaid.map { covered + $0 },
                    wasMoved: { model.wasMoved() }, showEveryone: { model.showEveryone() }
                )
                .accessibilityHidden(true)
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
                if !isPlaced {
                    Spacer(minLength: 0)
                    emptiness.frame(maxWidth: .infinity)
                    Spacer(minLength: 0)
                }
                HStack(alignment: .bottom) {
                    if isPlaced {
                        VStack(alignment: .leading, spacing: 8) {
                            free
                            MapScaleBar(viewport: viewport)
                        }
                    } else {
                        Spacer()
                    }
                    buttons
                }
                if isPlaced { credit }
            }
            .padding(8)
            .coordinateSpace(.named(Self.overlay))
            .padding(controls)
        }
    }

    private static let overlay = "overlay"

    /// The part of the map that nothing lies on, where the people are framed.
    private var free: some View {
        Color.clear
            .allowsHitTesting(false)
            .onGeometryChange(for: EdgeInsets?.self) { free in
                guard let all = free.bounds(of: .named(Self.overlay)) else { return nil }
                // Whole points, so that the map stays still while a finger pulls the list.
                return EdgeInsets(
                    top: (-all.minY).rounded(), leading: 0, bottom: (all.maxY - free.size.height).rounded(),
                    trailing: (all.maxX - free.size.width).rounded())
            } action: {
                overlaid = $0
            }
    }

    @ViewBuilder private var emptiness: some View {
        if !model.isLoaded {
            ProgressView()
        } else {
            Text(model.people.contains { $0.isSharing } ? "No position has come yet." : Self.nobodyShares)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
        }
    }

    #if os(iOS)
    private static let nobodyShares: LocalizedStringKey = "Nobody shares their location with this chat now."
    private static let buttonSize = 48.0
    #else
    private static let nobodyShares: LocalizedStringKey =
        "Nobody shares their location with this chat now. Sharing starts on a phone."
    private static let buttonSize = 32.0
    #endif

    private var explanation: some View {
        HStack {
            Text("The map comes from OpenFreeMap's server, which sees the area you look at.").font(.footnote)
            Spacer(minLength: 8)
            Button { isServerExplained = true } label: { Text("OK").fingerSized() }
        }
        .frame(minHeight: 44)
        .padding(.horizontal, 12)
        .background(.regularMaterial, in: .rect(cornerRadius: 8))
    }

    private var buttons: some View {
        VStack(spacing: 8) {
            #if os(macOS)
            button("Closer", "plus") { viewport.zoom(closer: true) }.disabled(!isPlaced)
            button("Farther", "minus") { viewport.zoom(closer: false) }.disabled(!isPlaced)
            #endif
            button("Show everyone", "person.2") { model.showEveryone() }
                .disabled(!model.people.contains { $0.position != nil })
            #if os(iOS)
            button("Go to my position", "location") { model.showMyself() }
                .disabled(sharing.sender.here == nil)
            #endif
        }
    }

    private func button(_ title: LocalizedStringKey, _ symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.title3)
                .frame(width: Self.buttonSize, height: Self.buttonSize)
                .background(.regularMaterial, in: .circle)
                .contentShape(.circle)
        }
        .buttonStyle(.borderless)
        #if os(macOS)
        .help(title)
        #endif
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
        let scale = viewport.metresPerPoint().flatMap { MapScale(metresPerPoint: $0, maxWidth: 100) }
        // Takes its room before there is a scale too, since the people are framed around it.
        VStack(alignment: .leading, spacing: 2) {
            Text(verbatim: scale.map { Double($0.metres).asDistance } ?? " ").font(.caption2)
            Rectangle().frame(width: scale?.width ?? 0, height: 3)
        }
        .padding(4)
        .background(.regularMaterial, in: .rect(cornerRadius: 4))
        .opacity(scale == nil ? 0 : 1)
        .accessibilityHidden(true)
    }
}

extension EdgeInsets {
    fileprivate static func + (one: EdgeInsets, other: EdgeInsets) -> EdgeInsets {
        EdgeInsets(
            top: one.top + other.top, leading: one.leading + other.leading, bottom: one.bottom + other.bottom,
            trailing: one.trailing + other.trailing)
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

/// A member in the list. Picked, how exact their position is, and on a phone the way there.
struct PersonRow: View {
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
                    #if os(iOS)
                    if !person.isOwn {
                        Button {
                            Self.showDirections(to: position)
                        } label: {
                            Label("Directions", systemImage: "arrow.triangle.turn.up.right.diamond")
                                .fingerSized(isBordered: true)
                        }
                        .buttonStyle(.bordered)
                    }
                    #endif
                }
            }
            .alignmentGuide(.listRowSeparatorLeading) { $0[.leading] }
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

    #if os(iOS)
    /// The maps app gets the position alone, with no name.
    private static func showDirections(to position: Position) {
        MKMapItem(placemark: MKPlacemark(coordinate: CLLocationCoordinate2D(position)))
            .openInMaps(launchOptions: [MKLaunchOptionsDirectionsModeKey: MKLaunchOptionsDirectionsModeDefault])
    }
    #endif
}
