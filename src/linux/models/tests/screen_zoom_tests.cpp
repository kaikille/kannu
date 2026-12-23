#include <gtest/gtest.h>

#include "kannu/models/screen_zoom.h"

namespace kannu::models {
namespace {

// A picture taller in shape than its view, so whole it leaves room at the view's sides.
struct Zoom : ScreenZoom {
    Zoom() {
        setViewSize({200, 100});
        setPictureSize({320, 200});
    }
    // The point of the picture under a point of the view, both sides of the picture being 1.
    QPointF under(const QPointF& at) const {
        return {(at.x() - pictureRect().x()) / pictureRect().width(),
                (at.y() - pictureRect().y()) / pictureRect().height()};
    }
};

void expectNear(const QPointF& point, const QPointF& expected) {
    EXPECT_NEAR(point.x(), expected.x(), 1e-9);
    EXPECT_NEAR(point.y(), expected.y(), 1e-9);
}

TEST(ScreenZoom, aPictureStartsWholeAndCentred) {
    Zoom zoom;
    EXPECT_EQ(zoom.pictureRect(), QRectF(20, 0, 160, 100));
    EXPECT_FALSE(zoom.isZoomed());
    zoom.setViewSize({100, 100});
    EXPECT_EQ(zoom.pictureRect(), QRectF(0, 18.75, 100, 62.5));
}

TEST(ScreenZoom, theWheelZoomsAroundThePointer) {
    Zoom zoom;
    const QPointF at(110, 40);
    // Until it is as wide as the view the picture stays in its middle.
    zoom.turnWheel(240, {100, 50});
    EXPECT_EQ(zoom.pictureRect().size(), QSizeF(250, 156.25));
    EXPECT_TRUE(zoom.isZoomed());
    const QPointF under = zoom.under(at);
    zoom.turnWheel(120, at);
    EXPECT_EQ(zoom.pictureRect().width(), 312.5);
    expectNear(zoom.under(at), under);

    zoom.turnWheel(-360, at);
    EXPECT_EQ(zoom.pictureRect(), QRectF(20, 0, 160, 100));
    EXPECT_FALSE(zoom.isZoomed());
}

TEST(ScreenZoom, itGoesFromTheWholePictureToEightTimesThat) {
    Zoom zoom;
    zoom.zoomBy(100, {100, 50});
    EXPECT_EQ(zoom.pictureRect().size(), QSizeF(1280, 800));
    zoom.zoomIn();
    EXPECT_EQ(zoom.pictureRect().size(), QSizeF(1280, 800));
    zoom.zoomBy(0.001, {0, 0});
    EXPECT_EQ(zoom.pictureRect(), QRectF(20, 0, 160, 100));
    zoom.zoomOut();
    EXPECT_EQ(zoom.pictureRect(), QRectF(20, 0, 160, 100));
}

TEST(ScreenZoom, noEdgeOfThePictureComesInsideTheView) {
    Zoom zoom;
    // Whole, there is nowhere to move it.
    zoom.moveBy({30, 30});
    EXPECT_EQ(zoom.pictureRect(), QRectF(20, 0, 160, 100));

    zoom.zoomBy(2, {100, 50});
    EXPECT_EQ(zoom.pictureRect(), QRectF(-60, -50, 320, 200));
    zoom.moveBy({10, -20});
    EXPECT_EQ(zoom.pictureRect(), QRectF(-50, -70, 320, 200));
    zoom.moveBy({1000, 1000});
    EXPECT_EQ(zoom.pictureRect().topLeft(), QPointF(0, 0));
    // What was asked for past the edge is not owed on the way back.
    zoom.moveBy({-10, -10});
    EXPECT_EQ(zoom.pictureRect().topLeft(), QPointF(-10, -10));
    zoom.moveBy({-1000, -1000});
    EXPECT_EQ(zoom.pictureRect().bottomRight(), QPointF(200, 100));

    // A picture narrower than the view stays in its middle.
    zoom.showWhole();
    zoom.zoomBy(1.2, {0, 0});
    EXPECT_EQ(zoom.pictureRect(), QRectF(4, 0, 192, 120));
}

TEST(ScreenZoom, theArrowKeysMoveTheViewByAnEighth) {
    Zoom zoom;
    zoom.zoomBy(4, {100, 50});
    const QPointF start = zoom.pictureRect().topLeft();
    zoom.step(1, 0);
    expectNear(zoom.pictureRect().topLeft(), start + QPointF(-25, 0));
    zoom.step(-1, 1);
    expectNear(zoom.pictureRect().topLeft(), start + QPointF(0, -12.5));
}

TEST(ScreenZoom, aZoomHoldsWhileItsScreenIsShown) {
    Zoom zoom;
    zoom.zoomBy(4, {100, 50});
    zoom.moveBy({-100, 40});
    const QPointF middle = zoom.under({100, 50});
    // The window and the shared screen may change size under it.
    zoom.setViewSize({400, 200});
    expectNear(zoom.under({200, 100}), middle);
    EXPECT_EQ(zoom.pictureRect().size(), QSizeF(1280, 800));
    zoom.setPictureSize({640, 400});
    expectNear(zoom.under({200, 100}), middle);

    // Another screen starts whole: no picture stands between the two.
    int changes = 0;
    QObject::connect(&zoom, &ScreenZoom::isZoomedChanged, [&] { ++changes; });
    zoom.setPictureSize({});
    EXPECT_EQ(zoom.pictureRect(), QRectF());
    zoom.setPictureSize({640, 400});
    EXPECT_EQ(zoom.pictureRect(), QRectF(40, 0, 320, 200));
    EXPECT_EQ(changes, 1);
}

// A touchpad tells either how many pixels it moved or, on X11, only by what angle.
TEST(ScreenZoom, twoFingersMoveByPixelsOrElseByTheAngle) {
    Zoom zoom;
    zoom.zoomBy(4, {100, 50});
    const QPointF before = zoom.pictureRect().topLeft();
    zoom.scroll({-10, 5}, {-800, 400});
    EXPECT_EQ(zoom.pictureRect().topLeft(), before + QPointF(-10, 5));
    zoom.scroll({}, {-80, 40});
    EXPECT_EQ(zoom.pictureRect().topLeft(), before + QPointF(-20, 10));
}

}  // namespace
}  // namespace kannu::models
