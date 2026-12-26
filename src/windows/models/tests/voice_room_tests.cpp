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

TEST(VoiceRoomModel, aShareStartsAndStops) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    EXPECT_TRUE(model.canShareScreen());
    int changes = 0;
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    model.changed.connect([&] { ++changes; });
    model.startScreenShare();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isSharingScreen(); }));
    EXPECT_EQ(changes, 1);
    EXPECT_TRUE(room.engine->isSharing());
    model.stopScreenShare();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.isSharingScreen(); }));
    EXPECT_TRUE(dispatcher.eventually([&] { return room.engine->shareStopCount() == 1; }));

    // A window that was closed ends its share by itself.
    model.startScreenShare();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isSharingScreen(); }));
    room.engine->endShare();
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isSharingScreen(); }));
    EXPECT_FALSE(model.error().has_value());

    const auto engine = std::make_shared<FakeCallEngine>();
    engine->setCanShareScreen(false);
    VoiceRoomModel cannot(dispatcher, kannu::test::testAccount("alice"), room.service, engine);
    EXPECT_FALSE(cannot.canShareScreen());
}

TEST(VoiceRoomModel, aShareThatDidNotStartSaysWhy) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    room.engine->setShareFailure(Error(Error::Code::screenNotPicked, "nothing was picked"));
    model.startScreenShare();
    ASSERT_TRUE(
        dispatcher.eventually([&] { return model.error() == Error::Code::screenNotPicked; }));
    EXPECT_EQ(model.errorGroupId(), group);
    EXPECT_FALSE(model.isSharingScreen());
    // The next try is about something else than the last.
    room.engine->setShareFailure(std::nullopt);
    model.startScreenShare();
    EXPECT_FALSE(model.error().has_value());
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isSharingScreen(); }));
}

TEST(VoiceRoomModel, whatGoesOutOfAShareIsChosenAndStays) {
    Room room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    EXPECT_EQ(model.shareSettings(), ShareSettings());
    model.join(group);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
    // Both before the view was told of the first.
    model.setShareQuality(ShareSettings::Quality::higher);
    model.setSharePriority(ShareSettings::Priority::sharpness);
    const ShareSettings chosen{ShareSettings::Quality::higher, ShareSettings::Priority::sharpness};
    EXPECT_TRUE(dispatcher.eventually([&] { return model.shareSettings() == chosen; }));
    EXPECT_TRUE(dispatcher.eventually([&] { return room.engine->shareSettings() == chosen; }));
    // The other way round too, and the view is told where nothing else changes.
    int changes = 0;
    model.changed.connect([&] { ++changes; });
    model.setSharePriority(ShareSettings::Priority::movement);
    model.setShareQuality(ShareSettings::Quality::lighter);
    const ShareSettings other{ShareSettings::Quality::lighter, ShareSettings::Priority::movement};
    EXPECT_TRUE(dispatcher.eventually([&] { return model.shareSettings() == other; }));
    EXPECT_GT(changes, 0);
    model.setShareQuality(chosen.quality);
    model.setSharePriority(chosen.priority);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.shareSettings() == chosen; }));
    model.leave();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId().empty(); }));
    EXPECT_EQ(model.shareSettings(), chosen);
}

// A room with Mia and Noa in it, whose screens can be told to begin and stop.
struct RoomWithScreens : Room {
    RoomWithScreens() {
        service->setMembers({"alice", "mia", "noa"}, group);
        model.join(group);
        EXPECT_TRUE(dispatcher.eventually([&] { return model.joinedGroupId() == group; }));
        push(*service, CallSignal::join(), mia.accountId, mia.sessionId);
        EXPECT_TRUE(dispatcher.eventually([&] { return engine->offered().size() == 1; }));
        push(*service, CallSignal::join(), noa.accountId, noa.sessionId);
        EXPECT_TRUE(dispatcher.eventually([&] { return engine->offered().size() == 2; }));
        toMia = engine->offered().front();
        toNoa = engine->offered().back();
    }

    bool shares(std::size_t row) {
        const auto& rows = model.participants().rows();
        return row < rows.size() && rows[row].isSharingScreen;
    }
    void watchMia() {
        engine->reportScreen(true, toMia);
        ASSERT_TRUE(dispatcher.eventually([&] { return shares(0); }));
        model.watchScreen(mia);
        ASSERT_TRUE(dispatcher.eventually([&] { return model.isWatchedScreenOn(); }));
    }
    void sendPicture(const std::string& link, int width = 32) {
        engine->sendPicture(
            {width, 16, std::make_shared<std::vector<std::uint8_t>>(width * 16 * 4, 0xff)}, link);
    }

    const CallPeer mia{"mia", "00000000000000b0"};
    const CallPeer noa{"noa", "00000000000000c0"};
    std::string toMia;
    std::string toNoa;
};

TEST(VoiceRoomModel, aWatchedScreenIsShownWithItsPictures) {
    RoomWithScreens room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    auto& screen = model.screen();
    room.engine->reportScreen(true, room.toMia);
    ASSERT_TRUE(dispatcher.eventually([&] { return room.shares(0); }));
    EXPECT_FALSE(model.watched().has_value());

    model.watchScreen(room.mia);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isWatchedScreenOn(); }));
    EXPECT_EQ(model.watched(), (VoiceRoomModel::Watched{"Mia", false}));
    // Nothing is read before a view draws it.
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 0);
    screen.watch();
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 1);
    EXPECT_EQ(screen.picture().pixels, nullptr);
    room.sendPicture(room.toMia);
    ASSERT_TRUE(dispatcher.eventually([&] { return screen.picture().pixels != nullptr; }));
    EXPECT_EQ(screen.picture().width, 32);
    EXPECT_EQ(screen.picture().height, 16);

    // A second view reads nothing of its own, and the first may go before it.
    screen.watch();
    screen.unwatch();
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 1);
    EXPECT_NE(screen.picture().pixels, nullptr);
    screen.unwatch();
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 0);
    EXPECT_EQ(screen.picture().pixels, nullptr);
    // A view that comes later gets the newest picture at once.
    screen.watch();
    EXPECT_TRUE(dispatcher.eventually([&] { return screen.picture().pixels != nullptr; }));

    // Pictures that stop may come back, and are then asked for anew.
    room.engine->reportScreen(false, room.toMia);
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isWatchedScreenOn(); }));
    EXPECT_TRUE(model.watched().has_value());
    EXPECT_EQ(screen.picture().pixels, nullptr);
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 0);
    room.engine->reportScreen(true, room.toMia);
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return model.isWatchedScreenOn() && screen.picture().pixels != nullptr; }));

    model.stopWatching();
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.watched().has_value(); }));
    EXPECT_EQ(screen.picture().pixels, nullptr);
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 0);
}

TEST(VoiceRoomModel, onlyTheNewestPictureWaitsForTheView) {
    RoomWithScreens room;
    room.watchMia();
    auto& screen = room.model.screen();
    std::vector<int> widths;
    screen.pictureChanged.connect([&] { widths.push_back(screen.picture().width); });
    screen.watch();
    for (const int width : {8, 16, 24}) room.sendPicture(room.toMia, width);
    ASSERT_TRUE(room.dispatcher.eventually([&] { return !widths.empty(); }));
    EXPECT_EQ(widths, std::vector<int>{24});
    // One that is on its way as the view goes comes to nobody.
    room.sendPicture(room.toMia, 32);
    screen.unwatch();
    room.dispatcher.runDue();
    EXPECT_EQ(screen.picture().pixels, nullptr);
    EXPECT_EQ(widths, (std::vector<int>{24, 0}));
}

TEST(ScreenFeed, picturesWaitInOneHandOverAndAnEmptyOneIsNone) {
    std::vector<std::function<void()>> posted;
    ScreenFeed feed([&](std::function<void()> work) { posted.push_back(std::move(work)); });
    std::function<void(const ScreenFrame&)> arrive;
    feed.watch();
    feed.show([&](auto onFrame) {
        arrive = std::move(onFrame);
        return nullptr;
    });
    const ScreenFrame picture{2, 1, std::make_shared<std::vector<std::uint8_t>>(8, 0xff)};
    for (int i = 0; i < 3; ++i) arrive(picture);
    ASSERT_EQ(posted.size(), 1u);
    posted.back()();
    EXPECT_EQ(feed.picture().pixels, picture.pixels);
    for (const ScreenFrame& empty : {ScreenFrame{}, ScreenFrame{0, 1, picture.pixels},
                                     ScreenFrame{2, 0, picture.pixels}}) {
        arrive(empty);
        posted.back()();
        EXPECT_EQ(feed.picture().width, 2);
        EXPECT_EQ(feed.picture().height, 1);
        EXPECT_EQ(feed.picture().pixels, picture.pixels);
    }
    EXPECT_EQ(posted.size(), 4u);
}

TEST(VoiceRoomModel, watchingAnotherScreenTakesTheFirstOnesPlace) {
    RoomWithScreens room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    auto& screen = model.screen();
    screen.watch();
    room.engine->reportScreen(true, room.toNoa);
    room.watchMia();
    room.sendPicture(room.toMia);
    ASSERT_TRUE(dispatcher.eventually([&] { return screen.picture().pixels != nullptr; }));

    // The picture goes at once, so nothing of one screen is taken for the next.
    int pictures = 0;
    int changes = 0;
    screen.pictureChanged.connect([&] { ++pictures; });
    model.changed.connect([&] { ++changes; });
    model.watchScreen(room.noa);
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return model.watched() == VoiceRoomModel::Watched{"Noa", false}; }));
    EXPECT_EQ(changes, 1);
    const auto& rows = model.participants().rows();
    EXPECT_FALSE(rows[0].isWatched);
    EXPECT_TRUE(rows[1].isWatched);
    EXPECT_EQ(screen.picture().pixels, nullptr);
    EXPECT_EQ(pictures, 1);
    EXPECT_EQ(room.engine->pictureReaders(room.toMia), 0);
    EXPECT_EQ(room.engine->pictureReaders(room.toNoa), 1);
}

TEST(VoiceRoomModel, theWatchedScreenIsMovedAndTheNextOneStartsInTheRoom) {
    using Place = ScreenPlace::Place;
    RoomWithScreens room;
    auto& dispatcher = room.dispatcher;
    auto& model = room.model;
    // With no screen there is none to move.
    model.showScreenInOwnWindow();
    EXPECT_EQ(model.screenPlace(), Place::room);

    room.watchMia();
    int changes = 0;
    model.changed.connect([&] { ++changes; });
    model.switchFullScreen();
    EXPECT_EQ(model.screenPlace(), Place::fullScreen);
    model.switchFullScreen();
    EXPECT_EQ(model.screenPlace(), Place::room);
    model.showScreenInOwnWindow();
    EXPECT_EQ(model.screenPlace(), Place::ownWindow);
    EXPECT_EQ(changes, 3);
    model.showScreenInOwnWindow();
    EXPECT_EQ(changes, 3);
    // From the full screen it goes back to where it was.
    model.switchFullScreen();
    model.switchFullScreen();
    EXPECT_EQ(model.screenPlace(), Place::ownWindow);
    model.showScreenInRoom();
    EXPECT_EQ(model.screenPlace(), Place::room);

    // It stays where it is while its device connects again, and goes with the watching.
    model.showScreenInOwnWindow();
    room.engine->reportScreen(false, room.toMia);
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.isWatchedScreenOn(); }));
    EXPECT_EQ(model.screenPlace(), Place::ownWindow);
    model.stopWatching();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.watched().has_value(); }));
    EXPECT_EQ(model.screenPlace(), Place::room);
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
