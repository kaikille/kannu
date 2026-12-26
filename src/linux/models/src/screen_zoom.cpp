#include "kannu/models/screen_zoom.h"

namespace kannu::models {

ScreenZoom::ScreenZoom(QObject* parent) : QObject(parent) {}

QRectF ScreenZoom::pictureRect() const {
    const auto& rect = zoom_.pictureRect();
    return {rect.x, rect.y, rect.width, rect.height};
}

void ScreenZoom::change(const std::function<void()>& how) {
    const PictureZoom before = zoom_;
    how();
    if (before.viewSize() != zoom_.viewSize()) emit viewSizeChanged();
    if (before.pictureSize() != zoom_.pictureSize()) emit pictureSizeChanged();
    if (before.pictureRect() != zoom_.pictureRect()) emit pictureRectChanged();
    if (before.isZoomed() != zoom_.isZoomed()) emit isZoomedChanged();
}

void ScreenZoom::setViewSize(const QSizeF& size) {
    change([&] { zoom_.setViewSize({size.width(), size.height()}); });
}

void ScreenZoom::setPictureSize(const QSizeF& size) {
    change([&] { zoom_.setPictureSize({size.width(), size.height()}); });
}

void ScreenZoom::zoomBy(qreal factor, const QPointF& at) {
    change([&] { zoom_.zoomBy(factor, {at.x(), at.y()}); });
}

void ScreenZoom::turnWheel(qreal angle, const QPointF& at) {
    change([&] { zoom_.turnWheel(angle, {at.x(), at.y()}); });
}

void ScreenZoom::zoomIn() {
    change([&] { zoom_.zoomIn(); });
}

void ScreenZoom::zoomOut() {
    change([&] { zoom_.zoomOut(); });
}

void ScreenZoom::moveBy(const QPointF& distance) {
    change([&] { zoom_.moveBy({distance.x(), distance.y()}); });
}

void ScreenZoom::scroll(const QPoint& pixels, const QPoint& angle) {
    // An angle is told in eighths of a degree, and Qt's own views move a pixel for each degree.
    moveBy(pixels.isNull() ? QPointF(angle) / 8 : QPointF(pixels));
}

void ScreenZoom::step(int right, int down) {
    change([&] { zoom_.step(right, down); });
}

void ScreenZoom::showWhole() {
    change([&] { zoom_.showWhole(); });
}

}  // namespace kannu::models
