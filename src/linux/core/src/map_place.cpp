#include "kannu/map_place.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace kannu {

namespace {

constexpr double maxLatitude = 85.0511287798066;
constexpr double equator = 40'075'016.68557849;
constexpr double wheelNotch = 120;
constexpr double stepsAcrossView = 8;
// So that a pinch that ends a hair off a whole zoom does not make a step of nothing.
constexpr double almost = 0.01;

double radians(double degrees) { return degrees * std::numbers::pi / 180; }

double fraction(double value) { return value - std::floor(value); }

// Web Mercator, both sides of the world being 1.
MapPlace::Point project(const MapPlace::Coordinate& point) {
    const double latitude = radians(std::clamp(point.latitude, -maxLatitude, maxLatitude));
    return {fraction(point.longitude / 360 + 0.5),
            0.5 - std::asinh(std::tan(latitude)) / (2 * std::numbers::pi)};
}

double latitudeAt(double y) {
    return std::atan(std::sinh((0.5 - y) * 2 * std::numbers::pi));
}

// The shortest way from one point to another around the world.
double shortest(double distance) { return distance - std::round(distance); }

}  // namespace

double MapPlace::world() const { return MapPicture::side * std::exp2(zoom_); }

void MapPlace::setViewSize(const Size& size) {
    if (size == viewSize_) return;
    viewSize_ = size;
    if (size.isEmpty()) return;
    if (!waiting_.empty())
        frame(std::exchange(waiting_, {}));
    else if (isPlaced_)
        place(zoom_, centre_);
}

void MapPlace::frame(const std::vector<Coordinate>& points) {
    if (points.empty()) return;
    if (viewSize_.isEmpty()) {
        waiting_ = points;
        return;
    }
    waiting_.clear();
    std::vector<double> across;
    double top = 1;
    double bottom = 0;
    for (const auto& each : points) {
        const Point point = project(each);
        across.push_back(point.x);
        top = std::min(top, point.y);
        bottom = std::max(bottom, point.y);
    }
    // Around the world the points lie on a circle: the view covers all of it but the widest gap.
    std::ranges::sort(across);
    double gap = across.front() + 1 - across.back();
    double left = across.front();
    for (std::size_t i = 1; i < across.size(); ++i) {
        if (across[i] - across[i - 1] <= gap) continue;
        gap = across[i] - across[i - 1];
        left = across[i];
    }
    const double width = 1 - gap;
    const double height = bottom - top;
    const auto fitting = [](double view, double span) {
        const double free = std::max(view - 2 * margin, 1.0);
        return span > 0 ? std::log2(free / (MapPicture::side * span)) : maxFramedZoom;
    };
    const double zoom = std::min({fitting(viewSize_.width, width),
                                  fitting(viewSize_.height, height), maxFramedZoom});
    isPlaced_ = true;
    place(std::floor(zoom), {left + width / 2, (top + bottom) / 2});
}

void MapPlace::show(const Coordinate& point) {
    if (!isPlaced_) return frame({point});
    place(zoom_, project(point));
}

void MapPlace::zoomTo(double zoom, const Point& at) {
    if (!isPlaced_ || viewSize_.isEmpty()) return;
    const double before = world();
    const double after = MapPicture::side * std::exp2(std::clamp(zoom, minZoom, maxZoom));
    const Point fromMiddle{at.x - middle().x, at.y - middle().y};
    place(zoom, {centre_.x + fromMiddle.x / before - fromMiddle.x / after,
                 centre_.y + fromMiddle.y / before - fromMiddle.y / after});
}

void MapPlace::zoomBy(double factor, const Point& at) {
    if (factor > 0) zoomTo(zoom_ + std::log2(factor), at);
}

void MapPlace::turnWheel(double angle, const Point& at) { zoomTo(zoom_ + angle / wheelNotch, at); }

void MapPlace::zoomIn() { zoomTo(std::floor(zoom_ + almost) + 1, middle()); }

void MapPlace::zoomOut() { zoomTo(std::ceil(zoom_ - almost) - 1, middle()); }

void MapPlace::moveBy(const Point& distance) {
    if (!isPlaced_) return;
    place(zoom_, {centre_.x - distance.x / world(), centre_.y - distance.y / world()});
}

void MapPlace::step(int right, int down) {
    moveBy({-right * viewSize_.width / stepsAcrossView,
            -down * viewSize_.height / stepsAcrossView});
}

void MapPlace::place(double zoom, const Point& centre) {
    zoom_ = std::clamp(zoom, minZoom, maxZoom);
    const double half = viewSize_.height / world() / 2;
    centre_ = {fraction(centre.x), half < 0.5 ? std::clamp(centre.y, half, 1 - half) : 0.5};
}

MapPlace::Point MapPlace::at(const Coordinate& point) const {
    const Point projected = project(point);
    return {middle().x + shortest(projected.x - centre_.x) * world(),
            middle().y + (projected.y - centre_.y) * world()};
}

double MapPlace::pixels(double metres, double latitude) const {
    const double lie = std::cos(radians(std::clamp(latitude, -maxLatitude, maxLatitude)));
    return metres / (equator * lie) * world();
}

MapPlace::Scale MapPlace::scale(double maxWidth) const {
    if (!isPlaced_) return {};
    const double metre = pixels(1, latitudeAt(centre_.y) * 180 / std::numbers::pi);
    Scale best;
    for (double power = 1; power < 1e8; power *= 10)
        for (const double step : {1.0, 2.0, 5.0})
            if (step * power * metre <= maxWidth)
                best = {static_cast<int>(step * power), step * power * metre};
    return best;
}

MapPlace::Rect MapPlace::rect(const MapPicture& picture) const {
    const double side = world() / std::exp2(picture.zoom);
    // On whole pixels, so that a picture at its own size is sharp.
    return {std::round(middle().x +
                       shortest((picture.x + 0.5) / std::exp2(picture.zoom) - centre_.x) * world() -
                       side / 2),
            std::round(middle().y - centre_.y * world()) + picture.y * side, side, side};
}

std::vector<MapPlace::Placed> MapPlace::pictures() const {
    if (!isPlaced_ || viewSize_.isEmpty()) return {};
    const int zoom = static_cast<int>(std::lround(zoom_));
    const int count = 1 << zoom;
    const double side = world() / count;
    const double left = std::round(middle().x - centre_.x * world());
    const double top = std::round(middle().y - centre_.y * world());
    const auto first = [&](double edge) { return static_cast<int>(std::floor(-edge / side)); };
    const auto last = [&](double edge, double view) {
        return static_cast<int>(std::ceil((view - edge) / side)) - 1;
    };
    std::vector<Placed> placed;
    const int lowest = std::min(last(top, viewSize_.height), count - 1);
    for (int y = std::max(first(top), 0); y <= lowest; ++y)
        for (int x = first(left); x <= last(left, viewSize_.width); ++x)
            placed.push_back({{zoom, (x % count + count) % count, y},
                              {left + x * side, top + y * side, side, side}});
    const auto fromMiddle = [&](const Placed& each) {
        return std::hypot(each.rect.x + side / 2 - middle().x, each.rect.y + side / 2 - middle().y);
    };
    std::ranges::stable_sort(placed, {}, fromMiddle);
    return placed;
}

}  // namespace kannu
