#include <gtest/gtest.h>

#include <initializer_list>

#include "kannu/connection_watch.h"

namespace kannu {
namespace {

using namespace std::chrono_literals;

class ConnectionWatchTest : public testing::Test {
protected:
    // Whether the loss shows after a look at each of these, an interval apart.
    bool showsAfter(std::initializer_list<bool> looks) {
        for (const bool isConnected : looks) {
            now += ConnectionWatch::interval;
            watch.look(isConnected);
        }
        return watch.isLost();
    }

    std::chrono::milliseconds now = 1h;
    ConnectionWatch watch{[this] { return now; }};
};

TEST_F(ConnectionWatchTest, onlyALossThatLastsShowsAndItGoesWithTheFirstRelay) {
    EXPECT_FALSE(showsAfter({false, false, false}));
    EXPECT_FALSE(showsAfter({true, false, false, false}));
    EXPECT_TRUE(showsAfter({false}));
    EXPECT_TRUE(showsAfter({false}));
    EXPECT_FALSE(showsAfter({true}));
}

TEST_F(ConnectionWatchTest, aDeviceThatSleptStartsTheCountAgain) {
    EXPECT_FALSE(showsAfter({false, false, false}));
    now += 1min;
    EXPECT_FALSE(showsAfter({false, false, false}));
    EXPECT_TRUE(showsAfter({false}));
}

TEST_F(ConnectionWatchTest, aLossThatShowsStaysAfterASleepUntilARelayIsThere) {
    EXPECT_TRUE(showsAfter({false, false, false, false}));
    now += 1min;
    EXPECT_TRUE(showsAfter({false}));
    EXPECT_TRUE(showsAfter({false, false}));
    EXPECT_FALSE(showsAfter({true}));
}

}  // namespace
}  // namespace kannu
