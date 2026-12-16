#include <fcntl.h>
#include <gtest/gtest.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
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

std::string listed(const std::vector<std::string>& relays, const std::string& between = ", ") {
    std::string text;
    for (const auto& relay : relays) text += (text.empty() ? "" : between) + relay;
    return text;
}

// The guests' page as a guest: src/guest-page/tests/drive.mjs runs it in Node, or in the Chrome
// that KANNU_PAGE_BROWSER names, takes commands on its stdin and writes the page's state to its
// stdout as a JSON line each time the state changes.
class PageGuest {
public:
    PageGuest(const std::string& code, const std::vector<std::string>& relays) {
        std::signal(SIGPIPE, SIG_IGN);
        int toPage[2];
        int fromPage[2];
        if (pipe2(toPage, O_CLOEXEC) != 0) throw std::runtime_error("no pipe to the page");
        if (pipe2(fromPage, O_CLOEXEC) != 0) throw std::runtime_error("no pipe from the page");
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, toPage[0], STDIN_FILENO);
        posix_spawn_file_actions_adddup2(&actions, fromPage[1], STDOUT_FILENO);
        std::string program = "node";
        std::string script = std::string(KANNU_GUEST_PAGE_DIR) + "/tests/drive.mjs";
        std::string shown = code;
        std::string relayList = listed(relays, ",");
        char* arguments[] = {program.data(), script.data(), shown.data(), relayList.data(), nullptr};
        const int failed =
            posix_spawnp(&pid_, program.c_str(), &actions, nullptr, arguments, environ);
        posix_spawn_file_actions_destroy(&actions);
        ::close(toPage[0]);
        ::close(fromPage[1]);
        input_ = toPage[1];
        output_ = fromPage[0];
        if (failed != 0) {
            ::close(input_);
            ::close(output_);
            throw std::runtime_error("could not start node: " + std::string(strerror(failed)));
        }
        reader_ = std::thread([this] { read(); });
    }

    ~PageGuest() {
        say("quit");
        ::close(input_);
        bool exited = false;
        for (int tries = 0; tries < 200 && !exited; ++tries) {
            exited = waitpid(pid_, nullptr, WNOHANG) == pid_;
            if (!exited) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!exited) {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
        reader_.join();
        ::close(output_);
    }

    void say(const std::string& command) {
        const std::string line = command + "\n";
        if (::write(input_, line.data(), line.size()) != static_cast<ssize_t>(line.size()))
            ADD_FAILURE() << "the page took no command " << command;
    }

    QJsonObject state() {
        std::lock_guard lock(mutex_);
        return state_;
    }
    std::string text(const char* key) { return state().value(key).toString().toStdString(); }
    std::vector<std::string> names() {
        std::vector<std::string> names;
        for (const auto& device : state().value("devices").toArray())
            names.push_back(device.toObject().value("name").toString().toStdString());
        return names;
    }
    std::vector<bool> hosts() {
        std::vector<bool> hosts;
        for (const auto& device : state().value("devices").toArray())
            hosts.push_back(device.toObject().value("isHost").toBool());
        return hosts;
    }
    bool isLinked() {
        const auto devices = state().value("devices").toArray();
        return devices.size() == 1 &&
               devices.first().toObject().value("state").toString() == "connected";
    }
    bool isSilenced() { return state().value("isSilenced").toBool(); }
    double packetsReceived() { return state().value("received").toDouble(); }
    std::string candidates() {
        std::vector<std::string> kinds;
        for (const auto& kind : state().value("candidates").toArray())
            kinds.push_back(kind.toString().toStdString());
        return kinds.empty() ? "none" : listed(kinds);
    }

private:
    void read() {
        std::string buffer;
        char chunk[4096];
        for (;;) {
            const ssize_t got = ::read(output_, chunk, sizeof chunk);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return;
            buffer.append(chunk, static_cast<std::size_t>(got));
            for (auto end = buffer.find('\n'); end != std::string::npos; end = buffer.find('\n')) {
                const auto line = QByteArray::fromStdString(buffer.substr(0, end));
                buffer.erase(0, end + 1);
                const auto document = QJsonDocument::fromJson(line);
                if (!document.isObject()) continue;
                std::lock_guard lock(mutex_);
                state_ = document.object();
            }
        }
    }

    pid_t pid_ = 0;
    int input_ = -1;
    int output_ = -1;
    std::thread reader_;
    std::mutex mutex_;
    QJsonObject state_;
};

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

// The guests' page as the guest of this app's host. In Node the page has no WebRTC, so the test
// checks what crosses the relays: names, the host's proof, mute, remove, a return and the end. In
// the browser it checks the link and its sound as well.
TEST(RelayIntegration, aGuestOnThePageTalksWithAHost) {
    if (!asked()) GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const char* browser = std::getenv("KANNU_PAGE_BROWSER");
    const bool inBrowser = browser && *browser;
    StageLog log;
    const GuestRoom room = GuestRoom::make();
    log.stage("room " + room.code.shown() + " on " + listed(guestRelays()) + ", the page in " +
              (inBrowser ? std::string(browser) : "Node, with no WebRTC"));
    Device host("Host", log);
    host.room->join(room, GuestRoomCall::Role::host, "Host");
    PageGuest page(room.code.shown(), guestRelays());
    page.say("shot entry");
    page.say("join Page guest");
    waitUntil("the host lists the page by its name",
              [&] { return host.names() == std::vector<std::string>{"Page guest"}; });
    waitUntil("the page lists the host as a member of the group", [&] {
        return page.names() == std::vector<std::string>{"Host"} &&
               page.hosts() == std::vector<bool>{true};
    });
    EXPECT_EQ(host.hosts(), std::vector<bool>{false});
    log.stage("the page's join and the host's offer crossed the relays; the page derived the "
              "room in " +
              std::to_string(std::lround(page.state().value("openRoomMs").toDouble())) + " ms");
    if (inBrowser) {
        waitUntil("both report the link connected",
                  [&] { return host.isLinked() && page.isLinked(); });
        waitUntil("audio packets arrive at both", [&] {
            return host.packetsReceived() > 20 && page.packetsReceived() > 20;
        });
        log.stage("audio arrives at both; the page's candidates carry " + page.candidates());
        page.say("shot room");
    }

    const std::string pageDevice = page.text("deviceKey");
    ASSERT_EQ(pageDevice.size(), 64u);
    host.room->setSilenced(true, pageDevice);
    waitUntil("the page learns it is silenced", [&] { return page.isSilenced(); });
    if (inBrowser)
        waitUntil("the host stops playing the page",
                  [&] { return host.isPlayingTheOther() == std::optional(false); });
    host.room->setSilenced(false, pageDevice);
    waitUntil("the page learns it is heard again", [&] { return !page.isSilenced(); });
    log.stage("the host silenced the page and let it be heard again");

    host.room->remove(pageDevice);
    waitUntil("the page is put out", [&] {
        return page.text("phase") == "out" && page.text("ending") == "removed";
    });
    waitUntil("the host drops the page", [&] { return host.room->state().participants.empty(); });
    log.stage("the host removed the page");

    page.say("join Page guest again");
    waitUntil("the host lists the page under its new name",
              [&] { return host.names() == std::vector<std::string>{"Page guest again"}; });
    waitUntil("the page is in under a new key", [&] {
        const std::string key = page.text("deviceKey");
        return page.text("phase") == "in" && key.size() == 64 && key != pageDevice;
    });
    if (inBrowser)
        waitUntil("the link is connected again",
                  [&] { return host.isLinked() && page.isLinked(); });
    log.stage("the page came back under a new key");

    host.room->end();
    waitUntil("the page learns the room ended", [&] { return page.text("ending") == "ended"; });
    log.stage("the host ended the room");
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
