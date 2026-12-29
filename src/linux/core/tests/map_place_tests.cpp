#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "kannu/map_place.h"

// Drawing the map in src/docs/map.md: where the view stands and which pictures it takes. Every
// place here is made up.
namespace kannu {
namespace {

using Coordinate = MapPlace::Coordinate;
using Point = MapPlace::Point;

const Coordinate square{60.17, 24.94};
const Coordinate harbour{60.155, 24.96};

MapPlace placed(const std::vector<Coordinate>& points, MapPlace::Size size = {360, 480}) {
    MapPlace place;
    place.setViewSize(size);
    place.frame(points);
    return place;
}

void expectNear(const Point& one, const Point& other, double within = 0.01) {
    EXPECT_NEAR(one.x, other.x, within);
    EXPECT_NEAR(one.y, other.y, within);
}

TEST(MapPlace, showsNothingBeforeThereIsSomethingToShow) {
    MapPlace place;
    place.setViewSize({360, 480});
    place.zoomIn();
    place.moveBy({10, 10});
    place.frame({});
    EXPECT_FALSE(place.isPlaced());
    EXPECT_TRUE(place.pictures().empty());
    EXPECT_EQ(place.scale(100), MapPlace::Scale());
}

TEST(MapPlace, framesOnePersonNoCloserThanAFewStreets) {
    const MapPlace place = placed({square});
    EXPECT_EQ(place.zoom(), MapPlace::maxFramedZoom);
    expectNear(place.at(square), {180, 240});
}

TEST(MapPlace, framesEveryoneInsideTheMargin) {
    const std::vector<Coordinate> people{square, harbour, {60.2, 24.7}};
    const MapPlace place = placed(people);
    EXPECT_EQ(place.zoom(), std::floor(place.zoom()));
    for (const auto& each : people) {
        const Point at = place.at(each);
        EXPECT_GE(at.x, MapPlace::margin - 0.01);
        EXPECT_LE(at.x, 360 - MapPlace::margin + 0.01);
        EXPECT_GE(at.y, MapPlace::margin - 0.01);
        EXPECT_LE(at.y, 480 - MapPlace::margin + 0.01);
    }
    MapPlace closer = place;
    closer.zoomIn();
    EXPECT_TRUE(std::ranges::any_of(people, [&](const Coordinate& each) {
        const Point at = closer.at(each);
        return at.x < MapPlace::margin || at.x > 360 - MapPlace::margin ||
               at.y < MapPlace::margin || at.y > 480 - MapPlace::margin;
    }));
}

TEST(MapPlace, framesPeopleOnBothSidesOfTheDateLineTheShortWay) {
    const MapPlace place = placed({{-17, 179}, {-14, -172}});
    EXPECT_GE(place.zoom(), 4);
    EXPECT_NEAR(place.at({-17, 179}).x + place.at({-14, -172}).x, 360, 0.01);
    EXPECT_LT(place.at({-17, 179}).x, place.at({-14, -172}).x);
}

TEST(MapPlace, framesOnceTheViewHasASize) {
    MapPlace place;
    place.frame({square});
    EXPECT_FALSE(place.isPlaced());
    place.setViewSize({200, 100});
    ASSERT_TRUE(place.isPlaced());
    expectNear(place.at(square), {100, 50});
}

TEST(MapPlace, keepsItsMiddleAsTheViewChangesItsSize) {
    MapPlace place = placed({square});
    place.setViewSize({0, 0});
    place.setViewSize({800, 200});
    expectNear(place.at(square), {400, 100});
}

TEST(MapPlace, knowsThePictureOfAPlace) {
    // By the formula of OpenStreetMap's wiki, worked out apart from this code.
    const auto pictures = placed({square}).pictures();
    ASSERT_FALSE(pictures.empty());
    EXPECT_EQ(pictures.front().picture, (MapPicture{16, 37308, 18969}));
}

TEST(MapPlace, itsPicturesCoverTheViewOnceAndNoMore) {
    MapPlace place = placed({square}, {700, 500});
    for (const double factor : {1.0, 1.3, 0.55, 1.9}) {
        place.zoomBy(factor, {100, 400});
        const auto pictures = place.pictures();
        const double side = pictures.front().rect.width;
        EXPECT_GE(side, MapPicture::side / std::sqrt(2) - 0.01);
        EXPECT_LE(side, MapPicture::side * std::sqrt(2) + 0.01);
        std::set<MapPicture> seen;
        double left = 1e9, top = 1e9, right = -1e9, bottom = -1e9;
        for (const auto& [picture, rect] : pictures) {
            EXPECT_TRUE(seen.insert(picture).second);
            EXPECT_TRUE(rect.x < 700 && rect.y < 500 && rect.x + side > 0 && rect.y + side > 0);
            left = std::min(left, rect.x);
            top = std::min(top, rect.y);
            right = std::max(right, rect.x + side);
            bottom = std::max(bottom, rect.y + side);
        }
        EXPECT_TRUE(left <= 0 && top <= 0 && right >= 700 && bottom >= 500);
        EXPECT_NEAR(pictures.size(),
                    std::round((right - left) / side) * std::round((bottom - top) / side),
                    0.01);
    }
}

TEST(MapPlace, asksForThePicturesInTheMiddleFirst) {
    const auto pictures = placed({square}, {1000, 800}).pictures();
    const auto away = [](const MapPlace::Placed& each) {
        return std::hypot(each.rect.x + each.rect.width / 2 - 500,
                          each.rect.y + each.rect.height / 2 - 400);
    };
    EXPECT_TRUE(std::ranges::is_sorted(pictures, {}, away));
}

TEST(MapPlace, aPictureIsDrawnAtItsOwnSizeOnWholePixels) {
    for (const auto& [picture, rect] : placed({square, harbour}).pictures()) {
        EXPECT_EQ(rect.width, MapPicture::side);
        EXPECT_EQ(rect.x, std::round(rect.x));
        EXPECT_EQ(rect.y, std::round(rect.y));
    }
}

TEST(MapPlace, aPictureOfAnotherZoomLiesOverItsPart) {
    MapPlace place = placed({square});
    const auto shown = place.pictures().front();
    const MapPicture parent{shown.picture.zoom - 1, shown.picture.x / 2, shown.picture.y / 2};
    const auto rect = place.rect(parent);
    EXPECT_EQ(rect.width, 2 * MapPicture::side);
    EXPECT_NEAR(rect.x + (shown.picture.x % 2) * MapPicture::side, shown.rect.x, 1);
    EXPECT_NEAR(rect.y + (shown.picture.y % 2) * MapPicture::side, shown.rect.y, 1);
    EXPECT_NEAR(place.rect(shown.picture).x, shown.rect.x, 1);
}

TEST(MapPlace, zoomingKeepsWhatIsUnderThePointer) {
    MapPlace place = placed({square, harbour});
    const Point pointer = place.at(harbour);
    place.zoomBy(1.7, pointer);
    expectNear(place.at(harbour), pointer);
    place.turnWheel(-240, pointer);
    expectNear(place.at(harbour), pointer);
}

TEST(MapPlace, aNotchOfTheWheelIsOneZoomAndTheButtonsGoToWholeOnes) {
    MapPlace place = placed({square});
    place.turnWheel(-120, {10, 10});
    EXPECT_EQ(place.zoom(), 15);
    place.turnWheel(30, {10, 10});
    EXPECT_EQ(place.zoom(), 15.25);
    place.zoomIn();
    EXPECT_EQ(place.zoom(), 16);
    place.turnWheel(-30, {10, 10});
    place.zoomOut();
    EXPECT_EQ(place.zoom(), 15);
    place.zoomOut();
    EXPECT_EQ(place.zoom(), 14);
}

TEST(MapPlace, staysBetweenItsZoomsAndInsideTheWorld) {
    MapPlace place = placed({square});
    place.turnWheel(120 * 40, {180, 240});
    EXPECT_EQ(place.zoom(), MapPlace::maxZoom);
    place.turnWheel(-120 * 40, {180, 240});
    EXPECT_EQ(place.zoom(), MapPlace::minZoom);
    place.moveBy({0, 1e6});
    EXPECT_NEAR(place.at({89, 0}).y, 0, 0.01);
    place.moveBy({0, -1e6});
    EXPECT_NEAR(place.at({-89, 0}).y, 480, 0.01);
    for (const auto& [picture, rect] : place.pictures()) {
        EXPECT_TRUE(picture.x >= 0 && picture.x < 4 && picture.y >= 0 && picture.y < 4);
        EXPECT_EQ(picture.zoom, 2);
    }
}

TEST(MapPlace, goesAroundTheWorldSideways) {
    MapPlace place = placed({{0, 179.9999}});
    place.moveBy({-100, 0});
    const auto pictures = place.pictures();
    EXPECT_TRUE(
        std::ranges::any_of(pictures, [](const auto& each) { return each.picture.x == 0; }));
    EXPECT_TRUE(std::ranges::all_of(pictures, [](const auto& each) {
        return each.picture.x >= 0 && each.picture.x < 1 << 16;
    }));
    EXPECT_LT(std::abs(place.at({0, 179.9999}).x), 360);
    EXPECT_LT(std::abs(place.at({0, -179.9999}).x), 360);
}

TEST(MapPlace, movesByTheHandAndByTheKeys) {
    MapPlace place = placed({square});
    place.moveBy({30, -20});
    expectNear(place.at(square), {210, 220});
    place.step(1, -1);
    expectNear(place.at(square), {210 - 45, 220 + 60});
    place.show(harbour);
    expectNear(place.at(harbour), {180, 240});
    EXPECT_EQ(place.zoom(), MapPlace::maxFramedZoom);
}

TEST(MapPlace, measuresMetresAtTheirLatitude) {
    const MapPlace place = placed({square});
    // A hundredth of a degree of latitude is some 1113 m.
    const double hundredth = place.at({60.165, 24.94}).y - place.at({60.175, 24.94}).y;
    EXPECT_NEAR(place.pixels(1113.2, 60.17), hundredth, hundredth * 0.01);
    const auto scale = place.scale(100);
    EXPECT_EQ(scale.metres, 100);
    EXPECT_NEAR(scale.width, place.pixels(100, 60.17), 0.5);
    EXPECT_GT(place.pixels(200, 60.17), 100);
}

}  // namespace
}  // namespace kannu
