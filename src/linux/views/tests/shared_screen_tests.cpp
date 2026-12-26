#include <gtest/gtest.h>

#include <QAccessible>
#include <QCoreApplication>
#include <QImage>
#include <QPointingDevice>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>
#include <QtTest/qtestwheel.h>

#include "voice_room_scene.h"

// What the pointer and the keyboard do to a shared screen, in a window of the offscreen platform.
namespace kannu {
namespace {

using test::eventually;

// The view away from the window's corner, with a picture of 640 by 320 pixels, which fills it.
// The picture is red with a green right half.
class SharedScreen : public test::VoiceRoomScene {
protected:
    void SetUp() override {
        VoiceRoomScene::SetUp();
        link = join("mia");
        window.resize(500, 300);
        shared = make("SharedScreen",
                      {{"x", corner.x()}, {"y", corner.y()}, {"width", 400}, {"height", 200}});
        ASSERT_TRUE(shared);
        for (QQuickItem* child : shared->childItems())
            if (child->inherits("kannu::views::ScreenView")) view = child;
        ASSERT_NE(view, nullptr);

        auto pixels = std::make_shared<std::vector<std::uint8_t>>();
        for (int i = 0; i < 640 * 320; ++i) {
            const bool isRight = i % 640 >= 320;
            pixels->insert(pixels->end(), {0, std::uint8_t(isRight ? 255 : 0),
                                           std::uint8_t(isRight ? 0 : 255), 255});
        }
        engine->reportScreen(true, link);
        watch("mia");
        engine->sendPicture({640, 320, pixels}, link);
        ASSERT_TRUE(eventually([&] { return rect() == whole; }));
    }

    QRectF rect() const { return view->property("pictureRect").toRectF(); }
    void key(Qt::Key key) { QTest::keyClick(&window, key); }
    QPoint at(int x, int y) const { return corner + QPoint(x, y); }

    // What is on the picture with that text, null while it is out of sight.
    QQuickItem* showing(const QString& text) const { return showing(shared.get(), text); }
    static QQuickItem* showing(QQuickItem* in, const QString& text) {
        for (QQuickItem* child : in->childItems()) {
            if (child->isVisible() && child->property("text").toString() == text) return child;
            if (QQuickItem* found = showing(child, text)) return found;
        }
        return nullptr;
    }

    std::string link;
    const QPoint corner{60, 40};
    const QRectF whole{0, 0, 400, 200};
    std::unique_ptr<QQuickItem> shared;
    QQuickItem* view = nullptr;
};

TEST_F(SharedScreen, thePictureIsDrawnWhereTheZoomPutsIt) {
    const auto isDrawn = [&](int greenFrom) {
        const QImage drawn = window.grabWindow();
        const auto colour = [&](int x) {
            return drawn.pixelColor(at(x, 100) * drawn.devicePixelRatio());
        };
        return colour(greenFrom - 4) == QColor(255, 0, 0) &&
               colour(greenFrom + 4) == QColor(0, 255, 0);
    };
    EXPECT_TRUE(eventually([&] { return isDrawn(200); }));
    shared->forceActiveFocus(Qt::TabFocusReason);
    key(Qt::Key_Plus);
    key(Qt::Key_Right);
    EXPECT_EQ(rect(), QRectF(-100, -25, 500, 250));
    EXPECT_TRUE(eventually([&] { return isDrawn(150); }));
}

TEST_F(SharedScreen, theWheelZoomsAtThePointerAndTheMouseDrags) {
    QTest::wheelEvent(&window, at(100, 50), {0, 120});
    EXPECT_EQ(rect(), QRectF(-25, -12.5, 500, 250));
    QTest::wheelEvent(&window, at(100, 50), {0, -120});
    EXPECT_EQ(rect(), whole);

    QTest::wheelEvent(&window, at(200, 100), {0, 480});
    const QRectF zoomed = rect();
    QTest::mousePress(&window, Qt::LeftButton, {}, at(200, 100));
    for (int moved = 4; moved <= 60; moved += 4)
        QTest::mouseMove(&window, at(200 + moved, 100 - moved / 2));
    EXPECT_EQ(window.cursor().shape(), Qt::ClosedHandCursor);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, at(260, 70));
    EXPECT_EQ(window.cursor().shape(), Qt::ArrowCursor);
    EXPECT_EQ(rect().size(), zoomed.size());
    // The drag counts from where it was told apart from a click.
    EXPECT_GT(rect().x(), zoomed.x() + 30);
    EXPECT_LE(rect().x(), zoomed.x() + 60);
    EXPECT_LT(rect().y(), zoomed.y() - 10);
}

TEST_F(SharedScreen, aTouchpadPinchesAndScrollsWithTwoFingers) {
    QPointingDevice touchpad("touchpad", 7, QInputDevice::DeviceType::TouchPad,
                             QPointingDevice::PointerType::Finger,
                             QInputDevice::Capability::Position, 5, 0);
    const QPointF fingers = at(100, 50);
    const auto pinch = [&](Qt::NativeGestureType type, qreal value) {
        QNativeGestureEvent event(type, &touchpad, 2, fingers, fingers,
                                  window.mapToGlobal(fingers), value, {});
        QCoreApplication::sendEvent(&window, &event);
    };
    pinch(Qt::BeginNativeGesture, 0);
    pinch(Qt::ZoomNativeGesture, 0.5);
    pinch(Qt::ZoomNativeGesture, 1.0 / 3);
    EXPECT_NEAR(rect().width(), 800, 1e-6);
    EXPECT_NEAR(rect().x(), -100, 1e-6);
    EXPECT_NEAR(rect().y(), -50, 1e-6);
    pinch(Qt::EndNativeGesture, 0);

    const auto scroll = [&](QPoint pixels, Qt::ScrollPhase phase) {
        QTest::wheelEvent(&window, fingers, pixels * 8, pixels, {}, phase);
    };
    scroll({0, -10}, Qt::ScrollBegin);
    scroll({-30, -10}, Qt::ScrollUpdate);
    scroll({-30, 0}, Qt::ScrollUpdate);
    EXPECT_NEAR(rect().x(), -160, 1e-6);
    EXPECT_NEAR(rect().y(), -70, 1e-6);
    EXPECT_NEAR(rect().width(), 800, 1e-6);

    // As X11 tells it: no phase and no pixels, from a device that is a touchpad.
    const auto turn = [&](QPoint angle) {
        QWheelEvent event(fingers, window.mapToGlobal(fingers), {}, angle, Qt::NoButton, {},
                          Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(&window, &event);
    };
    turn({0, -80});
    turn({-80, 0});
    EXPECT_NEAR(rect().x(), -170, 1e-6);
    EXPECT_NEAR(rect().y(), -80, 1e-6);
    EXPECT_NEAR(rect().width(), 800, 1e-6);
}

TEST_F(SharedScreen, theButtonForTheWholePictureHandsTheKeyboardToThePicture) {
    // What the keyboard would go on to otherwise.
    const auto after = add("VoiceRoomControls", {{"voice", QVariant::fromValue(&voice)}});
    shared->forceActiveFocus(Qt::TabFocusReason);
    key(Qt::Key_Plus);
    key(Qt::Key_Tab);
    ASSERT_EQ(window.activeFocusItem()->property("text"), "Whole picture");
    key(Qt::Key_Space);
    EXPECT_EQ(rect(), whole);
    EXPECT_TRUE(shared->hasActiveFocus());
    key(Qt::Key_Plus);
    EXPECT_EQ(rect(), QRectF(-50, -25, 500, 250));
}

TEST_F(SharedScreen, aScreenReaderHearsWhoseScreenItIs) {
    QAccessibleInterface* read = QAccessible::queryAccessibleInterface(shared.get());
    ASSERT_NE(read, nullptr);
    EXPECT_EQ(read->text(QAccessible::Name), "Screen of Mia");
}

TEST_F(SharedScreen, theKeysZoomMoveAndShowTheWholePicture) {
    QTest::keyClick(&window, Qt::Key_Plus);
    EXPECT_EQ(rect(), whole) << "the keys act before the picture has the keyboard";
    QTest::keyClick(&window, Qt::Key_Tab);
    ASSERT_TRUE(shared->hasActiveFocus());
    key(Qt::Key_Plus);
    EXPECT_EQ(rect(), QRectF(-50, -25, 500, 250));
    key(Qt::Key_Right);
    EXPECT_EQ(rect(), QRectF(-100, -25, 500, 250));
    key(Qt::Key_Left);
    key(Qt::Key_Down);
    EXPECT_EQ(rect(), QRectF(-50, -50, 500, 250));
    key(Qt::Key_Up);
    EXPECT_EQ(rect(), QRectF(-50, -25, 500, 250));
    key(Qt::Key_Plus);
    key(Qt::Key_Minus);
    EXPECT_EQ(rect(), QRectF(-50, -25, 500, 250));
    key(Qt::Key_0);
    EXPECT_EQ(rect(), whole);
}

TEST_F(SharedScreen, aButtonShowsTheWholePictureWhileItIsZoomed) {
    QTest::mouseMove(&window, at(200, 100));
    ASSERT_TRUE(eventually([&] { return showing("Full screen") != nullptr; }));
    EXPECT_EQ(showing("Whole picture"), nullptr);
    QTest::wheelEvent(&window, {200, 100}, {0, 360});
    QQuickItem* whole = showing("Whole picture");
    ASSERT_NE(whole, nullptr);
    // The row gives it its place in the next frame.
    ASSERT_TRUE(eventually([&] {
        const QQuickItem* next = showing("Show in its own window");
        return next && next->x() >= whole->x() + whole->width();
    }));
    const QPointF middle = whole->mapToScene({whole->width() / 2, whole->height() / 2});
    QTest::mouseClick(&window, Qt::LeftButton, {}, middle.toPoint());
    EXPECT_EQ(rect(), this->whole);
    EXPECT_EQ(showing("Whole picture"), nullptr);
}

TEST_F(SharedScreen, theButtonsShowWhileThePointerOrTheKeyboardIsUsed) {
    EXPECT_EQ(showing("Full screen"), nullptr);
    QTest::mouseMove(&window, at(200, 100));
    QTest::mouseMove(&window, at(210, 100));
    ASSERT_TRUE(eventually([&] { return showing("Full screen") != nullptr; }));
    EXPECT_NE(showing("Show in its own window"), nullptr);
    EXPECT_TRUE(eventually([&] { return showing("Full screen") == nullptr; }));
    // The pointer hides with them on the full screen alone.
    EXPECT_EQ(window.cursor().shape(), Qt::ArrowCursor);

    QTest::keyClick(&window, Qt::Key_Tab);
    ASSERT_TRUE(shared->hasActiveFocus());
    EXPECT_NE(showing("Full screen"), nullptr);
    ASSERT_TRUE(eventually([&] { return showing("Full screen") == nullptr; }));
    ASSERT_TRUE(shared->hasActiveFocus());
    key(Qt::Key_0);
    EXPECT_NE(showing("Full screen"), nullptr);
    key(Qt::Key_Tab);
    ASSERT_EQ(window.activeFocusItem()->property("text"), "Show in its own window");
    // Longer than they show by themselves.
    QTest::qWait(3500);
    EXPECT_NE(showing("Full screen"), nullptr);
    EXPECT_EQ(window.activeFocusItem()->property("text"), "Show in its own window");
}

TEST_F(SharedScreen, aTextSaysThatNoPictureComes) {
    const QString text = "No picture comes right now.";
    EXPECT_EQ(showing(text), nullptr);
    engine->report(CallLinkState::connecting, link);
    engine->reportScreen(false, link);
    EXPECT_TRUE(eventually([&] { return showing(text) != nullptr; }));
    engine->reportScreen(true, link);
    EXPECT_TRUE(eventually([&] { return showing(text) == nullptr; }));
}

}  // namespace
}  // namespace kannu
