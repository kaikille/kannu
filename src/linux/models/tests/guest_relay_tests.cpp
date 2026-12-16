#include <gtest/gtest.h>

#include <cstdlib>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/guest_room.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/guest_signal.h"
#include "kannu/kannu_client.h"
#include "kannu/models/relay_guest_room_transport.h"
#include "kannu/webrtc_call_engine.h"
#include "memory_secret_store.h"
#include "relay_test_support.h"
#include "temporary_folder.h"

// A guest room's events through real relays, as GuestRoomRelayTests.swift on the Mac: the relays
// KANNU_TEST_RELAYS names, else Configuration::defaultGuestRelays(). Runs only when
// KANNU_RELAY_TESTS=1 is in the environment. The engines use the silent device and link over
// loopback, as every device is in this process.
namespace kannu::models {
namespace {

using test::Latest;
using test::StageLog;
using test::waitUntil;
using Signal = GuestSignal::Type;

bool asked() {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    return enabled && std::string(enabled) == "1";
}

std::vector<std::string> guestRelays() {
    const char* list = std::getenv("KANNU_TEST_RELAYS");
    return list && *list ? test::testRelays() : Configuration::defaultGuestRelays();
}

std::shared_ptr<WebRTCCallEngine> silentEngine() {
    WebRTCCallEngine::Options options;
    options.stunServers = {};
    options.audio = WebRTCCallEngine::Options::Audio::silent;
    options.loopbackOnly = true;
    options.screen = nullptr;
    return std::make_shared<WebRTCCallEngine>(options);
}

// One device: its engine and its guest room over the relays.
struct Device {
    Device(const std::string& name, const StageLog& log)
        : room(std::make_shared<GuestRoomCall>(engine, [name, &log] {
              auto transport = std::make_shared<RelayGuestRoomTransport>(guestRelays());
              transport->setLog([name, &log](const std::string& line) {
                  log.stage(name + "'s transport: " + line);
              });
              return transport;
          })) {
        room->setLog(
            [name, &log](const std::string& line) { log.stage(name + "'s room: " + line); });
    }

    std::vector<std::string> names() {
        std::vector<std::string> names;
        for (const auto& participant : room->state().participants)
            names.push_back(participant.name.value_or(""));
        return names;
    }
    std::vector<bool> hosts() {
        std::vector<bool> hosts;
        for (const auto& participant : room->state().participants)
            hosts.push_back(participant.isHost);
        return hosts;
    }
    bool isLinked() {
        const auto participants = room->state().participants;
        return participants.size() == 1 && participants.front().link == CallLinkState::connected;
    }
    std::uint64_t packetsReceived() {
        const auto links = engine->openLinks();
        if (links.size() != 1) return 0;
        const auto counters = engine->audioCounters(links.front());
        return counters ? counters->packetsReceived : 0;
    }
    std::optional<bool> isPlayingTheOther() {
        const auto links = engine->openLinks();
        if (links.size() != 1) return std::nullopt;
        return engine->isPlaying(links.front());
    }

    std::shared_ptr<WebRTCCallEngine> engine = silentEngine();
    std::shared_ptr<GuestRoomCall> room;
};

// The kinds of signal a device that only listens read in the room.
class Heard {
public:
    void add(const GuestRoomEvent& event, const GuestRoom& room) {
        const auto opened = GuestSignal::open(event, room);
        if (!opened) return;
        std::lock_guard lock(mutex_);
        types_.insert(opened->signal.type);
    }
    bool has(const std::set<Signal>& types) {
        std::lock_guard lock(mutex_);
        for (const Signal type : types)
            if (!types_.contains(type)) return false;
        return true;
    }

private:
    std::mutex mutex_;
    std::set<Signal> types_;
};

std::string listed(const std::vector<std::string>& relays) {
    std::string text;
    for (const auto& relay : relays) text += (text.empty() ? "" : ", ") + relay;
    return text;
}

TEST(RelayIntegration, aHostAndAGuestTalkInAGuestRoom) {
    if (!asked()) GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    StageLog log;
    const GuestRoom room = GuestRoom::make();
    const GuestRoom visited = GuestRoom::open(room.code);
    log.stage("room " + room.code.shown() + " on " + listed(guestRelays()));
    Heard heard;
    RelayGuestRoomTransport listener(guestRelays());
    listener.open(room.id, [&](const GuestRoomEvent& event) { heard.add(event, room); });

    Device host("Host", log);
    Device guest("Guest", log);
    host.room->join(room, GuestRoomCall::Role::host, "Host");
    guest.room->join(visited, GuestRoomCall::Role::guest, "Guest");
    waitUntil("both devices report the link connected",
              [&] { return host.isLinked() && guest.isLinked(); });
    log.stage("join, offer and answer crossed the relays and the link is connected");
    EXPECT_EQ(host.names(), std::vector<std::string>{"Guest"});
    // The guest joined after the host, so it has the host's name from the offer alone.
    EXPECT_EQ(guest.names(), std::vector<std::string>{"Host"});
    EXPECT_EQ(host.hosts(), std::vector<bool>{false});
    EXPECT_EQ(guest.hosts(), std::vector<bool>{true});
    waitUntil("audio packets arrive at both devices",
              [&] { return host.packetsReceived() > 20 && guest.packetsReceived() > 20; });
    waitUntil("the listener read a join, an offer and an answer",
              [&] { return heard.has({Signal::join, Signal::offer, Signal::answer}); });
    log.stage("audio arrives at both devices and the listener read the signals");

    const std::string guestDevice = guest.room->state().deviceKey.value_or("");
    host.room->setSilenced(true, guestDevice);
    waitUntil("the guest learns it is silenced", [&] { return guest.room->state().isSilenced; });
    waitUntil("the host stops playing the guest",
              [&] { return host.isPlayingTheOther() == std::optional(false); });
    EXPECT_TRUE(host.room->state().participants.front().isSilenced);
    host.room->setSilenced(false, guestDevice);
    waitUntil("the guest learns it is heard again",
              [&] { return !guest.room->state().isSilenced; });
    waitUntil("the host plays the guest again",
              [&] { return host.isPlayingTheOther() == std::optional(true); });
    log.stage("the host silenced the guest and let it be heard again");

    host.room->remove(guestDevice);
    waitUntil("the guest is put out", [&] { return !guest.room->state().room; });
    EXPECT_EQ(guest.room->state().ending, std::optional(GuestRoomCall::Ending::removed));
    waitUntil("the host drops the guest",
              [&] { return host.room->state().participants.empty(); });
    log.stage("the host removed the guest");

    guest.room->join(visited, GuestRoomCall::Role::guest, "Guest again");
    waitUntil("the guest is linked again", [&] { return host.isLinked() && guest.isLinked(); });
    EXPECT_NE(guest.room->state().deviceKey.value_or(""), guestDevice);
    EXPECT_EQ(host.names(), std::vector<std::string>{"Guest again"});
    log.stage("the guest came back under a new key");

    host.room->end();
    waitUntil("the guest learns the room ended", [&] {
        return guest.room->state().ending == std::optional(GuestRoomCall::Ending::ended);
    });
    EXPECT_FALSE(host.room->state().room);
    log.stage("the host ended the room");
    listener.close();
}

TEST(RelayIntegration, aGroupLearnsOfAGuestRoomAndOfItsEnd) {
    if (!asked()) GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    test::TemporaryFolder folder;
    StageLog log;
    auto alice = std::make_shared<KannuClient>(test::configuration(folder, "alice"),
                                               std::make_shared<test::MemorySecretStore>());
    auto bob = std::make_shared<KannuClient>(test::configuration(folder, "bob"),
                                             std::make_shared<test::MemorySecretStore>());
    alice->setLog([&](const std::string& line) { log.stage("Alice's Marmot: " + line); });
    bob->setLog([&](const std::string& line) { log.stage("Bob's Marmot: " + line); });
    alice->start();
    bob->start();
    const Account aliceAccount = alice->createAccount();
    const Account bobAccount = bob->createAccount();
    test::published(log, *alice, aliceAccount, "Alice");
    test::published(log, *bob, bobAccount, "Bob");

    Latest<std::vector<Chat>> bobChats;
    auto bobChatFeed = bob->chats(
        bobAccount, [&](std::vector<Chat> chats) { bobChats.set(std::move(chats)); }, {});
    const GroupCreation creation = alice->createGroup("Kannu guest room test", {}, aliceAccount);
    ASSERT_TRUE(creation.groupId);
    const std::string groupId = *creation.groupId;
    const auto outcomes =
        alice->invite({alice->resolveMember(bobAccount.npub)}, groupId, aliceAccount);
    ASSERT_EQ(outcomes.size(), 1u);
    ASSERT_EQ(outcomes.front().status, MemberOutcome::Status::added);
    auto bobHas = [&](bool invitation) {
        for (const auto& chat : bobChats.get().value_or(std::vector<Chat>{}))
            if (chat.id == groupId && chat.isInvitation == invitation) return true;
        return false;
    };
    waitUntil("Bob sees the invitation", [&] { return bobHas(true); });
    bob->acceptInvitation(groupId, bobAccount);
    waitUntil("Bob's chat list shows the group as joined", [&] { return bobHas(false); });
    Latest<Conversation> aliceView;
    Latest<Conversation> bobView;
    auto aliceFeed = alice->conversation(
        groupId, aliceAccount, [&](Conversation next) { aliceView.set(std::move(next)); }, {});
    auto bobFeed = bob->conversation(
        groupId, bobAccount, [&](Conversation next) { bobView.set(std::move(next)); }, {});
    waitUntil("both may send", [&] {
        auto atAlice = aliceView.get();
        auto atBob = bobView.get();
        return atAlice && atAlice->canSend && atBob && atBob->canSend;
    });
    log.stage("Alice and Bob are in a group; guest relays " + listed(guestRelays()));

    {
        Device aliceDevice("Alice", log);
        Device bobDevice("Bob", log);
        GuestRooms aliceRooms(aliceAccount, alice, aliceDevice.room);
        GuestRooms bobRooms(bobAccount, bob, bobDevice.room);
        test::Collected bobEvents;
        auto bobEventFeed =
            bob->groupEvents([&](const GroupEvent& event) { bobEvents.add(event); });

        aliceRooms.make(groupId);
        EXPECT_EQ(aliceRooms.state().joinedGroupId, std::optional(groupId));
        const GuestRoomCode code = aliceRooms.state().open.at(groupId).code;
        waitUntil("Bob's device learns of the room", [&] {
            const auto open = bobRooms.state().open;
            return open.contains(groupId) && open.at(groupId).code == code;
        });
        bool told = false;
        for (const auto& event : bobEvents.values()) {
            const auto* message = std::get_if<GroupMessage>(&event.payload);
            if (message && message->kind == GuestRoomNotice::openKind &&
                message->senderId == aliceAccount.id)
                told = true;
        }
        EXPECT_TRUE(told);
        log.stage("Alice made a guest room and Bob's device learned of it");

        bobRooms.join(groupId);
        waitUntil("both devices report the link connected",
                  [&] { return aliceDevice.isLinked() && bobDevice.isLinked(); });
        EXPECT_EQ(aliceDevice.hosts(), std::vector<bool>{true});
        EXPECT_EQ(bobDevice.hosts(), std::vector<bool>{true});
        EXPECT_EQ(aliceDevice.names(), std::vector<std::string>{bobAccount.displayName});
        EXPECT_EQ(bobDevice.names(), std::vector<std::string>{aliceAccount.displayName});
        log.stage("Bob joined the room as a host");

        bobRooms.end();
        waitUntil("Alice's device is out of the room",
                  [&] { return !aliceDevice.room->state().room; });
        EXPECT_EQ(aliceDevice.room->state().ending,
                  std::optional(GuestRoomCall::Ending::ended));
        waitUntil("neither device lists the room", [&] {
            return aliceRooms.state().open.empty() && bobRooms.state().open.empty();
        });
        log.stage("Bob ended the room and both devices dropped it");
    }

    for (auto* view : {&aliceView, &bobView})
        for (const auto& message : view->get().value_or(Conversation{}).messages)
            if (const auto* text = std::get_if<std::string>(&message.content))
                EXPECT_EQ(text->find("\"code\""), std::string::npos) << *text;
    alice->close();
    bob->close();
}

}  // namespace
}  // namespace kannu::models
