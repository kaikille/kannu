#include <QGuiApplication>
#include <QtTest/qtestmouse.h>

#include "rooms_window.h"

// The screen a person watches in the room, in a window of its own and on the full screen.
namespace kannu {
namespace {

using test::eventually;
using test::longName;

class Watching : public test::RoomsWindow {
protected:
    void SetUp() override {
        open();
        joinRoom("hiking");
        letPeopleJoin();
        openChat(longName, "hiking");
    }

    // The window beside the app's own, null while there is none.
    static QQuickWindow* own() {
        for (QWindow* each : QGuiApplication::topLevelWindows())
            if (each->isVisible() && each->inherits("QQuickWindow") &&
                each->title().startsWith("Screen of "))
                return static_cast<QQuickWindow*>(each);
        return nullptr;
    }
    static QQuickItem* find(QQuickItem* in, const std::function<bool(QQuickItem*)>& fits) {
        if (!in->isVisible()) return nullptr;
        if (fits(in)) return in;
        for (QQuickItem* child : in->childItems())
            if (QQuickItem* found = find(child, fits)) return found;
        return nullptr;
    }
    static QQuickItem* picture(QQuickWindow* in) {
        return find(in->contentItem(),
                    [](QQuickItem* i) { return i->inherits("kannu::views::ScreenView"); });
    }
    static QPoint middle(QQuickItem* item) {
        return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint();
    }
    // Presses the button of that text on the picture, which shows once the pointer moves there.
    static void pressOnPicture(QQuickWindow* in, const QString& text) {
        QQuickItem* on = picture(in);
        ASSERT_NE(on, nullptr);
        QQuickItem* button = nullptr;
        for (int moved = 0; moved < 100 && !button; ++moved) {
            QTest::mouseMove(in, middle(on) + QPoint(moved % 7, 0));
            QCoreApplication::processEvents();
            button = find(in->contentItem(), [&](QQuickItem* i) {
                return i->inherits("QQuickAbstractButton") && i->property("text") == text;
            });
        }
        ASSERT_NE(button, nullptr) << text.toStdString();
        QCoreApplication::processEvents();
        QTest::mouseClick(in, Qt::LeftButton, {}, middle(button));
    }
    void openOwn() {
        pressOnPicture(window, "Show in its own window");
        ASSERT_TRUE(eventually([] { return own() != nullptr; }));
        own()->requestActivate();
        ASSERT_TRUE(eventually([] { return own()->isActive(); }));
    }
    KannuEnums::ScreenPlace place() const { return session->voiceRoom()->screenPlace(); }
};

TEST_F(Watching, noScreenShowsUntilItIsAskedFor) {
    QCoreApplication::processEvents();
    EXPECT_EQ(picture(window), nullptr);
    ASSERT_TRUE(reach("Watch screen"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return picture(window) != nullptr; }));
    EXPECT_TRUE(shows("Stop watching"));
    ASSERT_EQ(focused(), "Stop watching");
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return picture(window) == nullptr; }));
}

TEST_F(Watching, itsOwnWindowTakesThePictureOutOfTheRoomAndGivesItBack) {
    watch("mia");
    ASSERT_TRUE(eventually([&] { return picture(window) != nullptr; }));
    openOwn();
    EXPECT_EQ(own()->title(), "Screen of Mia");
    EXPECT_EQ(own()->visibility(), QWindow::Windowed);
    EXPECT_NE(picture(own()), nullptr);
    EXPECT_EQ(picture(window), nullptr);
    EXPECT_TRUE(says("The screen of Mia is shown in its own window."));
    // The zoom keys work there at once.
    ASSERT_NE(own()->activeFocusItem(), nullptr);
    EXPECT_EQ(textOf(own()->activeFocusItem()), "Screen of Mia");

    window->requestActivate();
    ASSERT_TRUE(eventually([&] { return window->isActive(); }));
    ASSERT_TRUE(reach("Show it here"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return own() == nullptr && picture(window) != nullptr; }));
    EXPECT_FALSE(says("is shown in its own window"));
}

TEST_F(Watching, closingItsWindowPutsThePictureBackInTheRoom) {
    watch("mia");
    openOwn();
    own()->close();
    EXPECT_TRUE(eventually([&] { return own() == nullptr && picture(window) != nullptr; }));
    EXPECT_TRUE(session->voiceRoom()->isWatching());
}

TEST_F(Watching, itsButtonPutsThePictureBackInTheRoomToo) {
    watch("mia");
    openOwn();
    pressOnPicture(own(), "Show in the room");
    EXPECT_TRUE(eventually([&] { return own() == nullptr && picture(window) != nullptr; }));
}

TEST_F(Watching, theFullScreenGoesBackToWhereThePictureWas) {
    watch("mia");
    pressOnPicture(window, "Full screen");
    ASSERT_TRUE(eventually([] { return own() != nullptr; }));
    EXPECT_EQ(own()->visibility(), QWindow::FullScreen);
    EXPECT_EQ(picture(window), nullptr);
    EXPECT_TRUE(says("The screen of Mia is shown on the full screen."));
    own()->requestActivate();
    ASSERT_TRUE(eventually([] { return own()->isActive(); }));
    QTest::keyClick(own(), Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return own() == nullptr && picture(window) != nullptr; }));

    openOwn();
    pressOnPicture(own(), "Full screen");
    ASSERT_TRUE(eventually([] { return own()->visibility() == QWindow::FullScreen; }));
    pressOnPicture(own(), "Leave the full screen");
    EXPECT_TRUE(eventually([] { return own() && own()->visibility() == QWindow::Windowed; }));
    // Escape is for the full screen alone.
    QTest::keyClick(own(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    EXPECT_EQ(place(), KannuEnums::ScreenPlace::OwnWindow);
}

TEST_F(Watching, onlyThePictureIsLeftOnTheFullScreenOnceTheMouseRests) {
    const auto buttons = [] {
        QStringList texts;
        find(own()->contentItem(), [&](QQuickItem* i) {
            if (i->inherits("QQuickAbstractButton")) texts << i->property("text").toString();
            return false;
        });
        return texts;
    };
    const auto isBare = [&] {
        return own()->cursor().shape() == Qt::BlankCursor && buttons().isEmpty();
    };
    watch("mia");
    openOwn();
    pressOnPicture(own(), "Full screen");
    ASSERT_TRUE(eventually([] { return own()->visibility() == QWindow::FullScreen; }));
    QTest::mouseMove(own(), middle(picture(own())));
    EXPECT_FALSE(isBare());
    EXPECT_TRUE(eventually(isBare));
    QTest::mouseMove(own(), {30, 30});
    EXPECT_TRUE(eventually([&] { return own()->cursor().shape() == Qt::ArrowCursor; }));
    EXPECT_EQ(buttons(), QStringList("Leave the full screen"));
}

TEST_F(Watching, aDoubleClickGoesToTheFullScreenAndBack) {
    watch("mia");
    ASSERT_TRUE(eventually([&] { return picture(window) != nullptr; }));
    QCoreApplication::processEvents();
    const auto doubleClick = [](QQuickWindow* in) {
        const QPoint at = middle(picture(in));
        QTest::mouseClick(in, Qt::LeftButton, {}, at);
        QTest::mouseDClick(in, Qt::LeftButton, {}, at);
    };
    doubleClick(window);
    ASSERT_TRUE(eventually([] { return own() && own()->visibility() == QWindow::FullScreen; }));
    doubleClick(own());
    EXPECT_TRUE(eventually([&] { return own() == nullptr && picture(window) != nullptr; }));
}

TEST_F(Watching, itsWindowStaysAsAnotherChatIsOpened) {
    watch("mia");
    openOwn();
    window->requestActivate();
    ASSERT_TRUE(eventually([&] { return window->isActive(); }));
    openChat("Family", "family");
    EXPECT_NE(own(), nullptr);
    EXPECT_NE(picture(own()), nullptr);
}

TEST_F(Watching, itsWindowGoesWithTheWatchingAndTheNextScreenShowsInTheRoom) {
    watch("mia");
    openOwn();
    // Leaves the room, which ends the watching at once.
    signal("mia", CallSignal::leave());
    EXPECT_TRUE(eventually([] { return own() == nullptr; }));
    EXPECT_EQ(place(), KannuEnums::ScreenPlace::Room);
    watch("zoe");
    EXPECT_TRUE(eventually([&] { return picture(window) != nullptr; }));
    EXPECT_EQ(own(), nullptr);
}

TEST_F(Watching, anotherPersonsScreenShowsInTheSameWindow) {
    watch("mia");
    openOwn();
    watch("zoe");
    EXPECT_TRUE(eventually([] { return own() && own()->title() == "Screen of Zoe"; }));
    EXPECT_EQ(place(), KannuEnums::ScreenPlace::OwnWindow);
}

TEST_F(Watching, theKeysThatMuteAndDeafenWorkInItsWindow) {
    watch("mia");
    openOwn();
    auto* voice = session->voiceRoom();
    QTest::keyClick(own(), Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_TRUE(eventually([&] { return voice->isMuted(); }));
    QTest::keyClick(own(), Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_TRUE(eventually([&] { return voice->isDeafened(); }));
}

TEST_F(Watching, itsWindowClosesWithTheApp) {
    watch("mia");
    openOwn();
    window->close();
    // At once, not only when the room is left.
    EXPECT_EQ(place(), KannuEnums::ScreenPlace::Room);
    EXPECT_TRUE(eventually([] { return own() == nullptr; }));
}

}  // namespace
}  // namespace kannu
