#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThreadPool>

#include <chrono>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "eventually.h"
#include "fake_chat_service.h"
#include "kannu/models/location_map_model.h"
#include "kannu/models/location_shares_model.h"
#include "kannu/models/session_model.h"
#include "location_devices.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeChatService;
using test::testAccount;
using Stopped = KannuEnums::StoppedShare;

const std::string group = "group";
const std::string other = "other";
const Error offline(Error::Code::other, "offline");

// The members' devices share a group and a relay. Bob's is the one with the models.
class LocationMap : public ::testing::Test, protected test::LocationDevices {
protected:
    LocationMap() : LocationDevices({group, other}, {"alice", "bob", "carol"}), bob(add("bob")) {}
    ~LocationMap() override {
        // Their last work ends before the fakes go.
        map.reset();
        shares.reset();
        QThreadPool::globalInstance()->waitForDone();
    }

    void openShares(std::chrono::milliseconds interval = 20ms) {
        shares =
            std::make_unique<LocationSharesModel>([this] { return make("bob", bob); }, interval);
    }
    void openMap(const std::string& groupId = group) {
        if (!shares) openShares();
        if (map) map->close();
        map = std::make_unique<LocationMapModel>(testAccount("bob"), groupId, bob.service,
                                                 shares.get(), nullptr);
    }
    std::vector<std::string> names() const {
        std::vector<std::string> names;
        for (const auto& person : map->peopleRows().rows()) names.push_back(person.name);
        return names;
    }
    std::optional<Position> position(const std::string& name) const {
        for (const auto& person : map->peopleRows().rows())
            if (person.name == name) return person.position;
        return std::nullopt;
    }

    const Device bob;
    std::unique_ptr<LocationSharesModel> shares;
    std::unique_ptr<LocationMapModel> map;
};

TEST_F(LocationMap, aChatCountsWhoSharesWithItAndAsksNoRelayForThat) {
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    openShares();
    shares->follow("group");
    shares->follow("other");
    ASSERT_TRUE(eventually([&] { return shares->counts() == QVariantMap{{"group", 1}}; }));

    const auto carol = phone("carol");
    carol->start(group, {});
    EXPECT_TRUE(eventually([&] { return shares->counts().value("group") == 2; }));
    alice->stop(group);
    carol->stop(group);
    EXPECT_TRUE(eventually([&] { return shares->counts().isEmpty(); }));
    EXPECT_TRUE(relay->asked().empty());
}

TEST_F(LocationMap, theMapShowsWhoSharesWhereAndTheOthersBelow) {
    openMap();
    ASSERT_TRUE(eventually([&] { return map->isLoaded(); }));
    EXPECT_EQ(map->sharingCount(), 0);
    EXPECT_FALSE(map->ground()->isPlaced());
    EXPECT_EQ(names(), (std::vector<std::string>{"Alice", "Bob", "Carol"}));

    const auto carol = phone("carol");
    map->ground()->setViewSize({400, 300});
    carol->start(group, std::time(nullptr) + 3600, at(60.17, 24.94));
    ASSERT_TRUE(eventually([&] { return position("Carol").has_value(); }));
    EXPECT_EQ(names(), (std::vector<std::string>{"Carol", "Alice", "Bob"}));
    EXPECT_EQ(map->sharingCount(), 1);
    EXPECT_FALSE(map->isOwnSharing());
    const auto value = [&](int role) { return map->people()->data(map->people()->index(0), role); };
    EXPECT_EQ(value(MapPeopleRows::Latitude), 60.17);
    EXPECT_EQ(value(MapPeopleRows::Longitude), 24.94);
    EXPECT_EQ(value(MapPeopleRows::Accuracy), 12);
    EXPECT_TRUE(value(MapPeopleRows::HasPosition).toBool());
    EXPECT_TRUE(value(MapPeopleRows::Until).toDateTime().isValid());
    EXPECT_LE(value(MapPeopleRows::Age).toInt(), 5);

    ASSERT_TRUE(map->ground()->isPlaced());
    const QPointF mark = map->ground()->at(60.17, 24.94);
    EXPECT_NEAR(mark.x(), 200, 1);
    EXPECT_NEAR(mark.y(), 150, 1);

    // The end takes the person off the map, and the map with them.
    carol->stop(group);
    EXPECT_TRUE(eventually([&] { return map->sharingCount() == 0 && !map->ground()->isPlaced(); }));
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
    test::eventually([&] { return QThreadPool::globalInstance()->waitForDone(1); });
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
    EXPECT_EQ(map->stopped(), Stopped::Told);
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
    EXPECT_EQ(map->stopped(), Stopped::Waiting);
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
    EXPECT_EQ(map->stopped(), Stopped::Waiting);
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
    EXPECT_EQ(map->stopped(), Stopped::NotKept);
}

TEST_F(LocationMap, whatFailsIsSaidOnceAndTriedAgain) {
    bob.store->setFailure(offline);
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    int errors = 0;
    openShares();
    openMap();
    QObject::connect(map.get(), &ViewModel::errorChanged, [&] { ++errors; });
    ASSERT_TRUE(eventually([&] { return map->error() == KannuEnums::ErrorCode::Other; }));
    EXPECT_EQ(map->errorDetail(), "offline");
    // The members are read all the same.
    ASSERT_TRUE(eventually([&] { return map->isLoaded(); }));
    const int before = made;
    ASSERT_TRUE(eventually([&] { return made > before; }));
    EXPECT_EQ(errors, 1);

    bob.store->setFailure({});
    EXPECT_TRUE(eventually([&] { return position("Alice").has_value(); }));
}

TEST_F(LocationMap, aStoreThatStaysClosedIsAskedForLessAndLess) {
    bob.store->setFailure(offline);
    openShares(5ms);
    shares->follow("group");
    QElapsedTimer timer;
    timer.start();
    eventually([&] { return timer.hasExpired(600); });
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
    ~LocationSession() override { session.reset(); }

    void open(std::chrono::milliseconds closingLimit = 5s) {
        bob.service->setAccounts({testAccount("bob")});
        session = std::make_unique<SessionModel>([this] { return bob.service; }, 1s,
                                                 SessionModel::EngineFactory(),
                                                 SessionModel::GuestRoomsFactory(), nullptr,
                                                 nullptr, nullptr, 1s, closingLimit);
        session->setMap(
            [this](const Account& account, std::shared_ptr<ChatService> service) {
                EXPECT_EQ(service, bob.service);
                return make(account.id, bob);
            },
            &pictures);
        session->load();
        ASSERT_TRUE(eventually([&] { return session->phase() == KannuEnums::Phase::Ready; }));
        ASSERT_NE(session->locations(), nullptr);
    }

    QTemporaryDir folder;
    MapPictures pictures{folder.filePath("map"), folder.filePath("map.ini")};
    std::unique_ptr<SessionModel> session;
};

TEST_F(LocationSession, aSessionWithoutAMapHasNone) {
    bob.service->setAccounts({testAccount("bob")});
    SessionModel plain([this] { return bob.service; });
    plain.load();
    ASSERT_TRUE(eventually([&] { return plain.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_EQ(plain.locations(), nullptr);
    EXPECT_EQ(plain.map("group"), nullptr);
}

TEST_F(LocationSession, theMapOfAnotherChatTakesThePlaceOfTheFirst) {
    const auto alice = phone("alice");
    alice->start(group, {}, at(60.17, 24.94));
    open();
    QPointer<LocationMapModel> first = session->map("group");
    ASSERT_TRUE(eventually([&] { return first->sharingCount() == 1; }));
    EXPECT_EQ(first->ground()->pictures(), &pictures);
    LocationMapModel* second = session->map("other");
    ASSERT_NE(second, nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_FALSE(first);
    EXPECT_TRUE(eventually([&] { return second->isLoaded(); }));
    EXPECT_TRUE(eventually([&] { return relay->watched().empty(); }));
}

TEST_F(LocationSession, signingOutTellsTheGroupsAndEmptiesTheMapsStore) {
    open();
    pictures.explain();
    session->map("group");
    bool wasTold = false;
    bob.service->onSignOut([&] { wasTold = true; });
    session->signOut();
    ASSERT_TRUE(eventually([&] { return !session->account(); }));
    EXPECT_TRUE(wasTold);
    EXPECT_EQ(session->locations(), nullptr);
    EXPECT_EQ(session->map("group"), nullptr);
    EXPECT_FALSE(pictures.isExplained());
    EXPECT_FALSE(session->hasSignOutNotice());
}

TEST_F(LocationSession, signingOutNamesAShareThatWasNotTakenBack) {
    // The store cannot be read, so nobody knows whether this device shares.
    bob.store->setFailure(offline);
    open();
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->hasSignOutNotice(); }));
    EXPECT_TRUE(session->signOutNotice().isSharingUntold);
}

TEST_F(LocationSession, aSignOutThatFailedLeavesAMapThatWorks) {
    const auto bobsPhone = phone("bob");
    open();
    QPointer<LocationSharesModel> before = session->locations();
    bob.service->setSignOutFailure(offline);
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->error() == KannuEnums::ErrorCode::Other; }));
    ASSERT_EQ(session->phase(), KannuEnums::Phase::Ready);
    EXPECT_NE(session->locations(), before);
    bobsPhone->start(group, {}, at(60.17, 24.94));
    LocationMapModel* map = session->map("group");
    ASSERT_TRUE(eventually([&] { return map->isOwnSharing(); }));
    map->stop();
    EXPECT_TRUE(eventually([&] { return map->stopped() == Stopped::Told; }));
}

TEST_F(LocationSession, aShareFromBeforeAnInvitationEndsBeforeItIsAccepted) {
    // As a phone would have left it.
    {
        const auto before = make("bob", bob);
        before->start(group, {}, at(60.17, 24.94));
    }
    open();
    ASSERT_TRUE(eventually([&] { return made == 2; }));
    std::vector<bool> isRunning;
    bob.store->onSave([&] {
        const auto kept = bob.store->saved().back();
        isRunning.push_back(!kept.empty() && !kept.front().hasEnded);
    });
    session->chatList()->accept("group");
    ASSERT_TRUE(eventually([&] { return !isRunning.empty(); }));
    EXPECT_FALSE(isRunning.back());
}

TEST_F(LocationSession, anInvitationIsAcceptedThoughTheSharesCannotBeRead) {
    bob.store->setFailure(offline);
    open();
    ChatListModel* chats = session->chatList();
    chats->accept("group");
    ASSERT_TRUE(eventually([&] { return chats->answering().isEmpty(); }));
    EXPECT_EQ(chats->error(), KannuEnums::ErrorCode::None);
}

TEST_F(LocationSession, closingWaitsForWhatIsUnderWay) {
    open();
    ASSERT_TRUE(eventually([&] { return made == 1; }));
    int finished = 0;
    QObject::connect(session.get(), &SessionModel::finished, [&] { ++finished; });
    EXPECT_TRUE(session->finish());
    EXPECT_TRUE(eventually([&] { return finished == 1; }));
}

}  // namespace
}  // namespace kannu::models
