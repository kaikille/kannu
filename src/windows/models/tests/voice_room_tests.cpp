#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "kannu/call_signal.h"
#include "kannu/win/voice_room_model.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeCallEngine;
using kannu::test::FakeChatService;
using test::TestDispatcher;

const char* const group = "group";

// An event of the group's voice room from another device, sent now, with an id of its own.
void push(FakeChatService& service, const CallSignal& signal, const std::string& sender,
          const std::string& session) {
    static int count = 0;
    GroupMessage message;
    message.id = "event-" + std::to_string(++count);
    message.senderId = sender;
    message.kind = signal.kind();
    message.content = signal.content(session);
    message.sentAt = static_cast<Timestamp>(std::chrono::duration_cast<std::chrono::seconds>(
                                                std::chrono::system_clock::now().time_since_epoch())
                                                .count());
    service.pushEvent(GroupEvent{"alice", group, message});
}

struct Room {
    Room() { service->setMembers({"alice", "mia"}, group); }

    TestDispatcher dispatcher;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    VoiceRoomModel model{dispatcher, kannu::test::testAccount("alice"), service, engine};
};

TEST(VoiceRoomModel, joiningShowsWhoIsHereAndEachLink) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(room.dispatcher.eventually([&] { return room.model.joinedGroupId() == group; }));
    EXPECT_FALSE(room.model.isOpeningRoom());
    EXPECT_EQ(room.model.participants().size(), 0u);

    int changes = 0;
    room.model.participants().changed.connect([&](const RowChange&) { ++changes; });
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(
        room.dispatcher.eventually([&] { return room.model.participants().size() == 1; }));
    const VoiceRoom::Participant mia = room.model.participants().rows().front();
    EXPECT_EQ(mia.name, "Mia");
    EXPECT_FALSE(mia.isOwnAccount);
    EXPECT_EQ(mia.link, CallLinkState::connecting);

    ASSERT_TRUE(room.dispatcher.eventually([&] { return room.engine->offered().size() == 1; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().front());
    EXPECT_TRUE(room.dispatcher.eventually([&] {
        return room.model.participants().rows().front().link == CallLinkState::connected;
    }));
    EXPECT_GE(changes, 2);

    room.model.leave();
    ASSERT_TRUE(room.dispatcher.eventually([&] { return room.model.joinedGroupId().empty(); }));
    EXPECT_EQ(room.model.participants().size(), 0u);
    // Mia was connected when this device left, so they are still listed as in the room.
    const auto seen = room.model.seen(group);
    ASSERT_EQ(seen.size(), 1u);
    EXPECT_EQ(seen.front().name, "Mia");
}

TEST(VoiceRoomModel, whoSpeaksIsToldWithoutTheRestOfTheRoom) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(dispatcher.eventually([&] { return room.engine->offered().size() == 1; }));
    const auto link = room.engine->offered().front();
    room.engine->report(CallLinkState::connected, link);
    const auto mia = [&] { return model.participants().rows().front(); };
    ASSERT_TRUE(dispatcher.eventually([&] { return mia().link == CallLinkState::connected; }));

    int changes = 0;
    int ownChanges = 0;
    std::vector<RowChange> rowChanges;
    model.changed.connect([&] { ++changes; });
    model.speakingChanged.connect([&] { ++ownChanges; });
    model.participants().changed.connect(
        [&](const RowChange& change) { rowChanges.push_back(change); });
    room.engine->setLoudness(20, link);
    EXPECT_TRUE(dispatcher.eventually([&] { return mia().isSpeaking; }));
    EXPECT_FALSE(model.isSpeaking());
    room.engine->setOwnLoudness(20);
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isSpeaking(); }));
    room.engine->setLoudness(127, link);
    EXPECT_TRUE(dispatcher.eventually([&] { return !mia().isSpeaking; }));
    room.engine->setOwnLoudness(std::nullopt);
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isSpeaking(); }));
    EXPECT_EQ(ownChanges, 2);
    EXPECT_EQ(changes, 0);
    // Each in the row the view has.
    EXPECT_EQ(rowChanges, std::vector<RowChange>(2, RowChange{.changed = {0}}));

    room.engine->setArrives(false, true, link);
    EXPECT_TRUE(dispatcher.eventually([&] { return mia().isMuted; }));
}

TEST(VoiceRoomModel, whoIsHeardIsToldWithoutTheRestOfTheRoom) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    const auto choices = std::make_shared<CallChoices>();
    model.room()->setChoices(choices);
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    EXPECT_EQ(model.talking(), Talking::open);

    int changes = 0;
    int talks = 0;
    model.changed.connect([&] { ++changes; });
    model.talkingChanged.connect([&] { ++talks; });
    choices->setPushToTalk(true);
    EXPECT_TRUE(dispatcher.eventually([&] { return model.talking() == Talking::closed; }));
    choices->press();
    EXPECT_TRUE(dispatcher.eventually([&] { return model.talking() == Talking::held; }));
    EXPECT_EQ(talks, 2);
    EXPECT_EQ(changes, 0);
    // Mute wins over the key.
    model.switchMute();
    EXPECT_TRUE(dispatcher.eventually([&] { return model.talking() == Talking::closed; }));
    EXPECT_TRUE(model.isMuted());
}

TEST(VoiceRoomModel, eachClickCountsInItsOrder) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    dispatcher.hold();
    model.join(group);
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isOpeningRoom(); }));
    model.leave();
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isOpeningRoom(); }));
    dispatcher.letGo();

    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    // Each by how it stands, also three before the view was told of one.
    for (int i = 0; i < 3; ++i) model.switchMute();
    EXPECT_TRUE(
        dispatcher.eventually([&] { return model.isMuted() && room.engine->isMuted(); }));
    EXPECT_FALSE(model.error().has_value());
}

TEST(VoiceRoomModel, muteAndDeafenHoldInEveryRoomAndUnmutingEndsBoth) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    model.switchDeafen();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isDeafened(); }));
    EXPECT_FALSE(model.isMuted());
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    EXPECT_TRUE(room.engine->isMuted());
    model.switchMute();
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return !model.isDeafened() && !model.isMuted() && !room.engine->isMuted(); }));

    model.switchMute();
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isMuted(); }));
    model.leave();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId().empty(); }));
    EXPECT_TRUE(model.isMuted());
}

TEST(VoiceRoomModel, deafeningIsToldAlsoWhereNothingElseChanges) {
    Room room;
    bool shown = false;
    room.model.changed.connect([&] { shown = room.model.isDeafened(); });
    room.model.switchDeafen();
    EXPECT_TRUE(room.dispatcher.eventually([&] { return shown; }));
}

TEST(VoiceRoomModel, whoIsDeafenedIsShown) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.participants().size() == 1; }));
    const auto isDeafened = [&] { return model.participants().rows().front().isDeafened; };
    EXPECT_FALSE(isDeafened());
    push(*room.service, CallSignal::here(true, 1), "mia", "00000000000000b0");
    EXPECT_TRUE(dispatcher.eventually(isDeafened));
    push(*room.service, CallSignal::here(false, 2), "mia", "00000000000000b0");
    EXPECT_TRUE(dispatcher.eventually([&] { return !isDeafened(); }));
}

TEST(VoiceRoomModel, itSaysHowTheCallIs) {
    Room room;
    auto& model = room.model;
    std::vector<RoomConnection> shown;
    model.changed.connect([&] {
        if (shown.empty() || shown.back() != model.connection()) shown.push_back(model.connection());
    });
    const auto becomes = [&](RoomConnection connection) {
        return room.dispatcher.eventually(
            [&] { return !shown.empty() && shown.back() == connection; });
    };
    EXPECT_EQ(model.connection(), RoomConnection::alone);
    model.join(group);
    ASSERT_TRUE(room.dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    EXPECT_TRUE(becomes(RoomConnection::connecting));
    ASSERT_TRUE(room.dispatcher.eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string link = room.engine->offered().front();
    room.engine->report(CallLinkState::connected, link);
    EXPECT_TRUE(becomes(RoomConnection::connected));
    room.engine->report(CallLinkState::failed, link);
    EXPECT_TRUE(becomes(RoomConnection::connectingAgain));
    model.leave();
    EXPECT_TRUE(becomes(RoomConnection::alone));
}

TEST(VoiceRoomModel, outsideTheRoomItListsWhoWasSeen) {
    Room room;
    push(*room.service, CallSignal::join(), "alice", "00000000000000a9");
    ASSERT_TRUE(room.dispatcher.eventually([&] { return !room.model.seen(group).empty(); }));
    EXPECT_TRUE(room.model.seen(group).front().isOwnAccount);
    EXPECT_TRUE(room.engine->offered().empty());
}

TEST(VoiceRoomModel, withoutAMicrophoneTheErrorSaysSo) {
    Room room;
    room.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no device"));
    room.model.join(group);
    ASSERT_TRUE(room.dispatcher.eventually(
        [&] { return room.model.error() == Error::Code::microphoneUnavailable; }));
    EXPECT_TRUE(room.model.joinedGroupId().empty());
    EXPECT_FALSE(room.model.isOpeningRoom());
}

TEST(VoiceRoomModel, aJoinOnItsWayIsGivenUpWhenTheModelGoes) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    service->setMembers({"alice", "mia"}, group);
    const auto engine = std::make_shared<FakeCallEngine>();
    std::promise<void> microphone;
    std::atomic<bool> isOpening = false;
    engine->onStart([&] {
        isOpening = true;
        microphone.get_future().wait();
    });
    auto model = std::make_unique<VoiceRoomModel>(dispatcher, kannu::test::testAccount("alice"),
                                                  service, engine);
    model->join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return isOpening.load(); }));
    model.reset();
    microphone.set_value();
    dispatcher.finish();
    EXPECT_TRUE(service->sentEvents().empty());
    EXPECT_EQ(engine->stopCount(), 1);
}

}  // namespace
}  // namespace kannu::win
