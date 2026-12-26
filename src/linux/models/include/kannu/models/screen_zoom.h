#pragma once

#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QtQml/qqmlregistration.h>

#include <functional>

#include "kannu/picture_zoom.h"

namespace kannu::models {

// kannu_core's PictureZoom for a view.
class ScreenZoom : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QSizeF viewSize READ viewSize WRITE setViewSize NOTIFY viewSizeChanged)
    Q_PROPERTY(QSizeF pictureSize READ pictureSize WRITE setPictureSize NOTIFY pictureSizeChanged)
    // In the view's coordinates. Reaches past the view while zoomed.
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY pictureRectChanged)
    Q_PROPERTY(bool isZoomed READ isZoomed NOTIFY isZoomedChanged)

public:
    static constexpr qreal maxLevel = PictureZoom::maxLevel;

    explicit ScreenZoom(QObject* parent = nullptr);

    QSizeF viewSize() const { return {zoom_.viewSize().width, zoom_.viewSize().height}; }
    void setViewSize(const QSizeF& size);
    QSizeF pictureSize() const { return {zoom_.pictureSize().width, zoom_.pictureSize().height}; }
    void setPictureSize(const QSizeF& size);
    QRectF pictureRect() const;
    bool isZoomed() const { return zoom_.isZoomed(); }

    // Keeps what is under the point where it is.
    Q_INVOKABLE void zoomBy(qreal factor, const QPointF& at);
    // By a mouse wheel's angle, 120 to a notch.
    Q_INVOKABLE void turnWheel(qreal angle, const QPointF& at);
    // One step around the middle of the view.
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    // Moves the picture, by the view's pixels.
    Q_INVOKABLE void moveBy(const QPointF& distance);
    // The same by a touchpad's two fingers, in pixels or, where the system tells none as on X11,
    // by the angle.
    Q_INVOKABLE void scroll(const QPoint& pixels, const QPoint& angle);
    // Moves the view over the picture, by steps to the right and down.
    Q_INVOKABLE void step(int right, int down);
    Q_INVOKABLE void showWhole();

signals:
    void viewSizeChanged();
    void pictureSizeChanged();
    void pictureRectChanged();
    void isZoomedChanged();

private:
    // Tells what a change of the zoom changed for the view.
    void change(const std::function<void()>& how);

    PictureZoom zoom_;
};

}  // namespace kannu::models
