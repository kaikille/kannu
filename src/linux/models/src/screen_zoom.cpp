#include "kannu/models/screen_zoom.h"

#include <algorithm>
#include <cmath>

namespace kannu::models {

namespace {

constexpr qreal stepFactor = 1.25;
constexpr qreal wheelNotch = 120;
constexpr qreal stepsAcrossView = 8;

// Where the picture's centre may lie along one side: no edge of the picture comes further in than
// the view's, and a picture that fits is centred.
qreal bounded(qreal centre, qreal picture, qreal view) {
    if (picture <= view) return 0.5;
    const qreal half = view / picture / 2;
    return std::clamp(centre, half, 1 - half);
}

}  // namespace

ScreenZoom::ScreenZoom(QObject* parent) : QObject(parent) {}

void ScreenZoom::setViewSize(const QSizeF& size) {
    if (size == viewSize_) return;
    viewSize_ = size;
    emit viewSizeChanged();
    place(level_, centre_);
}

void ScreenZoom::setPictureSize(const QSizeF& size) {
    if (size == pictureSize_) return;
    pictureSize_ = size;
    emit pictureSizeChanged();
    if (size.isEmpty())
        showWhole();
    else
        place(level_, centre_);
}

void ScreenZoom::zoomBy(qreal factor, const QPointF& at) {
    if (pictureRect_.isEmpty() || !(factor > 0)) return;
    const qreal level = std::clamp(level_ * factor, 1.0, maxLevel);
    const QPointF under((at.x() - pictureRect_.x()) / pictureRect_.width(),
                        (at.y() - pictureRect_.y()) / pictureRect_.height());
    const QSizeF drawn = pictureRect_.size() * (level / level_);
    const QPointF fromMiddle = at - middle();
    place(level, under - QPointF(fromMiddle.x() / drawn.width(), fromMiddle.y() / drawn.height()));
}

void ScreenZoom::turnWheel(qreal angle, const QPointF& at) {
    zoomBy(std::pow(stepFactor, angle / wheelNotch), at);
}

void ScreenZoom::zoomIn() {
    zoomBy(stepFactor, middle());
}

void ScreenZoom::zoomOut() {
    zoomBy(1 / stepFactor, middle());
}

void ScreenZoom::moveBy(const QPointF& distance) {
    if (pictureRect_.isEmpty()) return;
    place(level_, centre_ - QPointF(distance.x() / pictureRect_.width(),
                                    distance.y() / pictureRect_.height()));
}

void ScreenZoom::scroll(const QPoint& pixels, const QPoint& angle) {
    // An angle is told in eighths of a degree, and Qt's own views move a pixel for each degree.
    moveBy(pixels.isNull() ? QPointF(angle) / 8 : QPointF(pixels));
}

void ScreenZoom::step(int right, int down) {
    moveBy(QPointF(-right * viewSize_.width() / stepsAcrossView,
                   -down * viewSize_.height() / stepsAcrossView));
}

void ScreenZoom::showWhole() {
    place(1, {0.5, 0.5});
}

QPointF ScreenZoom::middle() const {
    return {viewSize_.width() / 2, viewSize_.height() / 2};
}

void ScreenZoom::place(qreal level, const QPointF& centre) {
    const bool wasZoomed = isZoomed();
    level_ = level;
    QRectF rect;
    if (!viewSize_.isEmpty() && !pictureSize_.isEmpty()) {
        const QSizeF drawn = pictureSize_.scaled(viewSize_, Qt::KeepAspectRatio) * level;
        centre_ = {bounded(centre.x(), drawn.width(), viewSize_.width()),
                   bounded(centre.y(), drawn.height(), viewSize_.height())};
        rect = QRectF(middle() - QPointF(centre_.x() * drawn.width(), centre_.y() * drawn.height()),
                      drawn);
    } else {
        centre_ = centre;
    }
    if (rect != pictureRect_) {
        pictureRect_ = rect;
        emit pictureRectChanged();
    }
    if (wasZoomed != isZoomed()) emit isZoomedChanged();
}

}  // namespace kannu::models
