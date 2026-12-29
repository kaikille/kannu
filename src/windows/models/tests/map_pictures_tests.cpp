#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "kannu/map_picture_store.h"
#include "kannu/win/map_pictures.h"
#include "memory_picture_server.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using test::MemoryPictureServer;

class MapPicturesTest : public ::testing::Test {
protected:
    void open(MapPictures::Timing timing = {.rest = 5ms, .retry = 50ms, .longestRetry = 200ms}) {
        // The one before is done with the folder first.
        map.reset();
        map = std::make_unique<MapPictures>(dispatcher, folder / "map", folder / "map.txt",
                                            server.fetcher(), MemoryPictureServer::decoder(),
                                            timing);
    }
    bool eventually(const std::function<bool()>& condition) {
        return dispatcher.eventually(condition);
    }
    bool isHere(const MapPicture& picture) const { return map->here().contains(picture); }
    std::string color(const MapPicture& picture) const {
        const auto found = map->here().find(picture);
        if (found == map->here().end()) return "";
        const auto& pixel = found->second->pixels;
        return pixel[0] ? "blue" : pixel[1] ? "green" : "red";
    }
    void wait(std::chrono::milliseconds time) {
        const auto until = std::chrono::steady_clock::now() + time;
        dispatcher.eventually([&] { return std::chrono::steady_clock::now() >= until; });
    }
    std::string settings() const {
        std::ifstream stream(folder / "map.txt", std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), {}};
    }
    void setSettings(const std::string& text) {
        std::ofstream(folder / "map.txt", std::ios::binary) << text;
    }

    test::TestFolder folder{"kannu-map-pictures"};
    MemoryPictureServer server;
    test::TestDispatcher dispatcher;
    std::unique_ptr<MapPictures> map;
    const MapPicture one{5, 18, 9};
    const MapPicture two{5, 19, 9};
};

TEST_F(MapPicturesTest, openStreetMapsServerIsAsked) {
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    const auto requests = server.requests();
    ASSERT_EQ(requests.size(), 1u);
    EXPECT_EQ(requests[0].address, "https://tile.openstreetmap.org/5/18/9.png");
    EXPECT_EQ(requests[0].etag, "");
    EXPECT_EQ(requests[0].lastModified, "");
    EXPECT_EQ(requests[0].answerLimit, 20s);
}

TEST_F(MapPicturesTest, theSettingsFileNamesAnotherServer) {
    setSettings("pictures http://127.0.0.1:7778/{z}/{x}/{y}.png\r\n");
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    EXPECT_EQ(server.addresses(), std::vector<std::string>{"http://127.0.0.1:7778/5/18/9.png"});
    // The line stays when another is written.
    map->explain();
    open();
    EXPECT_TRUE(map->isExplained());
    EXPECT_EQ(settings(), "pictures http://127.0.0.1:7778/{z}/{x}/{y}.png\nexplained\n");

    // One without a place for the picture's numbers is none.
    setSettings("pictures http://127.0.0.1:7778/map.png\n");
    open();
    map->want({two});
    ASSERT_TRUE(eventually([&] { return isHere(two); }));
    EXPECT_EQ(server.addresses().back(), "https://tile.openstreetmap.org/5/19/9.png");
}

TEST_F(MapPicturesTest, aPictureIsKeptForTheNextTime) {
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    EXPECT_EQ(color(one), "red");
    // A map that closed holds nothing in memory.
    map->want({});
    EXPECT_TRUE(map->here().empty());

    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests().size(), 1u);
}

TEST_F(MapPicturesTest, anOldPictureIsShownAndAskedForAnew) {
    const auto keepOld = [&](const MapPicture& picture) {
        const auto path = (folder / "map").u8string();
        MapPictureStore store({path.begin(), path.end()}, MapPictureStore::defaultAddress,
                              MapPictureStore::defaultLimit,
                              [] { return std::time(nullptr) - 9 * 24 * 3600; });
        store.keep(picture, "blue", {"", "\"old\"", "Tue, 01 Dec 2026 10:00:00 GMT"});
    };
    keepOld(one);
    server.hold();
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return server.open() == 1; }));
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    EXPECT_EQ(color(one), "blue");
    EXPECT_EQ(server.requests()[0].etag, "\"old\"");
    EXPECT_EQ(server.requests()[0].lastModified, "Tue, 01 Dec 2026 10:00:00 GMT");

    // Nothing newer: it is fresh again.
    server.answer(MemoryPictureServer::status(304));
    server.release();
    wait(50ms);
    EXPECT_FALSE(map->isFailing());
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests().size(), 1u);

    // A newer one takes its place.
    keepOld(two);
    server.answer(MemoryPictureServer::picture("green"));
    map->want({two});
    ASSERT_TRUE(eventually([&] { return color(two) == "green"; }));
}

TEST_F(MapPicturesTest, whatIsWantedNoMoreIsAskedForNoMore) {
    server.hold();
    open();
    std::vector<MapPicture> many;
    for (int x = 0; x < 9; ++x) many.push_back({5, x, 0});
    map->want(many);
    ASSERT_TRUE(eventually([&] { return server.open() == MapPictures::atOnce; }));
    wait(50ms);
    EXPECT_EQ(server.addresses(), (std::vector<std::string>{
                                      "https://tile.openstreetmap.org/5/0/0.png",
                                      "https://tile.openstreetmap.org/5/1/0.png",
                                      "https://tile.openstreetmap.org/5/2/0.png",
                                      "https://tile.openstreetmap.org/5/3/0.png"}));

    map->want({one});
    ASSERT_TRUE(eventually([&] { return server.requests().size() == MapPictures::atOnce + 1; }));
    EXPECT_EQ(server.open(), 1u);
    server.release();
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests().size(), MapPictures::atOnce + 1);
}

TEST_F(MapPicturesTest, aMapThatMovesAsksOnceItRests) {
    open({.rest = 200ms});
    for (int x = 0; x < 10; ++x) {
        map->want({{5, x, 0}});
        wait(10ms);
    }
    ASSERT_TRUE(eventually([&] { return !map->here().empty(); }));
    EXPECT_EQ(server.addresses(),
              std::vector<std::string>{"https://tile.openstreetmap.org/5/9/0.png"});
}

TEST_F(MapPicturesTest, aServerThatFailsIsAskedLessAndLess) {
    server.answer(MemoryPictureServer::status(503));
    open();
    std::vector<MapPicture> many;
    for (int x = 0; x < 9; ++x) many.push_back({5, x, 0});
    map->want(many);
    ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
    wait(750ms);
    // Four at first, then one after each pause of 50, 100 and 200 ms and every 200 ms from there.
    EXPECT_GE(server.requests().size(), 6u);
    EXPECT_LE(server.requests().size(), 9u);
    EXPECT_TRUE(map->here().empty());

    server.answer(MemoryPictureServer::picture("red"));
    ASSERT_TRUE(eventually([&] { return map->here().size() == many.size(); }));
    EXPECT_TRUE(eventually([&] { return !map->isFailing(); }));
}

TEST_F(MapPicturesTest, aServerThatNamesAPauseGetsIt) {
    auto wait1 = MemoryPictureServer::status(429);
    wait1.retryAfter = 1;
    server.answer(wait1);
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
    server.answer(MemoryPictureServer::picture("red"));
    // Also for another part of the map.
    map->want({two});
    wait(600ms);
    EXPECT_EQ(server.requests().size(), 1u);
    EXPECT_TRUE(eventually([&] { return isHere(two); }));
}

TEST_F(MapPicturesTest, anAnswerThatBreaksOffIsAFailure) {
    auto part = MemoryPictureServer::picture("red");
    part.isWhole = false;
    for (const auto& answer : {PictureAnswer(), part}) {
        SCOPED_TRACE(answer.status);
        server.answer(answer);
        open();
        map->want({one});
        ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
        EXPECT_FALSE(isHere(one));
        const auto before = server.requests().size();
        EXPECT_TRUE(eventually([&] { return server.requests().size() > before; }));
    }
}

TEST_F(MapPicturesTest, whatIsNoPictureOfAMapIsNotAskedForAgain) {
    auto tooBig = MemoryPictureServer::picture("red");
    tooBig.isWhole = false;
    tooBig.isTooBig = true;
    const PictureAnswer answers[] = {
        MemoryPictureServer::status(404),
        MemoryPictureServer::picture("<html>Sign in to this network</html>"),
        tooBig,
    };
    open();
    int x = 0;
    for (const auto& answer : answers) {
        SCOPED_TRACE(x);
        const MapPicture bad{5, x, 0};
        const MapPicture good{5, x, 1};
        ++x;
        const auto before = server.requests().size();
        server.answerEach([answer](const PictureRequest& request) {
            return request.address.ends_with("/0.png") ? answer
                                                       : MemoryPictureServer::picture("green");
        });
        map->want({bad});
        ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
        map->want({bad, good});
        ASSERT_TRUE(eventually([&] { return isHere(good); }));
        wait(150ms);
        EXPECT_FALSE(isHere(bad));
        EXPECT_FALSE(map->isFailing());
        EXPECT_EQ(server.requests().size(), before + 2);
    }
}

TEST_F(MapPicturesTest, forgetEmptiesEverything) {
    open();
    EXPECT_FALSE(map->isExplained());
    map->explain();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    server.hold();
    map->want({one, two});
    ASSERT_TRUE(eventually([&] { return server.open() == 1; }));

    map->forget();
    EXPECT_TRUE(map->here().empty());
    EXPECT_FALSE(map->isExplained());
    server.release();
    wait(50ms);
    EXPECT_TRUE(map->here().empty());

    // Also what a next map would find on the disk.
    const auto before = server.requests().size();
    open();
    EXPECT_FALSE(map->isExplained());
    EXPECT_FALSE(std::filesystem::exists(folder / "map.txt"));
    map->want({one});
    ASSERT_TRUE(eventually([&] { return isHere(one); }));
    EXPECT_EQ(server.requests().size(), before + 1);
}

TEST_F(MapPicturesTest, theLineOnTheServerIsReadOnce) {
    open();
    int changes = 0;
    map->changed.connect([&] { ++changes; });
    map->explain();
    map->explain();
    EXPECT_EQ(changes, 1);
    open();
    EXPECT_TRUE(map->isExplained());
}

TEST_F(MapPicturesTest, aLongWalkOverTheMapHoldsFewPictures) {
    open();
    for (int x = 0; x < 30; ++x) {
        std::vector<MapPicture> view;
        for (int y = 0; y < 4; ++y) view.push_back({5, x, y});
        map->want(view);
        ASSERT_TRUE(eventually([&] {
            return std::ranges::all_of(view, [&](const auto& each) { return isHere(each); });
        }));
    }
    EXPECT_LE(map->here().size(), 68u);
    EXPECT_GE(map->here().size(), 64u);
}

TEST_F(MapPicturesTest, whatIsOnItsWayAsThePicturesGoReachesNobody) {
    server.hold();
    open();
    int arrivals = 0;
    map->arrived.connect([&] { ++arrivals; });
    map->want({one});
    ASSERT_TRUE(eventually([&] { return server.open() == 1; }));
    map.reset();
    EXPECT_EQ(server.open(), 0u);
    server.release();
    wait(20ms);
    EXPECT_EQ(arrivals, 0);
}

}  // namespace
}  // namespace kannu::win
