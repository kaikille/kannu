#pragma once

#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QtQml/qqmlregistration.h>

namespace kannu::models {

// Where a view draws a shared screen's picture: whole, fitted and centred, until the person
// zooms into it. A picture whose size becomes empty, as between two screens, ends the zoom.
class ScreenZoom : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QSizeF viewSize READ viewSize WRITE setViewSize NOTIFY viewSizeChanged)
    Q_PROPERTY(QSizeF pictureSize READ pictureSize WRITE setPictureSize NOTIFY pictureSizeChanged)
    // In the view's coordinates. Reaches past the view while zoomed.
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY pictureRectChanged)
    Q_PROPERTY(bool isZoomed READ isZoomed NOTIFY isZoomedChanged)

public:
    static constexpr qreal maxLevel = 8;

    explicit ScreenZoom(QObject* parent = nullptr);

    QSizeF viewSize() const { return viewSize_; }
    void setViewSize(const QSizeF& size);
    QSizeF pictureSize() const { return pictureSize_; }
    void setPictureSize(const QSizeF& size);
    QRectF pictureRect() const { return pictureRect_; }
    // A pinch back to the whole picture seldom ends at 1 exactly.
    bool isZoomed() const { return level_ > 1.01; }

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
    QPointF middle() const;
    void place(qreal level, const QPointF& centre);

    QSizeF viewSize_;
    QSizeF pictureSize_;
    // How many times the fitted size the picture is drawn at.
    qreal level_ = 1;
    // The point of the picture in the middle of the view, both sides of the picture being 1.
    QPointF centre_{0.5, 0.5};
    QRectF pictureRect_;
};

}  // namespace kannu::models
