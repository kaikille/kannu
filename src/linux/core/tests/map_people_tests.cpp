#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "kannu/map_people.h"

namespace kannu {
namespace {

using Sharer = LocationShares::Sharer;

constexpr std::int64_t now = 1'766'500'000;
constexpr std::int64_t day = 24 * 3600;
const std::vector<GroupMember> members{{"alice", "Alice"}, {"bob", "Bob"}, {"carol", "Carol"}};

std::vector<std::string> ids(const std::vector<MapPerson>& people) {
    std::vector<std::string> ids;
    for (const auto& person : people) ids.push_back(person.accountId);
    return ids;
}

TEST(MapPeople, thoseWhoShareComeFirstAndThePersonsOwnBeforeThem) {
    const std::vector<Sharer> sharers{{"bob", {}, now, {}, 0}, {"carol", {}, now, {}, 0}};
    EXPECT_EQ(ids(mapPeople(members, sharers, "carol", now)),
              (std::vector<std::string>{"carol", "bob", "alice"}));
    EXPECT_EQ(ids(mapPeople(members, {}, "carol", now)),
              (std::vector<std::string>{"alice", "bob", "carol"}));
}

TEST(MapPeople, aSharerHasTheirPositionAndItsAge) {
    const Position position{1.5, 2.5, 30, now - 90};
    const auto people =
        mapPeople(members, {{"bob", now + 60, now - 100, position, 90}}, "alice", now);
    EXPECT_EQ(people.front(),
              (MapPerson{"bob", "Bob", false, true, now + 60, position, 90, false}));
    EXPECT_EQ(people.back(), (MapPerson{"carol", "Carol"}));
    EXPECT_TRUE(people[1].isOwn);
}

TEST(MapPeople, onlyAShareADayOldIsSilentWithoutAPosition) {
    const auto isSilent = [](std::int64_t announcedAt, std::optional<Position> position) {
        return mapPeople(members, {{"bob", {}, announcedAt, position, 0}}, "alice", now)
            .front()
            .isSilent;
    };
    EXPECT_FALSE(isSilent(now - day + 1, {}));
    EXPECT_TRUE(isSilent(now - day, {}));
    EXPECT_FALSE(isSilent(now - 2 * day, Position{1.5, 2.5, 30, now}));
}

// Someone who shares and is not listed among the members any more is not shown.
TEST(MapPeople, nobodyOutsideTheGroupIsListed) {
    EXPECT_EQ(ids(mapPeople({{"alice", "Alice"}}, {{"bob", {}, now, {}, 0}}, "alice", now)),
              std::vector<std::string>{"alice"});
}

}  // namespace
}  // namespace kannu
