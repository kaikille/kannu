#include <gtest/gtest.h>

#include <chrono>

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

// An event of the group's voice room from another device, sent now.
void push(FakeChatService& service, const CallSignal& signal, const std::string& sender,
          const std::string& session) {
    GroupMessage message;
    message.id = sender + session + std::to_string(signal.kind());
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
    EXPECT_FALSE(room.model.isJoining());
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

    room.model.setMuted(true);
    EXPECT_TRUE(room.dispatcher.eventually([&] { return room.model.isMuted(); }));
    EXPECT_TRUE(room.engine->isMuted());

    room.model.leave();
    ASSERT_TRUE(room.dispatcher.eventually([&] { return room.model.joinedGroupId().empty(); }));
    EXPECT_EQ(room.model.participants().size(), 0u);
    EXPECT_FALSE(room.model.isMuted());
    // Mia was connected when this device left, so she is still listed as in the room.
    const auto seen = room.model.seen(group);
    ASSERT_EQ(seen.size(), 1u);
    EXPECT_EQ(seen.front().name, "Mia");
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
    EXPECT_FALSE(room.model.isJoining());
}

}  // namespace
}  // namespace kannu::win
