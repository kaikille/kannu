#pragma once

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QSizeF>

#include <vector>

#include "kannu/map_place.h"
#include "kannu/models/map_pictures.h"

namespace kannu::models {

// Which part of the map the view shows, and its pictures. Every point is in the view's coordinates.
class MapGround final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The map's model makes it")
    // False until there is somebody to show.
    Q_PROPERTY(bool isPlaced READ isPlaced NOTIFY placeChanged)
    // Rises with every change of the place, for what is bound to at and length.
    Q_PROPERTY(int revision READ revision NOTIFY placeChanged)
    // Whether the person moved the map away from where it shows everyone.
    Q_PROPERTY(bool isMoved READ isMoved NOTIFY placeChanged)
    Q_PROPERTY(bool canZoomIn READ canZoomIn NOTIFY placeChanged)
    Q_PROPERTY(bool canZoomOut READ canZoomOut NOTIFY placeChanged)
    Q_PROPERTY(int scaleMetres READ scaleMetres NOTIFY placeChanged)
    Q_PROPERTY(double scaleWidth READ scaleWidth NOTIFY placeChanged)
    Q_PROPERTY(QSizeF viewSize READ viewSize WRITE setViewSize NOTIFY placeChanged)
    // Null where the app gave none: the people are on a plain ground then.
    Q_PROPERTY(kannu::models::MapPictures* pictures READ pictures CONSTANT)

public:
    struct Drawn {
        MapPicture picture;
        QRectF rect;
        QImage image;
    };

    static constexpr double maxScaleWidth = 100;

    explicit MapGround(MapPictures* pictures, QObject* parent = nullptr);
    ~MapGround() override;

    bool isPlaced() const { return place_.isPlaced(); }
    int revision() const { return revision_; }
    bool isMoved() const { return isMoved_; }
    bool canZoomIn() const { return place_.isPlaced() && place_.zoom() < MapPlace::maxZoom; }
    bool canZoomOut() const { return place_.isPlaced() && place_.zoom() > MapPlace::minZoom; }
    int scaleMetres() const { return scale().metres; }
    double scaleWidth() const { return scale().width; }
    QSizeF viewSize() const;
    void setViewSize(const QSizeF& size);
    MapPictures* pictures() const { return pictures_; }

    // Where the map is to show everyone, from where the person did not move it. Without a point
    // there is no map.
    void setPoints(const std::vector<MapPlace::Coordinate>& points);
    // The pictures that are here, in the order to draw them in.
    std::vector<Drawn> drawn() const;
    // Asks for no picture any more.
    void close();

    Q_INVOKABLE QPointF at(double latitude, double longitude) const;
    // How long so many metres are there.
    Q_INVOKABLE double length(double metres, double latitude) const;
    // Shows everyone again.
    Q_INVOKABLE void fit();
    Q_INVOKABLE void show(double latitude, double longitude);
    Q_INVOKABLE void moveBy(QPointF distance);
    Q_INVOKABLE void zoomBy(double factor, QPointF at);
    // By a mouse wheel's angle.
    Q_INVOKABLE void turnWheel(double angle, QPointF at);
    // By two fingers on a touchpad: pixels, or without them an angle.
    Q_INVOKABLE void scroll(QPoint pixels, QPoint angle);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void step(int right, int down);

signals:
    void placeChanged();
    // What drawn gives has changed.
    void drawnChanged();

private:
    MapPlace::Scale scale() const { return place_.scale(maxScaleWidth); }
    template <typename Change>
    void change(Change change);
    template <typename Change>
    void move(Change change);

    const QPointer<MapPictures> pictures_;
    MapPlace place_;
    std::vector<MapPlace::Coordinate> points_;
    bool isMoved_ = false;
    bool isClosed_ = false;
    int revision_ = 0;
};

}  // namespace kannu::models
