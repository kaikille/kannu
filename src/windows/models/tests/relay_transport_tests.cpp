#include <gtest/gtest.h>

#include <atomic>
#include <future>
#include <thread>

#include "memory_relay.h"
#include "transport_test_support.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using kannu::test::roomId;
using test::eventOf;
using test::eventually;
using test::failsUnreachable;
using test::Heard;
using test::MemoryRelay;
using test::quick;
using test::timed;

const auto ignore = [](const GuestRoomEvent&) {};

// A transport to relays in memory, whose addresses are their places in the list.
std::unique_ptr<RelayGuestRoomTransport> transportTo(std::vector<MemoryRelay*> relays,
                                                     RelayGuestRoomTiming timing = quick()) {
    std::vector<std::string> addresses;
    for (std::size_t i = 0; i < relays.size(); ++i) addresses.push_back(std::to_string(i));
    return std::make_unique<RelayGuestRoomTransport>(
        std::move(addresses),
        [relays](const std::string& url, RelaySocket::Events events) {
            return relays[std::stoul(url)]->connect(std::move(events));
        },
        timing);
}

TEST(RelayGuestRoomTransport, anEventOneDeviceSendsReachesTheOthersInTheRoom) {
    MemoryRelay relay;
    const auto sender = transportTo({&relay});
    const auto receiver = transportTo({&relay});
    Heard heard;
    sender->open(roomId, ignore);
    receiver->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 2; }));

    const GuestRoomEvent event = eventOf(1);
    sender->send(event);
    ASSERT_TRUE(eventually([&] { return heard.ids().size() == 1; }));
    EXPECT_EQ(heard.ids().front(), event.id);
}

TEST(RelayGuestRoomTransport, aSendWaitsForAConnectionStillOpening) {
    MemoryRelay silent;
    MemoryRelay relay;
    silent.setAnswer(MemoryRelay::Answer::nothing);
    relay.hold();
    const auto transport = transportTo({&silent, &relay});
    Heard heard;
    transport->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return silent.subscribers() == 1; }));
    const GuestRoomEvent event = eventOf(1);
    std::atomic<bool> failed = true;
    std::thread sending([&] { failed = failsUnreachable(*transport, event); });
    // Once one relay has the event, the send waits for the other's connection.
    EXPECT_TRUE(eventually([&] { return silent.events() == 1; }));
    relay.release();
    sending.join();
    EXPECT_FALSE(failed);
    EXPECT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{event.id}; }));
}

TEST(RelayGuestRoomTransport, onlyWholeSignedEventsOfTheRoomArriveAndEachOnce) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    Heard heard;
    transport->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    GuestRoomEvent altered = eventOf(2);
    altered.content = "aGVsbG9v";
    relay.hand(altered);
    relay.hand(eventOf(3, std::string(64, 'a')));
    relay.say("not even JSON");
    const GuestRoomEvent sound = eventOf(4);
    relay.hand(sound);
    relay.hand(sound);
    ASSERT_TRUE(eventually([&] { return !heard.ids().empty(); }));
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(heard.ids(), std::vector<std::string>{sound.id});
}

TEST(RelayGuestRoomTransport, anEventEveryRelayRefusesFailsAtOnce) {
    MemoryRelay first;
    MemoryRelay second;
    first.setAnswer(MemoryRelay::Answer::refuses);
    second.setAnswer(MemoryRelay::Answer::refuses);
    auto timing = quick();
    timing.takeTimeout = 10s;
    const auto transport = transportTo({&first, &second}, timing);
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return first.subscribers() == 1 && second.subscribers() == 1; }));
    EXPECT_LT(timed([&] { EXPECT_TRUE(failsUnreachable(*transport, eventOf(1))); }), 2s);
}

TEST(RelayGuestRoomTransport, oneRelayTakingTheEventIsEnough) {
    MemoryRelay refusing;
    MemoryRelay taking;
    refusing.setAnswer(MemoryRelay::Answer::refuses);
    const auto transport = transportTo({&refusing, &taking});
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return taking.subscribers() == 1; }));
    EXPECT_NO_THROW(transport->send(eventOf(1)));
}

TEST(RelayGuestRoomTransport, anEventNoRelayAnswersFailsAfterTheTimeout) {
    MemoryRelay relay;
    relay.setAnswer(MemoryRelay::Answer::nothing);
    auto timing = quick();
    timing.takeTimeout = 300ms;
    const auto transport = transportTo({&relay}, timing);
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    const auto took = timed([&] { EXPECT_TRUE(failsUnreachable(*transport, eventOf(1))); });
    EXPECT_GE(took, 290ms);
    EXPECT_LT(took, 2s);
}

TEST(RelayGuestRoomTransport, theTimeOfASendCountsFromTheCall) {
    MemoryRelay relay;
    relay.setAnswer(MemoryRelay::Answer::nothing);
    auto timing = quick();
    timing.takeTimeout = 3s;
    const auto transport = transportTo({&relay}, timing);
    std::atomic<bool> isBusy = false;
    transport->open(roomId, [&](const GuestRoomEvent&) {
        isBusy = true;
        std::this_thread::sleep_for(2s);
    });
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    relay.hand(eventOf(1));
    ASSERT_TRUE(eventually([&] { return isBusy.load(); }));
    const auto took = timed([&] { EXPECT_TRUE(failsUnreachable(*transport, eventOf(2))); });
    EXPECT_GE(took, 2990ms);
    EXPECT_LT(took, 4500ms);
}

TEST(RelayGuestRoomTransport, aRelayGetsRidOfAMessageOnlyOnceTheLastOneIsTaken) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    std::promise<void> release;
    std::atomic<bool> isBusy = false;
    Heard heard;
    transport->open(roomId, [&, feed = heard.feed()](const GuestRoomEvent& event) {
        if (!isBusy.exchange(true)) release.get_future().wait();
        feed(event);
    });
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1 && relay.handed() == 1; }));
    std::vector<std::string> sent;
    for (unsigned i = 1; i <= 50; ++i) {
        const GuestRoomEvent event = eventOf(i);
        sent.push_back(event.id);
        relay.hand(event);
    }
    ASSERT_TRUE(eventually([&] { return isBusy.load(); }));
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(relay.handed(), 2);
    release.set_value();
    EXPECT_TRUE(eventually([&] { return heard.ids() == sent; }));
}

TEST(RelayGuestRoomTransport, aRelayThatNeverStopsSendingHoldsNothingUp) {
    MemoryRelay flooding;
    MemoryRelay relay;
    flooding.setAnswer(MemoryRelay::Answer::nothing);
    const auto transport = transportTo({&flooding, &relay});
    transport->open(roomId, ignore);
    ASSERT_TRUE(
        eventually([&] { return flooding.subscribers() == 1 && relay.subscribers() == 1; }));
    flooding.flood();
    ASSERT_TRUE(eventually([&] { return flooding.handed() > 1000; }));
    EXPECT_LT(timed([&] { EXPECT_NO_THROW(transport->send(eventOf(1))); }), 1s);
    EXPECT_LT(timed([&] { transport->close(); }), 1s);
}

TEST(RelayGuestRoomTransport, aRelayThatCannotBeReachedFailsTheSendWithoutTheTimeout) {
    MemoryRelay relay;
    relay.setReachable(false);
    auto timing = quick();
    timing.takeTimeout = 10s;
    const auto transport = transportTo({&relay}, timing);
    transport->open(roomId, ignore);
    EXPECT_LT(timed([&] { EXPECT_TRUE(failsUnreachable(*transport, eventOf(1))); }), 2s);

    relay.setReachable(true);
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    EXPECT_NO_THROW(transport->send(eventOf(2)));
}

TEST(RelayGuestRoomTransport, aRelayThatDoesNotAnswerInTimeGetsANewConnection) {
    MemoryRelay relay;
    relay.hold();
    auto timing = quick();
    timing.openTimeout = 200ms;
    const auto transport = transportTo({&relay}, timing);
    transport->open(roomId, ignore);
    EXPECT_GE(timed([&] { EXPECT_TRUE(eventually([&] { return relay.connections() == 2; })); }),
              190ms);

    // The one given up does not open any more, and the one that opened stays.
    relay.release();
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    const int opened = relay.connections();
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(relay.connections(), opened);
    EXPECT_EQ(relay.subscribers(), 1);
}

TEST(RelayGuestRoomTransport, aDroppedConnectionIsOpenedAgainAndAsksForTheRoomAgain) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    Heard heard;
    transport->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    relay.dropAll();
    ASSERT_TRUE(eventually([&] { return relay.connections() == 2 && relay.subscribers() == 1; }));
    const GuestRoomEvent event = eventOf(1);
    transport->send(event);
    EXPECT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{event.id}; }));
}

TEST(RelayGuestRoomTransport, whatAReplacedConnectionStillSaysIsIgnored) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    Heard heard;
    transport->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    relay.dropAll();
    ASSERT_TRUE(eventually([&] { return relay.connections() == 2 && relay.subscribers() == 1; }));

    const RelaySocket::Events replaced = relay.firstEvents();
    replaced.onText("[\"EVENT\",\"kannu\"," + eventOf(1).json() + "]");
    replaced.onClosed("a second time");
    std::this_thread::sleep_for(150ms);
    EXPECT_TRUE(heard.ids().empty());
    EXPECT_EQ(relay.connections(), 2);
    EXPECT_EQ(relay.subscribers(), 1);
}

TEST(RelayGuestRoomTransport, aSubscriptionTheRelayClosesIsAskedForOnANewConnection) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    relay.say("[\"CLOSED\",\"kannu\",\"error: shutting down\"]");
    EXPECT_TRUE(eventually([&] { return relay.connections() == 2 && relay.subscribers() == 1; }));
}

TEST(RelayGuestRoomTransport, aRelayThatNoLongerAnswersAnAskGetsANewConnection) {
    MemoryRelay relay;
    auto timing = quick();
    timing.pingInterval = 50ms;
    const auto transport = transportTo({&relay}, timing);
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return relay.asks() >= 5; }));
    EXPECT_EQ(relay.connections(), 1);
    EXPECT_EQ(relay.subscribers(), 1);

    relay.setAnswersAsks(false);
    EXPECT_TRUE(eventually([&] { return relay.connections() == 2; }));
}

TEST(RelayGuestRoomTransport, closingFailsASendStillWaitingAndEndsTheConnections) {
    MemoryRelay relay;
    relay.setAnswer(MemoryRelay::Answer::nothing);
    auto timing = quick();
    timing.takeTimeout = 10s;
    const auto transport = transportTo({&relay}, timing);
    transport->open(roomId, ignore);
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    std::atomic<bool> failed = false;
    std::thread sending([&] { failed = failsUnreachable(*transport, eventOf(1)); });
    EXPECT_TRUE(eventually([&] { return relay.events() == 1; }));
    EXPECT_LT(timed([&] {
                  transport->close();
                  sending.join();
              }),
              2s);
    EXPECT_TRUE(failed);
    EXPECT_EQ(relay.subscribers(), 0);
    EXPECT_TRUE(failsUnreachable(*transport, eventOf(2)));
    std::this_thread::sleep_for(150ms);
    EXPECT_EQ(relay.connections(), 1);
}

TEST(RelayGuestRoomTransport, nothingArrivesOnceClosed) {
    MemoryRelay relay;
    const auto transport = transportTo({&relay});
    Heard heard;
    transport->open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    const RelaySocket::Events events = relay.firstEvents();
    transport->close();
    events.onText("[\"EVENT\",\"kannu\"," + eventOf(1).json() + "]");
    std::this_thread::sleep_for(100ms);
    EXPECT_TRUE(heard.ids().empty());
}

}  // namespace
}  // namespace kannu::win
