#include "kannu/picture_zoom.h"

#include <algorithm>
#include <cmath>

namespace kannu {

namespace {

constexpr double stepFactor = 1.25;
constexpr double wheelNotch = 120;
constexpr double stepsAcrossView = 8;

// Where the picture's centre may lie along one side: no edge of the picture comes further in than
// the view's, and a picture that fits is centred.
double bounded(double centre, double picture, double view) {
    if (picture <= view) return 0.5;
    const double half = view / picture / 2;
    return std::clamp(centre, half, 1 - half);
}

}  // namespace

void PictureZoom::setViewSize(const Size& size) {
    if (size == viewSize_) return;
    viewSize_ = size;
    place(level_, centre_);
}

void PictureZoom::setPictureSize(const Size& size) {
    if (size == pictureSize_) return;
    pictureSize_ = size;
    if (size.isEmpty())
        showWhole();
    else
        place(level_, centre_);
}

void PictureZoom::zoomBy(double factor, const Point& at) {
    if (pictureRect_.isEmpty() || !(factor > 0)) return;
    const double level = std::clamp(level_ * factor, 1.0, maxLevel);
    const double grown = level / level_;
    const Point under{(at.x - pictureRect_.x) / pictureRect_.width,
                      (at.y - pictureRect_.y) / pictureRect_.height};
    place(level, {under.x - (at.x - middle().x) / (pictureRect_.width * grown),
                  under.y - (at.y - middle().y) / (pictureRect_.height * grown)});
}

void PictureZoom::turnWheel(double angle, const Point& at) {
    zoomBy(std::pow(stepFactor, angle / wheelNotch), at);
}

void PictureZoom::zoomIn() {
    zoomBy(stepFactor, middle());
}

void PictureZoom::zoomOut() {
    zoomBy(1 / stepFactor, middle());
}

void PictureZoom::moveBy(const Point& distance) {
    if (pictureRect_.isEmpty()) return;
    place(level_, {centre_.x - distance.x / pictureRect_.width,
                   centre_.y - distance.y / pictureRect_.height});
}

void PictureZoom::step(int right, int down) {
    moveBy({-right * viewSize_.width / stepsAcrossView, -down * viewSize_.height / stepsAcrossView});
}

void PictureZoom::showWhole() {
    place(1, {0.5, 0.5});
}

void PictureZoom::place(double level, const Point& centre) {
    level_ = level;
    centre_ = centre;
    pictureRect_ = {};
    if (viewSize_.isEmpty() || pictureSize_.isEmpty()) return;
    const double fitted = std::min(viewSize_.width / pictureSize_.width,
                                   viewSize_.height / pictureSize_.height);
    const Size drawn{pictureSize_.width * fitted * level, pictureSize_.height * fitted * level};
    centre_ = {bounded(centre.x, drawn.width, viewSize_.width),
               bounded(centre.y, drawn.height, viewSize_.height)};
    pictureRect_ = {middle().x - centre_.x * drawn.width, middle().y - centre_.y * drawn.height,
                    drawn.width, drawn.height};
}

}  // namespace kannu
