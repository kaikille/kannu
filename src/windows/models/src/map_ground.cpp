#include "kannu/win/map_ground.h"

#include <algorithm>
#include <utility>

namespace kannu::win {

namespace {

// How far a name reaches to each side of its mark.
constexpr double nameReach = 64;

}  // namespace

MapGround::MapGround(std::shared_ptr<MapPictures> pictures) : pictures_(std::move(pictures)) {
    if (pictures_) arrived_ = pictures_->arrived.connect([this] { drawnChanged(); });
}

MapGround::~MapGround() { close(); }

void MapGround::close() {
    if (std::exchange(isClosed_, true) || !pictures_) return;
    pictures_->arrived.disconnect(arrived_);
    pictures_->want({});
}

template <typename Change>
void MapGround::change(Change change) {
    if (isClosed_) return;
    const MapPlace before = place_;
    const bool wasMoved = isMoved_;
    change();
    if (place_ == before && isMoved_ == wasMoved) return;
    if (pictures_) {
        std::vector<MapPicture> wanted;
        for (const auto& placed : place_.pictures()) wanted.push_back(placed.picture);
        pictures_->want(wanted);
    }
    placeChanged();
    drawnChanged();
}

// By the person's own hand.
template <typename Change>
void MapGround::move(Change change) {
    if (!place_.isPlaced()) return;
    this->change([&] {
        const MapPlace before = place_;
        change();
        isMoved_ = isMoved_ || place_ != before;
    });
}

void MapGround::frame() {
    place_.frame(points_);
    if (!place_.isPlaced()) return;
    double left = viewSize().width;
    double right = 0;
    for (const auto& point : points_) {
        const double x = place_.at(point).x;
        left = std::min(left, x);
        right = std::max(right, x);
    }
    const double covered = right + nameReach - (viewSize().width - buttonsWidth_);
    const double spare = left - nameReach;
    if (covered > 0 && spare > 0) place_.moveBy({-std::min(covered, spare), 0});
}

void MapGround::setViewSize(const MapPlace::Size& size) {
    change([&] {
        place_.setViewSize(size);
        // A view that opens in steps, or is dragged wider, goes on showing everyone.
        if (place_.isPlaced() && !isMoved_) frame();
    });
}

void MapGround::setButtonsWidth(double width) {
    change([&] {
        buttonsWidth_ = width;
        if (place_.isPlaced() && !isMoved_) frame();
    });
}

void MapGround::setPoints(const std::vector<MapPlace::Coordinate>& points) {
    points_ = points;
    change([&] {
        if (points_.empty()) {
            const auto size = place_.viewSize();
            place_ = MapPlace();
            place_.setViewSize(size);
            isMoved_ = false;
        } else if (!isMoved_) {
            frame();
        }
    });
}

std::vector<MapGround::Drawn> MapGround::drawn() const {
    std::vector<Drawn> drawn;
    if (!pictures_ || isClosed_) return drawn;
    const auto& here = pictures_->here();
    const auto placed = place_.pictures();
    if (placed.empty()) return drawn;
    const bool isWhole = std::ranges::all_of(
        placed, [&](const auto& each) { return here.contains(each.picture); });
    if (!isWhole) {
        // Those of another zoom stand in for what has not come yet.
        const auto view = viewSize();
        const int zoom = placed.front().picture.zoom;
        for (const auto& [picture, image] : here) {
            const auto rect = place_.rect(picture);
            const bool isSeen = rect.x < view.width && rect.x + rect.width > 0 &&
                                rect.y < view.height && rect.y + rect.height > 0;
            if (picture.zoom != zoom && isSeen) drawn.push_back({picture, rect, image});
        }
    }
    for (const auto& each : placed)
        if (const auto found = here.find(each.picture); found != here.end())
            drawn.push_back({each.picture, each.rect, found->second});
    return drawn;
}

void MapGround::fit() {
    change([&] {
        isMoved_ = false;
        if (!points_.empty()) frame();
    });
}

void MapGround::show(const MapPlace::Coordinate& point) {
    move([&] { place_.show(point); });
}

void MapGround::moveBy(const MapPlace::Point& distance) {
    move([&] { place_.moveBy(distance); });
}

void MapGround::zoomBy(double factor, const MapPlace::Point& at) {
    move([&] { place_.zoomBy(factor, at); });
}

void MapGround::turnWheel(double angle, const MapPlace::Point& at) {
    move([&] { place_.turnWheel(angle, at); });
}

void MapGround::zoomIn() {
    move([&] { place_.zoomIn(); });
}

void MapGround::zoomOut() {
    move([&] { place_.zoomOut(); });
}

void MapGround::step(int right, int down) {
    move([&] { place_.step(right, down); });
}

}  // namespace kannu::win
