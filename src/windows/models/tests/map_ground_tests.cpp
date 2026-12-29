#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <set>

#include "kannu/win/map_ground.h"
#include "memory_picture_server.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using test::MemoryPictureServer;

bool isWithin(const MapPlace::Point& point, double width, double height) {
    return point.x >= 0 && point.x <= width && point.y >= 0 && point.y <= height;
}

// A view of 400 by 300 over a server of pictures in memory.
class MapGroundTest : public ::testing::Test {
protected:
    MapGroundTest() {
        ground->setViewSize({400, 300});
        ground->placeChanged.connect([this] { ++moves; });
    }

    // Whether the pictures of one zoom cover the view.
    bool isCovered() const {
        double area = 0;
        std::set<int> zooms;
        for (const auto& each : ground->drawn()) {
            const auto& rect = each.rect;
            const double width = std::min(rect.x + rect.width, 400.0) - std::max(rect.x, 0.0);
            const double height = std::min(rect.y + rect.height, 300.0) - std::max(rect.y, 0.0);
            area += std::max(width, 0.0) * std::max(height, 0.0);
            zooms.insert(each.picture.zoom);
        }
        return zooms.size() == 1 && std::abs(area - 400 * 300) < 1;
    }
    bool eventually(const std::function<bool()>& condition) {
        return dispatcher.eventually(condition);
    }

    static constexpr MapPlace::Coordinate station{60.17, 24.94};
    static constexpr MapPlace::Coordinate island{60.14, 24.99};
    test::TestFolder folder{"kannu-map-ground"};
    MemoryPictureServer server;
    test::TestDispatcher dispatcher;
    const std::shared_ptr<MapPictures> pictures = std::make_shared<MapPictures>(
        dispatcher, folder / "map", folder / "map.txt", server.fetcher(),
        MemoryPictureServer::decoder(),
        MapPictures::Timing{.rest = 5ms, .retry = 50ms, .longestRetry = 200ms});
    const std::unique_ptr<MapGround> ground = std::make_unique<MapGround>(pictures);
    int moves = 0;
};

TEST_F(MapGroundTest, thereIsNoMapWithoutAPoint) {
    EXPECT_FALSE(ground->isPlaced());
    EXPECT_FALSE(ground->canZoomIn());
    EXPECT_FALSE(ground->canZoomOut());
    ground->zoomIn();
    ground->moveBy({10, 10});
    ground->show(station);
    ground->fit();
    EXPECT_FALSE(ground->isPlaced());
    EXPECT_TRUE(ground->drawn().empty());
    EXPECT_TRUE(server.requests().empty());

    ground->setPoints({station});
    EXPECT_TRUE(ground->isPlaced());
    EXPECT_GT(ground->scale().metres, 0);
    EXPECT_LE(ground->scale().width, MapGround::maxScaleWidth);
    ground->setPoints({});
    EXPECT_FALSE(ground->isPlaced());
}

TEST_F(MapGroundTest, thePicturesOfTheViewAreAskedForAndDrawn) {
    int drawings = 0;
    ground->drawnChanged.connect([&] { ++drawings; });
    ground->setPoints({station});
    ASSERT_TRUE(eventually([&] { return isCovered(); }));
    EXPECT_GT(drawings, 1);
    const std::size_t asked = server.requests().size();

    // Until those of the next zoom are here, these stand in for them.
    server.hold();
    ground->zoomIn();
    ASSERT_TRUE(eventually([&] { return server.requests().size() > asked; }));
    EXPECT_TRUE(isCovered());
    server.answer(MemoryPictureServer::picture("green"));
    server.release();
    ASSERT_TRUE(eventually(
        [&] { return isCovered() && ground->drawn().front().image->pixels[1] == 255; }));
}

TEST_F(MapGroundTest, itShowsEveryoneUntilThePersonMovesIt) {
    ground->setPoints({station});
    EXPECT_NEAR(ground->at(station).x, 200, 1);
    ground->setPoints({station, island});
    EXPECT_TRUE(isWithin(ground->at(station), 400, 300));
    EXPECT_TRUE(isWithin(ground->at(island), 400, 300));
    ground->setViewSize({200, 200});
    EXPECT_TRUE(isWithin(ground->at(island), 200, 200));
    ground->setViewSize({400, 300});
    EXPECT_FALSE(ground->isMoved());

    ground->moveBy({30, 0});
    EXPECT_TRUE(ground->isMoved());
    const auto at = ground->at(station);
    ground->setPoints({station});
    EXPECT_EQ(ground->at(station).x, at.x);
    EXPECT_EQ(ground->at(station).y, at.y);
    ground->fit();
    EXPECT_FALSE(ground->isMoved());
    EXPECT_NEAR(ground->at(station).x, 200, 1);
}

TEST_F(MapGroundTest, itShowsEveryoneClearOfTheButtonsWhereThereIsRoom) {
    constexpr MapPlace::Coordinate harbour{60.169, 24.958};
    ground->setPoints({station, harbour});
    const double before = ground->at(harbour).x;
    ground->setButtonsWidth(57);
    // A name reaches 64 to each side of its mark.
    EXPECT_LT(ground->at(harbour).x, before);
    EXPECT_NEAR(ground->at(harbour).x, 400 - 57 - 64, 0.01);
    EXPECT_GE(ground->at(station).x, 64);
    EXPECT_FALSE(ground->isMoved());

    // Those as far apart as the view leave no room for that.
    constexpr MapPlace::Coordinate cape{60.17, 24.966};
    ground->setPoints({station, cape});
    EXPECT_NEAR(ground->at(station).x + ground->at(cape).x, 400, 0.01);
    EXPECT_GT(ground->at(cape).x, 400 - 57 - 64);
    EXPECT_TRUE(isWithin(ground->at(cape), 400, 300));

    ground->moveBy({10, 0});
    const double moved = ground->at(station).x;
    ground->setButtonsWidth(100);
    EXPECT_EQ(ground->at(station).x, moved);
}

TEST_F(MapGroundTest, whatChangesNothingSaysNothing) {
    ground->setPoints({station});
    EXPECT_EQ(moves, 1);
    ground->setPoints({station});
    ground->setViewSize({400, 300});
    ground->moveBy({0, 0});
    ground->fit();
    EXPECT_EQ(moves, 1);
    EXPECT_FALSE(ground->isMoved());
    while (ground->canZoomIn()) ground->zoomIn();
    const int before = moves;
    ground->zoomIn();
    EXPECT_EQ(moves, before);
}

TEST_F(MapGroundTest, aWheelZoomsAroundThePointer) {
    ground->setPoints({station});
    const auto mark = ground->at(station);
    ground->turnWheel(-120, mark);
    EXPECT_NEAR(ground->at(station).x, mark.x, 1e-6);
    EXPECT_NEAR(ground->at(station).y, mark.y, 1e-6);
    EXPECT_TRUE(ground->isMoved());
    ground->step(1, 0);
    EXPECT_LT(ground->at(station).x, mark.x);
}

TEST_F(MapGroundTest, aClosedMapAsksForNothing) {
    server.hold();
    ground->setPoints({station});
    ASSERT_TRUE(eventually([&] { return server.open() > 0; }));
    ground->close();
    EXPECT_TRUE(eventually([&] { return server.open() == 0; }));
    const std::size_t asked = server.requests().size();
    ground->zoomIn();
    ground->setPoints({island});
    EXPECT_TRUE(ground->drawn().empty());
    EXPECT_EQ(server.requests().size(), asked);
}

TEST(MapGround, withoutPicturesThePeopleAreOnAPlainGround) {
    MapGround ground(nullptr);
    ground.setViewSize({400, 300});
    ground.setPoints({{60.17, 24.94}});
    EXPECT_TRUE(ground.isPlaced());
    EXPECT_NEAR(ground.at({60.17, 24.94}).x, 200, 1);
    EXPECT_TRUE(ground.drawn().empty());
    ground.close();
}

}  // namespace
}  // namespace kannu::win
