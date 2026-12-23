#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "fake_location_share_store.h"
#include "fake_position_transport.h"
#include "kannu/kannu_client.h"
#include "kannu/location_shares.h"
#include "marmot_client.h"
#include "memory_secret_store.h"
#include "relay_test_support.h"
#include "silent_relay.h"
#include "temporary_folder.h"

// The live map's rules over Marmot itself, with the relays the other relay tests use for the
// group and one in memory for the positions. Runs only when KANNU_RELAY_TESTS=1.
namespace kannu {
namespace {

using test::FakeLocationShareStore;
using test::FakePositionRelay;
using test::FakePositionTransport;
using test::Latest;
using test::published;
using test::StageLog;
using test::waitUntil;
using Outcome = LocationShares::Outcome;
using Outcomes = std::map<std::string, Outcome>;

// How far the maps' clock is ahead of the system's, in seconds, so that no test waits a minute.
std::atomic<std::int64_t> ahead{0};

std::int64_t now() { return std::time(nullptr) + ahead; }

const std::vector<std::uint64_t> shareKinds{LocationShareNotice::onKind,
                                            LocationShareNotice::offKind};

// The first of the test relays, some way off if it is on this machine. On Windows it has to be
// elsewhere, since the relay in between is one of POSIX.
struct DistantRelay {
#ifndef _WIN32
    DistantRelay() {
        if (const auto port = test::SilentRelay::portOf(test::testRelays().front()))
            between.emplace(*port);
    }
    std::string url() const { return between ? between->url() : test::testRelays().front(); }
    std::optional<test::SilentRelay> between;
#else
    std::string url() const { return test::testRelays().front(); }
#endif
};

// One account on a device of its own.
struct Person {
    Person(const test::TemporaryFolder& folder, const std::string& name,
           std::shared_ptr<FakePositionRelay> positions, const StageLog& log,
           const std::string& relay = {})
        : configuration(test::configuration(folder, name)),
          positions(std::move(positions)),
          log(log),
          name(name) {
        if (!relay.empty())
            configuration.relays = configuration.inboxRelays =
                configuration.discoveryRelays = {relay};
        open();
        account = client->createAccount();
        published(log, *client, account, name);
        restart();
    }
    ~Person() { shares.reset(); }

    void open() {
        client = std::make_shared<KannuClient>(configuration, secrets);
        client->start();
    }
    void close() {
        shares.reset();
        feed.reset();
        client->close();
        client.reset();
    }
    void restart() {
        shares.reset();
        shares = std::make_unique<LocationShares>(
            account, client,
            std::make_shared<FakePositionTransport>(
                std::vector<std::shared_ptr<FakePositionRelay>>{positions}),
            kept, [] { return now() * 1000; });
        shares->setLog([this](const std::string& line) { log.stage(name + "'s map: " + line); });
    }

    bool lists(const std::string& groupId, bool asInvitation) {
        if (!feed)
            feed = client->chats(
                account, [this](std::vector<Chat> next) { chats.set(std::move(next)); }, {});
        for (const auto& chat : chats.get().value_or(std::vector<Chat>()))
            if (chat.id == groupId && chat.isInvitation == asInvitation) return true;
        return false;
    }
    void invites(const Person& other, const std::string& groupId) {
        EXPECT_EQ(client->invite({client->resolveMember(other.account.npub)}, groupId, account),
                  (std::vector<MemberOutcome>{{other.account.id, MemberOutcome::Status::added}}));
    }
    void isInvitedBy(Person& host, const std::string& groupId) {
        host.invites(*this, groupId);
        waitUntil(name + " is invited", [&] { return lists(groupId, true); });
        client->acceptInvitation(groupId, account);
        waitUntil(name + " is in the group", [&] { return lists(groupId, false); });
    }

    // Marmot lists a group from about 15 seconds after this device joined it, and until then no
    // relay counts as having answered.
    void startsToShare(const std::string& groupId, std::optional<Position> position = {}) {
        waitUntil(
            name + " shares",
            [&] {
                try {
                    shares->start(groupId, std::nullopt, position);
                    return true;
                } catch (const Error&) {
                    return false;
                }
            },
            std::chrono::seconds(60));
    }

    std::optional<LocationShares::Sharer> sharer(const Person& other, const std::string& groupId) {
        for (const auto& each : shares->sharers(groupId))
            if (each.accountId == other.account.id) return each;
        return std::nullopt;
    }
    bool sees(const Person& other, double latitude, const std::string& groupId) {
        const auto found = sharer(other, groupId);
        return found && found->position && found->position->latitude == latitude;
    }

    Configuration configuration;
    std::shared_ptr<FakePositionRelay> positions;
    const StageLog& log;
    std::string name;
    std::shared_ptr<test::MemorySecretStore> secrets = std::make_shared<test::MemorySecretStore>();
    std::shared_ptr<FakeLocationShareStore> kept = std::make_shared<FakeLocationShareStore>();
    std::shared_ptr<KannuClient> client;
    Account account;
    Latest<std::vector<Chat>> chats;
    std::unique_ptr<Subscription> feed;
    std::unique_ptr<LocationShares> shares;
};

Position made(double latitude) { return {latitude, 2.5, 5, now()}; }

// Kannu has no way to take a member out, so Marmot C does it while the admin's client is closed.
void remove(Person& admin, const Person& member, const std::string& groupId) {
    admin.close();
    {
        test::MarmotCClient marmot(admin.configuration, admin.secrets);
        marmot.check(marmot_client_start(marmot.get()));
        const char* id = member.account.id.c_str();
        MarmotSendSummary* summary = nullptr;
        marmot.check(marmot_remove_members(marmot.get(), admin.account.reference.c_str(),
                                           groupId.c_str(), &id, 1, &summary));
        marmot_send_summary_free(summary);
    }
    admin.open();
    admin.restart();
}

TEST(RelayIntegration, aGroupLearnsOfALocationShareOfItsKeysAndOfItsEnd) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    const DistantRelay relay;
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person alice(folder, "alice", positions, log, relay.url());
    Person bob(folder, "bob", positions, log, relay.url());
    const std::string group =
        alice.client->createGroup("Kannu relay test", {}, alice.account).groupId.value();
    bob.isInvitedBy(alice, group);
    waitUntil("both devices have the same roster", [&] {
        return alice.client->roster(group, alice.account) == bob.client->roster(group, bob.account);
    });
    const GroupRoster before = bob.client->roster(group, bob.account);
    EXPECT_TRUE(before.isThisDeviceIn);
    EXPECT_EQ(before.devices,
              (std::map<std::string, int>{{alice.account.id, 1}, {bob.account.id, 1}}));

    alice.shares->openMap(group);
    bob.startsToShare(group);
    EXPECT_EQ(bob.shares->send(made(1.5)), (Outcomes{{group, Outcome::sent}}));
    waitUntil("Alice's map shows Bob", [&] { return alice.sees(bob, 1.5, group); });
    log.stage("Bob shares and Alice's map shows it");
    const auto own = bob.client->storedGroupEvents(group, shareKinds, bob.account);
    ASSERT_EQ(own.size(), 1u);
    EXPECT_TRUE(own.front().isPublished);
    EXPECT_EQ(own.front().message.senderId, bob.account.id);
    EXPECT_EQ(bob.shares->send(made(1.6)), (Outcomes{{group, Outcome::tooSoon}}));

    alice.restart();
    alice.shares->openMap(group);
    EXPECT_TRUE(alice.sees(bob, 1.5, group));
    log.stage("a map opened after a restart shows Bob from what Marmot stored");

    Person carol(folder, "carol", positions, log, relay.url());
    bob.close();
    carol.isInvitedBy(alice, group);
    ahead += LocationShares::minInterval;
    bob.open();
    bob.restart();
    EXPECT_EQ(bob.shares->send(made(1.7)), (Outcomes{{group, Outcome::sent}}));
    EXPECT_GT(bob.client->roster(group, bob.account).epoch, before.epoch);
    EXPECT_NE(positions->events().front().pubkey, positions->events().at(1).pubkey);
    waitUntil("Alice's map follows Bob to the new key",
              [&] { return alice.sees(bob, 1.7, group); });
    carol.shares->openMap(group);
    waitUntil("Carol's map shows Bob", [&] { return carol.sees(bob, 1.7, group); });
    log.stage("Carol came while Bob was away, so his share got a new key, which both others have");

    EXPECT_EQ(bob.shares->stop(group), LocationShares::Stopped::told);
    waitUntil("Bob is off both maps",
              [&] { return !alice.sharer(bob, group) && !carol.sharer(bob, group); });
    EXPECT_TRUE(bob.kept->load(bob.account.id).empty());
    log.stage("Bob stopped");

    bob.shares->start(group, std::nullopt);
    EXPECT_EQ(bob.shares->send(made(1.8)), (Outcomes{{group, Outcome::sent}}));
    waitUntil("Carol's map shows Bob again", [&] { return carol.sees(bob, 1.8, group); });
    remove(alice, bob, group);
    waitUntil("Bob's share has ended", [&] { return bob.shares->own().empty(); });
    EXPECT_FALSE(bob.client->roster(group, bob.account).isThisDeviceIn);
    ahead += LocationShares::minInterval;
    EXPECT_EQ(bob.shares->send(made(1.9)), Outcomes{});
    waitUntil("Bob is off Carol's map", [&] { return !carol.sharer(bob, group); });
    log.stage("Bob was taken out, and his share ended");
}

// Whose relay has nothing new, so that Marmot can be through with it at once.
TEST(RelayIntegration, theRelayOfAQuietGroupCountsAsHavingAnsweredEachTime) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    const DistantRelay relay;
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person alice(folder, "alice", positions, log, relay.url());
    Person bob(folder, "bob", positions, log, relay.url());
    const std::string group =
        alice.client->createGroup("Kannu relay test", {}, alice.account).groupId.value();
    bob.isInvitedBy(alice, group);
    int answers = 0;
    for (int i = 0; i < 15; ++i) answers += alice.client->catchUp({group}, alice.account).size();
    EXPECT_EQ(answers, 15);
    log.stage("the relay answered " + std::to_string(answers) + " of 15 times");
}

#ifndef _WIN32
TEST(RelayIntegration, someoneTakenOutReadsNoPositionThatWasSentOverASilentConnection) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const auto port = test::SilentRelay::portOf(test::testRelays().front());
    if (!port) GTEST_SKIP() << "needs a relay at ws://127.0.0.1 as the first of KANNU_TEST_RELAYS";

    using Next = test::SilentRelay::Next;
    test::SilentRelay relay(*port);
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person bob(folder, "bob", positions, log, relay.url());
    Person alice(folder, "alice", positions, log, relay.url());
    Person carol(folder, "carol", positions, log, relay.url());
    Person dan(folder, "dan", positions, log, relay.url());
    const std::string group =
        bob.client->createGroup("Kannu relay test", {}, bob.account).groupId.value();
    for (Person* person : {&alice, &carol, &dan}) person->isInvitedBy(bob, group);
    waitUntil("Alice's device knows all four",
              [&] { return alice.client->roster(group, alice.account).devices.size() == 4; });
    const auto send = [&](double latitude) {
        ahead += LocationShares::minInterval;
        return alice.shares->send(made(latitude)).at(group);
    };
    const auto keyThen = [&] { return alice.kept->load(alice.account.id).at(0).current.key; };

    alice.startsToShare(group);
    EXPECT_EQ(send(1.1), Outcome::sent);
    const std::string everyones = keyThen();
    EXPECT_EQ(send(1.2), Outcome::sent);
    EXPECT_EQ(keyThen(), everyones);
    EXPECT_TRUE(positions->events().back().open(everyones));
    log.stage("over a connection that works, two positions went out under one key");

    relay.silence();
    remove(bob, carol, group);
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 4u);
    relay.setNext(Next::silent);
    EXPECT_EQ(send(1.3), Outcome::noAnswer);
    {
        // Marmot does one thing at a time for an account, about 12 seconds for a message here. The
        // first holds up the new connection, and a later one the news that nothing answers on it.
        const auto sent = positions->events().size();
        std::vector<std::thread> messages;
        for (const std::string text : {"before the position", "beside it", "after it"}) {
            if (text == "after it") std::this_thread::sleep_for(std::chrono::seconds(14));
            messages.emplace_back([&, text] {
                try {
                    alice.client->sendText(text, group, alice.account);
                } catch (const Error&) {
                }
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (messages.size() == 1)
                messages.emplace_back([&] { EXPECT_EQ(send(1.3), Outcome::noAnswer); });
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        for (auto& message : messages) message.join();
        EXPECT_EQ(positions->events().size(), sent);
        log.stage("Carol was taken out, and nothing went out while messages waited for the relay");
    }
    relay.setNext(Next::answers);
    waitUntil(
        "a position goes out again", [&] { return send(1.3) == Outcome::sent; },
        std::chrono::seconds(25));
    const std::string carolless = keyThen();
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 3u);
    for (const auto& event : positions->events()) {
        const auto opened = event.open(everyones);
        EXPECT_FALSE(opened && opened->position && opened->position->latitude == 1.3);
    }
    log.stage("the relay answers again, and the next position is not for Carol");

    relay.silence();
    remove(bob, dan, group);
    const auto sent = positions->events().size();
    for (const auto next : {Next::unanswered, Next::closed, Next::silent}) {
        relay.setNext(next);
        relay.silence();
        EXPECT_EQ(send(1.4), Outcome::noAnswer) << static_cast<int>(next);
    }
    alice.close();
    alice.open();
    alice.restart();
    for (const auto next : {Next::closed, Next::unanswered, Next::silent}) {
        relay.setNext(next);
        relay.silence();
        EXPECT_EQ(send(1.5), Outcome::noAnswer) << static_cast<int>(next);
    }
    EXPECT_EQ(positions->events().size(), sent);
    log.stage("Dan was taken out, no relay answers, and nothing went out, after a restart either");

    relay.setNext(Next::answers);
    waitUntil(
        "a position goes out again", [&] { return send(1.6) == Outcome::sent; },
        std::chrono::seconds(25));
    EXPECT_NE(keyThen(), carolless);
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 2u);
    log.stage("the relay answers again, and the position is for Alice and Bob alone");
}

// Marmot lists a group as catching up only once a connection to its relay is made.
TEST(RelayIntegration, someoneTakenOutReadsNoPositionWhileNoConnectionIsMade) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const auto port = test::SilentRelay::portOf(test::testRelays().front());
    if (!port) GTEST_SKIP() << "needs a relay at ws://127.0.0.1 as the first of KANNU_TEST_RELAYS";

    using Next = test::SilentRelay::Next;
    test::SilentRelay relay(*port);
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person bob(folder, "bob", positions, log, relay.url());
    Person alice(folder, "alice", positions, log, relay.url());
    Person carol(folder, "carol", positions, log, relay.url());
    const std::string group =
        bob.client->createGroup("Kannu relay test", {}, bob.account).groupId.value();
    for (Person* person : {&alice, &carol}) person->isInvitedBy(bob, group);
    waitUntil("Alice's device knows all three",
              [&] { return alice.client->roster(group, alice.account).devices.size() == 3; });
    alice.startsToShare(group, made(1.1));

    relay.silence();
    remove(bob, carol, group);
    const auto sent = positions->events().size();
    EXPECT_GT(sent, 0u);
    for (const auto next : {Next::unanswered, Next::closed}) {
        relay.setNext(next);
        relay.silence();
        ahead += LocationShares::minInterval;
        EXPECT_EQ(alice.shares->send(made(1.2)), (Outcomes{{group, Outcome::noAnswer}}))
            << static_cast<int>(next);
    }
    EXPECT_EQ(positions->events().size(), sent);
    log.stage("Carol was taken out, no connection was made, and nothing went out");
}

// Marmot stores what others change, without a look at it, while a change of this device's own waits
// for a relay. It renews a device's keys 75 to 105 seconds after the last change it saw in a group
// it has joined. When no relay answers, it tries again after 30 seconds, and then after 60.
TEST(RelayIntegration, someoneTakenOutReadsNoPositionAfterAChangeOfThisDeviceWaited) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const auto port = test::SilentRelay::portOf(test::testRelays().front());
    if (!port) GTEST_SKIP() << "needs a relay at ws://127.0.0.1 as the first of KANNU_TEST_RELAYS";

    using Next = test::SilentRelay::Next;
    test::SilentRelay relay(*port);
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person bob(folder, "bob", positions, log, relay.url());
    Person alice(folder, "alice", positions, log, relay.url());
    Person carol(folder, "carol", positions, log, relay.url());
    const std::string group =
        bob.client->createGroup("Kannu relay test", {}, bob.account).groupId.value();
    for (Person* person : {&alice, &carol}) person->isInvitedBy(bob, group);
    waitUntil("Alice's device knows all three",
              [&] { return alice.client->roster(group, alice.account).devices.size() == 3; });
    const auto lastChange = std::chrono::steady_clock::now();
    alice.startsToShare(group, made(1.1));
    const std::string everyones = alice.kept->load(alice.account.id).at(0).current.key;

    relay.silence();
    remove(bob, carol, group);
    relay.setNext(Next::silent);
    std::this_thread::sleep_until(lastChange + std::chrono::seconds(155));
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 3u);
    log.stage("Carol was taken out, and a change of Alice's device waits for the relay");

    relay.setNext(Next::answers);
    const auto send = [&] {
        ahead += LocationShares::minInterval;
        return alice.shares->send(made(1.2)).at(group);
    };
    waitUntil(
        "a position goes out", [&] { return send() == Outcome::sent; }, std::chrono::seconds(25));
    for (const auto& event : positions->events()) {
        const auto opened = event.open(everyones);
        EXPECT_FALSE(opened && opened->position && opened->position->latitude == 1.2);
    }
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 2u);
    log.stage("the relay answers again, and the next position is not for Carol");
}

// Marmot reads a relay's information document, for up to 10 seconds, before it looks at the groups
// again after a new connection. Until then it lists none, whatever they missed.
TEST(RelayIntegration, someoneTakenOutReadsNoPositionWhileTheRelaysDocumentIsAwaited) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const auto port = test::SilentRelay::portOf(test::testRelays().front());
    if (!port) GTEST_SKIP() << "needs a relay at ws://127.0.0.1 as the first of KANNU_TEST_RELAYS";

    using Next = test::SilentRelay::Next;
    test::SilentRelay relay(*port);
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person bob(folder, "bob", positions, log, relay.url());
    Person alice(folder, "alice", positions, log, relay.url());
    Person carol(folder, "carol", positions, log, relay.url());
    const std::string group =
        bob.client->createGroup("Kannu relay test", {}, bob.account).groupId.value();
    for (Person* person : {&alice, &carol}) person->isInvitedBy(bob, group);
    waitUntil("Alice's device knows all three",
              [&] { return alice.client->roster(group, alice.account).devices.size() == 3; });
    alice.startsToShare(group, made(1.1));
    const std::string everyones = alice.kept->load(alice.account.id).at(0).current.key;
    const auto send = [&] {
        ahead += LocationShares::minInterval;
        return alice.shares->send(made(1.2)).at(group);
    };
    // Marmot keeps the document for an hour, so only a client that starts reads it.
    const auto reopen = [&](Next next) {
        relay.setNext(next);
        const int before = relay.documents();
        alice.open();
        alice.restart();
        return before;
    };

    alice.close();
    remove(bob, carol, group);
    const auto sent = positions->events().size();
    relay.setDocumentDelay(std::chrono::seconds(8));
    int before = reopen(Next::silent);
    EXPECT_EQ(send(), Outcome::noAnswer);
    EXPECT_GT(relay.documents(), before);
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 3u);
    EXPECT_EQ(positions->events().size(), sent);
    log.stage("Carol was taken out, the document came late and nothing else, and nothing went out");

    alice.close();
    before = reopen(Next::answers);
    waitUntil(
        "a position goes out", [&] { return send() == Outcome::sent; }, std::chrono::seconds(40));
    EXPECT_GT(relay.documents(), before);
    for (const auto& event : positions->events()) {
        const auto opened = event.open(everyones);
        EXPECT_FALSE(opened && opened->position && opened->position->latitude == 1.2);
    }
    EXPECT_EQ(alice.client->roster(group, alice.account).devices.size(), 2u);
    log.stage("the relay answers after a late document, and the next position is not for Carol");
}

TEST(RelayIntegration, noLocationShareStartsWhereTheGroupsRelayCannotBeAskedAnew) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const std::string direct = test::testRelays().front();
    const auto port = test::SilentRelay::portOf(direct);
    if (!port) GTEST_SKIP() << "needs a relay at ws://127.0.0.1 as the first of KANNU_TEST_RELAYS";

    // The same relay under an address that is not among the account's own.
    test::SilentRelay relay(*port);
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person bob(folder, "bob", positions, log, relay.url());
    Person alice(folder, "alice", positions, log, direct);
    const std::string group =
        bob.client->createGroup("Kannu relay test", {}, bob.account).groupId.value();
    alice.isInvitedBy(bob, group);
    try {
        alice.shares->start(group, std::nullopt, made(1.5));
        ADD_FAILURE() << "the share started";
    } catch (const Error& error) {
        EXPECT_EQ(error.code(), Error::Code::other);
    }
    EXPECT_TRUE(alice.shares->own().empty());
    EXPECT_TRUE(positions->events().empty());
    log.stage("Marmot opens no new connection to the relay of Bob's group, so no share started");
}

#endif

TEST(RelayIntegration, aLocationShareFromBeforeANewInvitationHasEnded) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    const DistantRelay relay;
    test::TemporaryFolder folder;
    StageLog log;
    const auto positions = std::make_shared<FakePositionRelay>();
    Person alice(folder, "alice", positions, log, relay.url());
    Person bob(folder, "bob", positions, log, relay.url());
    const std::string group =
        alice.client->createGroup("Kannu relay test", {}, alice.account).groupId.value();
    bob.isInvitedBy(alice, group);
    alice.shares->openMap(group);
    bob.startsToShare(group, made(1.5));
    waitUntil("Alice's map shows Bob", [&] { return alice.sees(bob, 1.5, group); });

    bob.close();
    remove(alice, bob, group);
    alice.invites(bob, group);
    bob.open();
    bob.restart();
    waitUntil("Bob is invited again", [&] { return bob.lists(group, true); });
    EXPECT_FALSE(bob.client->roster(group, bob.account).isThisDeviceIn);
    bob.shares->resume();
    EXPECT_TRUE(bob.shares->own().empty());
    try {
        bob.shares->start(group, std::nullopt);
        ADD_FAILURE() << "the share started";
    } catch (const Error& error) {
        EXPECT_EQ(error.code(), Error::Code::notReady);
    }
    log.stage("Bob was taken out and invited again while away, and his share has ended");

    bob.shares->endBeforeAccepting(group);
    bob.client->acceptInvitation(group, bob.account);
    waitUntil("Bob is in the group", [&] { return bob.lists(group, false); });
    EXPECT_TRUE(bob.client->roster(group, bob.account).isThisDeviceIn);
    bob.shares->resume();
    EXPECT_TRUE(bob.kept->load(bob.account.id).empty());
    alice.shares->openMap(group);
    waitUntil("Bob is off Alice's map", [&] { return !alice.sharer(bob, group); });
    bob.startsToShare(group, made(1.6));
    waitUntil("Alice's map shows Bob again", [&] { return alice.sees(bob, 1.6, group); });
    log.stage("Bob accepted, the group learned of the end, and a new share runs");
}

}  // namespace
}  // namespace kannu
