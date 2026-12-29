import Foundation

extension Position {
    /// Metres along the ground to another position.
    public func distance(to other: Position) -> Double {
        let (from, to) = (latitude * .pi / 180, other.latitude * .pi / 180)
        let north = sin((to - from) / 2)
        let east = sin((other.longitude - longitude) * .pi / 360)
        let part = north * north + cos(from) * cos(to) * east * east
        return 2 * MapFrame.earthRadius * asin(min(1, part.squareRoot()))
    }
}

/// The part of the map that shows some positions, in WGS 84 degrees.
public struct MapFrame: Sendable, Equatable {
    static let earthRadius = 6_371_008.8
    /// Metres across a few streets. The map goes no closer by itself.
    static let closest = 400.0

    public var south: Double
    public var west: Double
    public var north: Double
    public var east: Double

    /// One position with the circle that says how exact it is.
    public init?(around position: Position) {
        self.init([position], atLeast: 3 * Double(position.accuracy))
    }

    /// Nil without a position.
    public init?(_ positions: [Position]) { self.init(positions, atLeast: 0) }

    private init?(_ positions: [Position], atLeast span: Double) {
        let closest = max(span, Self.closest)
        let latitudes = positions.map(\.latitude)
        let longitudes = positions.map(\.longitude)
        guard let south = latitudes.min(), let north = latitudes.max(), let west = longitudes.min(),
            let east = longitudes.max()
        else { return nil }
        let degree = Self.earthRadius * .pi / 180
        let height = max(north - south, closest / degree)
        let middle = (south + north) / 2
        // Near a pole a degree of longitude has hardly any metres.
        let width = max(east - west, min(360, closest / (degree * max(0.01, cos(middle * .pi / 180)))))
        self.south = max(-90, middle - height / 2)
        self.north = min(90, middle + height / 2)
        self.west = (west + east) / 2 - width / 2
        self.east = (west + east) / 2 + width / 2
    }
}

/// The longest scale bar of 1, 2 or 5 times a power of ten metres that fits.
public struct MapScale: Sendable, Equatable {
    public let metres: Int
    /// In the view's points.
    public let width: Double

    /// Nil where not even a metre fits.
    public init?(metresPerPoint: Double, maxWidth: Double) {
        let most = metresPerPoint * maxWidth
        guard most >= 1, most.isFinite, metresPerPoint > 0 else { return nil }
        let power = pow(10, floor(log10(most)))
        let metres = [5, 2, 1].map { $0 * power }.first { $0 <= most } ?? power
        self.metres = Int(metres)
        width = metres / metresPerPoint
    }
}
