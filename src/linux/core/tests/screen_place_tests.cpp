#include "kannu/screen_place.h"

#include <gtest/gtest.h>

namespace kannu {
namespace {

using Place = ScreenPlace::Place;

TEST(ScreenPlace, theFullScreenGoesBackToWhereTheScreenWas) {
    ScreenPlace place;
    EXPECT_EQ(place.now(), Place::room);
    place.switchFullScreen();
    EXPECT_EQ(place.now(), Place::fullScreen);
    place.switchFullScreen();
    EXPECT_EQ(place.now(), Place::room);

    place.moveOut();
    place.switchFullScreen();
    place.switchFullScreen();
    EXPECT_EQ(place.now(), Place::ownWindow);
}

TEST(ScreenPlace, aScreenBroughtBackForgetsItsWindow) {
    ScreenPlace place;
    place.moveOut();
    place.switchFullScreen();
    place.bringBack();
    EXPECT_EQ(place.now(), Place::room);
    place.switchFullScreen();
    place.switchFullScreen();
    EXPECT_EQ(place.now(), Place::room);
}

}  // namespace
}  // namespace kannu
