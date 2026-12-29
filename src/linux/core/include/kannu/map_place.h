#pragma once

#include <vector>

#include "kannu/picture_zoom.h"

namespace kannu {

// One of the square pictures that OpenStreetMap cuts the world into: 2^zoom to a side, counted from
// the top left.
struct MapPicture {
    static constexpr double side = 256;
    static constexpr int maxZoom = 19;

    int zoom = 0;
    int x = 0;
    int y = 0;

    auto operator<=>(const MapPicture&) const = default;
};

// Which part of the map a view shows, and which pictures that takes. src/docs/map.md, under Drawing
// the map, has the rules.
class MapPlace {
public:
    using Size = PictureZoom::Size;
    using Point = PictureZoom::Point;
    using Rect = PictureZoom::Rect;

    static constexpr double minZoom = 2;
    static constexpr double maxZoom = MapPicture::maxZoom;
    // The closest that the map goes by itself: a view of 360 pixels is some 430 m wide in Helsinki.
    static constexpr double maxFramedZoom = 16;
    // What frame leaves free on each side, for the marks of the people at the edge.
    static constexpr double margin = 48;

    // WGS 84 degrees.
    struct Coordinate {
        double latitude = 0;
        double longitude = 0;

        bool operator==(const Coordinate&) const = default;
    };
    struct Scale {
        int metres = 0;
        double width = 0;

        bool operator==(const Scale&) const = default;
    };
    struct Placed {
        MapPicture picture;
        Rect rect;

        bool operator==(const Placed&) const = default;
    };

    const Size& viewSize() const { return viewSize_; }
    void setViewSize(const Size& size);
    // False until frame or show had something to show, and nothing below does anything until then.
    bool isPlaced() const { return isPlaced_; }
    double zoom() const { return zoom_; }

    // Shows all of the points, at a whole zoom.
    void frame(const std::vector<Coordinate>& points);
    // Puts the point in the middle, at the zoom there is.
    void show(const Coordinate& point);
    // Keeps what is under the point where it is.
    void zoomBy(double factor, const Point& at);
    // By a mouse wheel's angle, 120 to a notch, which is one zoom.
    void turnWheel(double angle, const Point& at);
    // To the next whole zoom, around the middle of the view.
    void zoomIn();
    void zoomOut();
    // Moves the map, by the view's pixels.
    void moveBy(const Point& distance);
    // Moves the view over the map, by steps to the right and down.
    void step(int right, int down);

    // Where a point lies in the view's coordinates, also outside the view.
    Point at(const Coordinate& point) const;
    // How long so many metres are in the view, at a latitude.
    double pixels(double metres, double latitude) const;
    // The longest scale bar of 1, 2 or 5 times a power of ten that fits, for the view's middle.
    Scale scale(double maxWidth) const;
    // The pictures that cover the view, the middle ones first.
    std::vector<Placed> pictures() const;
    // Where a picture of any zoom lies.
    Rect rect(const MapPicture& picture) const;

    bool operator==(const MapPlace&) const = default;

private:
    // How many of the view's pixels the whole world is wide and high.
    double world() const;
    Point middle() const { return {viewSize_.width / 2, viewSize_.height / 2}; }
    void place(double zoom, const Point& centre);
    void zoomTo(double zoom, const Point& at);

    Size viewSize_;
    bool isPlaced_ = false;
    double zoom_ = minZoom;
    // The point of the world in the middle of the view, both sides of the world being 1.
    Point centre_{0.5, 0.5};
    // What to frame once the view has a size.
    std::vector<Coordinate> waiting_;
};

}  // namespace kannu
