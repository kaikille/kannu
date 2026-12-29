#include "kannu/models/map_ground.h"

#include <algorithm>

namespace kannu::models {

namespace {

MapPlace::Point point(QPointF at) { return {at.x(), at.y()}; }

QRectF rectangle(const MapPlace::Rect& rect) {
    return {rect.x, rect.y, rect.width, rect.height};
}

}  // namespace

MapGround::MapGround(MapPictures* pictures, QObject* parent)
    : QObject(parent), pictures_(pictures) {
    if (pictures_) connect(pictures_, &MapPictures::arrived, this, &MapGround::drawnChanged);
}

MapGround::~MapGround() { close(); }

void MapGround::close() {
    if (std::exchange(isClosed_, true)) return;
    if (!pictures_) return;
    disconnect(pictures_, nullptr, this, nullptr);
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
    ++revision_;
    emit placeChanged();
    emit drawnChanged();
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

QSizeF MapGround::viewSize() const { return {place_.viewSize().width, place_.viewSize().height}; }

void MapGround::setViewSize(const QSizeF& size) {
    change([&] {
        place_.setViewSize({size.width(), size.height()});
        // A view that opens in steps, or is dragged wider, goes on showing everyone.
        if (place_.isPlaced() && !isMoved_) place_.frame(points_);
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
            place_.frame(points_);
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
        const QRectF view({0, 0}, viewSize());
        const int zoom = placed.front().picture.zoom;
        for (const auto& [picture, image] : here) {
            const QRectF rect = rectangle(place_.rect(picture));
            if (picture.zoom != zoom && rect.intersects(view))
                drawn.push_back({picture, rect, image});
        }
    }
    for (const auto& each : placed)
        if (const auto found = here.find(each.picture); found != here.end())
            drawn.push_back({each.picture, rectangle(each.rect), found->second});
    return drawn;
}

QPointF MapGround::at(double latitude, double longitude) const {
    const auto at = place_.at({latitude, longitude});
    return {at.x, at.y};
}

double MapGround::length(double metres, double latitude) const {
    return place_.pixels(metres, latitude);
}

void MapGround::fit() {
    change([&] {
        isMoved_ = false;
        if (!points_.empty()) place_.frame(points_);
    });
}

void MapGround::show(double latitude, double longitude) {
    move([&] { place_.show({latitude, longitude}); });
}

void MapGround::moveBy(QPointF distance) {
    move([&] { place_.moveBy(point(distance)); });
}

void MapGround::zoomBy(double factor, QPointF at) {
    move([&] { place_.zoomBy(factor, point(at)); });
}

void MapGround::turnWheel(double angle, QPointF at) {
    move([&] { place_.turnWheel(angle, point(at)); });
}

void MapGround::scroll(QPoint pixels, QPoint angle) {
    moveBy(pixels.isNull() ? QPointF(angle) / 8 : QPointF(pixels));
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

}  // namespace kannu::models
