#include <gtest/gtest.h>

#include <atomic>
#include <future>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/configuration.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/win/guest_rooms_model.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeCallEngine;
using kannu::test::FakeChatService;
using kannu::test::FakeGroupHub;
using kannu::test::FakeGuestRelay;
using kannu::test::FakeGuestRoomTransport;
using test::TestDispatcher;

const char* const group = "group";

// One member's device, its guest rooms over a relay in memory and a group the fake hub carries.
struct Member {
    Member(TestDispatcher& dispatcher, const std::string& name,
           std::shared_ptr<FakeGuestRelay> relay, std::shared_ptr<FakeGroupHub> hub,
           GuestRoomTiming timing = {})
        : account(kannu::test::testAccount(name)) {
        service->setMembers({"alice", "bob"}, group);
        service->setHub(hub);
        hub->add(service, name);
        auto call = std::make_shared<GuestRoomCall>(
            engine,
            [relay = std::move(relay)] { return std::make_shared<FakeGuestRoomTransport>(relay); },
            timing);
        model = std::make_unique<GuestRoomsModel>(
            dispatcher, std::make_shared<GuestRooms>(account, service, std::move(call)));
    }

    const std::vector<GuestRoomCall::Participant>& others() const {
        return model->participants().rows();
    }

    Account account;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    std::unique_ptr<GuestRoomsModel> model;
};

struct Group {
    TestDispatcher dispatcher;
    std::shared_ptr<FakeGuestRelay> relay = std::make_shared<FakeGuestRelay>();
    std::shared_ptr<FakeGroupHub> hub = std::make_shared<FakeGroupHub>();
    Member alice{dispatcher, "alice", relay, hub};
    // Knows soon that it is alone.
    Member bob{dispatcher, "bob", relay, hub,
               {.connectTimeout = std::chrono::milliseconds(200)}};
};

// The room's code from the link a model shows.
GuestRoomCode codeOf(const std::string& link) {
    return *GuestRoomCode::read(link.substr(link.find('#') + 1));
}

TEST(GuestRoomsModel, aMadeRoomShowsItsLinkToEveryMemberAndAnotherJoinsAsAHost) {
    Group members;
    auto& alice = *members.alice.model;
    auto& bob = *members.bob.model;
    alice.make(group);
    ASSERT_TRUE(members.dispatcher.eventually(
        [&] { return alice.joinedGroupId() == group && !alice.link(group).empty(); }));
    const std::string link = alice.link(group);
    EXPECT_TRUE(link.starts_with(std::string(Configuration::guestPage) + "/#"));
    ASSERT_TRUE(members.dispatcher.eventually([&] { return bob.link(group) == link; }));
    EXPECT_EQ(bob.joinedGroupId(), "");

    bob.join(group);
    ASSERT_TRUE(members.dispatcher.eventually([&] {
        return members.alice.others().size() == 1 && members.bob.others().size() == 1 &&
               bob.joinedGroupId() == group;
    }));
    EXPECT_EQ(members.alice.others().front().name, members.bob.account.displayName);
    EXPECT_TRUE(members.alice.others().front().isHost);
    EXPECT_TRUE(members.bob.others().front().isHost);
    EXPECT_EQ(members.alice.others().front().link, CallLinkState::connecting);

    EXPECT_EQ(alice.connection(), RoomConnection::connecting);
    alice.switchMute();
    EXPECT_TRUE(members.dispatcher.eventually(
        [&] { return alice.isMuted() && members.alice.engine->isMuted(); }));
    alice.switchDeafen();
    EXPECT_TRUE(members.dispatcher.eventually([&] { return alice.isDeafened(); }));

    alice.end();
    ASSERT_TRUE(members.dispatcher.eventually(
        [&] { return bob.joinedGroupId().empty() && bob.link(group).empty(); }));
    EXPECT_TRUE(members.dispatcher.eventually([&] { return alice.link(group).empty(); }));
    EXPECT_EQ(alice.joinedGroupId(), "");
    EXPECT_EQ(alice.connection(), RoomConnection::alone);
    EXPECT_TRUE(alice.isMuted());
    EXPECT_TRUE(alice.isDeafened());
    EXPECT_FALSE(alice.error().has_value());
}

TEST(GuestRoomsModel, aHostSilencesAndRemovesAGuestFromItsRow) {
    Group members;
    auto& alice = *members.alice.model;
    alice.make(group);
    ASSERT_TRUE(members.dispatcher.eventually([&] { return !alice.link(group).empty(); }));
    const GuestRoom visited = GuestRoom::open(codeOf(alice.link(group)));
    GuestRoomCall guest(std::make_shared<FakeCallEngine>(), [relay = members.relay] {
        return std::make_shared<FakeGuestRoomTransport>(relay);
    });
    guest.join(visited, GuestRoomCall::Role::guest, "Visitor");
    ASSERT_TRUE(
        members.dispatcher.eventually([&] { return members.alice.others().size() == 1; }));
    EXPECT_EQ(members.alice.others().front().name, "Visitor");
    EXPECT_FALSE(members.alice.others().front().isHost);
    const std::string device = members.alice.others().front().id;
    EXPECT_EQ(device, guest.state().deviceKey);

    alice.setSilenced(device, true);
    ASSERT_TRUE(members.dispatcher.eventually(
        [&] { return members.alice.others().front().isSilenced && guest.state().isSilenced; }));
    alice.setSilenced(device, false);
    ASSERT_TRUE(members.dispatcher.eventually(
        [&] { return !members.alice.others().front().isSilenced && !guest.state().isSilenced; }));

    alice.remove(device);
    ASSERT_TRUE(members.dispatcher.eventually([&] { return members.alice.others().empty(); }));
    EXPECT_TRUE(members.dispatcher.eventually(
        [&] { return guest.state().ending == GuestRoomCall::Ending::removed; }));
    EXPECT_FALSE(alice.error().has_value());
}

TEST(GuestRoomsModel, aVolumeIsReadAsItWasSetLast) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = *members.alice.model;
    alice.make(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return !alice.link(group).empty(); }));
    members.bob.model->join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return members.alice.others().size() == 1; }));
    const std::string bob = members.alice.others().front().id;
    EXPECT_EQ(alice.volume(bob), 100);

    // As a slider is dragged, whose person would be put back to where it was.
    for (int percent = 105; percent <= 150; percent += 5) {
        alice.setVolume(bob, percent);
        EXPECT_EQ(alice.volume(bob), percent);
    }
    EXPECT_EQ(members.alice.others().front().volume, 100);
    EXPECT_TRUE(
        dispatcher.eventually([&] { return members.alice.others().front().volume == 150; }));
    EXPECT_EQ(alice.volume("nobody"), 100);
}

TEST(GuestRoomsModel, whoIsHeardIsToldWithoutTheRestOfTheRoom) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = *members.alice.model;
    const auto choices = std::make_shared<CallChoices>();
    alice.rooms()->room()->setChoices(choices);
    alice.make(group);
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return alice.joinedGroupId() == group && !alice.link(group).empty(); }));

    int changes = 0;
    alice.changed.connect([&] { ++changes; });
    choices->setPushToTalk(true);
    EXPECT_TRUE(dispatcher.eventually([&] { return alice.talking() == Talking::closed; }));
    int talks = 0;
    alice.talkingChanged.connect([&] { ++talks; });
    choices->press();
    EXPECT_TRUE(dispatcher.eventually([&] { return alice.talking() == Talking::held; }));
    EXPECT_EQ(talks, 1);
    EXPECT_EQ(changes, 0);
}

TEST(GuestRoomsModel, deafeningAndHowTheCallIsAreTold) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = *members.alice.model;
    bool isDeafened = false;
    auto connection = RoomConnection::alone;
    alice.changed.connect([&] {
        isDeafened = alice.isDeafened();
        connection = alice.connection();
    });
    alice.switchDeafen();
    EXPECT_TRUE(dispatcher.eventually([&] { return isDeafened; }));

    alice.make(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return !members.bob.model->link(group).empty(); }));
    members.bob.model->join(group);
    EXPECT_TRUE(dispatcher.eventually([&] { return connection == RoomConnection::connecting; }));
    auto& engine = *members.alice.engine;
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return !engine.offered().empty() || !engine.answered().empty(); }));
    engine.report(CallLinkState::connected, engine.offered().empty()
                                                ? engine.answered().front().first
                                                : engine.offered().front());
    EXPECT_TRUE(dispatcher.eventually([&] { return connection == RoomConnection::connected; }));
}

TEST(GuestRoomsModel, aMemberKnowsWhetherLeavingEndsTheRoom) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = *members.alice.model;
    auto& bob = *members.bob.model;
    EXPECT_FALSE(alice.leavingEndsRoom());
    alice.make(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return alice.leavingEndsRoom(); }));
    EXPECT_EQ(alice.joinedGroupId(), group);
    ASSERT_TRUE(dispatcher.eventually([&] { return !bob.link(group).empty(); }));

    // Bob joins while Alice is asked about the leave, which then ends nothing.
    bool isAsked = true;
    alice.changed.connect([&] { isAsked = isAsked && alice.leavingEndsRoom(); });
    bob.join(group);
    ASSERT_TRUE(
        dispatcher.eventually([&] { return !isAsked && bob.joinedGroupId() == group; }));
    EXPECT_FALSE(alice.leavingEndsRoom());
    EXPECT_FALSE(bob.leavingEndsRoom());
    alice.leave();
    ASSERT_TRUE(dispatcher.eventually([&] { return bob.leavingEndsRoom(); }));
    EXPECT_FALSE(alice.leavingEndsRoom());
    EXPECT_EQ(bob.joinedGroupId(), group);
    ASSERT_EQ(members.alice.service->sentEvents().size(), 1u);

    // A device taken out of the group only leaves.
    members.bob.service->pushEvent(GroupEvent{"bob", group, GroupLeft{}});
    EXPECT_TRUE(dispatcher.eventually([&] { return !bob.leavingEndsRoom(); }));
    EXPECT_TRUE(members.bob.service->sentEvents().empty());

    // Not before the group's room is this device's.
    alice.rooms()->room()->join(GuestRoom::make(), GuestRoomCall::Role::host, "Alice", nullptr,
                                true);
    EXPECT_TRUE(alice.rooms()->room()->state().leavingEndsRoom);
    alice.switchMute();
    ASSERT_TRUE(dispatcher.eventually([&] { return alice.isMuted(); }));
    EXPECT_FALSE(alice.leavingEndsRoom());
}

TEST(GuestRoomsModel, eachClickCountsInItsOrder) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = *members.alice.model;
    dispatcher.hold();
    alice.make(group);
    alice.leave();
    dispatcher.letGo();
    dispatcher.finish();
    dispatcher.runDue();
    EXPECT_EQ(alice.joinedGroupId(), "");
    EXPECT_EQ(members.alice.engine->startCount(), 0);
    EXPECT_TRUE(members.alice.service->sentEvents().empty());

    alice.make(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return !alice.link(group).empty(); }));
    for (const auto goOut : {&GuestRoomsModel::leave, &GuestRoomsModel::end}) {
        const std::string before = alice.link(group);
        dispatcher.hold();
        (alice.*goOut)();
        alice.make(group);
        dispatcher.letGo();
        dispatcher.finish();
        dispatcher.runDue();
        EXPECT_EQ(alice.joinedGroupId(), group);
        EXPECT_NE(alice.link(group), before);
    }
    EXPECT_FALSE(alice.error().has_value());
}

TEST(GuestRoomsModel, aRoomStillBeingMadeIsGivenUpWhenTheModelGoes) {
    Group members;
    auto& dispatcher = members.dispatcher;
    auto& alice = members.alice;
    std::promise<void> microphone;
    std::atomic<bool> isOpening = false;
    alice.engine->onStart([&] {
        isOpening = true;
        microphone.get_future().wait();
    });
    alice.model->make(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return isOpening.load(); }));
    alice.model.reset();
    microphone.set_value();
    dispatcher.finish();
    EXPECT_TRUE(alice.service->sentEvents().empty());
    EXPECT_EQ(alice.engine->stopCount(), 1);
}

TEST(GuestRoomsModel, aRoomNoRelayTakesSaysSoAndIsNotMade) {
    Group members;
    auto& alice = *members.alice.model;
    members.relay->setRefuses(true);
    alice.make(group);
    ASSERT_TRUE(members.dispatcher.eventually(
        [&] { return alice.error() == Error::Code::guestRelaysUnreachable; }));
    EXPECT_EQ(alice.errorGroupId(), group);
    EXPECT_EQ(alice.joinedGroupId(), "");
    EXPECT_EQ(alice.link(group), "");
    EXPECT_TRUE(members.alice.service->sentEvents().empty());

    // The next try takes the error away at once.
    members.relay->setRefuses(false);
    alice.make(group);
    EXPECT_FALSE(alice.error().has_value());
    ASSERT_TRUE(members.dispatcher.eventually([&] { return alice.joinedGroupId() == group; }));
    EXPECT_FALSE(alice.error().has_value());
}

}  // namespace
}  // namespace kannu::win
