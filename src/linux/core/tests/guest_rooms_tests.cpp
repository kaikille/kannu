#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "gate.h"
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
using test::Gate;
using test::testAccount;

const std::string group = "group";

// Half a minute: making a room's keys takes seconds on a busy machine.
bool eventually(const std::function<bool()>& condition) {
    for (int i = 0; i < 6000; ++i) {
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

// How many engines of a device have the microphone, and the most that had it at once. An engine
// takes a moment to stop, as one with a sound device does.
struct Microphones {
    void watch(FakeCallEngine& engine, Gate& opening, Gate& closing) {
        engine.onStart([this, &opening] {
            const int now = ++open;
            int before = most;
            while (before < now && !most.compare_exchange_weak(before, now)) {
            }
            opening.pass();
        });
        engine.onStop([this, &closing] {
            std::this_thread::sleep_for(5ms);
            closing.pass();
            --open;
        });
    }

    std::atomic<int> open = 0;
    std::atomic<int> most = 0;
};

// One member's device: its guest rooms, its voice room, and their fakes.
struct Device {
    Device(const std::string& name, std::shared_ptr<FakeGuestRelay> relay,
           std::shared_ptr<FakeGroupHub> hub = nullptr,
           std::chrono::seconds lifetime = GuestRooms::defaultLifetime,
           GuestRooms::Clock now = {},
           std::chrono::milliseconds ageCheck = GuestRooms::defaultAgeCheck)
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
                                             std::move(now), ageCheck);
        microphones.watch(*engine, opening, closing);
        microphones.watch(*voiceEngine, voiceOpening, voiceClosing);
    }

    bool isInGuestRoomAlone() {
        return rooms->state().joinedGroupId == group && call->state().room &&
               !voice->state().joinedGroupId && !voice->state().isJoining &&
               microphones.open == 1 && engine->startCount() == engine->stopCount() + 1;
    }
    bool isInVoiceRoomAlone() {
        return voice->state().joinedGroupId == group && !rooms->state().joinedGroupId &&
               !rooms->state().isWorking && !call->state().room && microphones.open == 1 &&
               voiceEngine->startCount() == voiceEngine->stopCount() + 1;
    }
    bool isInNoRoom() {
        return !voice->state().joinedGroupId && !voice->state().isJoining &&
               !rooms->state().joinedGroupId && !rooms->state().isWorking &&
               !call->state().room && microphones.open == 0;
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
    // What holds the start or the stop of either engine, as a slow sound device does.
    Gate opening;
    Gate closing;
    Gate voiceOpening;
    Gate voiceClosing;
    Microphones microphones;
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

TEST(GuestRooms, aHostThatLeavesEarlyEndsNoRoom) {
    // Alice's room, in which Bob's device has linked to no host yet: it knows of Alice's in the
    // first round, and has not heard of it in the second.
    for (const bool hasHeard : {true, false}) {
        for (const bool switches : {false, true}) {
            auto hub = std::make_shared<FakeGroupHub>();
            Device alice("alice", std::make_shared<FakeGuestRelay>(), hub);
            auto relay = std::make_shared<FakeGuestRelay>();
            Device bob("bob", relay, hub);
            const Announced other;
            Device host("carol", relay);
            for (Device* device : {&alice, &bob, &host})
                device->receive(other.open(), "alice", systemNow());
            ASSERT_TRUE(eventually([&] { return bob.open() && host.open(); }));
            if (hasHeard) host.rooms->join(group);
            bob.rooms->join(group);
            const auto room = bob.call->state().room;
            ASSERT_TRUE(room);
            if (hasHeard)
                ASSERT_TRUE(eventually([&] {
                    const auto there = bob.call->state().participants;
                    return there.size() == 1 && there.front().isHost;
                }));

            switches ? bob.voice->join(group) : bob.rooms->leave();
            EXPECT_TRUE(eventually([&] {
                return switches ? bob.isInVoiceRoomAlone() : bob.isInNoRoom();
            }));
            auto last = [&] {
                const auto opened = GuestSignal::open(relay->events().back(), *room);
                return opened ? std::optional(opened->signal) : std::nullopt;
            };
            EXPECT_TRUE(eventually([&] { return last() == GuestSignal::leave(); }));
            settle();
            const auto kinds = bob.sentKinds();
            EXPECT_EQ(std::ranges::count(kinds, GuestRoomNotice::closedKind), 0);
            // The group's devices list the room as before.
            EXPECT_TRUE(bob.open());
            EXPECT_TRUE(alice.open());
            if (hasHeard) EXPECT_TRUE(host.call->state().room);
        }
    }
}

TEST(GuestRooms, anAppClosedEarlyEndsNoRoomOfAnother) {
    auto hub = std::make_shared<FakeGroupHub>();
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay, hub);
    Device bob("bob", relay, hub);
    alice.rooms->make(group);
    ASSERT_TRUE(eventually([&] { return bob.open().has_value(); }));
    bob.rooms->join(group);
    ASSERT_TRUE(eventually([&] { return alice.call->state().participants.size() == 1; }));

    bob.rooms.reset();
    bob.call.reset();
    EXPECT_TRUE(eventually([&] { return alice.call->state().participants.empty(); }));
    settle();
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    EXPECT_TRUE(alice.open());
    EXPECT_EQ(std::ranges::count(bob.sentKinds(), GuestRoomNotice::closedKind), 0);
}

TEST(GuestRooms, aRoomIsOpenOnlyByTheSpecsRules) {
    const Timestamp now = 1'800'000'000;
    Device alice("alice", std::make_shared<FakeGuestRelay>(), nullptr, GuestRooms::defaultLifetime,
                 [] { return now; });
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
    Device alice("alice", std::make_shared<FakeGuestRelay>(), nullptr, 3s);
    const Announced room;
    alice.receive(room.open(), "bob", systemNow());
    EXPECT_TRUE(eventually([&] { return alice.open() && alice.open()->code == room.code(); }));
    EXPECT_TRUE(eventually([&] { return !alice.open(); }));

    // The clock was set back meanwhile, so the room is not that old when its time was to end.
    const auto now = std::make_shared<std::atomic<Timestamp>>(1'800'000'000);
    Device bob("bob", std::make_shared<FakeGuestRelay>(), nullptr, 1s,
               [now] { return now->load(); });
    bob.receive(room.open(), "alice", *now);
    std::this_thread::sleep_for(1500ms);
    EXPECT_TRUE(bob.open());
    *now += 1;
    EXPECT_TRUE(eventually([&] { return !bob.open(); }));
}

TEST(GuestRooms, aRoomsTimeEndsAlsoWhileTheComputerSleeps) {
    const auto now = std::make_shared<std::atomic<Timestamp>>(1'800'000'000);
    const auto clock = [now] { return now->load(); };
    const auto relay = std::make_shared<FakeGuestRelay>();
    const Announced room;
    Device alice("alice", relay, nullptr, GuestRooms::defaultLifetime, clock, 20ms);
    Device bob("bob", relay, nullptr, GuestRooms::defaultLifetime, clock);
    for (Device* device : {&alice, &bob}) {
        device->receive(room.open(), "carol", *now);
        ASSERT_TRUE(eventually([&] { return device->open().has_value(); }));
    }
    // The waits have all of the 12 hours to go, as after a night's sleep.
    *now += 12 * 3600;
    EXPECT_TRUE(eventually([&] { return !alice.open(); }));

    // Bob's app has not looked yet.
    EXPECT_TRUE(bob.open());
    bob.rooms->join(group);
    EXPECT_FALSE(bob.open());
    EXPECT_TRUE(bob.isInNoRoom());
}

TEST(GuestRooms, aGroupShowsTheRoomThisDeviceIsIn) {
    const auto now = std::make_shared<std::atomic<Timestamp>>(1'800'000'000);
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay, nullptr, GuestRooms::defaultLifetime,
                 [now] { return now->load(); });
    const auto shows = [&](const GuestRoomCode& code) {
        const auto open = alice.open();
        return open && open->code == code;
    };
    const Announced first;
    const Announced second;
    const Announced third;
    alice.receive(first.open(), "bob", *now);
    ASSERT_TRUE(eventually([&] { return shows(first.code()); }));

    // On its way there, in it, and once it is 12 hours old.
    relay->setHolds(true);
    std::thread joining([&] { alice.rooms->join(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    alice.receive(second.open(), "carol", *now + 1);
    settle();
    EXPECT_TRUE(shows(first.code()));
    relay->setHolds(false);
    joining.join();
    EXPECT_TRUE(shows(first.code()));
    *now += 12 * 3600 + 1;
    alice.receive(third.open(), "carol", *now);
    settle();
    EXPECT_TRUE(shows(first.code()));
    alice.rooms->leave();
    EXPECT_TRUE(shows(third.code()));

    // A room of its own has no link before the group was told of it.
    const auto work = alice.rooms->making(group);
    EXPECT_FALSE(alice.open());
    relay->setHolds(true);
    std::thread making(work);
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    EXPECT_FALSE(alice.open());
    relay->setHolds(false);
    making.join();
    const auto made = alice.call->state().room;
    ASSERT_TRUE(made);
    EXPECT_TRUE(shows(made->code));
    const Announced fourth;
    alice.receive(fourth.open(), "bob", *now + 1);
    settle();
    EXPECT_TRUE(shows(made->code));
    alice.receive(GuestRoomNotice::closed(made->code), "bob", *now);
    EXPECT_TRUE(eventually([&] { return shows(fourth.code()); }));
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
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
    EXPECT_TRUE(eventually([&] {
        const auto kinds = alice.sentKinds();
        return std::find(kinds.begin(), kinds.end(), GuestRoomNotice::closedKind) != kinds.end();
    }));
    EXPECT_EQ(alice.microphones.most, 1);
}

TEST(GuestRooms, aVoiceRoomAskedForWhileAGuestRoomOpensIsTheOne) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    relay->setHolds(true);
    std::thread making([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    EXPECT_TRUE(alice.voice->state().isOpeningRoom);
    EXPECT_FALSE(alice.voice->state().isJoining);

    // The join of the voice room waits for no relay of the guest room's.
    alice.voice->join(group);
    EXPECT_TRUE(alice.isInVoiceRoomAlone());
    EXPECT_FALSE(alice.voice->state().isOpeningRoom);
    relay->setHolds(false);
    making.join();
    settle();
    EXPECT_TRUE(alice.isInVoiceRoomAlone());
    EXPECT_EQ(alice.microphones.most, 1);
    // The group hears of no guest room.
    EXPECT_FALSE(alice.open());
    const auto kinds = alice.sentKinds();
    EXPECT_EQ(std::find(kinds.begin(), kinds.end(), GuestRoomNotice::openKind), kinds.end());
}

TEST(GuestRooms, aJoinGivenUpOnItsWayEndsNoRoom) {
    auto hub = std::make_shared<FakeGroupHub>();
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay, hub);
    Device bob("bob", relay, hub);
    bob.rooms->make(group);
    ASSERT_TRUE(eventually([&] { return alice.open().has_value(); }));
    relay->setHolds(true);
    std::thread joining([&] { alice.rooms->join(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));

    alice.voice->join(group);
    relay->setHolds(false);
    joining.join();
    settle();
    EXPECT_TRUE(alice.isInVoiceRoomAlone());
    // Bob's room goes on, though Alice's device never heard of Bob's in it.
    EXPECT_TRUE(bob.isInGuestRoomAlone());
    EXPECT_TRUE(alice.open());
}

TEST(GuestRooms, aGuestRoomAskedForWhileTheVoiceRoomOpensIsTheOne) {
    // Held by the sound device: the guest room waits until that is closed again.
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    alice.voiceOpening.shut();
    std::thread joining([&] { alice.voice->join(group); });
    ASSERT_TRUE(eventually([&] { return alice.voiceOpening.holdsOne(); }));
    std::thread making([&] { alice.rooms->make(group); });
    settle();
    EXPECT_EQ(alice.engine->startCount(), 0);
    EXPECT_TRUE(alice.voice->state().isOpeningRoom);
    alice.voiceOpening.open();
    joining.join();
    making.join();
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    EXPECT_FALSE(alice.voice->state().isOpeningRoom);
    EXPECT_EQ(alice.microphones.most, 1);

    // Held by the member list: the voice room never opens the sound device.
    Device bob("bob", std::make_shared<FakeGuestRelay>());
    Gate listing;
    listing.shut();
    bob.service->onMembers([&] { listing.pass(); });
    std::thread waiting([&] { bob.voice->join(group); });
    ASSERT_TRUE(eventually([&] { return listing.holdsOne(); }));
    bob.rooms->make(group);
    EXPECT_TRUE(bob.isInGuestRoomAlone());
    listing.open();
    waiting.join();
    settle();
    EXPECT_TRUE(bob.isInGuestRoomAlone());
    EXPECT_EQ(bob.voiceEngine->startCount(), 0);
}

TEST(GuestRooms, theGroupHearsOfARoomOnceARelayTookItsJoin) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    relay->setHolds(true);
    std::thread making([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    settle();
    EXPECT_TRUE(alice.service->sentEvents().empty());
    EXPECT_FALSE(alice.open());
    relay->setHolds(false);
    making.join();
    EXPECT_EQ(alice.sentKinds(), std::vector{GuestRoomNotice::openKind});
    alice.rooms->leave();
    EXPECT_EQ(alice.sentKinds(),
              (std::vector{GuestRoomNotice::openKind, GuestRoomNotice::closedKind}));

    // One left, ended or given up for the voice room before that leaves the group nothing.
    using Choice = std::function<void(Device&)>;
    for (const Choice& givesUp : {Choice([](Device& bob) { bob.rooms->leave(); }),
                                  Choice([](Device& bob) { bob.rooms->end(); }),
                                  Choice([](Device& bob) { bob.voice->join(group); })}) {
        auto slow = std::make_shared<FakeGuestRelay>();
        Device bob("bob", slow);
        slow->setHolds(true);
        std::thread working([&] { bob.rooms->make(group); });
        ASSERT_TRUE(eventually([&] { return slow->waitingCount() == 1; }));
        std::thread choosing([&] { givesUp(bob); });
        EXPECT_TRUE(eventually([&] { return !bob.call->state().room; }));
        slow->setHolds(false);
        working.join();
        choosing.join();
        settle();
        const auto kinds = bob.sentKinds();
        EXPECT_EQ(std::ranges::count(kinds, GuestRoomNotice::openKind), 0);
        EXPECT_EQ(std::ranges::count(kinds, GuestRoomNotice::closedKind), 0);
        EXPECT_FALSE(bob.open());
        EXPECT_EQ(slow->events().size(), 2u);
    }
}

TEST(GuestRooms, whatIsLeftOnItsWayDoesNotComeUp) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    // While the room's key is derived.
    const auto making = alice.rooms->making(group);
    alice.rooms->leave();
    making();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_EQ(alice.engine->startCount(), 0);

    // While the sound device opens.
    alice.opening.shut();
    std::thread opening([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return alice.opening.holdsOne(); }));
    alice.rooms->leave();
    alice.opening.open();
    opening.join();
    EXPECT_TRUE(alice.isInNoRoom());

    // While the join waits for the relays.
    relay->setHolds(true);
    std::thread sending([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    std::thread leaving([&] { alice.rooms->leave(); });
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
    relay->setHolds(false);
    sending.join();
    leaving.join();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_FALSE(alice.open());
    EXPECT_TRUE(alice.service->sentEvents().empty());

    // The voice room while its sound device opens.
    alice.voiceOpening.shut();
    std::thread joining([&] { alice.voice->join(group); });
    ASSERT_TRUE(eventually([&] { return alice.voiceOpening.holdsOne(); }));
    alice.voice->leave();
    alice.voiceOpening.open();
    joining.join();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_EQ(alice.microphones.most, 1);

    // And either comes up again when it is asked for.
    alice.voice->join(group);
    EXPECT_TRUE(alice.isInVoiceRoomAlone());
    alice.rooms->make(group);
    EXPECT_TRUE(alice.isInGuestRoomAlone());
}

TEST(GuestRooms, theOrderOfTheChoicesCountsNotThatOfTheirWork) {
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    auto first = alice.rooms->making(group);
    auto second = alice.voice->joining(group);
    second();
    first();
    EXPECT_TRUE(alice.isInVoiceRoomAlone());

    // The join waits for the microphone, which the leave gives back.
    first = alice.voice->leaving();
    second = alice.voice->joining(group);
    std::thread joining(second);
    settle();
    first();
    joining.join();
    EXPECT_TRUE(alice.isInVoiceRoomAlone());

    alice.voice->leave();
    first = alice.voice->joining(group);
    second = alice.rooms->making(group);
    second();
    first();
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    // Asked for twice, a room is made once.
    first = alice.rooms->making(group);
    alice.rooms->making(group)();
    first();
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    const auto kinds = alice.sentKinds();
    EXPECT_EQ(std::count(kinds.begin(), kinds.end(), GuestRoomNotice::openKind), 2);
    EXPECT_EQ(alice.microphones.most, 1);
}

TEST(GuestRooms, howeverTheChoicesOverlapTheLastStands) {
    enum class In { none, voice, guest };
    std::minstd_rand random(20261223);
    for (int round = 0; round < 8; ++round) {
        Device alice("alice", std::make_shared<FakeGuestRelay>());
        std::vector<std::thread> works;
        In last = In::none;
        for (int i = 0; i < 12; ++i) {
            std::function<void()> work;
            switch (random() % 4) {
            case 0:
                work = alice.voice->joining(group);
                last = In::voice;
                break;
            case 1:
                work = alice.rooms->making(group);
                last = In::guest;
                break;
            case 2:
                work = alice.voice->leaving();
                if (last == In::voice) last = In::none;
                break;
            default:
                work = alice.rooms->leaving();
                if (last == In::guest) last = In::none;
            }
            works.emplace_back([work, wait = random() % 20] {
                std::this_thread::sleep_for(std::chrono::milliseconds(wait));
                work();
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(random() % 200));
        }
        for (auto& work : works) work.join();
        EXPECT_TRUE(eventually([&] {
            return last == In::voice   ? alice.isInVoiceRoomAlone()
                   : last == In::guest ? alice.isInGuestRoomAlone()
                                       : alice.isInNoRoom();
        })) << round;
        EXPECT_LE(alice.microphones.most, 1) << round;
    }
}

TEST(GuestRooms, theGroupHearsOfTheEndWithoutWaitingForTheGuestsRelays) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    for (const bool ends : {false, true}) {
        alice.rooms->make(group);
        relay->setHolds(true);
        std::thread leaving([&] { ends ? alice.rooms->end() : alice.rooms->leave(); });
        EXPECT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
        EXPECT_TRUE(
            eventually([&] { return alice.sentKinds().back() == GuestRoomNotice::closedKind; }));
        EXPECT_EQ(alice.microphones.open, 0);
        relay->setHolds(false);
        leaving.join();
    }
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

    // Closed while the device is on its way in.
    auto relay = std::make_shared<FakeGuestRelay>();
    Device bob("bob", relay);
    const Announced other;
    bob.receive(other.open(), "alice", systemNow());
    ASSERT_TRUE(eventually([&] { return bob.open().has_value(); }));
    relay->setHolds(true);
    std::thread joining([&] { bob.rooms->join(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    bob.receive(GuestRoomNotice::closed(other.code()), "alice", systemNow());
    EXPECT_TRUE(eventually([&] { return !bob.call->state().room; }));
    relay->setHolds(false);
    joining.join();
    bob.rooms->leave();
    EXPECT_TRUE(bob.isInNoRoom());

    // Closed while its sound device opens: the room does not come up.
    Device carol("carol", std::make_shared<FakeGuestRelay>());
    carol.receive(other.open(), "alice", systemNow());
    ASSERT_TRUE(eventually([&] { return carol.open().has_value(); }));
    carol.opening.shut();
    std::thread opening([&] { carol.rooms->join(group); });
    ASSERT_TRUE(eventually([&] { return carol.opening.holdsOne(); }));
    carol.receive(GuestRoomNotice::closed(other.code()), "alice", systemNow());
    ASSERT_TRUE(eventually([&] { return !carol.open(); }));
    settle();
    carol.opening.open();
    opening.join();
    EXPECT_TRUE(eventually([&] { return carol.isInNoRoom(); }));
}

TEST(GuestRooms, aDeviceOutOfTheGroupLeavesItsRoomToTheOthers) {
    // The only host, and the maker, which would end the room at a leave.
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    alice.rooms->make(group);
    const auto room = alice.call->state().room;
    ASSERT_TRUE(room);
    EXPECT_TRUE(alice.call->state().leavingEndsRoom);
    alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    EXPECT_FALSE(alice.rooms->state().joinedGroupId);
    EXPECT_FALSE(alice.open());
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
    EXPECT_FALSE(alice.call->state().leavingEndsRoom);
    alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    alice.rooms->leave();
    const auto events = relay->events();
    EXPECT_EQ(events.size(), 2u);
    const auto last = GuestSignal::open(events.back(), *room);
    ASSERT_TRUE(last);
    EXPECT_EQ(last->signal, GuestSignal::leave());
    EXPECT_EQ(alice.sentKinds(), std::vector{GuestRoomNotice::openKind});
    // Nothing is left to join.
    alice.rooms->join(group);
    EXPECT_TRUE(alice.isInNoRoom());

    // Beside another host, who stays.
    auto hub = std::make_shared<FakeGroupHub>();
    auto shared = std::make_shared<FakeGuestRelay>();
    Device bob("bob", shared, hub);
    Device carol("carol", shared, hub);
    bob.rooms->make(group);
    ASSERT_TRUE(eventually([&] { return carol.open().has_value(); }));
    carol.rooms->join(group);
    ASSERT_TRUE(eventually([&] { return bob.call->state().participants.size() == 1; }));
    bob.service->pushEvent(GroupEvent{"bob", group, GroupLeft{}});
    EXPECT_TRUE(eventually([&] { return bob.isInNoRoom(); }));
    EXPECT_TRUE(eventually([&] { return carol.call->state().participants.empty(); }));
    EXPECT_TRUE(carol.isInGuestRoomAlone());
    EXPECT_TRUE(carol.open());

    // Taken back in, it hears of rooms again.
    bob.service->pushEvent(GroupEvent{"bob", group, GroupJoined{}});
    bob.rooms->make(group);
    EXPECT_TRUE(bob.isInGuestRoomAlone());
    EXPECT_TRUE(bob.open());
}

TEST(GuestRooms, theRoomOfAnotherGroupAndOneJoinedAsAGuestGoOn) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    const Announced other;
    alice.receive(other.open(), "bob", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open().has_value(); }));
    alice.rooms->join(group);
    alice.service->pushEvent(GroupEvent{"alice", "another group", GroupLeft{}});
    alice.service->pushEvent(GroupEvent{"bob", group, GroupLeft{}});
    settle();
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    EXPECT_TRUE(alice.open());
    alice.rooms->leave();

    alice.call->join(GuestRoom::open(Announced().code()), GuestRoomCall::Role::guest, "Alice");
    alice.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    settle();
    EXPECT_TRUE(alice.call->state().room);
    EXPECT_EQ(alice.microphones.open, 1);
}

TEST(GuestRooms, aRoomOnItsWayWhenTheGroupIsGoneDoesNotComeUp) {
    const auto leaveGroup = [](Device& device) {
        device.service->pushEvent(GroupEvent{device.name, group, GroupLeft{}});
    };
    // While the room's key is derived.
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    const auto making = alice.rooms->making(group);
    leaveGroup(alice);
    EXPECT_FALSE(alice.rooms->state().isWorking);
    making();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_EQ(alice.engine->startCount(), 0);

    // While the sound device opens.
    alice.opening.shut();
    std::thread opening([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return alice.opening.holdsOne(); }));
    leaveGroup(alice);
    alice.opening.open();
    opening.join();
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));

    // While the join waits for the relays.
    relay->setHolds(true);
    std::thread sending([&] { alice.rooms->make(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    leaveGroup(alice);
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
    relay->setHolds(false);
    sending.join();
    alice.rooms->leave();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_FALSE(alice.open());
    EXPECT_TRUE(alice.service->sentEvents().empty());

    // While the group is being told of it.
    auto hub = std::make_shared<FakeGroupHub>();
    Device bob("bob", std::make_shared<FakeGuestRelay>(), hub);
    Device carol("carol", std::make_shared<FakeGuestRelay>(), hub);
    const auto told = carol.rooms->changes([&](const GuestRooms::State& state) {
        if (state.open.contains(group)) leaveGroup(bob);
    });
    bob.rooms->make(group);
    EXPECT_TRUE(carol.open());
    EXPECT_FALSE(bob.open());
    EXPECT_TRUE(eventually([&] { return bob.isInNoRoom(); }));
}

TEST(GuestRooms, anEndHeardLateLeavesTheRoomAlsoWhenItWasEnteredAgain) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    Device bob("bob", relay);
    const Announced room;
    for (Device* device : {&alice, &bob}) device->receive(room.open(), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open() && bob.open(); }));
    alice.rooms->join(group);
    bob.rooms->join(group);

    // Alice's sound device is slow to close when Bob ends the room, and the group's event is late.
    alice.closing.shut();
    bob.rooms->end();
    ASSERT_TRUE(eventually([&] { return alice.closing.holdsOne(); }));
    alice.rooms->leave();
    std::thread joining(alice.rooms->joining(group));
    EXPECT_TRUE(eventually([&] { return alice.call->state().isJoining; }));
    alice.closing.open();
    joining.join();
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
    settle();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_FALSE(alice.open());

    const Announced other;
    alice.receive(other.open(), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open().has_value(); }));
    alice.rooms->join(group);
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    alice.rooms->leave();
    alice.rooms->make(group);
    EXPECT_TRUE(alice.isInGuestRoomAlone());
    EXPECT_EQ(alice.microphones.most, 1);
}

TEST(GuestRooms, anEndHeardAfterALeaveTakesTheRoomOffTheList) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    Device bob("bob", relay);
    const Announced room;
    for (Device* device : {&alice, &bob}) device->receive(room.open(), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open() && bob.open(); }));
    alice.rooms->join(group);
    bob.rooms->join(group);
    alice.closing.shut();
    bob.rooms->end();
    EXPECT_TRUE(eventually([&] { return alice.closing.holdsOne(); }));
    alice.rooms->leave();
    EXPECT_TRUE(alice.open());
    alice.closing.open();
    EXPECT_TRUE(eventually([&] { return !alice.open(); }));
}

TEST(GuestRooms, nobodyEntersARoomThatWasClosedMeanwhile) {
    Device alice("alice", std::make_shared<FakeGuestRelay>());
    const Announced room;
    alice.receive(room.open(), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open().has_value(); }));
    // While the room's key is derived.
    const auto joining = alice.rooms->joining(group);
    alice.receive(GuestRoomNotice::closed(room.code()), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return !alice.open(); }));
    joining();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_EQ(alice.engine->startCount(), 0);

    // While the sound device closes after this device ended the room.
    alice.rooms->make(group);
    alice.closing.shut();
    std::thread ending(alice.rooms->ending());
    EXPECT_TRUE(eventually([&] { return alice.closing.holdsOne(); }));
    std::thread again(alice.rooms->joining(group));
    EXPECT_TRUE(eventually([&] { return alice.call->state().isJoining; }));
    alice.closing.open();
    ending.join();
    again.join();
    EXPECT_TRUE(eventually([&] { return alice.isInNoRoom(); }));
    settle();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_FALSE(alice.open());
    alice.rooms->make(group);
    EXPECT_TRUE(alice.isInGuestRoomAlone());
}

TEST(GuestRooms, aRoomEndedWhileItsJoinIsAnsweredEndsForAll) {
    auto relay = std::make_shared<FakeGuestRelay>();
    Device alice("alice", relay);
    const Announced room;
    alice.receive(room.open(), "carol", systemNow());
    ASSERT_TRUE(eventually([&] { return alice.open().has_value(); }));
    relay->setHolds(true);
    std::thread joining([&] { alice.rooms->join(group); });
    ASSERT_TRUE(eventually([&] { return relay->waitingCount() == 1; }));
    const auto entered = alice.call->state().room;
    const auto ending = alice.rooms->ending();
    relay->setHolds(false);
    joining.join();
    ending();
    EXPECT_TRUE(alice.isInNoRoom());
    EXPECT_EQ(alice.sentKinds(), std::vector{GuestRoomNotice::closedKind});
    ASSERT_TRUE(entered);
    const auto last = GuestSignal::open(relay->events().back(), *entered);
    ASSERT_TRUE(last);
    EXPECT_EQ(last->signal, GuestSignal::end());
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
    // It can be asked for again.
    bob.service->setSendFailure(std::nullopt);
    bob.rooms->make(group);
    EXPECT_TRUE(bob.isInGuestRoomAlone());
}

}  // namespace
}  // namespace kannu
