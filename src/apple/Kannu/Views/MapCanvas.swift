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
    @ObservationIgnored fileprivate weak var map: MapCanvas.SettlingMapView?

    fileprivate func moved() { moves += 1 }

    /// Nil until the map shows some place.
    func point(of position: Position) -> CGPoint? {
        guard moves > 0, let map else { return nil }
        let point = map.convert(CLLocationCoordinate2D(position), toPointTo: map)
        #if os(iOS)
        return point
        #else
        // The Mac counts from the lower edge.
        return CGPoint(x: point.x, y: map.bounds.height - point.y)
        #endif
    }

    /// Whether a mark at a point can be seen.
    func shows(_ point: CGPoint) -> Bool {
        map?.bounds.insetBy(dx: -100, dy: -100).contains(point) == true
    }

    func metresPerPoint(at position: Position? = nil) -> Double? {
        guard moves > 0, let map else { return nil }
        return map.metersPerPoint(atLatitude: position?.latitude ?? map.centerCoordinate.latitude)
    }

    #if os(macOS)
    /// One step, as the keys + and - make it.
    func zoom(closer: Bool) {
        if closer { map?.moveToBeginningOfParagraph(nil) } else { map?.moveToEndOfParagraph(nil) }
    }
    #endif
}

extension CLLocationCoordinate2D {
    init(_ position: Position) {
        self.init(latitude: position.latitude, longitude: position.longitude)
    }
}

/// The ground of the map. It is never given a person's name: MapLibre asks a server for the letters
/// of every text it draws.
@MainActor
struct MapCanvas {
    let aim: LiveMapModel.Aim
    let viewport: MapViewport
    /// What lies over the map's edges, nil until that is known. The map goes nowhere before.
    let covered: EdgeInsets?
    let wasMoved: () -> Void
    /// For the Mac's key 0.
    let showEveryone: () -> Void

    /// Bytes of map pictures kept on the device.
    private static let storeLimit: UInt = 50 * 1024 * 1024

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    private func makeView(_ coordinator: Coordinator, _ environment: EnvironmentValues) -> SettlingMapView {
        // Its messages name the addresses of map pictures, and it writes them to the system's log until
        // this object is there.
        MLNLoggingConfiguration.shared.loggingLevel = .none
        MLNOfflineStorage.shared.setMaximumAmbientCacheSize(Self.storeLimit) { _ in }
        let view = SettlingMapView(frame: .zero, styleURL: Self.style(environment))
        // The credit is a line of Kannu's own, always in sight, and north is always up.
        #if os(iOS)
        view.showsLogoView = false
        view.showsAttributionButton = false
        view.showsCompassView = false
        view.allowsRotating = false
        view.allowsTilting = false
        view.automaticallyAdjustsContentInset = false
        view.isAccessibilityElement = false
        view.accessibilityElementsHidden = true
        #else
        view.logoView.isHidden = true
        view.attributionView.isHidden = true
        view.zoomControls.isHidden = true
        view.compass.isHidden = true
        view.isRotateEnabled = false
        view.isPitchEnabled = false
        view.automaticallyAdjustsContentInsets = false
        view.wasMoved = { [weak coordinator] in coordinator?.canvas.wasMoved() }
        view.showEveryone = { [weak coordinator] in coordinator?.canvas.showEveryone() }
        #endif
        view.delegate = coordinator
        view.settle = { [weak coordinator] in coordinator?.settle($0) }
        viewport.map = view
        coordinator.waitForPicture()
        return view
    }

    private func update(_ view: SettlingMapView, _ coordinator: Coordinator, _ environment: EnvironmentValues) {
        coordinator.canvas = self
        coordinator.reducesMotion = environment.accessibilityReduceMotion
        let style = Self.style(environment)
        if view.styleURL != style { view.styleURL = style }
        #if os(iOS)
        view.setNeedsLayout()
        #else
        view.needsLayout = true
        #endif
    }

    private static func style(_ environment: EnvironmentValues) -> URL? {
        Bundle.main.url(
            forResource: environment.colorScheme == .dark ? "map-dark" : "map-light", withExtension: "json")
    }

    /// Goes where the map is to go once it has a size.
    final class SettlingMapView: MLNMapView {
        var settle: ((SettlingMapView) -> Void)?

        #if os(iOS)
        override func layoutSubviews() {
            super.layoutSubviews()
            settle?(self)
        }
        #else
        var wasMoved: (() -> Void)?
        var showEveryone: (() -> Void)?

        override func layout() {
            super.layout()
            settle?(self)
        }

        /// MapLibre makes its credit anew with each source of the style. Hidden, it still brightened
        /// the map behind it.
        override func didAddSubview(_ subview: NSView) {
            super.didAddSubview(subview)
            if subview === attributionView {
                subview.isHidden = true
                subview.backgroundFilters = []
            }
        }

        // The keys + and -, of which MapLibre tells its delegate nothing.
        override func moveToBeginningOfParagraph(_ sender: Any?) {
            wasMoved?()
            super.moveToBeginningOfParagraph(sender)
        }

        override func moveToEndOfParagraph(_ sender: Any?) {
            wasMoved?()
            super.moveToEndOfParagraph(sender)
        }

        override func insertText(_ text: Any) {
            if text as? String == "0" { showEveryone?() } else { super.insertText(text) }
        }
        #endif
    }

    @MainActor
    final class Coordinator: NSObject, @preconcurrency MLNMapViewDelegate {
        private struct Place: Equatable {
            var aim: LiveMapModel.Aim
            var covered: EdgeInsets
            var size: CGSize
        }

        /// Seconds without any picture after which the map says so.
        private static let patience = Duration.seconds(8)
        /// From what lies on the map to a person's dot, which has the name under it.
        private static let margin = 40.0

        var canvas: MapCanvas
        var reducesMotion = false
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
            guard size.width > 0, size.height > 0, let covered = canvas.covered else { return }
            let place = Place(aim: canvas.aim, covered: covered, size: size)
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
            let room = room(in: place)
            #if os(iOS)
            let padding = UIEdgeInsets(top: room.top, left: room.leading, bottom: room.bottom, right: room.trailing)
            #else
            let padding = NSEdgeInsets(top: room.top, left: room.leading, bottom: room.bottom, right: room.trailing)
            #endif
            // The Mac's MapLibre calls the handler without a look at whether there is one.
            view.setVisibleCoordinateBounds(
                MLNCoordinateBounds(
                    sw: CLLocationCoordinate2D(latitude: frame.south, longitude: frame.west),
                    ne: CLLocationCoordinate2D(latitude: frame.north, longitude: frame.east)),
                edgePadding: padding, animated: !isFirst && !reducesMotion, completionHandler: {})
        }

        /// Leaves the frame some room, however much of the map is covered.
        private func room(in place: Place) -> EdgeInsets {
            let covered = place.covered
            let across = max(0, min(Self.margin, (place.size.width - covered.leading - covered.trailing) / 4))
            let up = max(0, min(Self.margin, (place.size.height - covered.top - covered.bottom) / 4))
            return EdgeInsets(
                top: covered.top + up, leading: covered.leading + across, bottom: covered.bottom + up,
                trailing: covered.trailing + across)
        }

        #if os(iOS)
        private static let gestures: MLNCameraChangeReason = [
            .gesturePan, .gesturePinch, .gestureRotate, .gestureZoomIn, .gestureZoomOut, .gestureOneFingerZoom,
            .gestureTilt,
        ]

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
        #else
        /// Asked only of what the person does with the pointer or the arrow keys.
        func mapView(
            _ mapView: MLNMapView, shouldChangeFrom oldCamera: MLNMapCamera, to newCamera: MLNMapCamera
        ) -> Bool {
            canvas.wasMoved()
            return true
        }

        func mapViewCameraIsChanging(_ mapView: MLNMapView) { canvas.viewport.moved() }

        func mapView(_ mapView: MLNMapView, cameraDidChangeAnimated animated: Bool) { canvas.viewport.moved() }
        #endif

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

#if os(iOS)
extension MapCanvas: UIViewRepresentable {
    func makeUIView(context: Context) -> SettlingMapView { makeView(context.coordinator, context.environment) }

    func updateUIView(_ view: SettlingMapView, context: Context) {
        update(view, context.coordinator, context.environment)
    }

    static func dismantleUIView(_ view: SettlingMapView, coordinator: Coordinator) { coordinator.close() }
}
#else
extension MapCanvas: NSViewRepresentable {
    func makeNSView(context: Context) -> SettlingMapView { makeView(context.coordinator, context.environment) }

    func updateNSView(_ view: SettlingMapView, context: Context) {
        update(view, context.coordinator, context.environment)
    }

    static func dismantleNSView(_ view: SettlingMapView, coordinator: Coordinator) { coordinator.close() }
}
#endif
