#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/guest_signal.h"
#include "kannu/voice_room.h"

// The group's side of a guest room: the two events that tell the group of it, against a fake
// group, a relay in memory and fake engines, as GuestRoomsTests.swift has it.
namespace kannu {
namespace {

using namespace std::chrono_literals;
using test::FakeCallEngine;
using test::FakeChatService;
using test::FakeGroupHub;
using test::FakeGuestRelay;
using test::FakeGuestRoomTransport;
using test::testAccount;

const std::string group = "group";

bool eventually(const std::function<bool()>& condition) {
    for (int i = 0; i < 400; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return condition();
}

void settle() { std::this_thread::sleep_for(40ms); }

Timestamp systemNow() { return static_cast<Timestamp>(std::time(nullptr)); }

// A room as a member's 4820 names it.
struct Announced {
    GuestKey key = GuestKey::make();
    GuestRoomCode code() const { return GuestRoom::codeOf(key); }
    GuestRoomNotice open() const { return GuestRoomNotice::open(code(), key.secretHex()); }
};

// One member's device: its guest rooms, its voice room, and their fakes.
struct Device {
    Device(const std::string& name, std::shared_ptr<FakeGuestRelay> relay,
           std::shared_ptr<FakeGroupHub> hub = nullptr,
           std::chrono::seconds lifetime = GuestRooms::defaultLifetime,
           GuestRooms::Clock now = {})
        : name(name) {
        service->setMembers({"alice", "bob", "carol"}, group);
        if (hub) {
            service->setHub(hub);
            hub->add(service, name);
        }
        voice = std::make_shared<VoiceRoom>(testAccount(name), service, voiceEngine);
        call = std::make_shared<GuestRoomCall>(engine, [relay = std::move(relay)] {
            return std::make_shared<FakeGuestRoomTransport>(relay);
        });
        rooms = std::make_unique<GuestRooms>(testAccount(name), service, call, voice, lifetime,
                                             std::move(now));
    }

    // Delivers a notice as this account's Marmot would.
    void receive(const GuestRoomNotice& notice, const std::string& sender, Timestamp sentAt) {
        GroupMessage message;
        message.id = "message-" + std::to_string(nextMessage++);
        message.senderId = sender;
        message.kind = notice.kind();
        message.content = notice.content();
        message.sentAt = sentAt;
        service->pushEvent(GroupEvent{name, group, message});
    }

    std::optional<GuestRooms::OpenRoom> open(const std::string& groupId = group) {
        const auto rooms = this->rooms->state().open;
        const auto found = rooms.find(groupId);
        if (found == rooms.end()) return std::nullopt;
        return found->second;
    }

    std::vector<std::uint64_t> sentKinds() {
        std::vector<std::uint64_t> kinds;
        for (const auto& event : service->sentEvents()) kinds.push_back(event.kind);
        return kinds;
    }

    std::string name;
    int nextMessage = 0;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<FakeCallEngine> voiceEngine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<VoiceRoom> voice;
    std::shared_ptr<GuestRoomCall> call;
    std::unique_ptr<GuestRooms> rooms;
};

std::optional<Error::Code> errorOf(const std::function<void()>& action) {
    try {
        action();
    } catch (const Error& error) {
        return error.code();
    }
    return std::nullopt;
}

TEST(GuestRooms, aMemberMakesARoomAndAnotherJoinsItAsAHost) {
    auto hub = std::make_shared<FakeGroupHub>();
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay, hub);
    Device bob("bob", relay, hub);

    alice.rooms->make(group);
    EXPECT_EQ(alice.rooms->state().joinedGroupId, group);
    EXPECT_EQ(alice.call->state().role, GuestRoomCall::Role::host);
    const auto room = alice.call->state().room;
    ASSERT_TRUE(room && room->key);
    const auto sent = alice.service->sentEvents();
    ASSERT_FALSE(sent.empty());
    EXPECT_EQ(sent.front().kind, GuestRoomNotice::openKind);
    EXPECT_EQ(sent.front().groupId, group);
    const auto told = GuestRoomNotice::parse(sent.front().kind, sent.front().content);
    ASSERT_TRUE(told);
    EXPECT_EQ(told->type, GuestRoomNotice::Type::open);
    EXPECT_EQ(told->code, room->code);
    const auto secret = GuestKey::fromSecretHex(told->secret);
    ASSERT_TRUE(secret);
    EXPECT_EQ(secret->publicKey(), room->key->publicKey());
    ASSERT_TRUE(alice.open());
    EXPECT_EQ(alice.open()->code, room->code);
    EXPECT_EQ(alice.open()->link(), "kaikille.github.io/kannu/#" + room->code.shown());
    // The room took the member's join under the account's name.
    ASSERT_FALSE(relay->events().empty());
    const auto join = GuestSignal::open(relay->events().front(), *room);
    ASSERT_TRUE(join);
    EXPECT_EQ(join->signal, GuestSignal::join("alice"));

    // Every member's app sees the room open, and can join it as a host.
    EXPECT_TRUE(eventually([&] { return bob.open() && bob.open()->code == room->code; }));
    EXPECT_FALSE(bob.rooms->state().joinedGroupId);
    bob.rooms->join(group);
    EXPECT_EQ(bob.rooms->state().joinedGroupId, group);
    EXPECT_EQ(bob.call->state().room, room);
    EXPECT_EQ(bob.call->state().role, GuestRoomCall::Role::host);
    EXPECT_TRUE(eventually([&] { return alice.engine->offered().size() == 1; }));
    EXPECT_TRUE(eventually([&] { return bob.engine->answered().size() == 1; }));
    EXPECT_TRUE(eventually([&] {
        const auto participants = alice.call->state().participants;
        return participants.size() == 1 && participants.front().isHost;
    }));
    EXPECT_EQ(alice.call->state().participants.front().name, "bob");

    // Any host ends it: the room is told, and the group.
    bob.rooms->end();
    EXPECT_FALSE(bob.rooms->state().joinedGroupId);
    EXPECT_FALSE(bob.open());
    const auto last = bob.service->sentEvents().back();
    EXPECT_EQ(GuestRoomNotice::parse(last.kind, last.content), GuestRoomNotice::closed(room->code));
    EXPECT_TRUE(eventually([&] { return !alice.call->state().room; }));
    EXPECT_TRUE(eventually([&] { return !alice.rooms->state().joinedGroupId; }));
    EXPECT_TRUE(eventually([&] { return !alice.open(); }));
    EXPECT_TRUE(eventually([&] { return alice.engine->stopCount() == 1; }));
    // Nobody joins a room that was closed.
    alice.rooms->join(group);
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
}

TEST(GuestRooms, theLastHostToLeaveClosesTheRoom) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    alice.rooms->make(group);
    const auto room = alice.call->state().room;
    ASSERT_TRUE(room);
    alice.rooms->leave();
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
    EXPECT_FALSE(alice.call->state().room);
    EXPECT_FALSE(alice.open());
    EXPECT_EQ(alice.sentKinds(),
              (std::vector{GuestRoomNotice::openKind, GuestRoomNotice::closedKind}));
    const auto last = GuestSignal::open(relay->events().back(), *room);
    ASSERT_TRUE(last);
    EXPECT_EQ(last->signal, GuestSignal::end());
}

TEST(GuestRooms, aRoomIsOpenOnlyByTheSpecsRules) {
    const Timestamp now = 1'800'000'000;
    Device alice("alice", std::make_shared<FakeGuestRelay>(), nullptr, GuestRooms::defaultLifetime,
                 [now] { return now; });
    const Announced first;
    const Announced second;
    const Timestamp hours12 = 12 * 3600;

    // Not from someone outside the group, and not 12 hours old.
    alice.receive(Announced().open(), "mallory", now);
    alice.receive(Announced().open(), "bob", now - hours12);
    settle();
    EXPECT_TRUE(alice.rooms->state().open.empty());

    alice.receive(first.open(), "bob", now - hours12 + 60);
    EXPECT_TRUE(eventually([&] { return alice.open() && alice.open()->code == first.code(); }));
    EXPECT_EQ(alice.open()->link(), "kaikille.github.io/kannu/#" + first.code().shown());

    // A group shows its newest open room, whichever arrived last.
    alice.receive(second.open(), "carol", now - 60);
    EXPECT_TRUE(eventually([&] { return alice.open() && alice.open()->code == second.code(); }));
    alice.receive(Announced().open(), "bob", now - 3600);
    settle();
    EXPECT_EQ(alice.open()->code, second.code());

    // Only a member closes a room, and then the one before it shows again.
    alice.receive(GuestRoomNotice::closed(second.code()), "mallory", now);
    settle();
    EXPECT_EQ(alice.open()->code, second.code());
    alice.receive(GuestRoomNotice::closed(second.code()), "bob", now);
    EXPECT_TRUE(eventually([&] { return alice.open() && alice.open()->code != second.code(); }));

    // Relays keep no order: a room whose closing came first never shows.
    const Announced late;
    alice.receive(GuestRoomNotice::closed(late.code()), "bob", now);
    alice.receive(late.open(), "bob", now);
    settle();
    ASSERT_TRUE(alice.open());
    EXPECT_NE(alice.open()->code, late.code());
    // Another group's rooms are its own.
    EXPECT_FALSE(alice.open("another group"));
    EXPECT_TRUE(alice.service->sentEvents().empty());
}

TEST(GuestRooms, aRoomStopsShowingWhenItIsAsOldAsItsLifetime) {
    Device alice("alice", std::make_shared<FakeGuestRelay>(), nullptr, 1s);
    const Announced room;
    alice.receive(room.open(), "bob", systemNow());
    EXPECT_TRUE(eventually([&] { return alice.open() && alice.open()->code == room.code(); }));
    EXPECT_TRUE(eventually([&] { return !alice.open(); }));
}

TEST(GuestRooms, aRoomAnnouncedWithAnyTimeIsRead) {
    // Marmot gives an event's time as any 64 bits of seconds.
    for (const Timestamp sentAt : {Timestamp(1) << 53, Timestamp(1) << 62, Timestamp(1) << 63,
                                   ~Timestamp(0)}) {
        Device alice("alice", std::make_shared<FakeGuestRelay>());
        const Announced room;
        alice.receive(room.open(), "bob", sentAt);
        settle();
        ASSERT_TRUE(alice.open()) << sentAt;
        EXPECT_EQ(alice.open()->code, room.code()) << sentAt;
    }
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    alice.receive(Announced().open(), "bob", 0);
    settle();
    EXPECT_FALSE(alice.open());
}

TEST(GuestRooms, aDeviceIsInOneRoomAtATime) {
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    alice.voice->join(group);
    EXPECT_EQ(alice.voice->state().joinedGroupId, group);

    // Making a guest room leaves the group's room.
    alice.rooms->make(group);
    EXPECT_EQ(alice.rooms->state().joinedGroupId, group);
    EXPECT_FALSE(alice.voice->state().joinedGroupId);
    EXPECT_EQ(alice.voiceEngine->stopCount(), 1);

    // And joining the group's room leaves the guest room, which ends it here.
    alice.voice->join(group);
    EXPECT_EQ(alice.voice->state().joinedGroupId, group);
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
    EXPECT_FALSE(alice.call->state().room);
    EXPECT_EQ(alice.engine->stopCount(), 1);
    const auto kinds = alice.sentKinds();
    EXPECT_NE(std::find(kinds.begin(), kinds.end(), GuestRoomNotice::closedKind), kinds.end());
}

TEST(GuestRooms, aClosedRoomIsLeftAlsoWhenItsEndNeverArrived) {
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    alice.rooms->make(group);
    const auto room = alice.call->state().room;
    ASSERT_TRUE(room);
    alice.receive(GuestRoomNotice::closed(room->code), "bob", systemNow());
    EXPECT_TRUE(eventually([&] { return !alice.call->state().room; }));
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
    EXPECT_FALSE(alice.open());
    // The group was told already.
    EXPECT_EQ(alice.sentKinds(), std::vector{GuestRoomNotice::openKind});
}

TEST(GuestRooms, aRoomThatCannotBeToldOfIsNotMade) {
    // No relay takes the room's join: the group hears nothing.
    auto relay = std::make_shared<FakeGuestRelay>();
    relay->setRefuses(true);
    Device alice("alice", relay);
    EXPECT_EQ(errorOf([&] { alice.rooms->make(group); }),
              Error::Code::guestRelaysUnreachable);
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
    EXPECT_FALSE(alice.rooms->state().isWorking);
    EXPECT_TRUE(alice.rooms->state().open.empty());
    EXPECT_TRUE(alice.service->sentEvents().empty());

    // The group cannot be told: the room is left again.
    Device bob("bob", std::make_shared<FakeGuestRelay>());
    bob.service->setSendFailure(Error(Error::Code::other, "offline"));
    EXPECT_EQ(errorOf([&] { bob.rooms->make(group); }), Error::Code::other);
    EXPECT_FALSE(bob.rooms->state().joinedGroupId);
    EXPECT_FALSE(bob.call->state().room);
    EXPECT_TRUE(bob.rooms->state().open.empty());
}

}  // namespace
}  // namespace kannu
