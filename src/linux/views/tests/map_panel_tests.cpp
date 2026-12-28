#include <QImage>
#include <QPointingDevice>
#include <QSettings>
#include <QThreadPool>
#include <QtTest/qtestmouse.h>
#include <QtTest/qtestwheel.h>

#include "kannu/models/location_map_model.h"
#include "kannu/models/location_shares_model.h"
#include "location_devices.h"
#include "picture_server.h"
#include "rooms_window.h"

// The map beside a chat, over fakes and a server of red pictures on this machine. ctest runs it
// once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::longName;
using test::PictureServer;

class MapPanel : public test::RoomsWindow {
protected:
    MapPanel() {
        people.add("alice", computer);
        QSettings(folder.filePath("map.ini"), QSettings::IniFormat)
            .setValue("map/pictures", server.address());
        pictures = std::make_unique<models::MapPictures>(
            folder.filePath("map"), folder.filePath("map.ini"),
            models::MapPictures::Timing{.rest = std::chrono::milliseconds(5),
                                        .retry = std::chrono::milliseconds(50),
                                        .longestRetry = std::chrono::milliseconds(200)});
    }
    ~MapPanel() override {
        object.reset();
        session.reset();
        QThreadPool::globalInstance()->waitForDone();
    }

    std::unique_ptr<models::SessionModel> makeSession() override {
        auto session = RoomsWindow::makeSession();
        session->setMap([this](const Account&, std::shared_ptr<ChatService>) {
            return people.make("alice", computer);
        }, pictures.get());
        return session;
    }

    // Opens the chat Family, whose newest message shows, and its map.
    void openMap(QSize size = {1200, 700}) {
        open(size);
        openChat("Family", "family");
        ASSERT_TRUE(eventually([&] { return button("Map") != nullptr; }));
        click(button("Map"));
        ASSERT_TRUE(eventually([&] { return map() != nullptr && says("Mia"); }));
    }
    static bool isMapButton(const QString& text) {
        return text == "Map" || text.startsWith("Map (");
    }
    // The first button on the screen that begins so.
    QQuickItem* button(const QString& text) const {
        for (QQuickItem* item : items([](auto* i) { return i->inherits("QQuickAbstractButton"); }))
            if (item->property("text").toString().startsWith(text)) return item;
        return nullptr;
    }
    void click(QQuickItem* item) {
        ASSERT_NE(item, nullptr);
        QTest::mouseClick(window, Qt::LeftButton, {}, middle(item));
    }
    static QPoint middle(const QQuickItem* item) {
        return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint();
    }
    QQuickItem* map() const {
        const auto found = items([](auto* i) {
            return QString::fromLatin1(i->metaObject()->className()).startsWith("PeopleMap_");
        });
        return found.empty() ? nullptr : found.front();
    }
    models::MapGround* ground() const {
        return map()->property("ground").value<models::MapGround*>();
    }
    // Where the person's mark is, from the map's corner.
    std::optional<QPointF> mark(const std::string& accountId) const {
        for (QQuickItem* item : items([&](auto* i) {
                 return i->property("place").isValid() &&
                        i->property("accountId").toString().toStdString() == accountId;
             }))
            return item->position();
        return std::nullopt;
    }
    bool isCircled(const std::string& accountId) const {
        const QString id = QString::fromStdString(accountId);
        for (QQuickItem* item : items([&](auto* i) {
                 return i->property("reach").isValid() &&
                        i->parentItem()->property("accountId").toString() == id;
             }))
            return item->width() > 0;
        return false;
    }
    QColor colour(QPointF onTheMap) const {
        const QImage drawn = window->grabWindow();
        return drawn.pixelColor(
            (map()->mapToScene(onTheMap) * drawn.devicePixelRatio()).toPoint());
    }

    test::LocationDevices people{{"family", "hiking"}, {"alice", "bob", "mia"}};
    const test::LocationDevices::Device computer{service};
    PictureServer server;
    std::unique_ptr<models::MapPictures> pictures;
};

TEST_F(MapPanel, theChatsButtonCountsWhoSharesAndOpensTheMap) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    open({1200, 700});
    openChat("Family", "family");
    ASSERT_TRUE(shows("Map (1)"));
    EXPECT_TRUE(people.relay->asked().empty());
    click(button("Map"));
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    EXPECT_TRUE(showsChat("family")) << "the chat is beside the map";
    EXPECT_TRUE(says("Just now"));
    EXPECT_TRUE(says("Does not share"));
    EXPECT_EQ(items([](auto* i) { return i->property("text") == "Does not share"; }).size(), 2u);
    EXPECT_EQ(*mark("mia"), ground()->at(60.17, 24.94));
    EXPECT_NEAR(mark("mia")->x(), map()->width() / 2, 1);

    mia->stop("family");
    EXPECT_TRUE(eventually([&] { return !mark("mia") && !says("Map (1)"); }));
    EXPECT_TRUE(shows("Nobody shares their location"));
}

TEST_F(MapPanel, thePicturesAreDrawnWithTheirSourceInSight) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    EXPECT_TRUE(eventually([&] { return colour({5, 60}) == QColor(Qt::red); }));
    EXPECT_EQ(colour({map()->width() - 60, map()->height() / 2 + 40}), QColor(Qt::red));
    for (const char* line : {"© OpenStreetMap contributors", "Report a map issue"}) {
        QQuickItem* found = button(line);
        ASSERT_NE(found, nullptr) << line;
        const QRectF at = found->mapRectToItem(map(), {0, 0, found->width(), found->height()});
        EXPECT_TRUE(QRectF(0, 0, map()->width(), map()->height()).contains(at));
        EXPECT_GT(at.left(), map()->width() / 2);
    }
    EXPECT_FALSE(says("The map did not load"));

    ground()->zoomIn();
    ground()->moveBy({40, 40});
    EXPECT_TRUE(eventually([&] { return colour({5, 60}) == QColor(Qt::red); }));
}

TEST_F(MapPanel, theFirstOpeningSaysWhoSeesTheArea) {
    openMap();
    ASSERT_TRUE(says("which sees the area you look at"));
    click(button("OK"));
    EXPECT_FALSE(says("which sees the area you look at"));
    EXPECT_TRUE(pictures->isExplained());
    click(button("Close the map"));
    ASSERT_TRUE(eventually([&] { return map() == nullptr; }));
    EXPECT_TRUE(eventually([&] { return isMapButton(focused()); })) << focused().toStdString();
    click(button("Map"));
    ASSERT_TRUE(eventually([&] { return map() != nullptr; }));
    EXPECT_FALSE(says("which sees the area you look at"));
}

TEST_F(MapPanel, withoutPicturesThePeopleAreStillThere) {
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.status = 503}; };
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    EXPECT_TRUE(shows("The map did not load"));
    EXPECT_TRUE(mark("mia").has_value());
    EXPECT_TRUE(shows(" m")) << "the scale";
    server.answer = [](const QByteArray&) {
        return PictureServer::Answer{.body = test::png(Qt::red)};
    };
    EXPECT_TRUE(eventually([&] { return !says("The map did not load"); }));
}

TEST_F(MapPanel, aPersonOnTheMapOrInTheListShowsTheirCircle) {
    const auto mia = people.phone("mia");
    const auto bob = people.phone("bob");
    mia->start("family", {}, people.at(60.17, 24.94));
    bob->start("family", {}, people.at(60.14, 24.99));
    openMap();
    ASSERT_TRUE(eventually([&] { return mark("mia") && mark("bob"); }));
    EXPECT_FALSE(isCircled("mia"));
    QTest::mouseClick(window, Qt::LeftButton, {}, map()->mapToScene(*mark("mia")).toPoint());
    EXPECT_TRUE(eventually([&] { return isCircled("mia"); }));
    EXPECT_FALSE(isCircled("bob"));
    EXPECT_FALSE(ground()->isMoved());

    // From the list the map goes there.
    ASSERT_TRUE(reach("Mia. Just now"));
    press(Qt::Key_Up);
    ASSERT_EQ(focused(), "Bob. Just now");
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return isCircled("bob"); }));
    EXPECT_FALSE(isCircled("mia"));
    EXPECT_NEAR(mark("bob")->x(), map()->width() / 2, 1);
    EXPECT_NEAR(mark("bob")->y(), map()->height() / 2, 1);
}

TEST_F(MapPanel, theKeysZoomMoveAndShowEveryone) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    map()->forceActiveFocus(Qt::TabFocusReason);
    const QPointF before = *mark("mia");
    const int metres = ground()->scaleMetres();
    press(Qt::Key_Minus);
    EXPECT_GT(ground()->scaleMetres(), metres);
    press(Qt::Key_Plus);
    press(Qt::Key_Right);
    EXPECT_LT(mark("mia")->x(), before.x());
    press(Qt::Key_Left);
    press(Qt::Key_Down);
    EXPECT_LT(mark("mia")->y(), before.y());
    press(Qt::Key_0);
    EXPECT_NEAR(mark("mia")->x(), before.x(), 1e-6);
    EXPECT_NEAR(mark("mia")->y(), before.y(), 1e-6);
}

TEST_F(MapPanel, theWheelZoomsAtThePointerAndTheMouseDrags) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    const QPointF pointer = *mark("mia") + QPointF(50, 60);
    const QPoint inWindow = map()->mapToScene(pointer).toPoint();
    QTest::wheelEvent(window, inWindow, {0, -120});
    const QPointF closer = *mark("mia");
    EXPECT_LT(std::abs(closer.x() - pointer.x()), 50);
    EXPECT_LT(std::abs(closer.y() - pointer.y()), 60);

    QTest::mousePress(window, Qt::LeftButton, {}, inWindow);
    for (int moved = 4; moved <= 60; moved += 4)
        QTest::mouseMove(window, inWindow + QPoint(moved, -moved / 2));
    QTest::mouseRelease(window, Qt::LeftButton, {}, inWindow + QPoint(60, -30));
    // The drag counts from where it was told apart from a click.
    EXPECT_GT(mark("mia")->x(), closer.x() + 30);
    EXPECT_LT(mark("mia")->y(), closer.y() - 10);

    QPointingDevice touchpad("touchpad", 7, QInputDevice::DeviceType::TouchPad,
                             QPointingDevice::PointerType::Finger,
                             QInputDevice::Capability::Position, 5, 0);
    const QPointF dragged = *mark("mia");
    QWheelEvent event(inWindow, window->mapToGlobal(QPointF(inWindow)), {}, {-80, 0}, Qt::NoButton,
                      {}, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &touchpad);
    QCoreApplication::sendEvent(window, &event);
    EXPECT_NEAR(mark("mia")->x(), dragged.x() - 10, 1e-6);
}

TEST_F(MapPanel, theButtonsZoomAndShowEveryone) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    EXPECT_FALSE(button("Show everyone")->isEnabled());
    const int metres = ground()->scaleMetres();
    for (int i = 0; i < 2; ++i) click(button("Farther"));
    EXPECT_GT(ground()->scaleMetres(), metres);
    EXPECT_TRUE(button("Show everyone")->isEnabled());
    click(button("Show everyone"));
    EXPECT_EQ(ground()->scaleMetres(), metres);
    click(button("Closer"));
    EXPECT_LE(ground()->scaleMetres(), metres);
}

TEST_F(MapPanel, stopEndsWhatThePhoneShares) {
    const auto phone = people.phone("alice");
    phone->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(shows("Your phone shares your location with this chat."));
    EXPECT_TRUE(mark("alice").has_value());
    click(button("Stop"));
    EXPECT_TRUE(eventually([&] { return !says("Your phone shares your location"); }));
    EXPECT_TRUE(eventually([&] { return phone->own().empty(); }));
    EXPECT_FALSE(says("may not have heard"));
}

TEST_F(MapPanel, aStopThatDidNotReachEveryoneSaysWhatStaysReadable) {
    const auto phone = people.phone("alice");
    phone->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(shows("Your phone shares your location with this chat."));
    service->setHoldsBack(true);
    click(button("Stop"));
    EXPECT_TRUE(shows("Your last position can stay readable to the group for up to a day."));
}

TEST_F(MapPanel, theMapOfAChatGoesWithTheChat) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return !people.relay->watched().empty(); }));
    QMetaObject::invokeMethod(
        items([](auto* i) {
            return QString::fromLatin1(i->metaObject()->className()).startsWith("ChatsView_");
        }).front(),
        "open", Q_ARG(QVariant, QString("hiking")));
    ASSERT_TRUE(eventually([&] { return showsChat("hiking"); }));
    EXPECT_EQ(map(), nullptr);
    EXPECT_TRUE(eventually([&] { return people.relay->watched().empty(); }));
}

TEST_F(MapPanel, inANarrowWindowTheMapTakesTheChatsPlace) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    openMap({360, 640});
    EXPECT_FALSE(showsChat("family"));
    EXPECT_FALSE(showsList());
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    for (QQuickItem* item : items([](auto* i) { return i->inherits("QQuickAbstractButton"); })) {
        const QRectF at = item->mapRectToScene({0, 0, item->width(), item->height()});
        EXPECT_GE(at.left(), 0) << textOf(item).toStdString();
        EXPECT_LE(at.right(), 360) << textOf(item).toStdString();
    }
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsChat("family"); }));
    EXPECT_EQ(map(), nullptr);
    EXPECT_TRUE(eventually([&] { return isMapButton(focused()); })) << focused().toStdString();
    press(Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return showsList(); }));
}

TEST_F(MapPanel, theMapCanBeUsedByKeyboardAlone) {
    const auto mia = people.phone("mia");
    mia->start("family", {}, people.at(60.17, 24.94));
    open({1200, 700});
    openChat("Family", "family");
    ASSERT_TRUE(shows("Map (1)"));
    ASSERT_TRUE(reach("Map (1)"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return mark("mia").has_value(); }));
    for (const char* stop : {"Closer", "Farther", "© OpenStreetMap contributors",
                             "Report a map issue", "Mia. Just now", "Close the map"})
        EXPECT_TRUE(reach(stop)) << stop;
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return map() == nullptr; }));
}

}  // namespace
}  // namespace kannu
