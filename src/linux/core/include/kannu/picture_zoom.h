#pragma once

namespace kannu {

// Where a view draws a shared screen's picture: whole, fitted and centred, until the person zooms
// into it. A picture whose size becomes empty, as between two screens, ends the zoom.
class PictureZoom {
public:
    static constexpr double maxLevel = 8;

    struct Size {
        double width = 0;
        double height = 0;

        bool isEmpty() const { return !(width > 0 && height > 0); }
        bool operator==(const Size&) const = default;
    };
    struct Point {
        double x = 0;
        double y = 0;

        bool operator==(const Point&) const = default;
    };
    // In the view's coordinates. Reaches past the view while zoomed.
    struct Rect {
        double x = 0;
        double y = 0;
        double width = 0;
        double height = 0;

        bool isEmpty() const { return !(width > 0 && height > 0); }
        bool operator==(const Rect&) const = default;
    };

    const Size& viewSize() const { return viewSize_; }
    void setViewSize(const Size& size);
    const Size& pictureSize() const { return pictureSize_; }
    void setPictureSize(const Size& size);
    const Rect& pictureRect() const { return pictureRect_; }
    // A pinch back to the whole picture seldom ends at 1 exactly.
    bool isZoomed() const { return level_ > 1.01; }

    // Keeps what is under the point where it is.
    void zoomBy(double factor, const Point& at);
    // By a mouse wheel's angle, 120 to a notch.
    void turnWheel(double angle, const Point& at);
    // One step around the middle of the view.
    void zoomIn();
    void zoomOut();
    // Moves the picture, by the view's pixels.
    void moveBy(const Point& distance);
    // Moves the view over the picture, by steps to the right and down.
    void step(int right, int down);
    void showWhole();

private:
    Point middle() const { return {viewSize_.width / 2, viewSize_.height / 2}; }
    void place(double level, const Point& centre);

    Size viewSize_;
    Size pictureSize_;
    // How many times the fitted size the picture is drawn at.
    double level_ = 1;
    // The point of the picture in the middle of the view, both sides of the picture being 1.
    Point centre_{0.5, 0.5};
    Rect pictureRect_;
};

}  // namespace kannu
