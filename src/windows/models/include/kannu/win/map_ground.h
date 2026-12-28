#pragma once

#include <memory>
#include <vector>

#include "kannu/map_place.h"
#include "kannu/win/map_pictures.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// Which part of the map the view shows, and its pictures. Every point is in the view's coordinates.
class MapGround final {
public:
    struct Drawn {
        MapPicture picture;
        MapPlace::Rect rect;
        std::shared_ptr<const MapImage> image;
    };

    static constexpr double maxScaleWidth = 100;

    // Without pictures the people are on a plain ground.
    explicit MapGround(std::shared_ptr<MapPictures> pictures);
    ~MapGround();
    MapGround(const MapGround&) = delete;
    MapGround& operator=(const MapGround&) = delete;

    // False until there is somebody to show.
    bool isPlaced() const { return place_.isPlaced(); }
    // Whether the person moved the map away from where it shows everyone.
    bool isMoved() const { return isMoved_; }
    bool canZoomIn() const { return place_.isPlaced() && place_.zoom() < MapPlace::maxZoom; }
    bool canZoomOut() const { return place_.isPlaced() && place_.zoom() > MapPlace::minZoom; }
    MapPlace::Scale scale() const { return place_.scale(maxScaleWidth); }
    const MapPlace::Size& viewSize() const { return place_.viewSize(); }
    void setViewSize(const MapPlace::Size& size);
    // How much of the view its buttons cover at the right edge. Everyone is shown clear of them
    // where the left edge has room to spare for that.
    void setButtonsWidth(double width);
    const std::shared_ptr<MapPictures>& pictures() const { return pictures_; }

    // Where the map is to show everyone, from where the person did not move it. Without a point
    // there is no map.
    void setPoints(const std::vector<MapPlace::Coordinate>& points);
    // The pictures that are here, in the order to draw them in.
    std::vector<Drawn> drawn() const;
    // Asks for no picture any more.
    void close();

    MapPlace::Point at(const MapPlace::Coordinate& point) const { return place_.at(point); }
    // How long so many metres are there.
    double length(double metres, double latitude) const { return place_.pixels(metres, latitude); }
    // Shows everyone again.
    void fit();
    void show(const MapPlace::Coordinate& point);
    void moveBy(const MapPlace::Point& distance);
    void zoomBy(double factor, const MapPlace::Point& at);
    // By a mouse wheel's angle.
    void turnWheel(double angle, const MapPlace::Point& at);
    void zoomIn();
    void zoomOut();
    void step(int right, int down);

    Signal<> placeChanged;
    // What drawn gives has changed.
    Signal<> drawnChanged;

private:
    template <typename Change>
    void change(Change change);
    template <typename Change>
    void move(Change change);
    void frame();

    const std::shared_ptr<MapPictures> pictures_;
    Signal<>::Connection arrived_ = 0;
    MapPlace place_;
    std::vector<MapPlace::Coordinate> points_;
    double buttonsWidth_ = 0;
    bool isMoved_ = false;
    bool isClosed_ = false;
};

}  // namespace kannu::win
