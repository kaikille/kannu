#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include "kannu/map_picture_store.h"
#include "storage.h"

namespace kannu {
namespace {

namespace fs = std::filesystem;
using Headers = MapPictureStore::Headers;

constexpr std::int64_t day = 24 * 3600;
const MapPicture picture{16, 37308, 18969};
// Bytes a picture can have: a line's end and a zero among them.
const std::string bytes("\x89PNG\r\n\0picture\n", 15);

class MapPictureStoreTest : public testing::Test {
protected:
    MapPictureStoreTest()
        : folder_(fs::temp_directory_path() /
                  ("kannu-map-" + std::string(testing::UnitTest::GetInstance()
                                                  ->current_test_info()
                                                  ->name()) +
                   "-" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {}
    ~MapPictureStoreTest() override { fs::remove_all(folder_); }

    MapPictureStore store(std::uintmax_t limit = MapPictureStore::defaultLimit,
                          const std::string& address = "http://127.0.0.1/{z}/{x}/{y}.png") {
        return MapPictureStore(storage::utf8(folder_), address, limit, [this] { return now_; });
    }
    std::size_t files() const { return storage::entries(folder_).size(); }

    std::int64_t now_ = 1'766'500'000;
    const fs::path folder_;
};

TEST_F(MapPictureStoreTest, namesThePictureInTheAddress) {
    EXPECT_EQ(store().address(picture), "http://127.0.0.1/16/37308/18969.png");
    EXPECT_EQ(store(1, MapPictureStore::defaultAddress).address({2, 1, 3}),
              "https://tile.openstreetmap.org/2/1/3.png");
}

TEST_F(MapPictureStoreTest, givesAPictureBackAfterARestart) {
    EXPECT_FALSE(store().find(picture));
    store().keep(picture, bytes, {"max-age=100", "\"tag\"", "Mon, 01 Dec 2025 10:00:00 GMT"});
    const auto kept = store().find(picture);
    ASSERT_TRUE(kept);
    EXPECT_EQ(kept->bytes, bytes);
    EXPECT_EQ(kept->etag, "\"tag\"");
    EXPECT_EQ(kept->lastModified, "Mon, 01 Dec 2025 10:00:00 GMT");
    EXPECT_TRUE(kept->isFresh);
    EXPECT_FALSE(store().find({16, 37308, 18970}));
}

TEST_F(MapPictureStoreTest, isFreshAsLongAsTheServerSaysAndAtLeastAWeek) {
    const auto lastsFor = [&](const std::string& cacheControl) {
        const std::int64_t before = now_;
        store().keep(picture, bytes, {cacheControl, {}, {}});
        std::int64_t days = 0;
        while (store().find(picture)->isFresh) {
            now_ += day;
            ++days;
        }
        now_ = before;
        return days;
    };
    EXPECT_EQ(lastsFor(""), 7);
    EXPECT_EQ(lastsFor("max-age=0"), 7);
    EXPECT_EQ(lastsFor("public, Max-Age=864000, stale-if-error=1"), 10);
    EXPECT_EQ(lastsFor("s-maxage=864000"), 7);
    EXPECT_EQ(lastsFor("s-maxage=1, max-age=864000"), 10);
    EXPECT_EQ(lastsFor("max-age=99999999999999999999999"), 365);
}

TEST_F(MapPictureStoreTest, anOldOneIsStillThereWithWhatAsksForItAnew) {
    store().keep(picture, bytes, {{}, "\"one\"", "then"});
    now_ += 8 * day;
    EXPECT_FALSE(store().find(picture)->isFresh);
    store().renew(picture, {"max-age=1", "\"two\"", {}});
    const auto kept = store().find(picture);
    EXPECT_TRUE(kept->isFresh);
    EXPECT_EQ(kept->bytes, bytes);
    EXPECT_EQ(kept->etag, "\"two\"");
    EXPECT_EQ(kept->lastModified, "then");
    store().renew({1, 1, 1}, {});
    EXPECT_EQ(files(), 1u);
}

TEST_F(MapPictureStoreTest, aClockThatWasAheadKeepsNothingForLonger) {
    now_ += 1000 * day;
    store().keep(picture, bytes, {});
    now_ -= 1000 * day;
    EXPECT_FALSE(store().find(picture)->isFresh);
}

TEST_F(MapPictureStoreTest, aPictureOfAnotherServerIsNotFound) {
    store().keep(picture, bytes, {});
    EXPECT_FALSE(store(1000, "http://127.0.0.1/other/{z}/{x}/{y}.png").find(picture));
}

TEST_F(MapPictureStoreTest, aFileCutShortIsNotFound) {
    store().keep(picture, bytes, {});
    const fs::path file = storage::entries(folder_).front();
    fs::resize_file(file, 40);
    EXPECT_FALSE(store().find(picture));
}

TEST_F(MapPictureStoreTest, whatWasUsedTheLongestAgoMakesRoom) {
    const std::string large(1000, 'a');
    auto kept = store(10'000);
    for (int x = 0; x < 9; ++x) kept.keep({5, x, 0}, large, {});
    const auto hoursAgo = [&](int x, int hours) {
        fs::last_write_time(folder_ / ("5-" + std::to_string(x) + "-0"),
                            fs::file_time_type::clock::now() - std::chrono::hours(hours));
    };
    for (int x = 0; x < 9; ++x) hoursAgo(x, 20 - x);
    ASSERT_TRUE(kept.find({5, 0, 0}));
    kept.keep({5, 9, 0}, large, {});
    EXPECT_TRUE(kept.find({5, 0, 0}));
    EXPECT_FALSE(kept.find({5, 1, 0}));
    EXPECT_TRUE(kept.find({5, 9, 0}));
    std::uintmax_t used = 0;
    for (const auto& file : storage::entries(folder_)) used += fs::file_size(file);
    EXPECT_LE(used, 10'000u);
    EXPECT_GE(files(), 7u);
}

TEST_F(MapPictureStoreTest, clearingLeavesNothing) {
    auto kept = store();
    kept.keep(picture, bytes, {});
    kept.keep({1, 0, 0}, bytes, {});
    kept.clear();
    EXPECT_EQ(files(), 0u);
    EXPECT_FALSE(kept.find(picture));
    kept.keep(picture, bytes, {});
    EXPECT_TRUE(kept.find(picture));
}

#ifndef _WIN32
TEST_F(MapPictureStoreTest, onlyTheUserCanReadTheFolder) {
    store().keep(picture, bytes, {});
    EXPECT_EQ(fs::status(folder_).permissions(), fs::perms::owner_all);
}
#endif

TEST_F(MapPictureStoreTest, aFolderThatCannotBeMadeKeepsNothing) {
    std::ofstream(folder_) << "a file";
    store().keep(picture, bytes, {});
    EXPECT_FALSE(store().find(picture));
    EXPECT_TRUE(fs::is_regular_file(folder_));
}

// Not in the folder that the app happens to run in either.
TEST_F(MapPictureStoreTest, withoutAFolderNothingIsKept) {
    MapPictureStore none("", "http://127.0.0.1/{z}/{x}/{y}.png");
    none.keep(picture, bytes, {});
    EXPECT_FALSE(none.find(picture));
    EXPECT_FALSE(fs::exists("16-37308-18969"));
    none.clear();
}

}  // namespace
}  // namespace kannu
