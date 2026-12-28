#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "kannu/guest_room.h"
#include "kannu/models.h"
#include "kannu/win/relay_position_transport.h"
#include "memory_position_relay.h"
#include "transport_test_support.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::MemoryPositionRelay;
using test::timed;
using Reach = PositionTransport::Reach;

constexpr std::int64_t createdAt = 1'766'500'000;
const std::string key(64, 'a');
const auto ignore = [](const PositionEvent&) {};

// The ids of the events a transport handed on, in order.
class HeardPositions {
public:
    std::function<void(const PositionEvent&)> feed() {
        return [this](const PositionEvent& event) {
            std::lock_guard lock(mutex_);
            ids_.push_back(event.id);
        };
    }
    std::vector<std::string> ids() {
        std::lock_guard lock(mutex_);
        return ids_;
    }

private:
    std::mutex mutex_;
    std::vector<std::string> ids_;
};

class Lines {
public:
    std::function<void(const std::string&)> log() {
        return [this](const std::string& line) {
            std::lock_guard lock(mutex_);
            text_ += line + "\n";
        };
    }
    std::string all() {
        std::lock_guard lock(mutex_);
        return text_;
    }

private:
    std::mutex mutex_;
    std::string text_;
};

RelayPositionTiming fast(std::chrono::milliseconds sendLimit = 2000ms) {
    RelayPositionTiming timing;
    timing.sendLimit = sendLimit;
    timing.retryDelay = 20ms;
    timing.longestRetryDelay = 100ms;
    timing.pingInterval = 100ms;
    return timing;
}

// A transport to relays in memory, whose addresses are their places in the list.
std::unique_ptr<RelayPositionTransport> transportTo(std::vector<MemoryPositionRelay*> relays,
                                                    RelayPositionTiming timing = fast()) {
    std::vector<std::string> addresses;
    for (std::size_t i = 0; i < relays.size(); ++i) addresses.push_back(std::to_string(i));
    return std::make_unique<RelayPositionTransport>(
        std::move(addresses),
        [relays](const std::string& url, RelaySocket::Events events) {
            return relays[std::stoul(url)]->connect(std::move(events));
        },
        timing);
}

PositionEvent event(const GuestKey& author, std::int64_t at = createdAt) {
    return PositionEvent::make(Position{60.17, 24.94, 20, at}, author, key, at).value();
}

const GuestKey author = GuestKey::make();

TEST(RelayPositionTransport, handsAnEventToEveryRelayAndOpensNothingWithoutNeed) {
    MemoryPositionRelay first;
    MemoryPositionRelay second;
    const auto transport = transportTo({&first, &second});
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(first.connections(), 0);
    const PositionEvent sent = event(author);
    transport->send(sent, Reach::all);
    EXPECT_EQ(first.taken(), std::vector{sent.id});
    EXPECT_EQ(second.taken(), std::vector{sent.id});
    EXPECT_TRUE(eventually([&] { return first.open() == 0 && second.open() == 0; }));
}

TEST(RelayPositionTransport, oneRelayIsEnoughForAPositionAndNotForAnEnd) {
    MemoryPositionRelay first;
    MemoryPositionRelay second;
    second.stop();
    const auto transport = transportTo({&first, &second}, fast(400ms));
    EXPECT_NO_THROW(transport->send(event(author), Reach::one));
    EXPECT_THROW(transport->send(event(author), Reach::all), Error);
}

TEST(RelayPositionTransport, anEventWaitsForARelayThatComesBackInTime) {
    MemoryPositionRelay relay;
    relay.stop();
    const auto transport = transportTo({&relay});
    auto sent = std::async(std::launch::async, [&] { transport->send(event(author), Reach::all); });
    std::this_thread::sleep_for(150ms);
    relay.startAgain();
    EXPECT_NO_THROW(sent.get());
}

TEST(RelayPositionTransport, aRefusalFailsAtOnce) {
    MemoryPositionRelay relay;
    relay.answer("blocked: not here");
    const auto transport = transportTo({&relay}, fast(60s));
    EXPECT_LT(timed([&] { EXPECT_THROW(transport->send(event(author), Reach::one), Error); }), 30s);
}

TEST(RelayPositionTransport, aRelayThatHasTheEventOrALaterOneTookIt) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    for (const char* reason : {"duplicate: have it", "replaced: have a newer one"}) {
        relay.answer(reason);
        EXPECT_NO_THROW(transport->send(event(author), Reach::all)) << reason;
    }
}

TEST(RelayPositionTransport, aSilentRelayFailsTheEventWhenItsTimeIsUp) {
    MemoryPositionRelay relay;
    relay.answer({});
    const auto transport = transportTo({&relay}, fast(200ms));
    EXPECT_GE(timed([&] { EXPECT_THROW(transport->send(event(author), Reach::one), Error); }),
              190ms);
}

TEST(RelayPositionTransport, hearsTheNewestOfEachAuthorAndTheNextOnes) {
    const GuestKey other = GuestKey::make();
    MemoryPositionRelay relay;
    const auto sender = transportTo({&relay});
    const PositionEvent first = event(author);
    const PositionEvent next = event(author, createdAt + 60);
    sender->send(first, Reach::one);
    sender->send(event(other), Reach::one);
    const auto transport = transportTo({&relay});
    HeardPositions heard;
    transport->subscribe({author.publicKey()}, heard.feed());
    EXPECT_TRUE(eventually([&] { return !heard.ids().empty(); }));
    sender->send(next, Reach::one);
    sender->send(event(other, createdAt + 60), Reach::one);
    EXPECT_TRUE(eventually([&] { return heard.ids().back() == next.id; }));
    EXPECT_EQ(heard.ids().front(), first.id);

    const PositionEvent others = event(other, createdAt + 120);
    transport->subscribe({other.publicKey()}, heard.feed());
    sender->send(others, Reach::one);
    EXPECT_TRUE(eventually([&] { return heard.ids().back() == others.id; }));
    EXPECT_EQ(relay.asked(), (std::vector<std::vector<std::string>>{{other.publicKey()}}));
    // One for each event that was sent alone, and one for the question.
    EXPECT_EQ(relay.connections(), 5 + 1);
}

TEST(RelayPositionTransport, askingForNobodyEndsTheConnection) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    transport->subscribe({author.publicKey()}, ignore);
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    transport->subscribe({}, {});
    EXPECT_TRUE(eventually([&] { return relay.open() == 0; }));
    std::this_thread::sleep_for(150ms);
    EXPECT_EQ(relay.connections(), 1);
}

TEST(RelayPositionTransport, asksAgainAfterADropAndAfterAnEndedQuestion) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    transport->subscribe({author.publicKey()}, ignore);
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    relay.dropAll();
    EXPECT_TRUE(eventually([&] { return relay.connections() == 2 && relay.asked().size() == 1; }));
    relay.say(R"(["CLOSED","kannu","error: shutting down"])");
    EXPECT_TRUE(eventually([&] { return relay.connections() == 3 && relay.asked().size() == 1; }));
}

TEST(RelayPositionTransport, leavesAConnectionThatIsOpenAndSilent) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    Lines lines;
    transport->setLog(lines.log());
    transport->subscribe({author.publicKey()}, ignore);
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    // Asked again and again, a relay that answers keeps its connection.
    std::this_thread::sleep_for(350ms);
    EXPECT_EQ(relay.connections(), 1);
    relay.freeze();
    EXPECT_TRUE(eventually([&] { return relay.connections() > 1 && relay.asked().size() == 1; }));
    EXPECT_NE(lines.all().find("dropped: it no longer answers"), std::string::npos);
}

TEST(RelayPositionTransport, leavesARelayThatSendsTooMuchAtOnce) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    transport->subscribe({author.publicKey()}, ignore);
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    relay.say("[\"NOTICE\",\"" + std::string(1 << 16, 'x') + "\"]");
    EXPECT_TRUE(eventually([&] { return relay.connections() == 2 && relay.asked().size() == 1; }));
}

TEST(RelayPositionTransport, passesOverWhatIsNoEvent) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    HeardPositions heard;
    transport->subscribe({author.publicKey()}, heard.feed());
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    for (const char* text : {"", "[]", "{", R"(["EVENT","kannu",{}])", R"(["NOTICE","hello"])"})
        relay.say(text);
    transport->send(event(author), Reach::one);
    EXPECT_TRUE(eventually([&] { return !heard.ids().empty(); }));
    EXPECT_EQ(relay.connections(), 1);
}

TEST(RelayPositionTransport, closingFailsWhatWaitsAndWhatComesAfter) {
    MemoryPositionRelay relay;
    relay.answer({});
    const auto transport = transportTo({&relay}, fast(60s));
    transport->subscribe({author.publicKey()}, ignore);
    auto sent = std::async(std::launch::async, [&] { transport->send(event(author), Reach::one); });
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    transport->close();
    EXPECT_THROW(sent.get(), Error);
    EXPECT_THROW(transport->send(event(author), Reach::one), Error);
    transport->subscribe({author.publicKey()}, ignore);
    EXPECT_TRUE(eventually([&] { return relay.open() == 0; }));
}

TEST(RelayPositionTransport, itsLogNamesNoEvent) {
    MemoryPositionRelay relay;
    const auto transport = transportTo({&relay});
    Lines lines;
    transport->setLog(lines.log());
    const PositionEvent sent = event(author);
    transport->send(sent, Reach::one);
    relay.answer("blocked: " + sent.id + " of " + sent.pubkey);
    EXPECT_THROW(transport->send(sent, Reach::one), Error);
    relay.answer(sent.pubkey);
    EXPECT_THROW(transport->send(sent, Reach::one), Error);
    const std::string text = lines.all();
    EXPECT_NE(text.find("an event was taken: yes"), std::string::npos);
    EXPECT_NE(text.find("refused an event: blocked"), std::string::npos);
    EXPECT_NE(text.find("refused an event: no reason"), std::string::npos);
    EXPECT_EQ(text.find(sent.id), std::string::npos);
    EXPECT_EQ(text.find(sent.pubkey), std::string::npos);
}

}  // namespace
}  // namespace kannu::win
