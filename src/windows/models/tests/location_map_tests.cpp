#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fake_chat_service.h"
#include "kannu/win/location_map_model.h"
#include "kannu/win/location_shares_model.h"
#include "kannu/win/session_model.h"
#include "location_devices.h"
#include "memory_picture_server.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using kannu::test::testAccount;
using Counts = std::map<std::string, int>;
using Stopped = LocationShares::Stopped;

const std::string group = "group";
const std::string other = "other";
const Error offline(Error::Code::other, "offline");

// The members' devices share a group and a relay. Bob's is the one with the models.
class LocationMap : public ::testing::Test, protected kannu::test::LocationDevices {
protected:
    LocationMap() : LocationDevices({group, other}, {"alice", "bob", "carol"}), bob(add("bob")) {}

    void openShares(std::chrono::milliseconds interval = 20ms) {
        shares = std::make_shared<LocationSharesModel>(
            dispatcher, [this] { return make("bob", bob); }, interval);
    }
    void openMap(const std::string& groupId = group) {
        if (!shares) openShares();
        if (map) map->close();
        map = std::make_unique<LocationMapModel>(dispatcher, testAccount("bob"), groupId,
                                                 bob.service, shares, nullptr);
    }
    std::vector<std::string> names() const {
        std::vector<std::string> names;
        for (const auto& person : map->people().rows()) names.push_back(person.name);
        return names;
    }
    std::optional<Position> position(const std::string& name) const {
        for (const auto& person : map->people().rows())
            if (person.name == name) return person.position;
        return std::nullopt;
    }
    bool eventually(const std::function<bool()>& condition) {
        return dispatcher.eventually(condition);
    }

    const Device bob;
    // Waits for its threads before the fakes go.
    test::TestDispatcher dispatcher;
    std::shared_ptr<LocationSharesModel> shares;
    std::unique_ptr<LocationMapModel> map;
};

TEST_F(LocationMap, aChatCountsWhoSharesWithItAndAsksNoRelayForThat) {
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    openShares();
    shares->follow(group);
    shares->follow(other);
    ASSERT_TRUE(eventually([&] { return shares->counts() == Counts{{group, 1}}; }));

    const auto carol = phone("carol");
    carol->start(group, {});
    EXPECT_TRUE(eventually([&] { return shares->counts() == Counts{{group, 2}}; }));
    alice->stop(group);
    carol->stop(group);
    EXPECT_TRUE(eventually([&] { return shares->counts().empty(); }));
    EXPECT_TRUE(relay->asked().empty());
}

TEST_F(LocationMap, theMapShowsWhoSharesWhereAndTheOthersBelow) {
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isLoaded(); }));
    EXPECT_EQ(map->sharingCount(), 0);
    EXPECT_FALSE(map->ground().isPlaced());
    EXPECT_EQ(names(), (std::vector<std::string>{"Alice", "Bob", "Carol"}));

    const auto carol = phone("carol");
    map->ground().setViewSize({400, 300});
    const std::int64_t until = std::time(nullptr) + 3600;
    carol->start(group, until, at(60.17, 24.94));
    ASSERT_TRUE(eventually([&] { return position("Carol").has_value(); }));
    EXPECT_EQ(names(), (std::vector<std::string>{"Carol", "Alice", "Bob"}));
    EXPECT_EQ(map->sharingCount(), 1);
    EXPECT_FALSE(map->isOwnSharing());
    const MapPerson& row = map->people().rows().front();
    EXPECT_TRUE(row.isSharing);
    EXPECT_EQ(row.position->latitude, 60.17);
    EXPECT_EQ(row.position->longitude, 24.94);
    EXPECT_EQ(row.position->accuracy, 12);
    EXPECT_EQ(row.until, until);
    EXPECT_LE(row.age, 5);

    ASSERT_TRUE(map->ground().isPlaced());
    const auto mark = map->ground().at({60.17, 24.94});
    EXPECT_NEAR(mark.x, 200, 1);
    EXPECT_NEAR(mark.y, 150, 1);

    // The end takes the person off the map, and the map with them.
    carol->stop(group);
    EXPECT_TRUE(eventually([&] { return map->sharingCount() == 0 && !map->ground().isPlaced(); }));
}

TEST_F(LocationMap, theRelaysAreAskedOnlyWhileAMapIsOpen) {
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    alice->start(other, {}, at(60.17, 24.94));
    openShares();
    openMap(group);
    ASSERT_TRUE(eventually([&] { return position("Alice").has_value(); }));
    const auto first = relay->watched();
    EXPECT_EQ(first.size(), 1u);

    // One map at a time, also when they open and close faster than the relays are asked.
    openMap(other);
    openMap(group);
    openMap(other);
    ASSERT_TRUE(eventually([&] { return position("Alice").has_value(); }));
    ASSERT_TRUE(eventually([&] {
        const auto now = relay->watched();
        return now.size() == 1 && now != first;
    }));

    map->close();
    EXPECT_TRUE(eventually([&] { return relay->watched().empty(); }));
    openMap(group);
    map.reset();
    dispatcher.finish();
    EXPECT_TRUE(eventually([&] { return relay->watched().empty(); }));
}

TEST_F(LocationMap, stopEndsTheShareThatThePersonsPhoneRuns) {
    const auto bobsPhone = phone("bob");
    bobsPhone->start(group, {}, at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    EXPECT_EQ(names().front(), "Bob");
    map->stop();
    EXPECT_TRUE(map->isStopping());
    ASSERT_TRUE(eventually([&] { return !map->isStopping(); }));
    EXPECT_EQ(map->stopped(), Stopped::told);
    EXPECT_FALSE(map->isOwnSharing());
    EXPECT_TRUE(eventually([&] { return bobsPhone->own().empty(); }));
}

TEST_F(LocationMap, aStopThatDoesNotReachEveryoneSaysSo) {
    const auto bobsPhone = phone("bob");
    bobsPhone->start(group, {}, at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    bob.service->setHoldsBack(true);
    map->stop();
    ASSERT_TRUE(eventually([&] { return !map->isStopping(); }));
    EXPECT_EQ(map->stopped(), Stopped::waiting);
    EXPECT_FALSE(map->isOwnSharing());
}

TEST_F(LocationMap, aStopThatNobodyHeardGoesOnByItself) {
    const auto bobsPhone = phone("bob");
    bobsPhone->start(group, {}, at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    bob.service->setSendFailure(offline);
    map->stop();
    ASSERT_TRUE(eventually([&] { return !map->isStopping(); }));
    EXPECT_EQ(map->stopped(), Stopped::waiting);
    EXPECT_FALSE(bobsPhone->own().empty());

    map->close();
    bob.service->setSendFailure({});
    EXPECT_TRUE(eventually([&] { return bobsPhone->own().empty(); }));
}

TEST_F(LocationMap, aStopThatCannotBeWrittenDownSaysSo) {
    const auto bobsPhone = phone("bob");
    bobsPhone->start(group, {}, at(60.17, 24.94));
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    bob.service->setHoldsBack(true);
    bob.store->setFailure(offline);
    map->stop();
    ASSERT_TRUE(eventually([&] { return !map->isStopping(); }));
    EXPECT_EQ(map->stopped(), Stopped::notKept);
}

TEST_F(LocationMap, whatFailsIsSaidOnceAndTriedAgain) {
    bob.store->setFailure(offline);
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    openShares();
    openMap();
    ASSERT_TRUE(eventually([&] { return map->error().has_value(); }));
    EXPECT_EQ(map->error(), Error::Code::other);
    EXPECT_EQ(map->errorDetail(), "offline");
    // The members are read all the same.
    ASSERT_TRUE(eventually([&] { return map->isLoaded(); }));
    map->clearError();
    const int before = made;
    ASSERT_TRUE(eventually([&] { return made > before + 1; }));
    EXPECT_FALSE(map->error());

    bob.store->setFailure({});
    EXPECT_TRUE(eventually([&] { return position("Alice").has_value(); }));
}

TEST_F(LocationMap, aStoreThatStaysClosedIsAskedForLessAndLess) {
    bob.store->setFailure(offline);
    openShares(5ms);
    shares->follow(group);
    const auto end = std::chrono::steady_clock::now() + 600ms;
    ASSERT_TRUE(eventually([&] { return std::chrono::steady_clock::now() > end; }));
    // Some 120 ticks, and tries after 1, 2, 4 and so on of them, each with two reads at most.
    EXPECT_GE(made, 4);
    EXPECT_LE(made, 18);
}

TEST_F(LocationMap, aNewMemberIsListed) {
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isLoaded(); }));
    bob.service->setMembers({"alice", "bob", "carol", "dave"}, group);
    bob.service->pushEvent(GroupEvent{"bob", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return names().size() == 4; }));
}

// The session around the same fakes.
class LocationSession : public LocationMap {
protected:
    void open() {
        bob.service->setAccounts({testAccount("bob")});
        session = std::make_unique<SessionModel>(
            dispatcher, [this] { return bob.service; },
            SessionTiming{.setupPoll = 5ms, .storageRetry = 5ms, .storageWait = 100ms});
        session->setMap(
            [this](const Account& account, std::shared_ptr<ChatService> service) {
                EXPECT_EQ(service, bob.service);
                return make(account.id, bob);
            },
            pictures);
        session->load();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::ready; }));
        ASSERT_TRUE(session->locations());
    }

    test::TestFolder folder{"kannu-location-session"};
    test::MemoryPictureServer server;
    const std::shared_ptr<MapPictures> pictures =
        std::make_shared<MapPictures>(dispatcher, folder / "map", folder / "map.txt",
                                      server.fetcher(), test::MemoryPictureServer::decoder());
    std::unique_ptr<SessionModel> session;
};

TEST_F(LocationSession, aSessionWithoutAMapHasNone) {
    bob.service->setAccounts({testAccount("bob")});
    SessionModel plain(dispatcher, [this] { return bob.service; });
    plain.load();
    ASSERT_TRUE(eventually([&] { return plain.phase() == Phase::ready; }));
    EXPECT_FALSE(plain.locations());
    EXPECT_FALSE(plain.map(group));
}

TEST_F(LocationSession, theMapOfAnotherChatTakesThePlaceOfTheFirst) {
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    open();
    const auto first = session->map(group);
    ASSERT_TRUE(eventually([&] { return first->sharingCount() == 1; }));
    ASSERT_TRUE(eventually([&] { return !relay->watched().empty(); }));
    EXPECT_EQ(first->ground().pictures(), pictures);
    // The view may still hold the first, which asks nobody any more.
    const auto second = session->map(other);
    ASSERT_TRUE(second);
    EXPECT_TRUE(eventually([&] { return second->isLoaded(); }));
    EXPECT_TRUE(eventually([&] { return relay->watched().empty(); }));
    alice->stop(group);
    EXPECT_EQ(first->sharingCount(), 1);
}

TEST_F(LocationSession, signingOutTellsTheGroupsAndEmptiesTheMapsStore) {
    open();
    pictures->explain();
    const auto map = session->map(group);
    bool wasTold = false;
    bob.service->onSignOut([&] { wasTold = true; });
    session->signOut();
    ASSERT_TRUE(eventually([&] { return !session->account(); }));
    EXPECT_TRUE(wasTold);
    EXPECT_FALSE(session->locations());
    EXPECT_FALSE(session->map(group));
    EXPECT_FALSE(pictures->isExplained());
    EXPECT_FALSE(session->signOutNotice());
}

TEST_F(LocationSession, signingOutNamesAShareThatWasNotTakenBack) {
    // The store cannot be read, so nobody knows whether this device shares.
    bob.store->setFailure(offline);
    open();
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->signOutNotice().has_value(); }));
    EXPECT_TRUE(session->signOutNotice()->isSharingUntold);
}

TEST_F(LocationSession, aSignOutThatFailedLeavesAMapThatWorks) {
    const auto bobsPhone = phone("bob");
    open();
    const std::weak_ptr<LocationSharesModel> before = session->locations();
    bob.service->setSignOutFailure(offline);
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->error() == Error::Code::other; }));
    ASSERT_EQ(session->phase(), Phase::ready);
    EXPECT_TRUE(session->locations());
    EXPECT_TRUE(before.expired());
    bobsPhone->start(group, {}, at(60.17, 24.94));
    const auto map = session->map(group);
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    map->stop();
    EXPECT_TRUE(eventually([&] { return map->stopped() == Stopped::told; }));
}

TEST_F(LocationSession, aShareFromBeforeAnInvitationEndsBeforeItIsAccepted) {
    // As a phone would have left it.
    {
        const auto before = make("bob", bob);
        before->start(group, {}, at(60.17, 24.94));
    }
    open();
    ASSERT_TRUE(eventually([&] { return made == 2; }));
    std::atomic<int> saves = 0;
    std::atomic<bool> isRunning = true;
    bob.store->onSave([&] {
        const auto kept = bob.store->saved().back();
        isRunning = !kept.empty() && !kept.front().hasEnded;
        ++saves;
    });
    const auto chats = session->chatList();
    chats->accept(group);
    ASSERT_TRUE(eventually([&] { return saves > 0; }));
    EXPECT_FALSE(isRunning);
    // The store calls what is gone with this test no more.
    ASSERT_TRUE(eventually([&] { return chats->answering().empty(); }));
    bob.store->onSave({});
}

TEST_F(LocationSession, anInvitationIsAcceptedThoughTheSharesCannotBeRead) {
    bob.store->setFailure(offline);
    open();
    const auto chats = session->chatList();
    chats->accept(group);
    ASSERT_TRUE(eventually([&] { return chats->answering().empty(); }));
    EXPECT_FALSE(chats->error());
}

TEST_F(LocationSession, closingWaitsForWhatIsUnderWay) {
    open();
    ASSERT_TRUE(eventually([&] { return made == 1; }));
    int finished = 0;
    EXPECT_TRUE(session->finish([&] { ++finished; }));
    EXPECT_TRUE(eventually([&] { return finished == 1; }));
}

}  // namespace
}  // namespace kannu::win
