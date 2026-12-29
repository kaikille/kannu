#include <gtest/gtest.h>

#include <QSettings>
#include <QTemporaryDir>

#include <memory>
#include <set>

#include "eventually.h"
#include "kannu/models/map_ground.h"
#include "picture_server.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::PictureServer;
using test::png;

// A view of 400 by 300 over a server of pictures on this machine.
class MapGroundTest : public ::testing::Test {
protected:
    MapGroundTest() {
        QSettings(folder.filePath("map.ini"), QSettings::IniFormat)
            .setValue("map/pictures", server.address());
        pictures = std::make_unique<MapPictures>(
            folder.filePath("map"), folder.filePath("map.ini"),
            MapPictures::Timing{.rest = 5ms, .retry = 50ms, .longestRetry = 200ms});
        ground = std::make_unique<MapGround>(pictures.get());
        ground->setViewSize({400, 300});
        QObject::connect(ground.get(), &MapGround::placeChanged, [this] { ++moves; });
    }

    // Whether the pictures of one zoom cover the view.
    bool isCovered() const {
        double area = 0;
        std::set<int> zooms;
        for (const auto& each : ground->drawn()) {
            const QRectF seen = each.rect & QRectF(0, 0, 400, 300);
            area += seen.width() * seen.height();
            zooms.insert(each.picture.zoom);
        }
        return zooms.size() == 1 && std::abs(area - 400 * 300) < 1;
    }

    static constexpr MapPlace::Coordinate station{60.17, 24.94};
    static constexpr MapPlace::Coordinate island{60.14, 24.99};
    QTemporaryDir folder;
    PictureServer server;
    std::unique_ptr<MapPictures> pictures;
    std::unique_ptr<MapGround> ground;
    int moves = 0;
};

TEST_F(MapGroundTest, thereIsNoMapWithoutAPoint) {
    EXPECT_FALSE(ground->isPlaced());
    EXPECT_FALSE(ground->canZoomIn());
    EXPECT_FALSE(ground->canZoomOut());
    ground->zoomIn();
    ground->moveBy({10, 10});
    ground->show(60.17, 24.94);
    ground->fit();
    EXPECT_FALSE(ground->isPlaced());
    EXPECT_TRUE(ground->drawn().empty());
    EXPECT_TRUE(server.requests.empty());

    ground->setPoints({station});
    EXPECT_TRUE(ground->isPlaced());
    EXPECT_GT(ground->scaleMetres(), 0);
    EXPECT_LE(ground->scaleWidth(), MapGround::maxScaleWidth);
    ground->setPoints({});
    EXPECT_FALSE(ground->isPlaced());
}

TEST_F(MapGroundTest, thePicturesOfTheViewAreAskedForAndDrawn) {
    int drawings = 0;
    QObject::connect(ground.get(), &MapGround::drawnChanged, [&] { ++drawings; });
    ground->setPoints({station});
    ASSERT_TRUE(eventually([&] { return isCovered(); }));
    EXPECT_GT(drawings, 1);
    const std::size_t asked = server.requests.size();

    // Until those of the next zoom are here, these stand in for them.
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.isHeld = true}; };
    ground->zoomIn();
    ASSERT_TRUE(eventually([&] { return server.requests.size() > asked; }));
    EXPECT_TRUE(isCovered());
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::green)}; };
    server.release();
    ASSERT_TRUE(eventually([&] {
        return isCovered() && ground->drawn().front().image.pixelColor(5, 5) == QColor(Qt::green);
    }));
}

TEST_F(MapGroundTest, itShowsEveryoneUntilThePersonMovesIt) {
    ground->setPoints({station});
    EXPECT_NEAR(ground->at(60.17, 24.94).x(), 200, 1);
    ground->setPoints({station, island});
    const QRectF view(0, 0, 400, 300);
    EXPECT_TRUE(view.contains(ground->at(60.17, 24.94)));
    EXPECT_TRUE(view.contains(ground->at(60.14, 24.99)));
    ground->setViewSize({200, 200});
    EXPECT_TRUE(QRectF(0, 0, 200, 200).contains(ground->at(60.14, 24.99)));
    ground->setViewSize({400, 300});
    EXPECT_FALSE(ground->isMoved());

    ground->moveBy({30, 0});
    EXPECT_TRUE(ground->isMoved());
    const QPointF at = ground->at(60.17, 24.94);
    ground->setPoints({station});
    EXPECT_EQ(ground->at(60.17, 24.94), at);
    ground->fit();
    EXPECT_FALSE(ground->isMoved());
    EXPECT_NEAR(ground->at(60.17, 24.94).x(), 200, 1);
}

TEST_F(MapGroundTest, whatChangesNothingSaysNothing) {
    ground->setPoints({station});
    EXPECT_EQ(moves, 1);
    const int revision = ground->revision();
    ground->setPoints({station});
    ground->setViewSize({400, 300});
    ground->moveBy({0, 0});
    ground->fit();
    EXPECT_EQ(moves, 1);
    EXPECT_EQ(ground->revision(), revision);
    EXPECT_FALSE(ground->isMoved());
    while (ground->canZoomIn()) ground->zoomIn();
    const int before = moves;
    ground->zoomIn();
    EXPECT_EQ(moves, before);
}

TEST_F(MapGroundTest, aTouchpadMovesItByPixelsOrByAnAngle) {
    ground->setPoints({station});
    const QPointF before = ground->at(60.17, 24.94);
    ground->scroll({-20, 10}, {-160, 80});
    EXPECT_NEAR(ground->at(60.17, 24.94).x(), before.x() - 20, 1e-6);
    ground->scroll({}, {80, 0});
    EXPECT_NEAR(ground->at(60.17, 24.94).x(), before.x() - 10, 1e-6);
    EXPECT_NEAR(ground->at(60.17, 24.94).y(), before.y() + 10, 1e-6);
}

TEST_F(MapGroundTest, aClosedMapAsksForNothing) {
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.isHeld = true}; };
    ground->setPoints({station});
    ASSERT_TRUE(eventually([&] { return server.open() > 0; }));
    ground->close();
    EXPECT_TRUE(eventually([&] { return server.open() == 0; }));
    const std::size_t asked = server.requests.size();
    ground->zoomIn();
    ground->setPoints({island});
    EXPECT_TRUE(ground->drawn().empty());
    EXPECT_EQ(server.requests.size(), asked);
}

TEST(MapGround, withoutPicturesThePeopleAreOnAPlainGround) {
    MapGround ground(nullptr);
    ground.setViewSize({400, 300});
    ground.setPoints({{60.17, 24.94}});
    EXPECT_TRUE(ground.isPlaced());
    EXPECT_NEAR(ground.at(60.17, 24.94).x(), 200, 1);
    EXPECT_TRUE(ground.drawn().empty());
    ground.close();
}

}  // namespace
}  // namespace kannu::models
