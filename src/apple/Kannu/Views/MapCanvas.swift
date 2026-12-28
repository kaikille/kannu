#if os(iOS)
import KannuCore
import MapLibre
import SwiftUI

/// Where the map stands, for the views that the app itself draws on it.
@MainActor
@Observable
final class MapViewport {
    /// Grows as the map moves, so that what stands on it moves along.
    private var moves = 0
    /// Whether no picture of the ground came.
    fileprivate(set) var isFailing = false
    @ObservationIgnored fileprivate weak var map: MLNMapView?

    fileprivate func moved() { moves += 1 }

    /// Nil until the map shows some place.
    func point(of position: Position) -> CGPoint? {
        guard moves > 0, let map else { return nil }
        return map.convert(CLLocationCoordinate2D(position), toPointTo: map)
    }

    /// Whether a mark at a point can be seen.
    func shows(_ point: CGPoint) -> Bool {
        map?.bounds.insetBy(dx: -100, dy: -100).contains(point) == true
    }

    func metresPerPoint(at position: Position? = nil) -> Double? {
        guard moves > 0, let map else { return nil }
        return map.metersPerPoint(atLatitude: position?.latitude ?? map.centerCoordinate.latitude)
    }
}

extension CLLocationCoordinate2D {
    init(_ position: Position) {
        self.init(latitude: position.latitude, longitude: position.longitude)
    }
}

/// The ground of the map. It is never given a person's name: MapLibre asks a server for the letters
/// of every text it draws.
struct MapCanvas: UIViewRepresentable {
    let aim: LiveMapModel.Aim
    let viewport: MapViewport
    /// What lies over the map's edges.
    let covered: UIEdgeInsets
    let wasMoved: () -> Void
    @Environment(\.colorScheme) private var colorScheme

    /// Bytes of map pictures kept on the phone.
    private static let storeLimit: UInt = 50 * 1024 * 1024

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    func makeUIView(context: Context) -> SettlingMapView {
        // Its messages name the addresses of map pictures, and it writes them to the system's log until
        // this object is there.
        MLNLoggingConfiguration.shared.loggingLevel = .none
        MLNOfflineStorage.shared.setMaximumAmbientCacheSize(Self.storeLimit) { _ in }
        let view = SettlingMapView(frame: .zero, styleURL: styleURL)
        // The credit is a line of Kannu's own, always in sight, and north is always up.
        view.showsLogoView = false
        view.showsAttributionButton = false
        view.showsCompassView = false
        view.allowsRotating = false
        view.allowsTilting = false
        view.automaticallyAdjustsContentInset = false
        view.isAccessibilityElement = false
        view.accessibilityElementsHidden = true
        view.delegate = context.coordinator
        view.settle = { [weak coordinator = context.coordinator] in coordinator?.settle($0) }
        viewport.map = view
        context.coordinator.waitForPicture()
        return view
    }

    func updateUIView(_ view: SettlingMapView, context: Context) {
        context.coordinator.canvas = self
        if view.styleURL != styleURL { view.styleURL = styleURL }
        view.setNeedsLayout()
    }

    static func dismantleUIView(_ view: SettlingMapView, coordinator: Coordinator) {
        coordinator.close()
    }

    private var styleURL: URL? {
        Bundle.main.url(forResource: colorScheme == .dark ? "map-dark" : "map-light", withExtension: "json")
    }

    /// Goes where the map is to go once it has a size.
    final class SettlingMapView: MLNMapView {
        var settle: ((SettlingMapView) -> Void)?

        override func layoutSubviews() {
            super.layoutSubviews()
            settle?(self)
        }
    }

    @MainActor
    final class Coordinator: NSObject, @preconcurrency MLNMapViewDelegate {
        private struct Place: Equatable {
            var aim: LiveMapModel.Aim
            var covered: UIEdgeInsets
            var size: CGSize
        }

        /// Seconds without any picture after which the map says so.
        private static let patience = Duration.seconds(8)
        private static let margin = 48.0
        private static let gestures: MLNCameraChangeReason = [
            .gesturePan, .gesturePinch, .gestureRotate, .gestureZoomIn, .gestureZoomOut, .gestureOneFingerZoom,
            .gestureTilt,
        ]

        var canvas: MapCanvas
        private var shown: Place?
        private var waiting: Task<Void, Never>?

        init(_ canvas: MapCanvas) { self.canvas = canvas }

        func close() { waiting?.cancel() }

        /// MapLibre tells of a tile that fails, and not of the list of tiles that does.
        func waitForPicture() {
            waiting = Task { [viewport = canvas.viewport] in
                try? await Task.sleep(for: Self.patience)
                if !Task.isCancelled { viewport.isFailing = true }
            }
        }

        func settle(_ view: SettlingMapView) {
            let size = view.bounds.size
            guard size.width > 0, size.height > 0 else { return }
            let place = Place(aim: canvas.aim, covered: canvas.covered, size: size)
            guard place != shown else { return }
            let isFirst = shown == nil
            shown = place
            let frame: MapFrame? =
                switch place.aim {
                case .everyone(let frame): frame
                case .one(let position): MapFrame(around: position)
                case .free: nil
                }
            guard let frame else { return }
            view.setVisibleCoordinateBounds(
                MLNCoordinateBounds(
                    sw: CLLocationCoordinate2D(latitude: frame.south, longitude: frame.west),
                    ne: CLLocationCoordinate2D(latitude: frame.north, longitude: frame.east)),
                edgePadding: padding(of: place), animated: !isFirst && !UIAccessibility.isReduceMotionEnabled,
                completionHandler: nil)
        }

        /// Leaves the frame some room, however much of the map is covered.
        private func padding(of place: Place) -> UIEdgeInsets {
            let covered = place.covered
            let across = max(0, min(Self.margin, (place.size.width - covered.left - covered.right) / 4))
            let up = max(0, min(Self.margin, (place.size.height - covered.top - covered.bottom) / 4))
            return UIEdgeInsets(
                top: covered.top + up, left: covered.left + across, bottom: covered.bottom + up,
                right: covered.right + across)
        }

        func mapView(
            _ mapView: MLNMapView, regionWillChangeWith reason: MLNCameraChangeReason, animated: Bool
        ) {
            if !reason.isDisjoint(with: Self.gestures) { canvas.wasMoved() }
        }

        func mapView(_ mapView: MLNMapView, regionIsChangingWith reason: MLNCameraChangeReason) {
            canvas.viewport.moved()
        }

        func mapView(_ mapView: MLNMapView, regionDidChangeWith reason: MLNCameraChangeReason, animated: Bool) {
            canvas.viewport.moved()
        }

        // MapLibre reads tiles on threads of its own.
        nonisolated func mapViewDidFailLoadingMap(_ mapView: MLNMapView, withError error: any Error) {
            Task { @MainActor in pictureCame(false) }
        }

        nonisolated func mapView(
            _ mapView: MLNMapView, tileDidTriggerAction operation: MLNTileOperation, x: Int, y: Int, z: Int, wrap: Int,
            overscaledZ: Int, sourceID: String
        ) {
            switch operation {
            case .loadFromNetwork, .loadFromCache, .endParse: Task { @MainActor in pictureCame(true) }
            case .error: Task { @MainActor in pictureCame(false) }
            default: break
            }
        }

        private func pictureCame(_ came: Bool) {
            waiting?.cancel()
            if canvas.viewport.isFailing == came { canvas.viewport.isFailing = !came }
        }
    }
}
#endif
