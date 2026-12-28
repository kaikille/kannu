#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kannu/kannu_client.h"
#include "kannu/location_shares.h"
#include "kannu/models/relay_position_transport.h"
#include "location_devices.h"
#include "relay_test_support.h"

// Made-up positions through a relay on this machine, and through no other. Runs only when
// KANNU_RELAY_TESTS=1 is in the environment and every relay that KANNU_TEST_RELAYS names is here.
namespace kannu::models {
namespace {

using test::StageLog;
using test::waitUntil;

TEST(RelayIntegration, aSharedPositionReachesAnotherMemberThroughARelay) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    const char* named = std::getenv("KANNU_TEST_RELAYS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "KANNU_RELAY_TESTS is not 1";
    const auto relays = test::testRelays();
    if (!named || !*named || !std::ranges::all_of(relays, Configuration::isOnThisDevice))
        GTEST_SKIP() << "KANNU_TEST_RELAYS names no relay on this machine";

    constexpr std::chrono::seconds limit(20);
    const StageLog log;
    test::LocationDevices people({"group"}, {"alice", "bob"});
    std::atomic<std::int64_t> ahead = 0;
    const auto device = [&](const std::string& name) {
        auto transport = std::make_shared<RelayPositionTransport>(relays);
        transport->setLog(
            [name, &log](const std::string& line) { log.stage(name + "'s transport: " + line); });
        const auto made = people.add(name);
        return std::make_unique<LocationShares>(test::testAccount(name), made.service, transport,
                                                made.store, [&ahead] {
                                                    using namespace std::chrono;
                                                    const auto now = system_clock::now();
                                                    return duration_cast<milliseconds>(
                                                               now.time_since_epoch()).count() +
                                                           ahead;
                                                });
    };
    const auto alice = device("alice");
    const auto bob = device("bob");
    const auto computer = device("bob");
    const auto seen = [](LocationShares& shares) -> std::optional<Position> {
        const auto sharers = shares.sharers("group");
        return sharers.empty() ? std::nullopt : sharers.front().position;
    };

    // One that was kept, then one that comes while Bob watches.
    const Position first = people.at(60.17, 24.94);
    alice->start("group", {}, first);
    bob->openMap("group");
    waitUntil("Bob sees where Alice was", [&] { return seen(*bob) == first; }, limit);
    // A minute later by every device's clock, since a position goes out once a minute.
    ahead = 61'000;
    const Position second{60.18, 24.95, 20, first.measuredAt + 61};
    EXPECT_EQ(alice->send(second).at("group"), LocationShares::Outcome::sent);
    waitUntil("Bob sees Alice move", [&] { return seen(*bob) == second; }, limit);

    // The relay replaced the first with the second.
    computer->openMap("group");
    waitUntil("Bob's computer sees the last one", [&] { return seen(*computer) == second; }, limit);

    EXPECT_EQ(alice->stop("group"), LocationShares::Stopped::told);
    waitUntil("nobody shares", [&] { return bob->sharers("group").empty(); }, limit);
    log.stage("done");
}

}  // namespace
}  // namespace kannu::models
