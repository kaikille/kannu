#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>

#include <chrono>
#include <ctime>
#include <map>
#include <memory>
#include <vector>

#include "eventually.h"
#include "kannu/map_picture_store.h"
#include "kannu/models/map_pictures.h"
#include "picture_server.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::PictureServer;
using test::png;

class MapPicturesTest : public ::testing::Test {
protected:
    MapPicturesTest() {
        QSettings(settings(), QSettings::IniFormat).setValue("map/pictures", server.address());
    }

    QString settings() const { return folder.filePath("map.ini"); }
    QString pictures() const { return folder.filePath("map"); }
    void open(MapPictures::Timing timing = {.rest = 5ms, .retry = 50ms, .longestRetry = 200ms}) {
        map = std::make_unique<MapPictures>(pictures(), settings(), timing);
    }
    QColor color(const MapPicture& picture) const {
        const auto found = map->here().find(picture);
        return found == map->here().end() ? QColor() : found->second.pixelColor(5, 5);
    }
    static void wait(std::chrono::milliseconds time) {
        QElapsedTimer timer;
        timer.start();
        test::eventually([&] { return timer.hasExpired(time.count()); });
    }

    QTemporaryDir folder;
    PictureServer server;
    std::unique_ptr<MapPictures> map;
    const MapPicture one{5, 18, 9};
    const MapPicture two{5, 19, 9};
};

TEST_F(MapPicturesTest, asksAsTheServersRulesSay) {
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    ASSERT_EQ(server.requests.size(), 1u);
    const QByteArray& request = server.requests.front();
    EXPECT_TRUE(request.startsWith("GET /5/18/9.png HTTP/1.1")) << request.toStdString();
    EXPECT_TRUE(request.contains("\r\nuser-agent: kannu (+https://github.com/kaikille/kannu)\r\n"))
        << request.toStdString();
    for (const char* header : {"referer", "cookie", "cache-control", "pragma", "if-"})
        EXPECT_FALSE(request.contains(QByteArray("\r\n") + header)) << request.toStdString();
}

TEST_F(MapPicturesTest, aPictureIsKeptForTheNextTime) {
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    EXPECT_EQ(color(one), QColor(Qt::red));
    // A map that closed holds nothing in memory.
    map->want({});
    EXPECT_TRUE(map->here().empty());

    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests.size(), 1u);
}

TEST_F(MapPicturesTest, anOldPictureIsShownAndAskedForAnew) {
    const auto keepOld = [&](const MapPicture& picture) {
        MapPictureStore store(pictures().toStdString(), server.address().toStdString(),
                              MapPictureStore::defaultLimit,
                              [] { return std::time(nullptr) - 9 * 24 * 3600; });
        store.keep(picture, png(Qt::blue).toStdString(),
                   {"", "\"old\"", "Tue, 01 Dec 2026 10:00:00 GMT"});
    };
    keepOld(one);
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.isHeld = true}; };
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return server.requests.size() == 1; }));
    EXPECT_EQ(color(one), QColor(Qt::blue));
    EXPECT_TRUE(server.requests[0].contains("\r\nif-none-match: \"old\"\r\n"));
    EXPECT_TRUE(
        server.requests[0].contains("\r\nif-modified-since: tue, 01 dec 2026 10:00:00 gmt\r\n"));

    // Nothing newer: it is fresh again.
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.status = 304}; };
    server.release();
    wait(50ms);
    EXPECT_FALSE(map->isFailing());
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests.size(), 1u);

    // A newer one takes its place.
    keepOld(two);
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::green)}; };
    map->want({two});
    ASSERT_TRUE(eventually([&] { return color(two) == QColor(Qt::green); }));
}

TEST_F(MapPicturesTest, whatIsWantedNoMoreIsAskedForNoMore) {
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.isHeld = true}; };
    open();
    std::vector<MapPicture> many;
    for (int x = 0; x < 9; ++x) many.push_back({5, x, 0});
    map->want(many);
    ASSERT_TRUE(eventually([&] { return server.open() == int(MapPictures::atOnce); }));
    wait(50ms);
    EXPECT_EQ(server.paths, (std::vector<QByteArray>{"/5/0/0.png", "/5/1/0.png", "/5/2/0.png",
                                                     "/5/3/0.png"}));

    server.answer = {};
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::red)}; };
    map->want({one});
    EXPECT_TRUE(eventually([&] { return server.open() == 0; }));
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    wait(50ms);
    EXPECT_EQ(server.requests.size(), MapPictures::atOnce + 1);
}

TEST_F(MapPicturesTest, aMapThatMovesAsksOnceItRests) {
    open({.rest = 200ms});
    for (int x = 0; x < 10; ++x) {
        map->want({{5, x, 0}});
        wait(10ms);
    }
    ASSERT_TRUE(eventually([&] { return !map->here().empty(); }));
    EXPECT_EQ(server.paths, std::vector<QByteArray>{"/5/9/0.png"});
}

TEST_F(MapPicturesTest, aServerThatFailsIsAskedLessAndLess) {
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.status = 503}; };
    open();
    std::vector<MapPicture> many;
    for (int x = 0; x < 9; ++x) many.push_back({5, x, 0});
    map->want(many);
    ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
    wait(750ms);
    // Four at first, then one after each pause of 50, 100 and 200 ms and every 200 ms from there.
    EXPECT_GE(server.requests.size(), 6u);
    EXPECT_LE(server.requests.size(), 9u);
    EXPECT_TRUE(map->here().empty());

    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::red)}; };
    ASSERT_TRUE(eventually([&] { return map->here().size() == many.size(); }));
    EXPECT_FALSE(map->isFailing());
}

TEST_F(MapPicturesTest, aServerThatNamesAPauseGetsIt) {
    server.answer = [](const QByteArray&) {
        return PictureServer::Answer{.status = 429, .headers = "Retry-After: 1\r\n"};
    };
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::red)}; };
    // Also for another part of the map.
    map->want({two});
    wait(600ms);
    EXPECT_EQ(server.requests.size(), 1u);
    EXPECT_TRUE(eventually([&] { return map->here().contains(two); }));
}

TEST_F(MapPicturesTest, noServerIsAFailureToo) {
    QTcpServer closed;
    closed.listen(QHostAddress::LocalHost);
    const auto port = closed.serverPort();
    closed.close();
    QSettings(settings(), QSettings::IniFormat)
        .setValue("map/pictures", QString("http://127.0.0.1:%1/{z}/{x}/{y}.png").arg(port));
    open();
    map->want({one});
    EXPECT_TRUE(eventually([&] { return map->isFailing(); }));
}

TEST_F(MapPicturesTest, whatIsNoPictureOfAMapIsNotAskedForAgain) {
    const PictureServer::Answer answers[] = {
        {.status = 404},
        {.body = "<html>Sign in to this network</html>"},
        {.body = "<svg xmlns='http://www.w3.org/2000/svg' width='256' height='256'/>"},
        {.body = png(Qt::red, MapPictures::maxSide + 1)},
        {.body = QByteArray(MapPictures::maxBytes + 100'000, 'x')},
    };
    open();
    int x = 0;
    for (const auto& answer : answers) {
        SCOPED_TRACE(x);
        const MapPicture bad{5, x, 0};
        const MapPicture good{5, x, 1};
        ++x;
        const auto before = server.requests.size();
        server.answer = [&](const QByteArray& path) {
            return path.endsWith("/0.png") ? answer
                                           : PictureServer::Answer{.body = png(Qt::green)};
        };
        map->want({bad});
        ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
        map->want({bad, good});
        ASSERT_TRUE(eventually([&] { return map->here().contains(good); }));
        wait(150ms);
        EXPECT_FALSE(map->here().contains(bad));
        EXPECT_FALSE(map->isFailing());
        EXPECT_EQ(server.requests.size(), before + 2);
    }
}

TEST_F(MapPicturesTest, noOtherServerIsAsked) {
    PictureServer other;
    server.answer = [&](const QByteArray&) {
        return PictureServer::Answer{
            .status = 302,
            .headers =
                "Location: " + other.address().replace("{z}/{x}/{y}", "a").toUtf8() + "\r\n"};
    };
    open();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->isFailing(); }));
    EXPECT_TRUE(other.requests.empty());
}

TEST_F(MapPicturesTest, forgetEmptiesEverything) {
    open();
    EXPECT_FALSE(map->isExplained());
    map->explain();
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.isHeld = true}; };
    map->want({one, two});
    ASSERT_TRUE(eventually([&] { return server.open() == 1; }));

    map->forget();
    EXPECT_TRUE(map->here().empty());
    EXPECT_FALSE(map->isExplained());
    server.answer = [](const QByteArray&) { return PictureServer::Answer{.body = png(Qt::red)}; };
    server.release();
    wait(50ms);
    EXPECT_TRUE(map->here().empty());

    // Also what a next map would find on the disk.
    map.reset();
    server.requests.clear();
    open();
    EXPECT_FALSE(map->isExplained());
    map->want({one});
    ASSERT_TRUE(eventually([&] { return map->here().contains(one); }));
    EXPECT_EQ(server.requests.size(), 1u);
}

TEST_F(MapPicturesTest, theLineOnTheServerIsReadOnce) {
    open();
    map->explain();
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
            return std::ranges::all_of(
                view, [&](const auto& each) { return map->here().contains(each); });
        }));
    }
    EXPECT_LE(map->here().size(), 68u);
    EXPECT_GE(map->here().size(), 64u);
}

}  // namespace
}  // namespace kannu::models
