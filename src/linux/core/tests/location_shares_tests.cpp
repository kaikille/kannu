#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef __linux__
#include <pthread.h>
#endif

#include "fake_chat_service.h"
#include "fake_location_share_store.h"
#include "fake_position_transport.h"
#include "guest_test_rooms.h"
#include "kannu/location_shares.h"

// The rules of the live map in src/docs/design.md, against a fake group, a relay in memory and a
// clock the tests set.
namespace kannu {
namespace {

using namespace std::chrono_literals;
using test::FakeChatService;
using test::FakeGroupHub;
using test::FakeLocationShareStore;
using test::FakePositionRelay;
using test::FakePositionTransport;
using test::numberedKey;
using test::testAccount;
using Outcome = LocationShares::Outcome;
using Outcomes = std::map<std::string, Outcome>;
using Stopped = LocationShares::Stopped;
using Type = LocationShareNotice::Type;

const std::string group = "group";
constexpr std::int64_t start = test::guestNow;
constexpr std::int64_t day = 24 * 3600;

bool eventually(const std::function<bool()>& condition) {
    for (int i = 0; i < 400; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return condition();
}

void settle() { std::this_thread::sleep_for(40ms); }

std::optional<Error::Code> errorOf(const std::function<void()>& action) {
    try {
        action();
    } catch (const Error& error) {
        return error.code();
    }
    return std::nullopt;
}

const Error offline(Error::Code::other, "offline");

// The world the devices share: a clock, a group and two relays.
struct World {
    std::atomic<std::int64_t> now{start * 1000};
    std::shared_ptr<FakeGroupHub> hub = std::make_shared<FakeGroupHub>();
    std::shared_ptr<FakePositionRelay> relay = std::make_shared<FakePositionRelay>();
    std::shared_ptr<FakePositionRelay> secondRelay = std::make_shared<FakePositionRelay>();

    std::int64_t seconds() const { return now / 1000; }
    void pass(std::int64_t seconds) { now += seconds * 1000; }
    void setRelaysRefuse(bool refuse) {
        relay->setRefuses(refuse);
        secondRelay->setRefuses(refuse);
    }
};

// One device of an account: its location shares and their fakes.
struct Device {
    Device(
        World& world, const std::string& account,
        std::shared_ptr<FakeLocationShareStore> kept = std::make_shared<FakeLocationShareStore>())
        : world(world), account(account), store(std::move(kept)) {
        for (const std::string& id : {group, std::string("other")})
            service->setMembers({"alice", "bob", "carol"}, id);
        service->setClock([&world] { return world.seconds(); });
        service->setHub(world.hub);
        world.hub->add(service, account);
        restart();
    }

    void restart() {
        shares.reset();
        shares = std::make_unique<LocationShares>(
            testAccount(account), service,
            std::make_shared<FakePositionTransport>(
                std::vector<std::shared_ptr<FakePositionRelay>>{world.relay, world.secondRelay}),
            store, [this] { return world.now + behind; });
    }

    // Waits for the looks that a start or a stop set off, and leaves none under way.
    void rest() {
        restart();
        shares->follow(group);
    }

    // Delivers a notice to this device alone, as its Marmot would.
    void receive(const LocationShareNotice& notice, const std::string& sender) {
        GroupMessage message;
        message.id = "message";
        message.senderId = sender;
        message.kind = notice.kind();
        message.content = notice.content();
        service->pushEvent(GroupEvent{account, group, message});
    }

    void groupChanged() { service->pushEvent(GroupEvent{account, group, GroupStateChanged{}}); }

    std::optional<LocationShares::Sharer> sharer(const std::string& id) {
        for (const auto& each : shares->sharers(group))
            if (each.accountId == id) return each;
        return std::nullopt;
    }
    std::optional<Position> position(const std::string& id) {
        const auto found = sharer(id);
        return found ? found->position : std::nullopt;
    }

    Position here(double latitude = 1.5) const { return {latitude, 2.5, 5, world.seconds()}; }
    Outcome send(double latitude = 1.5) {
        const auto outcomes = shares->send(here(latitude));
        const auto found = outcomes.find(group);
        return found == outcomes.end() ? Outcome::ended : found->second;
    }

    std::vector<LocationShareNotice> sent() {
        std::vector<LocationShareNotice> notices;
        for (const auto& event : service->sentEvents())
            if (const auto notice = LocationShareNotice::parse(event.kind, event.content))
                notices.push_back(*notice);
        return notices;
    }
    std::vector<OwnLocationShare> kept() { return store->load(account); }

    World& world;
    std::string account;
    // Added to the world's clock, in milliseconds.
    std::atomic<std::int64_t> behind = 0;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeLocationShareStore> store;
    std::unique_ptr<LocationShares> shares;
};

// A share as another member's 4840 names it, whose events a test makes itself.
struct Announced {
    explicit Announced(unsigned number, std::string share = "a1000000000000000000000000000001")
        : author(numberedKey(number)), share(std::move(share)) {}

    LocationShareNotice on(std::int64_t at = start * 1000,
                           std::optional<std::int64_t> until = std::nullopt) const {
        return {Type::on, share, at, author.publicKey(), key, until};
    }
    PositionEvent event(double latitude, std::int64_t createdAt) const {
        return *PositionEvent::make(Position{latitude, 2.5, 5, createdAt}, author, key, createdAt);
    }
    PositionEvent closing(std::int64_t createdAt) const {
        return *PositionEvent::make(std::nullopt, author, key, createdAt);
    }

    GuestKey author;
    std::string share;
    std::string key = std::string(64, '7');
};

// What a member who watches learns

class Watching : public testing::Test {
protected:
    void SetUp() override {
        bob.shares->follow(group);
        bob.shares->openMap(group);
    }
    // Hands bob a notice and waits until it was read.
    void receive(const LocationShareNotice& notice, const std::string& sender = "alice") {
        std::atomic<int> count = 0;
        const auto changes = bob.shares->changes([&](const std::string&) { ++count; });
        bob.receive(notice, sender);
        EXPECT_TRUE(eventually([&] { return count > 0; }));
    }
    std::optional<double> latitude(const std::string& id = "alice") {
        const auto position = bob.position(id);
        return position ? std::optional(position->latitude) : std::nullopt;
    }

    World world;
    Device bob{world, "bob"};
    Announced first{3};
    Announced second{4};
    Announced other{5, "b2000000000000000000000000000002"};
};

TEST_F(Watching, aMemberWhoSharesIsShownWithTheirLastPosition) {
    receive(first.on(start * 1000, start + 3600));
    world.pass(30);
    ASSERT_TRUE(bob.sharer("alice"));
    EXPECT_EQ(bob.sharer("alice")->until, start + 3600);
    EXPECT_EQ(bob.sharer("alice")->announcedAt, start);
    EXPECT_FALSE(bob.sharer("alice")->position);

    world.relay->push(first.event(1, start + 30));
    world.pass(300);
    EXPECT_EQ(bob.position("alice"), (Position{1, 2.5, 5, start + 30}));
    EXPECT_EQ(bob.sharer("alice")->age, 300);
    EXPECT_EQ(bob.shares->sharers(group).size(), 1u);
    EXPECT_TRUE(bob.shares->sharers("other").empty());
}

TEST_F(Watching, everyChangeIsToldWithItsGroup) {
    std::atomic<int> count = 0;
    const auto changes = bob.shares->changes([&](const std::string& groupId) {
        EXPECT_EQ(groupId, group);
        ++count;
    });
    receive(first.on());
    EXPECT_TRUE(eventually([&] { return count == 1; }));
    const auto event = first.event(1, start);
    world.relay->push(event);
    EXPECT_EQ(count, 2);
    // The other relay's copy.
    world.secondRelay->push(event);
    EXPECT_EQ(count, 2);
}

TEST_F(Watching, theNewestAnnouncementCounts) {
    receive(first.on(start * 1000 + 5));
    EXPECT_EQ(bob.sharer("alice")->announcedAt, start);
    world.relay->push(first.event(1, start));
    receive(second.on(start * 1000 + 4, start + 60));
    EXPECT_FALSE(bob.sharer("alice")->until);
    receive(first.on(start * 1000 + 5));
    EXPECT_EQ(latitude(), 1);

    receive(second.on(start * 1000 + 6, start + 60));
    EXPECT_EQ(bob.sharer("alice")->until, start + 60);
    world.relay->push(first.event(2, start + 1));
    EXPECT_EQ(latitude(), 1);
    world.relay->push(second.event(3, start + 1));
    EXPECT_EQ(latitude(), 3);
}

TEST_F(Watching, ofTwoWithTheSameTimeTheHigherAuthorCounts) {
    const bool isFirstHigher = first.author.publicKey() > second.author.publicKey();
    const Announced& higher = isFirstHigher ? first : second;
    const Announced& lower = isFirstHigher ? second : first;
    receive(higher.on());
    receive(lower.on());
    world.relay->push(lower.event(1, start));
    world.relay->push(higher.event(2, start));
    EXPECT_EQ(latitude(), 2);
    receive(lower.on(), "carol");
    receive(higher.on(), "carol");
    EXPECT_EQ(latitude("carol"), std::nullopt);
    world.relay->push(higher.event(3, start + 1));
    EXPECT_EQ(latitude("carol"), 3);
}

TEST_F(Watching, anEndCountsUnderEveryKeyAndBeforeItsStart) {
    receive(first.on());
    receive(LocationShareNotice::off(first.share));
    EXPECT_FALSE(bob.sharer("alice"));
    // The phone changed its key before it learned of the Stop.
    receive(second.on(start * 1000 + 9));
    EXPECT_FALSE(bob.sharer("alice"));

    receive(LocationShareNotice::off(other.share), "carol");
    receive(other.on(), "carol");
    EXPECT_FALSE(bob.sharer("carol"));
}

TEST_F(Watching, anotherMemberCannotEndAShare) {
    receive(first.on());
    receive(LocationShareNotice::off(first.share), "carol");
    EXPECT_TRUE(bob.sharer("alice"));
}

TEST_F(Watching, whatTheGroupWentOnWithoutCountsNoLonger) {
    const auto newer = second.on(start * 1000 + 1);
    receive(first.on());
    receive(newer);
    world.relay->push(second.event(2, start));
    EXPECT_EQ(latitude(), 2);
    bob.service->invalidate(newer.content());
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] {
        world.relay->push(first.event(1, start + 1));
        return latitude() == 1;
    }));

    const auto off = LocationShareNotice::off(first.share);
    receive(off);
    EXPECT_FALSE(bob.sharer("alice"));
    bob.service->invalidate(off.content());
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] { return bob.sharer("alice").has_value(); }));
}

TEST_F(Watching, noOlderShareTakesThePlaceOfOneThatEnded) {
    receive(first.on(start * 1000));
    receive(other.on(start * 1000 + 1));
    receive(LocationShareNotice::off(other.share));
    EXPECT_FALSE(bob.sharer("alice"));

    receive(first.on(start * 1000), "carol");
    receive(other.on(start * 1000 + 1, start + 60), "carol");
    world.pass(60);
    EXPECT_FALSE(bob.sharer("carol"));
}

TEST_F(Watching, aShareCountsUntilItsEnd) {
    receive(first.on(start * 1000, start + 60));
    world.pass(59);
    EXPECT_TRUE(bob.sharer("alice"));
    world.pass(1);
    EXPECT_FALSE(bob.sharer("alice"));
}

TEST_F(Watching, anAnnouncementCountsForSevenDays) {
    receive(first.on());
    world.now = (start + 7 * day) * 1000 - 1;
    EXPECT_TRUE(bob.sharer("alice"));
    world.now += 1;
    EXPECT_FALSE(bob.sharer("alice"));
}

TEST_F(Watching, anAnnouncementFromFarAheadIsIgnored) {
    receive(first.on((start + 7 * day) * 1000 + 1));
    EXPECT_FALSE(bob.sharer("alice"));
    // It holds back no later one either.
    receive(second.on(start * 1000));
    EXPECT_TRUE(bob.sharer("alice"));
    receive(first.on((start + 7 * day) * 1000));
    world.relay->push(first.event(1, start));
    EXPECT_EQ(latitude(), 1);
}

TEST_F(Watching, anAnnouncementReadBeforeTheClockWasSetBackHoldsNothingBack) {
    world.pass(30 * day);
    receive(first.on(world.now));
    EXPECT_TRUE(bob.sharer("alice"));
    world.pass(-30 * day);
    EXPECT_FALSE(bob.sharer("alice"));
    receive(second.on(start * 1000));
    EXPECT_TRUE(bob.sharer("alice"));
}

TEST_F(Watching, onlyAMemberOfTheGroupNowIsShown) {
    receive(first.on(), "dave");
    EXPECT_FALSE(bob.sharer("dave"));
    receive(first.on());
    EXPECT_TRUE(bob.sharer("alice"));
    bob.service->setMembers({"bob", "carol", "dave"}, group);
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice") && bob.sharer("dave"); }));
    bob.service->setIsInGroup(false, group);
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] { return bob.shares->sharers(group).empty(); }));
}

TEST_F(Watching, anAppThatStartsLaterReadsWhatIsStored) {
    receive(other.on(start * 1000 + 1), "carol");
    receive(LocationShareNotice::off(other.share), "carol");
    receive(first.on());
    bob.restart();
    EXPECT_TRUE(bob.shares->sharers(group).empty());
    bob.shares->follow(group);
    EXPECT_TRUE(bob.sharer("alice"));
    EXPECT_FALSE(bob.sharer("carol"));

    bob.restart();
    bob.shares->openMap(group);
    EXPECT_TRUE(bob.sharer("alice"));
}

TEST_F(Watching, theRelaysAreAskedOnlyWhileTheMapIsOpen) {
    const auto authors = [](std::vector<const Announced*> of) {
        std::vector<std::string> keys;
        for (const auto* each : of) keys.push_back(each->author.publicKey());
        std::sort(keys.begin(), keys.end());
        return keys;
    };
    bob.shares->closeMap();
    receive(first.on());
    EXPECT_TRUE(world.relay->asked().empty());

    bob.shares->openMap(group);
    // What a look finds unchanged is not asked again.
    bob.shares->follow(group);
    receive(other.on(), "carol");
    receive(second.on(start * 1000 + 1));
    receive(LocationShareNotice::off(first.share));
    EXPECT_EQ(world.relay->asked(), (std::vector<std::vector<std::string>>{
                                        authors({&first}), authors({&first, &other}),
                                        authors({&second, &other}), authors({&other})}));
    bob.shares->closeMap();
    world.relay->push(other.event(1, start));
    EXPECT_FALSE(bob.position("carol"));
    EXPECT_EQ(world.relay->asked().size(), 4u);
}

TEST_F(Watching, aLateOrRepeatedPositionChangesNothing) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    world.relay->push(first.event(2, start - 1));
    EXPECT_EQ(latitude(), 1);
    world.relay->push(first.event(3, start + 1));
    EXPECT_EQ(latitude(), 3);
}

TEST_F(Watching, ofTwoPositionsWithTheSameTimeTheLowerIdCounts) {
    receive(first.on());
    auto lower = first.event(1, start);
    auto higher = first.event(2, start);
    std::optional<double> expected = 1;
    if (higher.id < lower.id) {
        std::swap(lower, higher);
        expected = 2;
    }
    world.relay->push(higher);
    world.relay->push(lower);
    EXPECT_EQ(latitude(), expected);
    world.relay->push(higher);
    EXPECT_EQ(latitude(), expected);
}

TEST_F(Watching, aPositionFromTheFutureWaitsForItsTime) {
    receive(first.on());
    world.relay->push(first.event(1, start + 600));
    EXPECT_EQ(latitude(), 1);
    EXPECT_EQ(bob.sharer("alice")->age, 0);
    // A relay hands each of these over once.
    world.relay->push(first.event(2, start + 601));
    EXPECT_EQ(latitude(), 1);
    world.pass(1);
    EXPECT_EQ(latitude(), 2);

    world.relay->push(first.event(4, start + 700));
    world.relay->push(first.event(3, start + 650));
    Announced elsewhere = first;
    elsewhere.key = std::string(64, '8');
    world.relay->push(elsewhere.event(5, start + 701));
    world.pass(98);
    EXPECT_EQ(latitude(), 2);
    world.pass(1);
    EXPECT_EQ(latitude(), 4);
}

TEST_F(Watching, whatWaitedUnderAKeyGoesWithIt) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    world.relay->push(first.event(2, start + 760));
    receive(second.on(start * 1000 + 1));
    // It holds back none of the new key.
    world.relay->push(second.event(3, start + 700));
    EXPECT_EQ(latitude(), 1);
    world.pass(100);
    EXPECT_EQ(latitude(), 3);
    world.pass(60);
    EXPECT_EQ(latitude(), 3);
}

TEST_F(Watching, anExpiredPositionIsIgnored) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    world.pass(day + 1);
    world.relay->push(first.event(2, start + 1));
    world.pass(-2);
    EXPECT_EQ(latitude(), 1);
    world.relay->push(first.event(2, start + 1));
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Watching, aPositionFromTheSharesEndOnIsIgnored) {
    receive(first.on(start * 1000, start + 60));
    world.relay->push(first.event(1, start + 60));
    EXPECT_EQ(latitude(), std::nullopt);
    world.relay->push(first.event(2, start + 59));
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Watching, aPositionGoesADayAfterItWasMeasured) {
    receive(first.on());
    world.relay->push(
        *PositionEvent::make(Position{1, 2.5, 5, start - 1000}, first.author, first.key, start));
    world.pass(day - 1001);
    EXPECT_EQ(latitude(), 1);
    EXPECT_EQ(bob.sharer("alice")->age, day - 1);
    world.pass(1);
    EXPECT_EQ(latitude(), std::nullopt);
    EXPECT_TRUE(bob.sharer("alice"));
}

TEST_F(Watching, aClosingEventTakesThePositionAwayAndTheShareGoesOn) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    world.relay->push(first.closing(start + 1));
    EXPECT_TRUE(bob.sharer("alice"));
    EXPECT_EQ(latitude(), std::nullopt);
    world.relay->push(first.event(1, start));
    EXPECT_EQ(latitude(), std::nullopt);
    world.relay->push(first.event(2, start + 2));
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Watching, thePositionStaysThroughAChangeOfKey) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    // On its way when the new key came, so the transport still hands it over.
    receive(second.on(start * 1000 + 1));
    EXPECT_EQ(latitude(), 1);
    world.relay->push(first.closing(start + 1));
    EXPECT_EQ(latitude(), 1);
    // The new key's clock starts anew.
    world.relay->push(second.event(2, start - 5));
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Watching, thePositionGoesWithItsShare) {
    receive(first.on());
    world.relay->push(first.event(1, start));
    receive(other.on(start * 1000 + 1));
    EXPECT_TRUE(bob.sharer("alice"));
    EXPECT_EQ(latitude(), std::nullopt);
}

TEST_F(Watching, anEventThatIsNotWholeOrNotOfTheShareIsIgnored) {
    receive(first.on());
    auto changed = first.event(1, start);
    changed.sig[0] = changed.sig[0] == 'a' ? 'b' : 'a';
    world.relay->push(changed);
    Announced elsewhere = first;
    elsewhere.key = std::string(64, '8');
    world.relay->push(elsewhere.event(1, start));
    EXPECT_EQ(latitude(), std::nullopt);
    // Neither holds back a sound one of the same time.
    world.relay->push(first.event(2, start - 1));
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Watching, aMemberWhoCopiesAnAuthorTakesNobodyOffTheMap) {
    receive(first.on());
    auto copied = first.on(start * 1000 + 1);
    copied.key = std::string(64, '8');
    receive(copied, "carol");
    world.relay->push(first.event(1, start));
    EXPECT_EQ(latitude(), 1);
    EXPECT_EQ(latitude("carol"), std::nullopt);
    copied.key = first.key;
    copied.at += 1;
    receive(copied, "carol");
    world.relay->push(first.event(2, start + 1));
    EXPECT_EQ(latitude(), 2);
    EXPECT_EQ(latitude("carol"), 2);
}

TEST_F(Watching, eventsOfAnotherAccountOfTheDeviceAreLeftAlone) {
    GroupMessage message;
    message.senderId = "alice";
    message.kind = first.on().kind();
    message.content = first.on().content();
    bob.service->pushEvent(GroupEvent{"dora", group, message});
    settle();
    EXPECT_TRUE(bob.shares->sharers(group).empty());
}

TEST_F(Watching, openingTheMapJudgesTheGroupAgain) {
    receive(first.on());
    receive(other.on(), "carol");
    bob.shares->closeMap();
    // No event says so.
    bob.service->invalidate(first.on().content());
    bob.shares->openMap(group);
    EXPECT_FALSE(bob.sharer("alice"));
    EXPECT_TRUE(bob.sharer("carol"));
    bob.service->setMembers({"alice", "bob"}, group);
    bob.shares->openMap(group);
    EXPECT_FALSE(bob.sharer("carol"));

    // One that cannot be read shows what was read last.
    receive(first.on());
    bob.service->setFailure(offline);
    bob.shares->openMap(group);
    EXPECT_TRUE(bob.sharer("alice"));
    EXPECT_TRUE(errorOf([&] { bob.shares->openMap("other"); }));
    bob.service->setFailure(std::nullopt);
}

TEST_F(Watching, aGroupThatCouldNotBeReadIsReadAgain) {
    receive(first.on());
    bob.service->setFailure(offline);
    receive(LocationShareNotice::off(first.share));
    EXPECT_TRUE(bob.sharer("alice"));
    bob.service->setFailure(std::nullopt);
    bob.shares->resume();
    EXPECT_FALSE(bob.sharer("alice"));

    receive(other.on(start * 1000 + 1));
    bob.service->setFailure(offline);
    receive(LocationShareNotice::off(other.share));
    EXPECT_TRUE(bob.sharer("alice"));
    bob.service->setFailure(std::nullopt);
    // Without anyone asking, after a second.
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
}

TEST_F(Watching, aFirstReadThatFailsIsRepeated) {
    Device carol(world, "carol");
    std::atomic<int> failures = 0;
    carol.shares->setLog([&](const std::string&) { ++failures; });
    carol.service->setFailure(offline);
    carol.receive(first.on(), "alice");
    EXPECT_TRUE(eventually([&] { return failures > 0; }));
    carol.service->setFailure(std::nullopt);
    EXPECT_FALSE(carol.sharer("alice"));
    EXPECT_TRUE(eventually([&] { return carol.sharer("alice").has_value(); }));
}

TEST_F(Watching, onlyWhatMayChangeAShareIsRead) {
    std::atomic<int> reads = 0;
    bob.service->onRoster([&] { ++reads; });
    const auto readsAfter = [&](const GroupEvent& event) {
        reads = 0;
        bob.service->pushEvent(event);
        // Once the read is through, if there is one.
        bob.restart();
        const int count = reads;
        bob.shares->follow(group);
        return count;
    };
    GroupMessage chat;
    chat.id = "chat";
    chat.senderId = "alice";
    chat.kind = 9;
    chat.content = first.on().content();
    EXPECT_EQ(readsAfter({"bob", group, chat}), 0);
    EXPECT_EQ(readsAfter({"bob", "nobody follows", GroupStateChanged{}}), 0);
    EXPECT_EQ(readsAfter({"bob", group, GroupStateChanged{}}), 1);
    chat.kind = LocationShareNotice::onKind;
    EXPECT_EQ(readsAfter({"bob", "nobody follows", chat}), 1);
    bob.shares.reset();
}

TEST_F(Watching, aMapThatIsStillReadUndoesNoLaterCall) {
    receive(first.on());
    receive(other.on(), "carol");
    bob.service->onRoster([&] { bob.shares->closeMap(); });
    bob.shares->openMap(group);
    EXPECT_TRUE(world.relay->watched().empty());

    std::promise<void> released;
    std::atomic<bool> isReading = false;
    bob.service->onRoster([&, wait = released.get_future().share()] {
        isReading = true;
        wait.wait();
    });
    auto older = std::async(std::launch::async, [&] { bob.shares->openMap(group); });
    EXPECT_TRUE(eventually([&] { return isReading.load(); }));
    auto newer = std::async(std::launch::async, [&] { bob.shares->openMap("other"); });
    settle();
    released.set_value();
    older.get();
    newer.get();
    bob.service->onRoster({});
    world.relay->push(first.event(1, start));
    EXPECT_EQ(latitude(), std::nullopt);
}

TEST_F(Watching, aFloodOfEventsIsReadOnceMore) {
    std::promise<void> released;
    std::atomic<int> looks = 0;
    bob.service->onRoster([&, wait = released.get_future().share()] {
        ++looks;
        wait.wait();
    });
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] { return looks == 1; }));
    for (int i = 0; i < 50; ++i) bob.groupChanged();
    bob.receive(first.on(), "alice");
    released.set_value();
    EXPECT_TRUE(eventually([&] { return bob.sharer("alice").has_value(); }));
    settle();
    EXPECT_EQ(looks, 2);
    bob.service->onRoster({});
}

TEST_F(Watching, theRelaysAreAskedForMembersAlone) {
    receive(first.on(), "dave");
    EXPECT_TRUE(world.relay->asked().empty());
    bob.service->setMembers({"alice", "bob", "dave"}, group);
    bob.groupChanged();
    EXPECT_TRUE(eventually([&] { return world.relay->asked().size() == 1; }));
    bob.service->setIsInGroup(false, group);
    bob.groupChanged();
    world.relay->push(first.event(1, start));
    EXPECT_TRUE(eventually([&] { return bob.shares->sharers(group).empty(); }));
    EXPECT_TRUE(eventually([&] { return world.relay->watched().empty(); }));
    EXPECT_EQ(world.relay->asked().size(), 1u);
}

TEST_F(Watching, aCopiedAuthorThatComesFirstHidesNobody) {
    auto copied = first.on();
    copied.key = std::string(64, '8');
    receive(copied, "carol");
    world.relay->carry(first.event(1, start));
    EXPECT_EQ(latitude("carol"), std::nullopt);
    // The relay is asked again, since it hands an event over once.
    receive(first.on());
    EXPECT_EQ(latitude(), 1);
}

TEST_F(Watching, nobodyMovesAnotherMember) {
    other.key = std::string(64, '8');
    receive(first.on());
    receive(other.on(), "carol");
    // Everyone in the group has every key, so Carol can seal with Alice's.
    world.relay->push(
        *PositionEvent::make(Position{9, 2.5, 5, start}, other.author, first.key, start));
    EXPECT_EQ(latitude(), std::nullopt);
    EXPECT_EQ(latitude("carol"), std::nullopt);
}

TEST_F(Watching, anEarlyEventOfAnEarlierKeyIsNeverTaken) {
    receive(first.on());
    world.relay->push(first.event(1, start + 700));
    // The same person again under another author, whose key opens the old event too.
    receive(second.on(start * 1000 + 1));
    world.pass(700);
    EXPECT_TRUE(bob.sharer("alice"));
    EXPECT_EQ(latitude(), std::nullopt);
}

// What the device that shares does

class Sharing : public testing::Test {
protected:
    void SetUp() override {
        bob.shares->follow(group);
        bob.shares->openMap(group);
    }
    std::vector<PositionEvent> events() { return world.relay->events(); }
    std::optional<double> latitude() {
        const auto position = bob.position("alice");
        return position ? std::optional(position->latitude) : std::nullopt;
    }
    bool isSeenAt(double expected) {
        return eventually([&] { return latitude() == expected; });
    }
    // Whether an event is under the keys a 4840 named, and what it holds.
    static std::optional<OpenedPosition> opened(const PositionEvent& event,
                                                const LocationShareNotice& notice) {
        return event.pubkey == notice.author ? event.open(notice.key) : std::nullopt;
    }
    static bool isClosing(const PositionEvent& event, const LocationShareNotice& notice) {
        return opened(event, notice) == OpenedPosition{};
    }
    // Sends a position, waits a minute and changes the group, so that the next one needs a new key.
    LocationShareNotice shareUntilAKeyIsDue() {
        alice.shares->start(group, std::nullopt);
        EXPECT_EQ(alice.send(1), Outcome::sent);
        EXPECT_TRUE(isSeenAt(1));
        world.pass(60);
        alice.service->setDeviceCount(2, "bob", group);
        return alice.sent()[0];
    }

    World world;
    Device alice{world, "alice"};
    Device bob{world, "bob"};
};

TEST_F(Sharing, aShareTellsTheGroupAndThenSendsPositions) {
    alice.shares->start(group, start + 3600);
    ASSERT_EQ(alice.sent().size(), 1u);
    const auto notice = alice.sent()[0];
    EXPECT_EQ(notice.type, Type::on);
    EXPECT_EQ(notice.at, start * 1000);
    EXPECT_EQ(notice.until, start + 3600);
    EXPECT_TRUE(events().empty());
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{group, start + 3600}}));
    EXPECT_TRUE(alice.sharer("alice"));

    EXPECT_EQ(alice.send(), Outcome::sent);
    ASSERT_EQ(events().size(), 1u);
    EXPECT_EQ(events()[0].createdAt, start);
    // Its end would tell the relay when the share ends.
    EXPECT_EQ(events()[0].expiration(), start + day);
    EXPECT_EQ(world.secondRelay->events(), events());
    EXPECT_EQ(opened(events()[0], notice), OpenedPosition{alice.here()});
    EXPECT_TRUE(isSeenAt(1.5));
    EXPECT_EQ(alice.sent().size(), 1u);
}

TEST_F(Sharing, twoSharesHaveNothingInCommon) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.send();
    const auto sent = alice.sent();
    ASSERT_EQ(sent.size(), 2u);
    EXPECT_NE(sent[0].share, sent[1].share);
    EXPECT_NE(sent[0].author, sent[1].author);
    EXPECT_NE(sent[0].key, sent[1].key);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(opened(events()[0], sent[0]));
    EXPECT_TRUE(opened(events()[1], sent[1]));
}

TEST_F(Sharing, anEndThatHasPassedStartsNothing) {
    alice.shares->start(group, start);
    EXPECT_TRUE(alice.sent().empty());
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStartTheGroupWasNotToldOfSharesNothing) {
    alice.service->setSendFailure(offline);
    EXPECT_EQ(errorOf([&] { alice.shares->start(group, std::nullopt); }), Error::Code::other);
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());
    EXPECT_TRUE(events().empty());

    // The 4840 may have gone out all the same, so its end is still told.
    alice.service->setSendFailure(std::nullopt);
    alice.shares->resume();
    ASSERT_EQ(alice.sent().size(), 1u);
    EXPECT_EQ(alice.sent()[0].type, Type::off);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, nothingStartsWhereTheGroupCannotBeLookedAt) {
    alice.service->setCatchUpFailure(offline);
    EXPECT_TRUE(errorOf([&] { alice.shares->start(group, std::nullopt); }));
    alice.service->setCatchUpFailure(std::nullopt);
    alice.service->setIsInGroup(false, group);
    EXPECT_EQ(errorOf([&] { alice.shares->start(group, std::nullopt); }), Error::Code::notReady);
    EXPECT_TRUE(alice.sent().empty());
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, keysThatCannotBeKeptAreNeverHandedOut) {
    alice.store->setFailure(offline);
    EXPECT_TRUE(errorOf([&] { alice.shares->start(group, std::nullopt); }));
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.sent().empty());
    EXPECT_TRUE(errorOf([&] { alice.restart(); }));
    alice.store->setFailure(std::nullopt);
    alice.restart();
}

TEST_F(Sharing, onAFullDiskAFailedStartLeavesTheOtherShares) {
    alice.shares->start("other", std::nullopt);
    alice.store->setIsFull(true);
    EXPECT_TRUE(errorOf([&] { alice.shares->start(group, std::nullopt); }));
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{"other", std::nullopt}}));
    EXPECT_EQ(alice.sent().size(), 1u);
    alice.restart();
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{"other", std::nullopt}}));
}

// A start with a position at hand

TEST_F(Sharing, aPositionAtHandGoesOutWithTheStart) {
    world.relay->onSend([&](const auto&) { EXPECT_EQ(alice.sent().size(), 1u); });
    alice.shares->start(group, std::nullopt, alice.here(1));
    ASSERT_EQ(events().size(), 1u);
    EXPECT_EQ(opened(events()[0], alice.sent()[0]), OpenedPosition{alice.here(1)});
    EXPECT_TRUE(isSeenAt(1));
    EXPECT_EQ(alice.service->catchUps().size(), 1u);
    EXPECT_EQ(alice.send(2), Outcome::tooSoon);
    EXPECT_EQ(alice.service->catchUps().size(), 1u);
}

TEST_F(Sharing, aPositionAtHandWaitsWhileMarmotHoldsTheAnnouncementBack) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt, alice.here(1));
    EXPECT_TRUE(events().empty());
    EXPECT_EQ(alice.send(2), Outcome::sent);
    EXPECT_EQ(alice.service->catchUps().size(), 2u);
}

TEST_F(Sharing, aPositionAtHandWaitsWhenTheGroupChangedSinceItsRelaysAnswered) {
    const std::vector<std::function<void()>> changes{
        [&] { alice.service->setEpoch(7, group); },
        [&] { alice.service->setDeviceCount(2, "bob", group); },
        [&] { alice.service->setMembers({"alice", "bob"}, group); },
    };
    for (const auto& change : changes) {
        const auto before = events().size();
        alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
            if (event.kind == LocationShareNotice::onKind) change();
        });
        alice.shares->start(group, std::nullopt, alice.here(1));
        alice.service->onSendEvent({});
        EXPECT_EQ(events().size(), before);
        const auto old = alice.kept().back().current;
        EXPECT_EQ(alice.send(2), Outcome::sent);
        EXPECT_FALSE(events().at(before).open(old.key));
        alice.shares->stop(group);
    }
}

TEST_F(Sharing, aPositionAtHandWaitsWhenTheRelaysAnsweredTooLongAgo) {
    const std::vector<std::pair<std::int64_t, std::size_t>> cases{{10, 1}, {11, 0}, {-1, 0}};
    for (const auto& [seconds, count] : cases) {
        const auto before = events().size();
        alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
            if (event.kind == LocationShareNotice::onKind) world.pass(seconds);
        });
        alice.shares->start(group, std::nullopt, alice.here(1));
        alice.service->onSendEvent({});
        EXPECT_EQ(events().size(), before + count) << seconds;
        EXPECT_EQ(alice.send(2), count ? Outcome::tooSoon : Outcome::sent) << seconds;
        alice.shares->stop(group);
    }
}

TEST_F(Sharing, noPositionAtHandGoesOutAfterAStop) {
    const std::vector<std::function<void()>> ends{
        [&] { alice.shares->stop(group); },
        [&] { alice.shares->stopAll(); },
    };
    for (const auto& end : ends) {
        alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
            if (event.kind == LocationShareNotice::onKind) end();
        });
        alice.shares->start(group, std::nullopt, alice.here(1));
        EXPECT_TRUE(events().empty());
        EXPECT_TRUE(alice.shares->own().empty());
    }
}

TEST_F(Sharing, aPositionAtHandThatCannotGoLeavesTheShareRunning) {
    world.setRelaysRefuse(true);
    EXPECT_NO_THROW(alice.shares->start(group, std::nullopt, alice.here(1)));
    world.setRelaysRefuse(false);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    alice.shares->stop(group);

    const auto before = events().size();
    auto old = alice.here(1);
    old.measuredAt -= PositionEvent::maxMeasuredBefore + 1;
    alice.shares->start(group, std::nullopt, old);
    EXPECT_EQ(events().size(), before);
    EXPECT_EQ(alice.kept().at(0).current.lastEventAt, 0);
    EXPECT_EQ(alice.shares->own().size(), 1u);
}

TEST_F(Sharing, noPositionAtHandGoesOutWhereThisDeviceIsNotInTheGroupAnyMore) {
    alice.service->onSendEvent([&](const auto&) { alice.service->setIsInGroup(false, group); });
    alice.shares->start(group, std::nullopt, alice.here(1));
    EXPECT_TRUE(events().empty());
    EXPECT_TRUE(alice.shares->own().empty());
    // It owes the 4841, and has no key left.
    ASSERT_EQ(alice.kept().size(), 1u);
    EXPECT_TRUE(alice.kept()[0].replaced.empty());
}

TEST_F(Sharing, aSecondStartEndsTheFirst) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.shares->start(group, start + 60);
    const auto sent = alice.sent();
    ASSERT_EQ(sent.size(), 3u);
    EXPECT_EQ(sent[1], LocationShareNotice::off(sent[0].share));
    EXPECT_NE(sent[2].share, sent[0].share);
    EXPECT_GT(sent[2].at, sent[0].at);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], sent[0]));
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{group, start + 60}}));
    // The new share's first position does not wait for the last one of the old.
    EXPECT_EQ(alice.send(2), Outcome::sent);
}

TEST_F(Sharing, aShareOnASecondPhoneEndsTheFirstAlsoWithItsClockBehind) {
    Device tablet(world, "alice");
    tablet.behind = -3600'000;
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    ASSERT_TRUE(isSeenAt(1));
    tablet.shares->start(group, std::nullopt);
    EXPECT_EQ(tablet.sent()[0].at, start * 1000 + 1);
    EXPECT_TRUE(eventually([&] { return alice.shares->own().empty(); }));
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    world.pass(60);
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());
    EXPECT_EQ(events().size(), 2u);
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_EQ(tablet.send(2), Outcome::sent);
    EXPECT_TRUE(isSeenAt(2));
}

TEST_F(Sharing, aPhoneThatWasAsleepLearnsOfTheSecondOneBeforeItSends) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(60);
    const Announced second{4, "b2000000000000000000000000000002"};
    alice.service->onCatchUp([&] { alice.receive(second.on(world.now), "alice"); });
    EXPECT_EQ(alice.send(2), Outcome::ended);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, atMostOnePositionAMinute) {
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.send(1), Outcome::sent);
    world.pass(59);
    const auto looks = alice.service->catchUps().size();
    EXPECT_EQ(alice.send(2), Outcome::tooSoon);
    EXPECT_EQ(alice.service->catchUps().size(), looks);
    world.pass(1);
    EXPECT_EQ(alice.send(3), Outcome::sent);
    // A clock that was set back holds nothing up.
    world.pass(-300);
    EXPECT_EQ(alice.send(4), Outcome::sent);
    EXPECT_EQ(events().size(), 3u);
}

TEST_F(Sharing, aPositionNoRelayTookDoesNotCount) {
    alice.shares->start(group, std::nullopt);
    world.setRelaysRefuse(true);
    EXPECT_EQ(alice.send(1), Outcome::failed);
    world.setRelaysRefuse(false);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    // The first try may have reached a relay unnoticed.
    ASSERT_EQ(events().size(), 1u);
    EXPECT_EQ(events()[0].createdAt, start + 1);
}

TEST_F(Sharing, oneRelayIsEnoughForAPosition) {
    alice.shares->start(group, std::nullopt);
    world.relay->setRefuses(true);
    EXPECT_EQ(alice.send(1), Outcome::sent);
    EXPECT_TRUE(isSeenAt(1));
    EXPECT_EQ(alice.send(2), Outcome::tooSoon);
}

TEST_F(Sharing, eachEventIsDatedAfterTheLastOneOfItsKey) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(-300);
    alice.send(2);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_EQ(events()[1].pubkey, events()[0].pubkey);
    EXPECT_EQ(events()[1].createdAt, start + 1);
}

TEST_F(Sharing, onePositionGoesToEveryGroupAfterOneCatchUp) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    const auto looks = alice.service->catchUps().size();
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::sent}, {"other", Outcome::sent}}));
    EXPECT_EQ(alice.service->catchUps().size(), looks + 1);
    EXPECT_EQ(events().size(), 2u);
}

TEST_F(Sharing, withoutALookAtTheGroupNothingIsSent) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.service->setCatchUpFailure(offline);
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::noAnswer}, {"other", Outcome::noAnswer}}));
    EXPECT_TRUE(events().empty());
    alice.service->setCatchUpFailure(std::nullopt);
    world.pass(60);
    EXPECT_EQ(alice.send(), Outcome::sent);
}

TEST_F(Sharing, aPositionThatIsNotSoundOrOldIsNotSent) {
    alice.shares->start(group, std::nullopt);
    Position position = alice.here();
    position.accuracy = -1;
    EXPECT_TRUE(alice.shares->send(position).empty());
    position = alice.here();
    position.measuredAt -= 3601;
    EXPECT_TRUE(alice.shares->send(position).empty());
    EXPECT_TRUE(events().empty());
    // Only the start asked the relays.
    EXPECT_EQ(alice.service->catchUps().size(), 1u);
    position.measuredAt += 1;
    EXPECT_EQ(alice.shares->send(position), (Outcomes{{group, Outcome::sent}}));
}

// Keys

TEST_F(Sharing, theKeyStaysWhileTheMembersDo) {
    alice.shares->start(group, std::nullopt);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(alice.send(), Outcome::sent);
        world.pass(3600);
        alice.restart();
    }
    EXPECT_EQ(alice.sent().size(), 1u);
}

TEST_F(Sharing, theKeyChangesWithTheMembersAndTheirDevices) {
    alice.shares->start(group, start + day);
    const std::vector<std::function<void()>> changes{
        [&] { alice.service->setMembers({"alice", "bob", "carol", "dave"}, group); },
        [&] { alice.service->setMembers({"alice", "bob", "dave"}, group); },
        [&] { alice.service->setMembers({"alice", "bob", "erin"}, group); },
        [&] { alice.service->setDeviceCount(2, "bob", group); },
        [&] { alice.service->setDeviceCount(1, "bob", group); },
        // One device of an account in place of another leaves the counts alone.
        [&] { alice.service->setEpoch(7, group); },
    };
    std::size_t count = 1;
    double latitude = 0;
    for (const auto& change : changes) {
        EXPECT_EQ(alice.send(++latitude), Outcome::sent);
        change();
        world.pass(60);
        const auto before = events().size();
        EXPECT_EQ(alice.send(++latitude), Outcome::sent);
        const auto sent = alice.sent();
        ASSERT_EQ(sent.size(), ++count);
        const auto& last = sent[count - 2];
        const auto& next = sent[count - 1];
        EXPECT_EQ(next.type, Type::on);
        EXPECT_EQ(next.share, last.share);
        EXPECT_EQ(next.until, last.until);
        EXPECT_NE(next.author, last.author);
        EXPECT_NE(next.key, last.key);
        EXPECT_GT(next.at, last.at);
        ASSERT_EQ(events().size(), before + 2);
        ASSERT_TRUE(opened(events()[before], next));
        EXPECT_EQ(opened(events()[before], next)->position->latitude, latitude);
        EXPECT_TRUE(isClosing(events()[before + 1], last));
        EXPECT_TRUE(isSeenAt(latitude));
        world.pass(60);
    }
}

TEST_F(Sharing, aNewKeyIsKeptThenUsedThenToldAndTheOldOneClosedLast) {
    const auto old = shareUntilAKeyIsDue();

    std::mutex mutex;
    std::vector<std::string> order;
    const auto add = [&](const std::string& step) {
        std::lock_guard lock(mutex);
        if (order.empty() || order.back() != step) order.push_back(step);
    };
    alice.store->onSave([&] { add("kept"); });
    const auto told = alice.service->groupEvents([&](const GroupEvent&) { add("told"); });
    world.relay->onSend(
        [&](const PositionEvent& event) { add(isClosing(event, old) ? "closed" : "sent"); });
    EXPECT_EQ(alice.send(), Outcome::sent);
    world.relay->onSend({});
    alice.store->onSave({});
    std::lock_guard lock(mutex);
    EXPECT_EQ(order,
              (std::vector<std::string>{"kept", "sent", "kept", "told", "kept", "closed", "kept"}));
}

TEST_F(Sharing, theFirstPositionUnderANewKeyDoesNotWait) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    EXPECT_EQ(alice.send(2), Outcome::tooSoon);
    alice.service->setDeviceCount(2, "bob", group);
    alice.groupChanged();
    EXPECT_TRUE(eventually([&] { return alice.send(2) == Outcome::sent; }));
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(isSeenAt(2));
    EXPECT_EQ(alice.send(3), Outcome::tooSoon);
}

TEST_F(Sharing, theKeyChangesAfterSixDays) {
    alice.shares->start(group, std::nullopt);
    alice.send();
    world.now = (start + 6 * day) * 1000 - 1;
    alice.send();
    EXPECT_EQ(alice.sent().size(), 1u);
    world.pass(61);
    EXPECT_EQ(alice.send(3), Outcome::sent);
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(isSeenAt(3));
    world.pass(2 * day);
    EXPECT_TRUE(bob.sharer("alice"));
}

TEST_F(Sharing, theKeyChangesWhenTheClockWasSetBack) {
    // The phone's clock is an hour ahead when it starts, and then right.
    alice.behind = 3600'000;
    alice.shares->start(group, std::nullopt);
    alice.shares->send({1, 2.5, 5, start + 3600});
    EXPECT_EQ(latitude(), std::nullopt);
    alice.behind = 0;
    world.pass(60);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_GT(alice.sent()[1].at, alice.sent()[0].at);
    EXPECT_TRUE(isSeenAt(2));
    ASSERT_EQ(events().size(), 3u);
    EXPECT_TRUE(isClosing(events()[2], alice.sent()[0]));
    EXPECT_EQ(events()[2].createdAt, start + 3601);
    EXPECT_TRUE(alice.kept()[0].replaced.empty());
    world.pass(3600);
    EXPECT_EQ(latitude(), 2);
}

TEST_F(Sharing, anAnnouncementLeftFarAheadBySettingTheClockBackIsSentAgain) {
    alice.behind = 30 * day * 1000;
    alice.shares->start(group, std::nullopt);
    alice.behind = 0;
    settle();
    EXPECT_FALSE(bob.sharer("alice"));
    EXPECT_EQ(alice.send(2), Outcome::sent);
    EXPECT_EQ(alice.sent().back().at, start * 1000);
    EXPECT_TRUE(isSeenAt(2));
}

TEST_F(Sharing, aPhoneStoppedAnywhereInAChangeOfKeyGoesOn) {
    const auto old = shareUntilAKeyIsDue();
    const auto before = alice.store->saved().size();
    alice.send(2);
    const auto saved = alice.store->saved();
    // The new keys, the position's time before and after it went, the 4840's time before and after
    // it went, and the old keys gone.
    ASSERT_EQ(saved.size(), before + 6);

    for (std::size_t i = before - 1; i < saved.size(); ++i) {
        SCOPED_TRACE("stopped after save " + std::to_string(i + 1 - before));
        const bool isPositionOut = i >= before + 2;
        const bool isTold = i >= before + 4;
        // The world as it was then, for a phone that wakes with this list.
        World later;
        Device woken(later, "alice", std::make_shared<FakeLocationShareStore>("alice", saved[i]));
        Device watcher(later, "bob");
        woken.service->setDeviceCount(2, "bob", group);
        watcher.shares->follow(group);
        watcher.shares->openMap(group);
        later.pass(180);
        later.relay->carry(events()[0]);
        if (isPositionOut) later.relay->carry(events()[1]);
        for (Device* device : {&watcher, &woken}) {
            device->receive(old, "alice");
            if (isTold) device->receive(alice.sent()[1], "alice");
        }
        const auto isSeenAt = [&](double latitude) {
            return eventually([&] {
                const auto position = watcher.position("alice");
                return position && position->latitude == latitude;
            });
        };
        EXPECT_TRUE(isSeenAt(isTold ? 2 : 1));

        EXPECT_EQ(woken.send(3), Outcome::sent);
        EXPECT_TRUE(isSeenAt(3));
        const auto kept = woken.kept();
        ASSERT_EQ(kept.size(), 1u);
        EXPECT_TRUE(kept[0].replaced.empty());
        EXPECT_TRUE(kept[0].isAnnounced);
        EXPECT_NE(kept[0].current.secret, saved[before - 1][0].current.secret);
        if (i >= before) {
            EXPECT_EQ(kept[0].current.secret, saved[i][0].current.secret);
        }
        EXPECT_EQ(woken.sent().empty(), isTold);
        const auto last = later.relay->events();
        const bool isOldClosed = std::any_of(
            last.begin(), last.end(), [&](const auto& event) { return isClosing(event, old); });
        // Only the last list no longer holds the old key.
        EXPECT_EQ(isOldClosed, i + 1 < saved.size());
    }
}

TEST_F(Sharing, aRefusedAnnouncementGoesAgainUnderTheSameKeys) {
    const auto old = shareUntilAKeyIsDue();
    alice.service->setSendFailure(offline);
    EXPECT_EQ(alice.send(2), Outcome::failed);
    EXPECT_FALSE(alice.shares->own().empty());
    const auto tried = alice.kept()[0];
    EXPECT_NE(tried.current.secret, tried.replaced.at(0).secret);
    EXPECT_FALSE(tried.isAnnounced);
    // Whoever still reads the old key keeps its position.
    EXPECT_EQ(events().size(), 2u);
    EXPECT_EQ(latitude(), 1);

    alice.service->setSendFailure(std::nullopt);
    EXPECT_EQ(alice.send(3), Outcome::tooSoon);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1].key, tried.current.key);
    EXPECT_GT(alice.sent()[1].at, tried.at);
    ASSERT_EQ(events().size(), 3u);
    EXPECT_TRUE(isClosing(events()[2], old));
    EXPECT_TRUE(isSeenAt(2));
}

TEST_F(Sharing, keysThatMayHaveGoneOutAreNotUsedAfterAnotherChange) {
    const auto old = shareUntilAKeyIsDue();
    alice.service->setSendFailure(offline);
    EXPECT_EQ(alice.send(2), Outcome::failed);
    const auto tried = alice.kept()[0].current;

    alice.service->setDeviceCount(1, "bob", group);
    alice.service->setSendFailure(std::nullopt);
    EXPECT_EQ(alice.send(3), Outcome::sent);
    EXPECT_NE(alice.kept()[0].current.secret, tried.secret);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_NE(alice.sent()[1].key, tried.key);
    // A position under each of the three keys, and the end of the first two in either order.
    ASSERT_EQ(events().size(), 5u);
    for (const auto& key : {old.key, tried.key})
        EXPECT_TRUE(events()[3].open(key) == OpenedPosition{} ||
                    events()[4].open(key) == OpenedPosition{});
    EXPECT_TRUE(alice.kept()[0].replaced.empty());
}

TEST_F(Sharing, aHeldBackAnnouncementIsNotSentTwiceAndHoldsNoPositionUp) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.shares->own().size(), 1u);
    EXPECT_FALSE(alice.kept()[0].isAnnounced);
    EXPECT_FALSE(alice.sharer("alice"));
    EXPECT_EQ(alice.send(1), Outcome::sent);
    const auto looks = alice.service->catchUps().size();
    EXPECT_EQ(alice.send(1), Outcome::tooSoon);
    EXPECT_EQ(alice.service->catchUps().size(), looks);
    world.pass(60);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_FALSE(alice.kept()[0].isAnnounced);
    EXPECT_FALSE(bob.sharer("alice"));

    alice.service->publishHeld();
    EXPECT_TRUE(isSeenAt(2));
    EXPECT_TRUE(eventually([&] { return alice.kept()[0].isAnnounced; }));
    EXPECT_EQ(alice.sent().size(), 1u);
}

TEST_F(Sharing, theOldPositionStaysUntilTheNewKeyIsPublished) {
    const auto old = shareUntilAKeyIsDue();
    alice.service->setHoldsBack(true);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    alice.shares->resume();
    EXPECT_EQ(events().size(), 2u);
    EXPECT_EQ(alice.kept()[0].replaced.size(), 1u);
    EXPECT_EQ(latitude(), 1);

    // It need not wait for the next position.
    alice.service->publishHeld();
    EXPECT_TRUE(eventually([&] { return alice.kept()[0].replaced.empty(); }));
    ASSERT_EQ(events().size(), 3u);
    EXPECT_TRUE(isClosing(events()[2], old));
    EXPECT_TRUE(isSeenAt(2));
}

TEST_F(Sharing, aRelaySilentToAnOldKeysEndHoldsNoPositionUp) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.shares->send(alice.here(1));
    const auto old = alice.sent()[0];
    world.pass(60);
    alice.service->setDeviceCount(2, "bob", group);
    EXPECT_EQ(alice.shares->send(alice.here(2)),
              (Outcomes{{group, Outcome::sent}, {"other", Outcome::sent}}));
    ASSERT_EQ(events().size(), 5u);
    EXPECT_TRUE(isClosing(events()[4], old));

    // Nor a start, when the new key was published later.
    world.pass(60);
    alice.service->setDeviceCount(1, "bob", group);
    alice.service->setHoldsBack(true);
    alice.shares->send(alice.here(3));
    ASSERT_EQ(events().size(), 7u);
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    world.relay->onSend([&, wait = released.get_future().share()](const auto&) {
        isWaiting = true;
        wait.wait();
    });
    alice.service->publishHeld();
    alice.service->setHoldsBack(false);
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    auto started = std::async(std::launch::async, [&] { alice.shares->start("third", {}); });
    EXPECT_EQ(started.wait_for(5s), std::future_status::ready);
    released.set_value();
    started.get();
}

TEST_F(Sharing, aSendThatClosesAnOldKeyHoldsNoStartUp) {
    const auto old = shareUntilAKeyIsDue();
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    world.relay->onSend([&, wait = released.get_future().share()](const PositionEvent& event) {
        if (event.pubkey != old.author) return;
        isWaiting = true;
        wait.wait();
    });
    auto sent = std::async(std::launch::async, [&] { return alice.send(2); });
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    auto started = std::async(std::launch::async, [&] { alice.shares->start("third", {}); });
    EXPECT_EQ(started.wait_for(5s), std::future_status::ready);
    released.set_value();
    started.get();
    EXPECT_EQ(sent.get(), Outcome::sent);
}

TEST_F(Sharing, oneOldKeysEndWaitsForNoOther) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt, alice.here(1));
    for (const std::uint64_t epoch : {1, 2, 3}) {
        world.pass(60);
        alice.service->setEpoch(epoch, group);
        EXPECT_EQ(alice.send(), Outcome::sent);
    }
    ASSERT_EQ(alice.kept()[0].replaced.size(), 3u);
    const auto count = events().size();
    std::promise<void> released;
    std::atomic<int> tries = 0;
    world.relay->onSend([&, wait = released.get_future().share()](const auto&) {
        if (++tries == 1) wait.wait();
    });
    auto stopped = std::async(std::launch::async, [&] { return alice.shares->stop(group); });
    EXPECT_TRUE(eventually([&] { return events().size() == count + 2; }));
    released.set_value();
    // The 4841 is held back.
    EXPECT_EQ(stopped.get(), Stopped::waiting);
    EXPECT_EQ(events().size(), count + 3);
}

TEST_F(Sharing, aCheckThatWaitedClosesNoKeyTheGroupStillHas) {
    const auto first = shareUntilAKeyIsDue();
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    world.relay->onSend([&, wait = released.get_future().share()](const PositionEvent& event) {
        if (event.pubkey != first.author) return;
        isWaiting = true;
        wait.wait();
    });
    alice.service->setHoldsBack(true);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    const auto second = alice.sent()[1];
    alice.service->publishHeld();
    // One check sends the first key's end, and another one waits for it.
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    auto resumed = std::async(std::launch::async, [&] { alice.shares->resume(); });
    settle();
    world.pass(60);
    alice.service->setDeviceCount(1, "bob", group);
    EXPECT_EQ(alice.send(3), Outcome::sent);
    ASSERT_FALSE(alice.kept()[0].isAnnounced);
    released.set_value();
    resumed.get();
    const auto isClosed = [&] {
        const auto all = events();
        return std::any_of(all.begin(), all.end(),
                           [&](const auto& event) { return isClosing(event, second); });
    };
    EXPECT_FALSE(isClosed());
    EXPECT_TRUE(isSeenAt(2));
    alice.service->publishHeld();
    EXPECT_TRUE(eventually(isClosed));
    EXPECT_TRUE(isSeenAt(3));
    alice.shares.reset();
}

TEST_F(Sharing, whatTheOthersShareIsReadWhileASendWaits) {
    alice.shares->start(group, std::nullopt);
    alice.rest();
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    alice.service->onCatchUp([&, wait = released.get_future().share()] {
        isWaiting = true;
        wait.wait();
    });
    auto sent = std::async(std::launch::async, [&] { return alice.send(); });
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    const auto threads = [] {
        const std::filesystem::path folder = "/proc/self/task";
        return std::filesystem::exists(folder)
                   ? std::distance(std::filesystem::directory_iterator(folder), {})
                   : 0;
    };
    const auto before = threads();
    bob.shares->start(group, std::nullopt);
    EXPECT_TRUE(eventually([&] { return alice.sharer("bob").has_value(); }));
    for (int i = 0; i < 20; ++i) {
        alice.groupChanged();
        std::this_thread::sleep_for(5ms);
    }
    // The checks of this device's share wait for the send, and in one thread. The others end.
    EXPECT_TRUE(eventually([&] { return threads() <= before + 1; }));
    released.set_value();
    EXPECT_EQ(sent.get(), Outcome::sent);
}

TEST_F(Sharing, anAnnouncementTheGroupNeverGotGoesAgain) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    alice.service->dropHeld();
    alice.service->setHoldsBack(false);
    EXPECT_EQ(alice.send(1), Outcome::sent);
    auto sent = alice.sent();
    ASSERT_EQ(sent.size(), 2u);
    EXPECT_EQ(sent[1].key, sent[0].key);
    EXPECT_GT(sent[1].at, sent[0].at);
    EXPECT_TRUE(isSeenAt(1));

    // One that was published and then left out, also with the clock behind it.
    alice.service->invalidate(sent[1].content());
    world.pass(-300);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    sent = alice.sent();
    ASSERT_EQ(sent.size(), 3u);
    EXPECT_EQ(sent[2].key, sent[0].key);
    EXPECT_GT(sent[2].at, sent[1].at);
}

TEST_F(Sharing, aChangeWhileAnAnnouncementWaitsMakesAnotherKey) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(60);
    alice.service->setEpoch(1, group);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    const auto sent = alice.sent();
    ASSERT_EQ(sent.size(), 2u);
    EXPECT_NE(sent[1].key, sent[0].key);
    EXPECT_GT(sent[1].at, sent[0].at);
    alice.service->publishHeld();
    EXPECT_TRUE(isSeenAt(2));
    EXPECT_TRUE(eventually([&] { return alice.kept()[0].replaced.empty(); }));
    EXPECT_TRUE(isClosing(events().back(), sent[0]));
}

TEST_F(Sharing, aSilentGroupGetsNoPositionAndItsShareSaysSo) {
    using State = LocationShares::Own::State;
    const auto states = [&] {
        std::map<std::string, State> found;
        for (const auto& own : alice.shares->own()) found[own.groupId] = own.state;
        return found;
    };
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    // The 4840s' own changes are told by now.
    alice.rest();
    alice.service->setIsSilent(true, group);
    std::mutex mutex;
    int count = 0;
    const auto changes = alice.shares->changes([&](const std::string& groupId) {
        std::lock_guard lock(mutex);
        if (groupId == group) ++count;
    });
    const auto told = [&] {
        std::lock_guard lock(mutex);
        return std::exchange(count, 0);
    };
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::noAnswer}, {"other", Outcome::sent}}));
    EXPECT_EQ(states(),
              (std::map<std::string, State>{{group, State::noAnswer}, {"other", State::running}}));
    EXPECT_EQ(told(), 1);
    ASSERT_EQ(events().size(), 1u);
    EXPECT_TRUE(opened(events()[0], alice.sent()[1]));

    // The relays are asked again once a minute, and the first answer ends it.
    const auto looks = alice.service->catchUps().size();
    EXPECT_EQ(alice.send(), Outcome::noAnswer);
    EXPECT_EQ(alice.service->catchUps().size(), looks);
    world.pass(60);
    EXPECT_EQ(alice.send(), Outcome::noAnswer);
    EXPECT_EQ(alice.service->catchUps().size(), looks + 1);
    EXPECT_EQ(told(), 0);
    world.pass(60);
    alice.service->setIsSilent(false, group);
    EXPECT_EQ(alice.send(), Outcome::sent);
    EXPECT_EQ(states()[group], State::running);
    EXPECT_EQ(told(), 1);
}

TEST_F(Sharing, aPositionGoesOutOnlyWhileTheRelaysAnswerHolds) {
    using State = LocationShares::Own::State;
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    std::int64_t late = 0;
    std::atomic<bool> hasAnswered = false;
    alice.service->onCatchUp([&] { hasAnswered = true; });
    // In the look after the relays' answer, as when the computer sleeps there.
    alice.service->onRoster([&] {
        if (hasAnswered.exchange(false)) world.pass(late);
    });
    for (const std::int64_t seconds : {11, 3600, -1}) {
        world.pass(120);
        alice.service->setEpoch(world.now, group);
        late = seconds;
        const auto count = events().size();
        EXPECT_EQ(alice.send(2), Outcome::noAnswer) << seconds;
        EXPECT_EQ(events().size(), count) << seconds;
        EXPECT_EQ(alice.shares->own().at(0).state, State::noAnswer) << seconds;
    }
    // Nor does the group get a key without a position under it.
    EXPECT_EQ(alice.sent().size(), 1u);
    world.pass(120);
    late = 10;
    EXPECT_EQ(alice.send(3), Outcome::sent);
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.shares->own().at(0).state, State::running);
}

TEST_F(Sharing, aGroupThatIsSentToLateIsLeftOut) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    world.relay->onSend([&](const auto&) { world.pass(11); });
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::sent}, {"other", Outcome::noAnswer}}));
    EXPECT_EQ(events().size(), 1u);
}

TEST_F(Sharing, aPositionThatGrewOldWhileTheRelaysWereAskedIsNotSent) {
    alice.shares->start(group, std::nullopt);
    auto position = alice.here();
    position.measuredAt -= 3600;
    alice.service->onCatchUp([&] { world.pass(1); });
    EXPECT_EQ(alice.shares->send(position), Outcomes{});
    EXPECT_TRUE(events().empty());
    EXPECT_EQ(alice.shares->own().size(), 1u);
}

TEST_F(Sharing, noShareStartsInASilentGroup) {
    alice.service->setIsSilent(true, group);
    EXPECT_TRUE(errorOf([&] { alice.shares->start(group, std::nullopt); }));
    EXPECT_TRUE(alice.sent().empty());
    EXPECT_TRUE(alice.shares->own().empty());
}

TEST_F(Sharing, theRelaysAreAskedOnceAMinuteForAllShares) {
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.send(), Outcome::sent);
    world.pass(30);
    alice.shares->start("other", std::nullopt);
    // The first position of a share does not wait.
    const auto looks = alice.service->catchUps().size();
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::tooSoon}, {"other", Outcome::sent}}));
    EXPECT_EQ(alice.service->catchUps().size(), looks + 1);
    // From then on they go together.
    world.pass(30);
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::tooSoon}, {"other", Outcome::tooSoon}}));
    EXPECT_EQ(alice.service->catchUps().size(), looks + 1);
    world.pass(30);
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::sent}, {"other", Outcome::sent}}));
    EXPECT_EQ(alice.service->catchUps().size(), looks + 2);
}

TEST_F(Sharing, theKeyStaysWhileTheEpochDoes) {
    alice.service->setEpoch(7, group);
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.send(), Outcome::sent);
    EXPECT_EQ(alice.sent().size(), 1u);
    alice.service->setEpoch(8, group);
    for (int i = 0; i < 2; ++i) {
        world.pass(60);
        EXPECT_EQ(alice.send(), Outcome::sent);
        EXPECT_EQ(alice.sent().size(), 2u);
    }
}

TEST_F(Sharing, aHeldBackAnnouncementCountsNowhere) {
    alice.shares->follow(group);
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    alice.shares->follow(group);
    EXPECT_FALSE(alice.sharer("alice"));
    alice.service->publishHeld();
    EXPECT_TRUE(eventually([&] { return alice.sharer("alice").has_value(); }));
}

TEST_F(Sharing, whatMarmotRefusedGoesAgainAfterAnHour) {
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    alice.service->refuseHeld();
    world.pass(3599);
    alice.send(1);
    EXPECT_EQ(alice.sent().size(), 1u);
    world.pass(60);
    alice.service->setHoldsBack(false);
    alice.send(2);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1].key, alice.sent()[0].key);
    EXPECT_TRUE(isSeenAt(2));

    alice.service->setHoldsBack(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.service->refuseHeld();
    world.pass(3599);
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 3u);
    world.pass(1);
    alice.service->setHoldsBack(false);
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 4u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, anAnnouncementTheGroupNeverGotHoldsNoPlaceAgainstALaterShare) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(70);
    alice.service->setDeviceCount(2, "bob", group);
    alice.send(2);
    ASSERT_EQ(alice.sent().size(), 2u);
    alice.service->invalidate(alice.sent()[1].content());
    // From a second phone whose clock is 50 seconds behind.
    const Announced second{4, "b2000000000000000000000000000002"};
    alice.service->onCatchUp([&] { alice.receive(second.on((start + 20) * 1000), "alice"); });
    world.pass(60);
    EXPECT_EQ(alice.send(3), Outcome::ended);
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStartTheGroupNeverGotIsNotEndedByTheShareBeforeIt) {
    const Announced before{4, "b2000000000000000000000000000002"};
    alice.receive(before.on((start - 60) * 1000), "alice");
    alice.receive(LocationShareNotice::off(before.share), "alice");
    alice.service->setHoldsBack(true);
    alice.shares->start(group, std::nullopt);
    alice.service->dropHeld();
    alice.service->setHoldsBack(false);
    EXPECT_EQ(alice.send(1), Outcome::sent);
    EXPECT_TRUE(isSeenAt(1));
}

// Ends

TEST_F(Sharing, stopTellsTheGroupTakesThePositionAwayAndDeletesTheKeys) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    ASSERT_TRUE(isSeenAt(1));
    EXPECT_EQ(alice.shares->stop(group), Stopped::told);
    const auto sent = alice.sent();
    ASSERT_EQ(sent.size(), 2u);
    EXPECT_EQ(sent[1], LocationShareNotice::off(sent[0].share));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], sent[0]));
    EXPECT_EQ(events()[1].createdAt, start + 1);
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());
}

TEST_F(Sharing, aShareWithoutAPositionNeedsNoClosingEvent) {
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.shares->stop(group), Stopped::told);
    EXPECT_TRUE(events().empty());
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStopWithoutANetworkIsNotLost) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setSendFailure(offline);
    world.setRelaysRefuse(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_FALSE(alice.sharer("alice"));
    world.pass(60);
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());

    alice.restart();
    EXPECT_TRUE(alice.shares->own().empty());
    // Each part goes once it can, alone.
    world.setRelaysRefuse(false);
    alice.shares->resume();
    ASSERT_EQ(events().size(), 2u);
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_EQ(alice.kept().size(), 1u);
    alice.service->setSendFailure(std::nullopt);
    alice.shares->resume();
    EXPECT_EQ(events().size(), 2u);
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aClosingEventGoesAgainUntilEveryRelayTookIt) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.secondRelay->setRefuses(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.shares->resume();
    EXPECT_EQ(alice.kept().at(0).replaced.size(), 1u);
    world.secondRelay->setRefuses(false);
    world.pass(100);
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().empty());
    ASSERT_EQ(world.secondRelay->events().size(), 2u);
    EXPECT_TRUE(isClosing(world.secondRelay->events()[1], alice.sent()[0]));
    EXPECT_EQ(world.secondRelay->events()[1].createdAt, world.seconds());
    EXPECT_EQ(alice.sent().size(), 2u);
}

TEST_F(Sharing, anEndCountsAsToldOnlyOnceItIsPublished) {
    alice.shares->start(group, std::nullopt);
    alice.service->setHoldsBack(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.kept().size(), 1u);
    alice.service->dropHeld();
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 3u);
    EXPECT_EQ(alice.kept().size(), 1u);
    alice.service->publishHeld();
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    EXPECT_EQ(alice.sent().size(), 3u);
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
}

TEST_F(Sharing, whatIsLeftOfAStopWaitsForNoSend) {
    alice.shares->start("other", std::nullopt);
    alice.shares->start(group, std::nullopt);
    alice.service->setSendFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.rest();
    alice.service->setSendFailure(std::nullopt);
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    alice.service->onCatchUp([&, wait = released.get_future().share()] {
        isWaiting = true;
        wait.wait();
    });
    auto sent = std::async(std::launch::async, [&] { return alice.send(); });
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));

    EXPECT_EQ(alice.kept().size(), 2u);
    alice.groupChanged();
    EXPECT_TRUE(eventually([&] { return alice.kept().size() == 1; }));
    released.set_value();
    sent.get();
}

TEST_F(Sharing, whatIsLeftOfAStopIsGivenUpOnceItChangesNothing) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setSendFailure(offline);
    world.setRelaysRefuse(true);
    alice.shares->stop(group);
    // Leaves no look of the share's own under way.
    alice.restart();
    world.pass(day - 1);
    alice.shares->resume();
    ASSERT_EQ(alice.kept()[0].replaced.size(), 1u);
    world.pass(1);
    std::atomic<int> tries = 0;
    world.relay->onSend([&](const auto&) { ++tries; });
    alice.shares->resume();
    EXPECT_TRUE(alice.kept()[0].replaced.empty());
    EXPECT_EQ(tries, 0);
    world.now = (start + 7 * day) * 1000 - 1;
    alice.shares->resume();
    EXPECT_EQ(alice.kept().size(), 1u);
    world.now += 1;
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStopOnTheComputerEndsTheShareOfThePhone) {
    Device computer(world, "alice");
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    EXPECT_EQ(computer.shares->stop(group), Stopped::told);
    ASSERT_EQ(computer.sent().size(), 1u);
    EXPECT_EQ(computer.sent()[0], LocationShareNotice::off(alice.sent()[0].share));
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));

    // Nothing is left to stop.
    EXPECT_EQ(computer.shares->stop(group), Stopped::told);
    EXPECT_EQ(computer.sent().size(), 1u);
    computer.service->setFailure(offline);
    EXPECT_EQ(errorOf([&] { computer.shares->stop(group); }), offline.code());
}

TEST_F(Sharing, aStopOnAComputerWithoutANetworkIsNotLostEither) {
    Device computer(world, "alice");
    alice.shares->start(group, start + 3600);
    computer.service->setSendFailure(offline);
    EXPECT_EQ(computer.shares->stop(group), Stopped::waiting);
    EXPECT_FALSE(computer.sharer("alice"));
    EXPECT_TRUE(computer.shares->own().empty());
    ASSERT_EQ(computer.kept().size(), 1u);
    EXPECT_EQ(computer.kept()[0].until, start + 3600);

    computer.restart();
    computer.service->setSendFailure(std::nullopt);
    computer.shares->resume();
    EXPECT_EQ(computer.sent(), (std::vector{LocationShareNotice::off(alice.sent()[0].share)}));
    EXPECT_TRUE(computer.kept().empty());
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
}

TEST_F(Sharing, aStopAnswersAlsoWhenTheGroupCannotBeRead) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    EXPECT_TRUE(alice.shares->own().empty());
    alice.service->setFailure(std::nullopt);

    alice.shares->start(group, std::nullopt);
    alice.service->setFailure(offline);
    alice.store->setFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::notKept);
    alice.store->setFailure(std::nullopt);
}

TEST_F(Sharing, aStopTellsOfAShareElsewhereWhileThisDevicesOwnWaits) {
    Device tablet(world, "alice");
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setSendFailure(offline);
    world.setRelaysRefuse(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.rest();
    alice.service->setSendFailure(std::nullopt);
    world.setRelaysRefuse(false);
    std::promise<void> released;
    world.relay->onSend([wait = released.get_future().share()](const auto&) { wait.wait(); });
    tablet.shares->start(group, std::nullopt);
    auto stopped = std::async(std::launch::async, [&] { return alice.shares->stop(group); });
    EXPECT_TRUE(eventually([&] { return tablet.shares->own().empty(); }));
    EXPECT_EQ(stopped.wait_for(0s), std::future_status::timeout);
    released.set_value();
    EXPECT_EQ(stopped.get(), Stopped::told);
}

TEST_F(Sharing, aComputerThatCannotWriteStillStopsThePhone) {
    Device computer(world, "alice");
    computer.store->setFailure(offline);
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(computer.shares->stop(group), Stopped::told);
    alice.shares->start(group, std::nullopt);
    computer.service->setSendFailure(offline);
    // A restart would forget to tell the group.
    EXPECT_EQ(computer.shares->stop(group), Stopped::notKept);
    computer.store->setFailure(std::nullopt);
}

TEST_F(Sharing, aClockThatWasMovedAheadMakesNoStopSilent) {
    alice.shares->start(group, start + 3600);
    alice.send(1);
    ASSERT_TRUE(isSeenAt(1));
    alice.rest();
    alice.behind = 30 * day * 1000;
    EXPECT_EQ(alice.shares->stop(group), Stopped::told);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1], LocationShareNotice::off(alice.sent()[0].share));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    EXPECT_EQ(events()[1].createdAt, start + 1);
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));

    alice.behind = 0;
    Device computer(world, "alice");
    alice.shares->start(group, start + 3600);
    computer.behind = 30 * day * 1000;
    EXPECT_EQ(computer.shares->stop(group), Stopped::told);
    ASSERT_EQ(computer.sent().size(), 1u);
    EXPECT_EQ(computer.sent()[0], LocationShareNotice::off(alice.sent()[2].share));
}

TEST_F(Sharing, aStopThatFailedWithAClockMovedAheadIsTriedAgain) {
    for (const bool hasRestarted : {false, true}) {
        alice.shares->start(group, world.seconds() + 3600, alice.here(1));
        const auto sent = alice.sent().size();
        const auto count = events().size();
        alice.rest();
        alice.behind = 30 * day * 1000;
        alice.service->setSendFailure(offline);
        world.setRelaysRefuse(true);
        EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
        EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
        // Stops that the app does not know of any more, so that the next one has to say so again.
        if (hasRestarted) alice.restart();
        alice.service->setSendFailure(std::nullopt);
        EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
        world.setRelaysRefuse(false);
        EXPECT_EQ(alice.shares->stop(group), Stopped::told);
        ASSERT_EQ(alice.sent().size(), sent + 1);
        EXPECT_EQ(alice.sent().back(), LocationShareNotice::off(alice.sent()[sent - 1].share));
        ASSERT_EQ(events().size(), count + 1);
        EXPECT_TRUE(isClosing(events().back(), alice.sent()[sent - 1]));
        EXPECT_TRUE(alice.kept().empty());
        alice.behind = 0;
        world.pass(60);
    }
}

TEST_F(Sharing, aPositionThatIsADayOldHoldsNoStopUp) {
    // The relays have dropped it, and refuse what has expired.
    for (const auto& relay : {world.relay, world.secondRelay})
        relay->onSend([&](const PositionEvent& event) {
            if (event.expiration() <= world.seconds()) throw offline;
        });
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(day + 1);
    EXPECT_EQ(alice.shares->stop(group), Stopped::told);
    EXPECT_TRUE(alice.kept().empty());
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));

    alice.shares->start(group, std::nullopt);
    alice.send(2);
    world.pass(day + 1);
    // No look runs beside the sign-out, also none after a 4841, which would delete the key too.
    alice.service->disband(group);
    alice.restart();
    EXPECT_TRUE(alice.shares->stopAll().empty());
}

TEST_F(Sharing, aStopDoesNotWaitUntilTheGroupIsRead) {
    alice.shares->start(group, std::nullopt);
    alice.rest();
    std::promise<void> released;
    std::atomic<std::thread::id> stopping;
    alice.service->onRoster([&, wait = released.get_future().share()] {
        if (std::this_thread::get_id() == stopping.load()) wait.wait();
    });
    auto stopped = std::async(std::launch::async, [&] {
        stopping = std::this_thread::get_id();
        return alice.shares->stop(group);
    });
    EXPECT_TRUE(eventually([&] { return alice.sent().size() == 2; }));
    EXPECT_EQ(alice.sent()[1], LocationShareNotice::off(alice.sent()[0].share));
    released.set_value();
    EXPECT_EQ(stopped.get(), Stopped::told);
    EXPECT_EQ(alice.sent().size(), 2u);
    alice.shares.reset();
}

TEST_F(Sharing, anotherMembersEndOfAShareEndsNothing) {
    alice.shares->start(group, std::nullopt);
    const auto off = LocationShareNotice::off(alice.sent()[0].share);
    alice.receive(off, "carol");
    alice.rest();
    EXPECT_EQ(alice.send(1), Outcome::sent);
    EXPECT_EQ(alice.shares->own().size(), 1u);
    EXPECT_EQ(alice.shares->stop(group), Stopped::told);
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1], off);
}

TEST_F(Sharing, aStopThatCrossesAChangeOfKeyStillEndsTheShare) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    const auto first = alice.sent()[0];
    world.pass(60);
    alice.service->setDeviceCount(2, "bob", group);
    // The computer's 4841 reaches the others first and the phone only after its new 4840.
    bob.receive(LocationShareNotice::off(first.share), "alice");
    EXPECT_EQ(alice.send(2), Outcome::sent);
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
    alice.receive(LocationShareNotice::off(first.share), "alice");
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    // With all of it read.
    bob.rest();
    EXPECT_FALSE(bob.sharer("alice"));
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(isClosing(events().back(), alice.sent()[1]));
}

TEST_F(Sharing, thePositionGoesWhileTheGroupIsNotReachedAndTheOtherWayRound) {
    std::promise<void> released;
    const auto wait = released.get_future().share();
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.send(1);
    ASSERT_TRUE(isSeenAt(1));
    ASSERT_EQ(events().size(), 2u);
    alice.rest();

    alice.service->onSendEvent([&](const auto&) { wait.wait(); });
    auto first = std::async(std::launch::async, [&] { return alice.shares->stop(group); });
    EXPECT_TRUE(eventually([&] { return events().size() == 3; }));
    EXPECT_TRUE(isClosing(events()[2], alice.sent()[0]));
    EXPECT_EQ(alice.sent().size(), 2u);

    alice.service->onSendEvent({});
    world.relay->onSend([&](const auto&) { wait.wait(); });
    auto second = std::async(std::launch::async, [&] { return alice.shares->stop("other"); });
    EXPECT_TRUE(eventually([&] { return alice.sent().size() == 3; }));
    EXPECT_EQ(alice.sent()[2], LocationShareNotice::off(alice.sent()[1].share));
    EXPECT_EQ(events().size(), 3u);
    released.set_value();
    EXPECT_EQ(first.get(), Stopped::told);
    EXPECT_EQ(second.get(), Stopped::told);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStartThatAStopOvertookIsNoFailure) {
    std::future<Stopped> stopped;
    alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
        if (event.kind != LocationShareNotice::onKind) return;
        stopped = std::async(std::launch::async, [&] { return alice.shares->stop(group); });
        EXPECT_TRUE(eventually([&] { return alice.shares->own().empty(); }));
        stopped.wait();
        alice.service->setSendFailure(offline);
    });
    EXPECT_NO_THROW(alice.shares->start(group, std::nullopt));
    EXPECT_EQ(stopped.get(), Stopped::told);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStartAfterAStopThatIsUnderWayRunsOn) {
    alice.shares->start(group, std::nullopt);
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    alice.service->onSendEvent(
        [&, wait = released.get_future().share()](const FakeChatService::SentEvent& event) {
            if (event.kind != LocationShareNotice::offKind) return;
            isWaiting = true;
            wait.wait();
        });
    auto stopped = std::async(std::launch::async, [&] { return alice.shares->stop(group); });
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    std::atomic<std::thread::id> starting;
    std::atomic<bool> hasLooked = false;
    alice.service->onRoster([&] {
        if (std::this_thread::get_id() == starting.load()) hasLooked = true;
    });
    // The first share's end waits here too, so the new one starts once it is through.
    auto started = std::async(std::launch::async, [&] {
        starting = std::this_thread::get_id();
        alice.shares->start(group, start + 3600);
    });
    EXPECT_TRUE(eventually([&] { return hasLooked.load(); }));
    released.set_value();
    EXPECT_EQ(stopped.get(), Stopped::told);
    started.get();
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{group, start + 3600}}));
    EXPECT_EQ(alice.sent().size(), 3u);
    // Ends the looks still under way, which read what stands here.
    alice.shares.reset();
}

TEST_F(Sharing, aStopThatCannotReadTheGroupSaysSoAndLeavesAShareStartedSinceAlone) {
    alice.service->setFailure(offline);
    EXPECT_EQ(errorOf([&] { alice.shares->stop(group); }), offline.code());
    bool hasStarted = false;
    // The stop notes the failure and only then asks whether another device shares.
    alice.shares->setLog([&](const std::string&) {
        if (std::exchange(hasStarted, true)) return;
        alice.service->setFailure(std::nullopt);
        std::async(std::launch::async, [&] { alice.shares->start(group, std::nullopt); }).get();
    });
    EXPECT_EQ(errorOf([&] { alice.shares->stop(group); }), offline.code());
    alice.shares->setLog({});
    EXPECT_EQ(alice.shares->own().size(), 1u);
    EXPECT_EQ(alice.sent().size(), 1u);
}

TEST_F(Sharing, aStopInOneGroupLeavesAStartInAnotherAlone) {
    alice.service->onCatchUp([&] { alice.shares->stop("other"); });
    alice.shares->start(group, std::nullopt);
    EXPECT_EQ(alice.shares->own().size(), 1u);
}

TEST_F(Sharing, atItsTimeAShareEndsAndItsPositionIsTakenAway) {
    alice.shares->start(group, start + 60);
    alice.send(1);
    world.pass(60);
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_EQ(alice.send(2), Outcome::ended);
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_FALSE(bob.sharer("alice"));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));

    alice.shares->start(group, start + 120);
    alice.send(3);
    world.pass(60);
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().empty());
    ASSERT_EQ(events().size(), 4u);
    EXPECT_TRUE(isClosing(events()[3], alice.sent()[1]));
    // The group knows the end, so no 4841 goes.
    EXPECT_EQ(alice.sent().size(), 2u);
}

TEST_F(Sharing, noPositionIsDatedAtTheSharesEnd) {
    alice.shares->start(group, start + 60);
    world.pass(59);
    EXPECT_EQ(alice.send(1), Outcome::sent);
    world.pass(-30);
    EXPECT_EQ(alice.send(2), Outcome::ended);
    EXPECT_EQ(events().size(), 1u);
}

TEST_F(Sharing, aRemovedDeviceStopsAndTellsTheGroupOnceItIsBack) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.restart();
    alice.service->setIsInGroup(false, group);
    alice.groupChanged();
    EXPECT_TRUE(eventually([&] { return events().size() == 2; }));
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    alice.shares->resume();
    EXPECT_TRUE(alice.shares->own().empty());
    ASSERT_EQ(alice.kept().size(), 1u);
    EXPECT_TRUE(alice.kept()[0].replaced.empty());
    EXPECT_TRUE(alice.kept()[0].current.secret.empty());
    EXPECT_EQ(alice.sent().size(), 1u);

    alice.service->setIsInGroup(true, group);
    alice.groupChanged();
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    EXPECT_EQ(alice.sent().back(), LocationShareNotice::off(alice.sent()[0].share));
    EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());
}

TEST_F(Sharing, aRemovalLearnedBeforeASendEndsTheShareToo) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    world.pass(60);
    alice.service->setIsInGroup(false, group);
    EXPECT_EQ(alice.send(2), Outcome::ended);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    EXPECT_TRUE(alice.shares->own().empty());
}

TEST_F(Sharing, aGroupThatMarmotSaysIsDisbandedEndsTheShareAtOnce) {
    const auto over = [&] { alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}}); };
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->disband(group);
    over();
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    // Marmot can say it again at the next start.
    alice.restart();
    over();
    EXPECT_TRUE(alice.shares->send(alice.here()).empty());
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_EQ(events().size(), 2u);
}

// What Marmot says of a disbanded group can be missed.

TEST_F(Sharing, aWakeKeepsNothingOfAShareInADisbandedGroup) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->disband(group);
    alice.restart();
    alice.shares->resume();
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_EQ(alice.sent().size(), 1u);
    ASSERT_EQ(events().size(), 2u);
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
}

TEST_F(Sharing, noShareStartsInADisbandedGroupAndOneThatRunsThereEnds) {
    alice.shares->start(group, std::nullopt);
    alice.service->disband(group);
    const auto asked = alice.service->catchUps().size();
    EXPECT_EQ(errorOf([&] { alice.shares->start(group, std::nullopt); }), Error::Code::notReady);
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_EQ(alice.service->catchUps().size(), asked);
}

TEST_F(Sharing, aSendEndsTheShareInADisbandedGroupAndAsksNoRelayForIt) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.send(1);
    world.pass(60);
    alice.service->disband(group);
    EXPECT_EQ(alice.shares->send(alice.here(2)),
              (std::map<std::string, Outcome>{{group, Outcome::ended}, {"other", Outcome::sent}}));
    EXPECT_EQ(alice.service->catchUps().back(), std::vector<std::string>{"other"});
    ASSERT_EQ(alice.kept().size(), 1u);
    EXPECT_EQ(alice.kept()[0].groupId, "other");
    EXPECT_EQ(alice.sent().size(), 2u);
    ASSERT_EQ(events().size(), 4u);
    EXPECT_TRUE(isClosing(events()[3], alice.sent()[0]));
}

TEST_F(Sharing, aGroupDisbandedWhileTheRelaysAreAskedGetsNoPosition) {
    alice.shares->start(group, std::nullopt);
    alice.service->onCatchUp([&] { alice.service->disband(group); });
    EXPECT_EQ(alice.send(1), Outcome::noAnswer);
    EXPECT_TRUE(events().empty());
    world.pass(60);
    EXPECT_EQ(alice.send(1), Outcome::ended);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, signingOutEndsEveryShareOfThisDevice) {
    Device tablet(world, "alice");
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    tablet.shares->start("other", std::nullopt);
    EXPECT_TRUE(alice.shares->stopAll().empty());
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1].type, Type::off);
    EXPECT_EQ(events().size(), 2u);
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_EQ(tablet.shares->own().size(), 1u);
}

TEST_F(Sharing, signingOutWaitsNoLongerThanItsLimit) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    std::promise<void> released;
    world.relay->onSend([wait = released.get_future().share()](const auto&) { wait.wait(); });
    const auto from = std::chrono::steady_clock::now();
    EXPECT_EQ(alice.shares->stopAll(100ms), std::vector<std::string>{group});
    EXPECT_LT(std::chrono::steady_clock::now() - from, 2s);
    EXPECT_TRUE(alice.kept().empty());
    released.set_value();
    alice.shares.reset();
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, signingOutWithoutANetworkNamesTheGroupsAndDeletesTheKeys) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.send(1);
    alice.shares->stop("other");
    world.setRelaysRefuse(true);
    EXPECT_EQ(alice.shares->stopAll(), std::vector<std::string>{group});
    EXPECT_TRUE(alice.kept().empty());
    EXPECT_EQ(LocationShares::signOutLimit, 10s);
}

TEST_F(Sharing, aSignOutThatCannotDeleteTheKeysSaysSo) {
    alice.shares->start(group, std::nullopt);
    alice.store->setFailure(offline);
    EXPECT_EQ(errorOf([&] { alice.shares->stopAll(); }), offline.code());
    EXPECT_TRUE(alice.shares->own().empty());
    alice.store->setFailure(std::nullopt);
}

TEST_F(Sharing, aStopFromBeforeARestartTellsNobodyPastTheSharesEnd) {
    alice.shares->start(group, start + 60);
    alice.service->setSendFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
    alice.restart();
    world.pass(60);
    alice.service->setSendFailure(std::nullopt);
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 1u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, aStopThatCannotBeKeptIsSaidAndTriedAgain) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setSendFailure(offline);
    alice.store->setFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::notKept);
    EXPECT_TRUE(alice.shares->own().empty());
    alice.store->setFailure(std::nullopt);
    EXPECT_FALSE(alice.kept().at(0).hasEnded);
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().at(0).hasEnded);

    alice.restart();
    EXPECT_TRUE(alice.shares->own().empty());
    alice.service->setSendFailure(std::nullopt);
    alice.shares->resume();
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_TRUE(alice.kept().empty());
}

TEST_F(Sharing, everyLaterStepTriesToKeepAStop) {
    const std::vector<std::function<void()>> steps{
        [&] { alice.send(); },
        [&] { alice.shares->start("other", start); },
        [&] { alice.shares->stop("other"); },
        [&] { alice.shares->resume(); },
        [&] { alice.shares.reset(); },
    };
    // Whether the group was told all the same, after which nothing of the share is left to keep.
    for (const bool isTold : {true, false})
        for (const auto& step : steps) {
            alice.restart();
            alice.shares->start(group, std::nullopt);
            if (!isTold) alice.service->setSendFailure(offline);
            alice.store->setFailure(offline);
            EXPECT_EQ(alice.shares->stop(group), Stopped::notKept);
            alice.store->setFailure(std::nullopt);
            step();
            const auto kept = alice.kept();
            EXPECT_EQ(kept.empty(), isTold);
            EXPECT_TRUE(isTold || kept.at(0).hasEnded);
            alice.service->setSendFailure(std::nullopt);
        }
}

TEST_F(Sharing, onAFullDiskAStoppedShareDoesNotRunAgain) {
    alice.shares->start(group, std::nullopt);
    alice.service->setSendFailure(offline);
    alice.store->setIsFull(true);
    EXPECT_EQ(alice.shares->stop(group), Stopped::notKept);
    EXPECT_TRUE(alice.kept().empty());
    // The rest of the stop is still known, and kept once there is room.
    alice.store->setIsFull(false);
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().at(0).hasEnded);
}

TEST_F(Sharing, aStopThatMarmotHoldsBackIsHeededAfterARestart) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.service->setHoldsBack(true);
    alice.store->setFailure(offline);
    EXPECT_EQ(alice.shares->stop(group), Stopped::notKept);
    alice.shares->setLog({});
    const auto before = events().size();
    std::vector<OwnLocationShare> older;
    // An app that was killed: nothing more is saved.
    alice.store->setFailure(std::nullopt);
    older = alice.kept();
    ASSERT_FALSE(older.at(0).hasEnded);
    alice.shares.reset();
    alice.store = std::make_shared<FakeLocationShareStore>("alice", older);
    alice.restart();
    world.pass(60);
    EXPECT_EQ(alice.send(2), Outcome::ended);
    EXPECT_TRUE(alice.shares->own().empty());
    for (std::size_t i = before; i < events().size(); ++i)
        EXPECT_TRUE(isClosing(events()[i], alice.sent()[0]));
    EXPECT_EQ(alice.sent().size(), 2u);
    alice.service->publishHeld();
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
}

TEST_F(Sharing, aDeviceThatLeftTheGroupEndsItsShareAlsoWhenTheGroupCannotBeRead) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    alice.receive(Announced(5).on(), "bob");
    ASSERT_TRUE(eventually([&] { return alice.sharer("bob").has_value(); }));
    alice.service->setFailure(offline);
    alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    EXPECT_TRUE(alice.shares->sharers(group).empty());
    ASSERT_TRUE(eventually([&] { return events().size() == 2; }));
    EXPECT_TRUE(isClosing(events()[1], alice.sent()[0]));
    EXPECT_TRUE(alice.shares->own().empty());
    alice.service->setFailure(std::nullopt);
}

TEST_F(Sharing, aRemovalEndsTheShareAlsoWhereThisDeviceIsBackAlready) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    settle();
    const auto left = [&] { alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}}); };
    left();
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
    ASSERT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(alice.sent()[1], LocationShareNotice::off(alice.sent()[0].share));
    EXPECT_EQ(events().size(), 2u);

    // One that was started since runs on, and one that was starting then does not.
    alice.shares->start(group, std::nullopt);
    alice.groupChanged();
    settle();
    EXPECT_EQ(alice.send(2), Outcome::sent);
    alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
        if (event.kind == LocationShareNotice::offKind) left();
    });
    EXPECT_EQ(errorOf([&] { alice.shares->start(group, std::nullopt); }), Error::Code::notReady);
    alice.service->onSendEvent({});
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_EQ(alice.sent().size(), 4u);
}

TEST_F(Sharing, aRemovalInTheMiddleOfASendStopsIt) {
    alice.shares->start(group, std::nullopt);
    alice.service->onCatchUp(
        [&] { alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}}); });
    EXPECT_EQ(alice.send(), Outcome::ended);
    EXPECT_TRUE(events().empty());
}

TEST_F(Sharing, acceptingAnInvitationEndsAShareFromBeforeIt) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.shares->send(alice.here(1));
    // Taken out and invited again while the app was closed.
    alice.restart();
    std::atomic<int> count = 0;
    const auto changes = alice.shares->changes([&](const std::string&) { ++count; });
    alice.shares->endBeforeAccepting(group);
    EXPECT_EQ(count, 1);
    EXPECT_EQ(alice.shares->own(), (std::vector<LocationShares::Own>{{"other", std::nullopt}}));
    EXPECT_TRUE(alice.kept().at(0).hasEnded);
    EXPECT_EQ(alice.sent().size(), 2u);
    EXPECT_EQ(events().size(), 2u);
    alice.shares->resume();
    ASSERT_EQ(alice.sent().size(), 3u);
    EXPECT_EQ(alice.sent()[2], LocationShareNotice::off(alice.sent()[0].share));
    ASSERT_EQ(events().size(), 3u);
    EXPECT_TRUE(isClosing(events()[2], alice.sent()[0]));
    EXPECT_EQ(alice.kept().size(), 1u);

    alice.shares->start(group, std::nullopt);
    alice.shares->resume();
    world.pass(60);
    EXPECT_EQ(alice.send(2), Outcome::sent);
    EXPECT_EQ(alice.shares->own().size(), 2u);
}

TEST_F(Sharing, acceptingWaitsForNoSend) {
    alice.shares->start(group, std::nullopt);
    std::promise<void> released;
    std::atomic<bool> isWaiting = false;
    alice.service->onCatchUp([&, wait = released.get_future().share()] {
        isWaiting = true;
        wait.wait();
    });
    auto sent = std::async(std::launch::async, [&] { return alice.send(1); });
    EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
    auto ended = std::async(std::launch::async, [&] { alice.shares->endBeforeAccepting(group); });
    EXPECT_EQ(ended.wait_for(2s), std::future_status::ready);
    EXPECT_TRUE(alice.shares->own().empty());
    released.set_value();
    EXPECT_NO_THROW(ended.get());
    EXPECT_EQ(sent.get(), Outcome::ended);
    EXPECT_TRUE(events().empty());
}

TEST_F(Sharing, aStartThatWaitedThroughARemovalSharesNothing) {
    alice.shares->start("other", std::nullopt);
    for (const bool isAccepted : {false, true}) {
        std::promise<void> released;
        std::atomic<bool> isWaiting = false;
        alice.service->onCatchUp([&, wait = released.get_future().share()] {
            if (!isWaiting.exchange(true)) wait.wait();
        });
        world.pass(60);
        auto sent = std::async(std::launch::async, [&] { alice.send(1); });
        EXPECT_TRUE(eventually([&] { return isWaiting.load(); }));
        auto started = std::async(std::launch::async, [&] {
            return errorOf([&] { alice.shares->start(group, std::nullopt); });
        });
        // Begun, and behind the send.
        settle();
        // The person asked from before the invitation that puts this device back.
        if (isAccepted)
            alice.shares->endBeforeAccepting(group);
        else
            alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
        released.set_value();
        sent.get();
        EXPECT_EQ(started.get(), isAccepted ? std::nullopt : std::optional(Error::Code::notReady));
        EXPECT_EQ(alice.shares->own().size(), 1u);
        EXPECT_EQ(alice.sent().size(), 1u);
    }
}

TEST_F(Sharing, aGroupThatCannotBeReadHoldsUpNoOther) {
    alice.shares->start(group, std::nullopt);
    alice.shares->start("other", std::nullopt);
    alice.service->setRosterFailure(offline, group);
    EXPECT_EQ(alice.shares->send(alice.here()),
              (Outcomes{{group, Outcome::failed}, {"other", Outcome::sent}}));
    ASSERT_EQ(events().size(), 1u);
    EXPECT_TRUE(opened(events()[0], alice.sent()[1]));

    alice.service->setFailure(offline);
    world.pass(60);
    EXPECT_EQ(alice.send(), Outcome::noAnswer);
}

TEST_F(Sharing, acceptingWaitsForNothingAndFailsNever) {
    alice.shares->start(group, std::nullopt);
    alice.store->setFailure(offline);
    // A send that is under way.
    alice.service->onCatchUp([&] { alice.shares->endBeforeAccepting(group); });
    EXPECT_EQ(alice.send(), Outcome::ended);
    alice.service->onCatchUp({});
    EXPECT_TRUE(events().empty());
    EXPECT_TRUE(alice.shares->own().empty());
    alice.store->setFailure(std::nullopt);
    alice.shares->resume();
    EXPECT_TRUE(alice.kept().empty());
}

#ifdef __linux__
// While it lives no thread can be made: a new one would get a stack larger than there is room for.
class NoThreads {
public:
    NoThreads() {
        pthread_attr_t none;
        pthread_getattr_default_np(&usual_);
        pthread_getattr_default_np(&none);
        pthread_attr_setstacksize(&none, std::size_t{1} << 47);
        pthread_setattr_default_np(&none);
        pthread_attr_destroy(&none);
    }
    ~NoThreads() {
        pthread_setattr_default_np(&usual_);
        pthread_attr_destroy(&usual_);
    }

private:
    pthread_attr_t usual_;
};

TEST_F(Sharing, aSystemWithoutAThreadLeftOnlyDelays) {
    alice.shares->start(group, std::nullopt);
    alice.send(1);
    settle();
    {
        const NoThreads none;
        ASSERT_THROW(std::thread([] {}).join(), std::system_error);
        EXPECT_NO_THROW(alice.receive(Announced(5).on(), "bob"));
        EXPECT_FALSE(alice.sharer("bob"));
        EXPECT_EQ(alice.shares->stop(group), Stopped::waiting);
        EXPECT_TRUE(alice.shares->own().empty());
        alice.service->setFailure(offline);
        EXPECT_NO_THROW(alice.shares->resume());
        alice.service->setFailure(std::nullopt);
    }
    alice.shares->resume();
    EXPECT_TRUE(alice.sharer("bob"));
    EXPECT_TRUE(alice.kept().empty());
    // And the next event is read again.
    alice.receive(LocationShareNotice::off(Announced(5).share), "bob");
    EXPECT_TRUE(eventually([&] { return !alice.sharer("bob"); }));
}

TEST_F(Sharing, whatCameWithoutAThreadLeftIsReadAtTheNextWake) {
    {
        const NoThreads none;
        alice.receive(Announced(5).on(), "bob");
    }
    settle();
    ASSERT_FALSE(alice.sharer("bob"));
    alice.shares->resume();
    EXPECT_TRUE(alice.sharer("bob"));
}
#endif

TEST_F(Sharing, aLookThatBeganBeforeThisDeviceLeftDoesNotBringItBack) {
    alice.shares->start(group, std::nullopt);
    alice.receive(Announced(5).on(), "bob");
    ASSERT_TRUE(eventually([&] { return alice.sharer("bob").has_value(); }));
    alice.rest();
    ASSERT_TRUE(alice.sharer("bob"));
    std::atomic<int> looks = 0;
    alice.service->onRoster([&] {
        if (++looks > 1) throw offline;
        alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    });
    alice.shares->follow(group);
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(alice.shares->sharers(group).empty());
    // Ends the looks still under way, which count here.
    alice.shares.reset();
}

// A Stop and signing out in every wait

// Lets the count-th call that comes by wait until release.
class Hold {
public:
    explicit Hold(int count) : left_(count) {}
    void pass(bool isEnding = false) {
        if (--left_ != 0) return;
        isEnding_ = isEnding;
        reached_ = true;
        released_.wait();
    }
    bool isReached() const { return reached_; }
    // Whether what waits here is itself the end of a share.
    bool isEnding() const { return isEnding_; }
    void release() { release_.set_value(); }

private:
    std::atomic<int> left_;
    std::atomic<bool> reached_ = false;
    std::atomic<bool> isEnding_ = false;
    std::promise<void> release_;
    std::shared_future<void> released_ = release_.get_future().share();
};

struct Crossing {
    std::string work;
    std::string wait;
    bool isSignOut = false;
};

std::string nameOf(const testing::TestParamInfo<Crossing>& info) {
    return info.param.work + (info.param.isSignOut ? "SignedOutIn" : "StoppedIn") + info.param.wait;
}

class Crossed : public testing::TestWithParam<Crossing> {
protected:
    // Every key that was in the store at any time.
    static std::vector<std::string> keysOf(Device& device) {
        std::vector<std::string> keys;
        for (const auto& shares : device.store->saved())
            for (const auto& share : shares) {
                keys.push_back(share.current.key);
                for (const auto& each : share.replaced) keys.push_back(each.key);
            }
        return keys;
    }
    static std::optional<OpenedPosition> opened(const PositionEvent& event,
                                                const std::vector<std::string>& keys) {
        for (const auto& key : keys)
            if (const auto found = event.open(key)) return found;
        return std::nullopt;
    }
    // The positions that the relay would hand to whoever asks.
    static int openPositions(Device& device) {
        std::map<std::string, PositionEvent> newest;
        for (const auto& event : device.world.relay->events()) {
            const auto found = newest.find(event.pubkey);
            if (found == newest.end() || found->second.createdAt < event.createdAt)
                newest.insert_or_assign(event.pubkey, event);
        }
        const auto keys = keysOf(device);
        return static_cast<int>(std::count_if(newest.begin(), newest.end(), [&](const auto& each) {
            return opened(each.second, keys) != OpenedPosition{};
        }));
    }

    static void expectNothingTwice(Device& device) {
        const auto notices = device.sent();
        EXPECT_EQ(device.service->sentEvents().size(), notices.size());
        for (const auto& notice : notices)
            EXPECT_EQ(std::count(notices.begin(), notices.end(), notice), 1);
        std::map<std::string, int> closings;
        const auto keys = keysOf(device);
        for (const auto& event : device.world.relay->events())
            if (opened(event, keys) == OpenedPosition{}) {
                EXPECT_EQ(++closings[event.pubkey], 1);
            }
    }

    // False once the work has fewer than count waits of that kind.
    static bool cross(const Crossing& crossing, int count) {
        SCOPED_TRACE("wait " + std::to_string(count));
        World world;
        Device alice(world, "alice");
        Device bob(world, "bob");
        bob.shares->follow(group);
        const bool isFirst = crossing.work == "FirstStart" || crossing.work == "PositionedStart";
        if (!isFirst) {
            alice.shares->start(group, std::nullopt);
            alice.send(1);
            world.pass(60);
            alice.service->setDeviceCount(2, "bob", group);
        }

        Hold hold(count);
        if (crossing.wait == "CatchUp") alice.service->onCatchUp([&] { hold.pass(); });
        if (crossing.wait == "Group")
            alice.service->onSendEvent([&](const FakeChatService::SentEvent& event) {
                hold.pass(event.kind == LocationShareNotice::offKind);
            });
        if (crossing.wait == "Relay")
            world.relay->onSend([&](const PositionEvent& event) {
                hold.pass(opened(event, keysOf(alice)) == OpenedPosition{});
            });
        if (crossing.wait == "Store") alice.store->beforeSave([&] { hold.pass(); });
        auto work = std::async(std::launch::async, [&] {
            if (crossing.work == "Send")
                alice.send(2);
            else if (crossing.work == "PositionedStart")
                alice.shares->start(group, std::nullopt, alice.here(2));
            else
                alice.shares->start(group, std::nullopt);
        });
        EXPECT_TRUE(eventually(
            [&] { return hold.isReached() || work.wait_for(0s) == std::future_status::ready; }));
        const bool isReached = hold.isReached();
        if (!isReached) {
            work.get();
            return false;
        }

        auto end = std::async(std::launch::async, [&] {
            if (crossing.isSignOut)
                alice.shares->stopAll();
            else
                alice.shares->stop(group);
        });
        // The end waits only for the store and for what ends a share already.
        if (crossing.wait != "Store" && !hold.isEnding())
            EXPECT_EQ(end.wait_for(5s), std::future_status::ready);
        else
            settle();
        hold.release();
        end.get();
        EXPECT_NO_THROW(work.get());

        EXPECT_TRUE(alice.shares->own().empty());
        EXPECT_TRUE(eventually([&] { return alice.kept().empty(); }));
        EXPECT_TRUE(eventually([&] { return openPositions(alice) == 0; }));
        EXPECT_TRUE(eventually([&] { return !bob.sharer("alice"); }));
        expectNothingTwice(alice);
        world.pass(60);
        const auto sent = world.relay->events().size();
        EXPECT_TRUE(alice.shares->send(alice.here()).empty());
        EXPECT_EQ(world.relay->events().size(), sent);
        // The next start is another matter, but none comes after signing out.
        alice.shares->start(group, std::nullopt);
        EXPECT_EQ(alice.shares->own().size(), crossing.isSignOut ? 0u : 1u);
        return true;
    }
};

TEST_P(Crossed, nothingRunsOnAfterTheEnd) {
    int count = 1;
    while (cross(GetParam(), count) && !HasFailure()) ++count;
    EXPECT_GT(count, 1);
}

std::vector<Crossing> crossings() {
    std::vector<Crossing> all;
    for (const std::string work : {"FirstStart", "PositionedStart", "SecondStart", "Send"})
        for (const std::string wait : {"CatchUp", "Group", "Relay", "Store"})
            for (const bool isSignOut : {false, true})
                // A first start has no position to take away.
                if (work != "FirstStart" || wait != "Relay") all.push_back({work, wait, isSignOut});
    return all;
}

INSTANTIATE_TEST_SUITE_P(EveryWait, Crossed, testing::ValuesIn(crossings()), nameOf);

}  // namespace
}  // namespace kannu
