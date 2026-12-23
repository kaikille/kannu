#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>
#include <QtTest/qtestwheel.h>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "kannu/models/voice_room_model.h"


// What the pointer and the keyboard do to a shared screen, in a window of the offscreen platform.
namespace kannu {
namespace {

using test::eventually;

// The view with a picture of 640 by 320 pixels, which fills it.
class SharedScreen : public ::testing::Test {
protected:
    void SetUp() override {
        service->setMembers({"alice", "mia"}, "group");
        voice.join("group");
        ASSERT_TRUE(eventually([&] { return voice.joinedGroupId() == "group"; }));
        GroupMessage join;
        join.id = "join";
        join.senderId = "mia";
        join.kind = CallSignal::join().kind();
        join.content = CallSignal::join().content("00000000000000b0");
        join.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
        service->pushEvent(GroupEvent{"alice", "group", join});
        ASSERT_TRUE(eventually([&] { return engine->offered().size() == 1; }));

        QQmlComponent component(&qml, "Kannu.Views", "SharedScreen");
        shared.reset(qobject_cast<QQuickItem*>(component.createWithInitialProperties(
            {{"voice", QVariant::fromValue(&voice)}, {"width", 400}, {"height", 200}})));
        ASSERT_TRUE(shared) << component.errorString().toStdString();
        window.resize(400, 200);
        shared->setParentItem(window.contentItem());
        window.show();
        window.requestActivate();
        for (QQuickItem* child : shared->childItems())
            if (child->inherits("kannu::views::ScreenView")) view = child;
        ASSERT_NE(view, nullptr);

        engine->reportScreen(true, engine->offered().front());
        engine->sendPicture(
            {640, 320, std::make_shared<std::vector<std::uint8_t>>(640 * 320 * 4, 0xff)},
            engine->offered().front());
        ASSERT_TRUE(eventually([&] { return rect() == whole; }));
    }

    QRectF rect() const { return view->property("pictureRect").toRectF(); }
    void key(Qt::Key key) { QTest::keyClick(&window, key); }

    const QRectF whole{0, 0, 400, 200};
    std::shared_ptr<test::FakeChatService> service = std::make_shared<test::FakeChatService>();
    std::shared_ptr<test::FakeCallEngine> engine = std::make_shared<test::FakeCallEngine>();
    models::VoiceRoomModel voice{test::testAccount("alice"), service, engine};
    QQmlEngine qml;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> shared;
    QQuickItem* view = nullptr;
};

TEST_F(SharedScreen, theWheelZoomsAtThePointerAndTheMouseDrags) {
    QTest::wheelEvent(&window, {100, 50}, {0, 120});
    EXPECT_EQ(rect(), QRectF(-25, -12.5, 500, 250));
    QTest::wheelEvent(&window, {100, 50}, {0, -120});
    EXPECT_EQ(rect(), whole);

    QTest::wheelEvent(&window, {200, 100}, {0, 480});
    const QRectF zoomed = rect();
    QTest::mousePress(&window, Qt::LeftButton, {}, {200, 100});
    for (int moved = 4; moved <= 60; moved += 4)
        QTest::mouseMove(&window, {200 + moved, 100 - moved / 2});
    QTest::mouseRelease(&window, Qt::LeftButton, {}, {260, 70});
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
    const auto pinch = [&](Qt::NativeGestureType type, qreal value) {
        const QPointF at(100, 50);
        QNativeGestureEvent event(type, &touchpad, 2, at, at, window.mapToGlobal(at), value, {});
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
        QTest::wheelEvent(&window, {100, 50}, pixels * 8, pixels, {}, phase);
    };
    scroll({0, -10}, Qt::ScrollBegin);
    scroll({-30, -10}, Qt::ScrollUpdate);
    scroll({-30, 0}, Qt::ScrollUpdate);
    EXPECT_NEAR(rect().x(), -160, 1e-6);
    EXPECT_NEAR(rect().y(), -70, 1e-6);
    EXPECT_NEAR(rect().width(), 800, 1e-6);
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
    QQuickItem* button = nullptr;
    for (QQuickItem* child : shared->childItems())
        if (child->property("text").toString() == "Whole picture") button = child;
    ASSERT_NE(button, nullptr);
    EXPECT_FALSE(button->isVisible());
    QTest::wheelEvent(&window, {200, 100}, {0, 360});
    EXPECT_TRUE(button->isVisible());
    const QPointF middle = button->mapToScene({button->width() / 2, button->height() / 2});
    QTest::mouseClick(&window, Qt::LeftButton, {}, middle.toPoint());
    EXPECT_EQ(rect(), whole);
    EXPECT_FALSE(button->isVisible());
}

}  // namespace
}  // namespace kannu
