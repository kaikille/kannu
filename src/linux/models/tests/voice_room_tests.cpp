#include <gtest/gtest.h>

#include <QDateTime>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "gate.h"
#include "held_pool.h"
#include "shown.h"
#include "kannu/models/session_model.h"
#include "kannu/models/voice_room_model.h"

namespace kannu::models {
namespace {

using test::eventually;
using test::FakeCallEngine;
using test::FakeChatService;
using test::shown;

const char* const group = "group";

// An event of the group's voice room from another device, sent now.
void push(FakeChatService& service, const CallSignal& signal, const std::string& sender,
          const std::string& session) {
    GroupMessage message;
    static int sent = 0;
    message.id = sender + session + std::to_string(++sent);
    message.senderId = sender;
    message.kind = signal.kind();
    message.content = signal.content(session);
    message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
    service.pushEvent(GroupEvent{"alice", group, message});
}

struct Room {
    Room() { service->setMembers({"alice", "mia"}, group); }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    VoiceRoomModel model{test::testAccount("alice"), service, engine};
};

TEST(VoiceRoomModel, joiningShowsWhoIsHereAndEachLink) {
    Room room;
    const auto others = shown(room.model, &VoiceRoomModel::others, &VoiceRoomModel::othersChanged);
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    EXPECT_FALSE(room.model.isJoining());
    EXPECT_EQ(room.model.participants()->count(), 0);

    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.model.participants()->count() == 1; }));
    const QModelIndex mia = room.model.participants()->index(0);
    EXPECT_EQ(mia.data(ParticipantRows::Name).toString(), "Mia");
    EXPECT_TRUE(eventually([&] {
        return *others == QVariantList{QVariantMap{{"name", "Mia"}, {"isOwnAccount", false}}};
    }));
    EXPECT_FALSE(mia.data(ParticipantRows::IsOwnAccount).toBool());
    EXPECT_EQ(mia.data(ParticipantRows::Link).value<KannuEnums::LinkState>(),
              KannuEnums::LinkState::Connecting);

    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().front());
    EXPECT_TRUE(eventually([&] {
        return room.model.participants()->index(0).data(ParticipantRows::Link)
                   .value<KannuEnums::LinkState>() == KannuEnums::LinkState::Connected;
    }));

    room.model.setMuted(true);
    EXPECT_TRUE(eventually([&] { return room.model.isMuted() && room.engine->isMuted(); }));

    room.model.leave();
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId().isEmpty(); }));
    EXPECT_EQ(room.model.participants()->count(), 0);
    EXPECT_TRUE(eventually([&] { return others->isEmpty(); }));
    // For the next room too.
    EXPECT_TRUE(room.model.isMuted());
    // Mia was connected when this device left, so she is still listed as in the room.
    const QVariantList seen = room.model.seen().value(group).toList();
    ASSERT_EQ(seen.size(), 1);
    EXPECT_EQ(seen.front().toMap().value("name").toString(), "Mia");
}

TEST(VoiceRoomModel, aLinkThatMayComeBackSaysSo) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const auto isAgain = [&] {
        return room.model.participants()->index(0).data(ParticipantRows::IsConnectingAgain).toBool();
    };
    const std::string link = room.engine->offered().front();
    room.engine->report(CallLinkState::connected, link);
    room.engine->report(CallLinkState::failed, link);
    EXPECT_TRUE(eventually(isAgain));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().back());
    EXPECT_TRUE(eventually([&] { return !isAgain(); }));
}

TEST(VoiceRoomModel, whoSpeaksIsShownInTheRowTheyHave) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string link = room.engine->offered().front();
    room.engine->report(CallLinkState::connected, link);
    const auto isSpeaking = [&] {
        return room.model.participants()->index(0).data(ParticipantRows::IsSpeaking).toBool();
    };
    ASSERT_TRUE(eventually([&] { return room.model.participants()->rowCount() == 1; }));
    EXPECT_FALSE(isSpeaking());
    int madeAnew = 0;
    int ownChanges = 0;
    QObject::connect(room.model.participants(), &QAbstractItemModel::modelReset,
                     [&] { ++madeAnew; });
    QObject::connect(room.model.participants(), &QAbstractItemModel::rowsInserted,
                     [&] { ++madeAnew; });
    QObject::connect(&room.model, &VoiceRoomModel::isSpeakingChanged, [&] { ++ownChanges; });
    room.engine->setLoudness(20, link);
    EXPECT_TRUE(eventually(isSpeaking));
    EXPECT_FALSE(room.model.isSpeaking());
    room.engine->setOwnLoudness(20);
    EXPECT_TRUE(eventually([&] { return room.model.isSpeaking(); }));
    room.engine->setLoudness(127, link);
    EXPECT_TRUE(eventually([&] { return !isSpeaking(); }));
    room.model.setMuted(true);
    EXPECT_TRUE(eventually([&] { return !room.model.isSpeaking(); }));
    EXPECT_EQ(ownChanges, 2);
    EXPECT_EQ(madeAnew, 0);
}

TEST(VoiceRoomModel, aPersonWhoseLinkBringsNoSoundIsMuted) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.model.participants()->rowCount() == 1; }));
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string link = room.engine->offered().front();
    const auto isMuted = [&] {
        return room.model.participants()->index(0).data(ParticipantRows::IsMuted).toBool();
    };
    room.engine->setLoudness(127, link);
    room.engine->setArrives(false, true, link);
    room.engine->report(CallLinkState::connected, link);
    EXPECT_TRUE(eventually(isMuted));
    room.engine->setArrives(true, true, link);
    EXPECT_TRUE(eventually([&] { return !isMuted(); }));
}

TEST(VoiceRoomModel, eachClickCountsInItsOrder) {
    Room room;
    {
        // Before the thread pool has run any of it.
        test::HeldPool pool;
        room.model.join(group);
        EXPECT_TRUE(eventually([&] { return room.model.isJoining(); }));
        EXPECT_TRUE(room.model.isOpeningRoom());
        room.model.leave();
        EXPECT_TRUE(eventually([&] { return !room.model.isJoining(); }));
        EXPECT_FALSE(room.model.isOpeningRoom());
    }
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_EQ(room.engine->startCount(), room.engine->stopCount());
    EXPECT_TRUE(room.model.joinedGroupId().isEmpty());

    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    {
        test::HeldPool pool;
        room.model.setMuted(true);
        EXPECT_TRUE(eventually([&] { return room.model.isMuted(); }));
        room.model.setMuted(false);
        EXPECT_TRUE(eventually([&] { return !room.model.isMuted(); }));
        room.model.setMuted(true);
    }
    EXPECT_TRUE(eventually([&] { return room.model.isMuted() && room.engine->isMuted(); }));
    EXPECT_EQ(room.model.error(), KannuEnums::ErrorCode::None);
}

TEST(VoiceRoomModel, outsideTheRoomItListsWhoWasSeen) {
    Room room;
    push(*room.service, CallSignal::join(), "alice", "00000000000000a9");
    ASSERT_TRUE(eventually([&] { return room.model.seen().contains(group); }));
    const QVariantMap seen = room.model.seen().value(group).toList().front().toMap();
    EXPECT_TRUE(seen.value("isOwnAccount").toBool());
    EXPECT_TRUE(room.engine->offered().empty());
}

TEST(VoiceRoomModel, withoutAMicrophoneTheErrorSaysSo) {
    Room room;
    room.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no device"));
    room.model.join(group);
    ASSERT_TRUE(eventually(
        [&] { return room.model.error() == KannuEnums::ErrorCode::MicrophoneUnavailable; }));
    EXPECT_TRUE(room.model.joinedGroupId().isEmpty());
    EXPECT_FALSE(room.model.isJoining());
}

TEST(VoiceRoomModel, aShareStartsAndStops) {
    Room room;
    EXPECT_TRUE(room.model.canShareScreen());
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));

    room.model.startScreenShare();
    EXPECT_TRUE(eventually([&] { return room.model.isSharingScreen(); }));
    EXPECT_TRUE(room.engine->isSharing());
    room.model.stopScreenShare();
    EXPECT_TRUE(eventually([&] { return !room.model.isSharingScreen(); }));
    EXPECT_EQ(room.engine->shareStopCount(), 1);

    room.model.startScreenShare();
    ASSERT_TRUE(eventually([&] { return room.model.isSharingScreen(); }));
    room.engine->endShare();
    EXPECT_TRUE(eventually([&] { return !room.model.isSharingScreen(); }));
    EXPECT_EQ(room.engine->shareStopCount(), 1);
    EXPECT_EQ(room.model.error(), KannuEnums::ErrorCode::None);

    auto service = std::make_shared<FakeChatService>();
    auto engine = std::make_shared<FakeCallEngine>();
    engine->setCanShareScreen(false);
    VoiceRoomModel cannot(test::testAccount("alice"), service, engine);
    EXPECT_FALSE(cannot.canShareScreen());
}

TEST(VoiceRoomModel, whatIsSentOfTheScreenIsChosen) {
    using KannuEnums::SharePriority;
    using KannuEnums::ShareQuality;
    Room room;
    EXPECT_EQ(room.model.shareQuality(), ShareQuality::Normal);
    EXPECT_EQ(room.model.sharePriority(), SharePriority::Movement);

    // Both before the event loop has run once.
    room.model.setShareQuality(ShareQuality::Higher);
    room.model.setSharePriority(SharePriority::Sharpness);
    EXPECT_TRUE(eventually([&] {
        return room.model.shareQuality() == ShareQuality::Higher &&
               room.model.sharePriority() == SharePriority::Sharpness;
    }));
    const ShareSettings chosen{ShareSettings::Quality::higher, ShareSettings::Priority::sharpness};
    EXPECT_TRUE(eventually([&] { return room.engine->shareSettings() == chosen; }));
}

TEST(VoiceRoomModel, aPickerClosedWithNothingChosenSaysSo) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    room.engine->setShareFailure(Error(Error::Code::screenNotPicked, "nothing was picked"));
    room.model.startScreenShare();
    ASSERT_TRUE(eventually(
        [&] { return room.model.error() == KannuEnums::ErrorCode::ScreenNotPicked; }));
    EXPECT_FALSE(room.model.isSharingScreen());
    EXPECT_TRUE(room.model.errorDetail().isEmpty());

    room.model.clearError();
    room.engine->setShareFailure(Error(Error::Code::screenUnavailable, "no portal"));
    room.model.startScreenShare();
    EXPECT_TRUE(eventually(
        [&] { return room.model.error() == KannuEnums::ErrorCode::ScreenUnavailable; }));
}

TEST(VoiceRoomModel, aWatchedScreenIsShownWithItsPictures) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string toMia = room.engine->offered().front();
    const auto isWatching = shown(room.model, &VoiceRoomModel::isWatching,
                                  &VoiceRoomModel::isWatchingChanged);
    const auto isOn = shown(room.model, &VoiceRoomModel::isWatchedScreenOn,
                            &VoiceRoomModel::isWatchedScreenOnChanged);
    room.engine->reportScreen(true, toMia);
    ASSERT_TRUE(eventually([&] {
        return room.model.participants()->index(0).data(ParticipantRows::IsSharingScreen).toBool();
    }));
    EXPECT_FALSE(room.model.isWatching());

    room.model.watchScreen("mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return *isWatching && *isOn; }));
    // Nothing is read before a view draws it.
    EXPECT_EQ(room.engine->pictureReaders(toMia), 0);
    ScreenFeed* screen = room.model.screen();
    screen->watch();
    EXPECT_EQ(room.engine->pictureReaders(toMia), 1);
    EXPECT_TRUE(screen->picture().isNull());

    auto pixels = std::make_shared<std::vector<std::uint8_t>>(32 * 16 * 4, 0xff);
    (*pixels)[0] = 0x10;  // the first pixel's blue
    room.engine->sendPicture({32, 16, pixels}, toMia);
    ASSERT_TRUE(eventually([&] { return !screen->picture().isNull(); }));
    EXPECT_EQ(screen->picture().size(), QSize(32, 16));
    EXPECT_EQ(screen->picture().pixel(0, 0), qRgb(0xff, 0xff, 0x10));

    screen->unwatch();
    EXPECT_EQ(room.engine->pictureReaders(toMia), 0);
    EXPECT_TRUE(screen->picture().isNull());
    // A view that comes later gets the newest picture at once.
    screen->watch();
    EXPECT_TRUE(eventually([&] { return !screen->picture().isNull(); }));

    // Pictures that stop may come back, and are then asked for anew.
    room.engine->reportScreen(false, toMia);
    EXPECT_TRUE(eventually([&] { return !*isOn; }));
    EXPECT_TRUE(*isWatching);
    EXPECT_TRUE(screen->picture().isNull());
    EXPECT_EQ(room.engine->pictureReaders(toMia), 0);
    room.engine->reportScreen(true, toMia);
    EXPECT_TRUE(eventually([&] { return *isOn && !screen->picture().isNull(); }));

    room.model.stopWatching();
    EXPECT_TRUE(eventually([&] { return !*isWatching && !*isOn; }));
    EXPECT_TRUE(screen->picture().isNull());
    EXPECT_EQ(room.engine->pictureReaders(toMia), 0);
    screen->unwatch();
}

TEST(VoiceRoomModel, watchingAnotherScreenTakesTheFirstOnesPlace) {
    Room room;
    room.service->setMembers({"alice", "mia", "noa"}, group);
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    push(*room.service, CallSignal::join(), "noa", "00000000000000c0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
    const std::string toMia = room.engine->offered().front();
    const std::string toNoa = room.engine->offered().back();
    ASSERT_TRUE(eventually([&] { return room.model.participants()->count() == 2; }));
    const auto isWatched = [&](int row) {
        return room.model.participants()->index(row).data(ParticipantRows::IsWatched).toBool();
    };
    const auto whose = shown(room.model, &VoiceRoomModel::watchedParticipant,
                             &VoiceRoomModel::watchedParticipantChanged);
    ScreenFeed* screen = room.model.screen();
    screen->watch();

    room.engine->reportScreen(true, toMia);
    room.engine->reportScreen(true, toNoa);
    room.model.watchScreen("mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return isWatched(0); }));
    EXPECT_EQ(*whose, (QVariantMap{{"name", "Mia"}, {"isOwnAccount", false}}));
    EXPECT_FALSE(isWatched(1));
    room.engine->sendPicture(
        {32, 16, std::make_shared<std::vector<std::uint8_t>>(32 * 16 * 4, 0xff)}, toMia);
    ASSERT_TRUE(eventually([&] { return screen->pictureSize() == QSizeF(32, 16); }));

    // The picture goes at once, so nothing of one screen is taken for the next.
    int sizes = 0;
    QObject::connect(screen, &ScreenFeed::pictureSizeChanged, [&] { ++sizes; });
    room.model.watchScreen("noa", "00000000000000c0");
    ASSERT_TRUE(eventually([&] { return isWatched(1); }));
    EXPECT_FALSE(isWatched(0));
    EXPECT_EQ(whose->value("name").toString(), "Noa");
    EXPECT_TRUE(screen->pictureSize().isEmpty());
    EXPECT_EQ(sizes, 1);
    EXPECT_EQ(room.engine->pictureReaders(toMia), 0);
    EXPECT_EQ(room.engine->pictureReaders(toNoa), 1);

    room.model.stopWatching();
    ASSERT_TRUE(eventually([&] { return !isWatched(1); }));
    EXPECT_TRUE(whose->isEmpty());
    screen->unwatch();
}

TEST(VoiceRoomModel, theWatchedScreenIsMovedAndTheNextOneStartsInTheRoom) {
    using Place = KannuEnums::ScreenPlace;
    Room room;
    int moves = 0;
    QObject::connect(&room.model, &VoiceRoomModel::screenPlaceChanged, [&] { ++moves; });
    // With no screen there is none to move.
    room.model.showScreenInOwnWindow();
    room.model.switchFullScreen();
    EXPECT_EQ(room.model.screenPlace(), Place::Room);

    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string toMia = room.engine->offered().front();
    room.engine->reportScreen(true, toMia);
    room.model.watchScreen("mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.model.isWatching(); }));
    EXPECT_EQ(moves, 0);
    room.model.showScreenInOwnWindow();
    EXPECT_EQ(room.model.screenPlace(), Place::OwnWindow);
    EXPECT_EQ(moves, 1);
    room.model.showScreenInOwnWindow();
    EXPECT_EQ(moves, 1);
    room.model.switchFullScreen();
    EXPECT_EQ(room.model.screenPlace(), Place::FullScreen);
    room.model.switchFullScreen();
    EXPECT_EQ(room.model.screenPlace(), Place::OwnWindow);

    // It stays where it is without pictures, and goes with the watching.
    room.engine->reportScreen(false, toMia);
    ASSERT_TRUE(eventually([&] { return !room.model.isWatchedScreenOn(); }));
    EXPECT_EQ(room.model.screenPlace(), Place::OwnWindow);
    room.model.stopWatching();
    ASSERT_TRUE(eventually([&] { return !room.model.isWatching(); }));
    EXPECT_EQ(room.model.screenPlace(), Place::Room);
}

TEST(VoiceRoomModel, theRoomLeavesWhenTheModelGoes) {
    auto service = std::make_shared<FakeChatService>();
    service->setMembers({"alice", "mia"}, group);
    auto engine = std::make_shared<FakeCallEngine>();
    {
        VoiceRoomModel model(test::testAccount("alice"), service, engine);
        model.join(group);
        ASSERT_TRUE(eventually([&] { return model.joinedGroupId() == group; }));
    }
    EXPECT_TRUE(eventually([&] { return engine->stopCount() == 1; }));
    EXPECT_TRUE(eventually([&] { return service->openEventFeeds() == 0; }));
}

TEST(VoiceRoomModel, aJoinOnItsWayIsGivenUpWhenTheModelGoes) {
    auto service = std::make_shared<FakeChatService>();
    service->setMembers({"alice", "mia"}, group);
    auto engine = std::make_shared<FakeCallEngine>();
    test::Gate opening;
    opening.shut();
    engine->onStart([&] { opening.pass(); });
    {
        VoiceRoomModel model(test::testAccount("alice"), service, engine);
        model.join(group);
        EXPECT_TRUE(eventually([&] { return opening.holdsOne(); }));
    }
    opening.open();
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_TRUE(service->sentEvents().empty());
    EXPECT_EQ(engine->stopCount(), 1);
}

TEST(VoiceRoomModel, theSessionMakesOneOnlyWithAnEngine) {
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    int engines = 0;
    SessionModel withEngine([service] { return service; }, std::chrono::milliseconds(5), [&] {
        ++engines;
        return std::make_shared<FakeCallEngine>();
    });
    withEngine.load();
    ASSERT_TRUE(eventually([&] { return withEngine.phase() == KannuEnums::Phase::Ready; }));
    ASSERT_NE(withEngine.voiceRoom(), nullptr);
    EXPECT_EQ(withEngine.voiceRoom()->parent(), &withEngine);
    EXPECT_EQ(engines, 1);

    SessionModel withoutEngine([service] { return service; }, std::chrono::milliseconds(5));
    withoutEngine.load();
    ASSERT_TRUE(eventually([&] { return withoutEngine.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_EQ(withoutEngine.voiceRoom(), nullptr);
}

TEST(VoiceRoomModel, muteAndDeafenHoldBeforeAJoinAndUnmutingEndsBoth) {
    Room room;
    const auto isDeafened =
        shown(room.model, &VoiceRoomModel::isDeafened, &VoiceRoomModel::isDeafenedChanged);
    room.model.setDeafened(true);
    ASSERT_TRUE(eventually([&] { return *isDeafened; }));
    EXPECT_FALSE(room.model.isMuted());
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    EXPECT_TRUE(room.engine->isMuted());
    room.model.setMuted(true);
    room.model.setMuted(false);
    EXPECT_TRUE(eventually([&] {
        return !*isDeafened && !room.model.isMuted() && !room.engine->isMuted();
    }));

    // Each by how it stands, also twice before the event loop has run.
    room.model.switchMute();
    EXPECT_TRUE(eventually([&] { return room.model.isMuted(); }));
    room.model.switchDeafen();
    room.model.switchDeafen();
    room.model.switchDeafen();
    EXPECT_TRUE(eventually([&] { return *isDeafened; }));
    room.model.switchMute();
    EXPECT_TRUE(eventually([&] { return !*isDeafened && !room.model.isMuted(); }));
}

TEST(VoiceRoomModel, whoIsDeafenedIsShown) {
    Room room;
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    ASSERT_TRUE(eventually([&] { return room.model.participants()->count() == 1; }));
    const auto isDeafened = [&] {
        return room.model.participants()->index(0).data(ParticipantRows::IsDeafened).toBool();
    };
    EXPECT_FALSE(isDeafened());
    push(*room.service, CallSignal::here(true, 1), "mia", "00000000000000b0");
    EXPECT_TRUE(eventually(isDeafened));
    push(*room.service, CallSignal::here(false, 2), "mia", "00000000000000b0");
    EXPECT_TRUE(eventually([&] { return !isDeafened(); }));
}

TEST(VoiceRoomModel, itSaysHowTheCallIs) {
    using Connection = KannuEnums::RoomConnection;
    Room room;
    const auto shownConnection =
        shown(room.model, &VoiceRoomModel::connection, &VoiceRoomModel::connectionChanged);
    const auto becomes = [&](Connection connection) {
        return eventually([&] { return *shownConnection == connection; });
    };
    EXPECT_EQ(*shownConnection, Connection::Alone);
    room.model.join(group);
    ASSERT_TRUE(eventually([&] { return room.model.joinedGroupId() == group; }));
    push(*room.service, CallSignal::join(), "mia", "00000000000000b0");
    EXPECT_TRUE(becomes(Connection::Connecting));
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string link = room.engine->offered().front();
    room.engine->report(CallLinkState::connected, link);
    EXPECT_TRUE(becomes(Connection::Connected));
    room.engine->report(CallLinkState::failed, link);
    EXPECT_TRUE(becomes(Connection::ConnectingAgain));
    room.model.leave();
    EXPECT_TRUE(becomes(Connection::Alone));
}

}  // namespace
}  // namespace kannu::models
