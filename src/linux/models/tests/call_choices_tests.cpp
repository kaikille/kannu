#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>
#include <thread>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "fake_talk_key.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/session_model.h"
#include "shared_call_engine.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeTalkKey;
using Key = KannuEnums::TalkKey;
using Testing = KannuEnums::MicrophoneTest;

struct Desk {
    std::unique_ptr<CallChoicesModel> model(std::chrono::milliseconds keepDelay = 5ms) {
        auto made = std::make_unique<FakeTalkKey>();
        key = made.get();
        return std::make_unique<CallChoicesModel>(std::move(made), file, keepDelay, [this] {
            return std::make_unique<test::SharedCallEngine>(testEngine);
        });
    }

    QTemporaryDir folder;
    const QString file = folder.filePath("Kannu/call-choices.ini");
    // Of the newest model.
    FakeTalkKey* key = nullptr;
    // Of its tests of the microphone.
    const std::shared_ptr<test::FakeCallEngine> testEngine =
        std::make_shared<test::FakeCallEngine>();
};

void settle() {
    QThread::msleep(20);
    QCoreApplication::processEvents();
}

// Longer than two looks at the microphone.
void settleLong() {
    for (int i = 0; i < 6; ++i) settle();
}

TEST(CallChoicesModel, whatIsChosenIsKeptForTheNextStart) {
    Desk desk;
    {
        auto model = desk.model();
        EXPECT_FALSE(model->isPushToTalk());
        EXPECT_TRUE(model->hasChimes());
        model->setVolume("mia", 140);
        model->setVolume("bob", 0);
        model->setPushToTalk(true);
        model->setChimes(false);
        EXPECT_FALSE(model->hasMuteKeys());
        model->setMuteKeys(true);
        model->choices()->setMuted(true);
        model->choices()->setDeafened(true);
        ASSERT_TRUE(eventually([&] { return model->isPushToTalk() && !model->hasChimes(); }));
        ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    }
    constexpr auto others = QFile::ReadGroup | QFile::ReadOther;
    EXPECT_FALSE(QFile::permissions(desk.file) & others);
    auto model = desk.model();
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_FALSE(model->hasChimes());
    EXPECT_TRUE(model->hasMuteKeys());
    EXPECT_TRUE(model->choices()->state().isMuted);
    EXPECT_TRUE(model->choices()->state().isDeafened);
    EXPECT_EQ(model->choices()->state().volumes,
              (std::map<std::string, int>{{"bob", 0}, {"mia", 140}}));

    model->setVolume("mia", CallChoices::normalVolume);
    model.reset();
    model = desk.model();
    EXPECT_EQ(model->choices()->state().volumes, (std::map<std::string, int>{{"bob", 0}}));
    EXPECT_FALSE(QFile::permissions(desk.file) & others);

    model->setMuteKeys(false);
    model.reset();
    EXPECT_FALSE(desk.model()->hasMuteKeys());
}

TEST(CallChoicesModel, whenAndHowTheOthersHearIsKeptForTheNextStart) {
    Desk desk;
    const auto choices = [](const CallChoicesModel& model) {
        return std::tuple(model.findsSpeech(), model.quietest(), model.releaseDelay(),
                          model.hasKeyDownSound(), model.hasKeyUpSound(), model.suppressesNoise());
    };
    const std::tuple untouched(true, 50, 200, true, true, true);
    const std::tuple chosen(false, 35, 1200, false, false, false);
    {
        auto model = desk.model();
        EXPECT_EQ(choices(*model), untouched);
        int changes = 0;
        QObject::connect(model.get(), &CallChoicesModel::changed, [&] { ++changes; });
        const std::vector<std::function<void()>> picks{
            [&] { model->setFindsSpeech(false); },   [&] { model->setQuietest(35); },
            [&] { model->setReleaseDelay(1200); },   [&] { model->setKeyDownSound(false); },
            [&] { model->setKeyUpSound(false); },    [&] { model->setSuppressesNoise(false); },
        };
        for (std::size_t i = 0; i < picks.size(); ++i) {
            picks[i]();
            EXPECT_TRUE(eventually([&] { return changes == int(i) + 1; })) << i;
        }
        EXPECT_EQ(choices(*model), chosen);
        // Nothing that the menu shows elsewhere.
        model->setVolume("mia", 140);
        model->choices()->setMuted(true);
        settle();
        EXPECT_EQ(changes, int(picks.size()));
    }
    EXPECT_EQ(choices(*desk.model()), chosen);
}

TEST(CallChoicesModel, aSliderOnItsWayIsWrittenOnce) {
    Desk desk;
    auto model = desk.model(1h);
    for (int percent = 100; percent <= 200; percent += 5) model->setVolume("mia", percent);
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
    model.reset();
    EXPECT_EQ(desk.model()->choices()->state().volume("mia"), 200);
}

TEST(CallChoicesModel, aHeldKeyIsNeitherKeptNorAReasonToWrite) {
    Desk desk;
    auto model = desk.model();
    model->setPushToTalk(true);
    ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    ASSERT_TRUE(QFile::remove(desk.file));
    model->setRoom([] { return MicrophoneLevel{}; });
    emit desk.key->pressed();
    settle();
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
    model.reset();
    EXPECT_FALSE(desk.model()->choices()->state().isKeyHeld);
}

TEST(CallChoicesModel, aTestIsNotKept) {
    Desk desk;
    auto model = desk.model();
    model->microphone()->startTest();
    ASSERT_TRUE(eventually([&] { return model->microphone()->test() == Testing::Waiting; }));
    ASSERT_TRUE(model->choices()->state().isTesting);
    settle();
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
    model.reset();
    EXPECT_EQ(desk.testEngine->stopCount(), 1);
    EXPECT_FALSE(desk.model()->choices()->state().isTesting);
}

TEST(MicrophoneModel, showsHowLoudItIsWhileTheMenuIsOpen) {
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    MicrophoneLevel level{62, false};
    int looks = 0;
    choices->setRoom([&] {
        ++looks;
        return level;
    });
    settleLong();
    EXPECT_EQ(looks, 0);
    EXPECT_EQ(microphone.loudness(), -1);

    microphone.setShown(true);
    EXPECT_EQ(microphone.loudness(), 62);
    EXPECT_FALSE(microphone.isSending());
    level = {30, true};
    EXPECT_TRUE(eventually([&] { return microphone.loudness() == 30 && microphone.isSending(); }));
    level = {};
    EXPECT_TRUE(eventually([&] { return microphone.loudness() == -1; }));
    level = {30, true};
    EXPECT_TRUE(eventually([&] { return microphone.loudness() == 30; }));

    choices->setRoom({});
    EXPECT_EQ(microphone.loudness(), -1);
    EXPECT_FALSE(microphone.isSending());
    choices->setRoom([&] {
        ++looks;
        return level;
    });
    EXPECT_EQ(microphone.loudness(), 30);
    microphone.setShown(false);
    EXPECT_EQ(microphone.loudness(), -1);
    looks = 0;
    settleLong();
    EXPECT_EQ(looks, 0);
}

TEST(MicrophoneModel, showsTheTestInPlaceOfTheRoomAndEndsItWithTheMenu) {
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    desk.testEngine->setOwnLoudness(44);
    choices->setRoom([] { return MicrophoneLevel{90, false}; });
    microphone.setShown(true);
    EXPECT_EQ(microphone.test(), Testing::Off);
    EXPECT_EQ(microphone.loudness(), 90);

    microphone.startTest();
    EXPECT_TRUE(eventually([&] { return microphone.test() == Testing::Waiting; }));
    EXPECT_TRUE(eventually([&] { return microphone.loudness() == 44 && microphone.isSending(); }));
    desk.testEngine->setSayBack(SayBack::keeping);
    EXPECT_TRUE(eventually([&] { return microphone.test() == Testing::Keeping; }));
    desk.testEngine->setSayBack(SayBack::playing);
    EXPECT_TRUE(eventually([&] { return microphone.test() == Testing::Playing; }));
    microphone.stopTest();
    EXPECT_TRUE(eventually([&] { return microphone.test() == Testing::Off; }));
    EXPECT_EQ(microphone.loudness(), 90);

    microphone.startTest();
    ASSERT_TRUE(eventually([&] { return choices->choices()->state().isTesting; }));
    microphone.setShown(false);
    EXPECT_TRUE(eventually([&] {
        return microphone.test() == Testing::Off && !choices->choices()->state().isTesting;
    }));
    EXPECT_EQ(desk.testEngine->stopCount(), 2);
}

TEST(MicrophoneModel, saysWhyATestDidNotStartUntilTheNextOrTheMenuCloses) {
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    microphone.setShown(true);
    desk.testEngine->setStartFailure(Error(Error::Code::microphoneUnavailable, "none"));
    const auto hasFailed = [&] {
        return microphone.error() == KannuEnums::ErrorCode::MicrophoneUnavailable;
    };
    microphone.startTest();
    EXPECT_TRUE(eventually(hasFailed));
    EXPECT_EQ(microphone.test(), Testing::Off);
    // The same once more is news again, also when it is over before the model hears that it began.
    microphone.startTest();
    EXPECT_FALSE(hasFailed());
    std::this_thread::sleep_for(100ms);
    EXPECT_TRUE(eventually(hasFailed));
    microphone.setShown(false);
    EXPECT_EQ(microphone.error(), KannuEnums::ErrorCode::None);

    microphone.setShown(true);
    desk.testEngine->setStartFailure({});
    microphone.startTest();
    EXPECT_TRUE(eventually([&] { return microphone.test() == Testing::Waiting; }));
    EXPECT_EQ(microphone.error(), KannuEnums::ErrorCode::None);
}

TEST(CallChoicesModel, theKeyIsListenedForOnlyWhereACallCanUseIt) {
    Desk desk;
    auto model = desk.model();
    model->setRoom([] { return MicrophoneLevel{}; });
    EXPECT_FALSE(desk.key->isListening);
    model->setPushToTalk(true);
    ASSERT_TRUE(eventually([&] { return desk.key->isListening; }));
    EXPECT_EQ(model->key(), Key::Ready);
    EXPECT_EQ(model->keyName(), "F8");

    emit desk.key->pressed();
    EXPECT_TRUE(model->choices()->state().isKeyHeld);
    emit desk.key->released();
    EXPECT_FALSE(model->choices()->state().isKeyHeld);

    // A key that is down as the person leaves tells no more of its end.
    emit desk.key->pressed();
    model->setRoom({});
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_FALSE(model->choices()->state().isKeyHeld);
    EXPECT_EQ(model->key(), Key::Off);

    model->setRoom([] { return MicrophoneLevel{}; });
    EXPECT_TRUE(desk.key->isListening);
    model->setPushToTalk(false);
    EXPECT_TRUE(eventually([&] { return !desk.key->isListening; }));
}

TEST(CallChoicesModel, whatTheDesktopSaysOfTheKeyIsShown) {
    Desk desk;
    auto model = desk.model();
    desk.key->isGiven = false;
    model->setPushToTalk(true);
    model->setRoom([] { return MicrophoneLevel{}; });
    EXPECT_TRUE(eventually([&] { return model->key() == Key::Asking; }));
    int changes = 0;
    QObject::connect(model.get(), &CallChoicesModel::keyChanged, [&] { ++changes; });
    desk.key->answer(TalkKey::Access::none, {}, true);
    EXPECT_EQ(model->key(), Key::None);
    EXPECT_TRUE(model->canChooseKey());
    model->chooseKey();
    EXPECT_EQ(desk.key->choosings, 1);
    desk.key->answer(TalkKey::Access::unavailable);
    EXPECT_EQ(model->key(), Key::Unavailable);
    EXPECT_FALSE(model->canChooseKey());
    EXPECT_EQ(changes, 2);
}

TEST(CallChoicesModel, theKeysForMuteAndDeafenWorkOnlyWhereACallCanUseThem) {
    Desk desk;
    auto model = desk.model();
    model->setMuteKeys(true);
    EXPECT_TRUE(model->hasMuteKeys());
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_EQ(model->muteKey(), Key::Off);
    model->setRoom([] { return MicrophoneLevel{}; });
    ASSERT_TRUE(desk.key->isListening);
    EXPECT_EQ(model->muteKey(), Key::Ready);
    EXPECT_EQ(model->muteKeyName(), "F9");
    EXPECT_EQ(model->deafenKey(), Key::Ready);
    EXPECT_EQ(model->deafenKeyName(), "F10");
    // Without push to talk nobody waits for its key.
    EXPECT_EQ(model->key(), Key::Off);

    emit desk.key->mutePressed();
    EXPECT_TRUE(model->choices()->state().isMuted);
    emit desk.key->deafenPressed();
    EXPECT_TRUE(model->choices()->state().isDeafened);
    emit desk.key->mutePressed();
    EXPECT_FALSE(model->choices()->state().isMicrophoneClosed());

    model->setPushToTalk(true);
    EXPECT_TRUE(eventually([&] { return model->key() == Key::Ready; }));
    EXPECT_EQ(model->muteKey(), Key::Ready);
    model->setMuteKeys(false);
    EXPECT_EQ(model->muteKey(), Key::Off);
    EXPECT_EQ(model->key(), Key::Ready);
    model->setMuteKeys(true);
    // One that is down is up once push to talk is off.
    emit desk.key->pressed();
    model->setPushToTalk(false);
    EXPECT_TRUE(eventually([&] { return model->key() == Key::Off; }));
    EXPECT_FALSE(model->choices()->state().isKeyHeld);
    EXPECT_EQ(model->muteKey(), Key::Ready);
    model->setRoom({});
    EXPECT_FALSE(desk.key->isListening);
}

// Both kinds of room of a session follow the one choice, and signing out forgets it.
TEST(CallChoicesModel, bothRoomsOfTheSessionFollowIt) {
    auto service = std::make_shared<test::FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    service->setMembers({"alice", "mia"}, "group");
    auto relay = std::make_shared<test::FakeGuestRelay>();
    Desk desk;
    auto model = desk.model();
    model->setPushToTalk(true);
    model->setMuteKeys(true);
    model->choices()->setDeafened(true);
    model->setVolume("mia", 60);
    ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    auto voiceEngine = std::make_shared<test::FakeCallEngine>();
    auto guestEngine = std::make_shared<test::FakeCallEngine>();
    voiceEngine->setOwnLoudness(41);
    guestEngine->setOwnLoudness(42);
    MicrophoneModel& microphone = *model->microphone();
    microphone.setShown(true);
    SessionModel session(
        [service] { return service; }, 5ms, [&] { return voiceEngine; },
        [&](const Account& account, std::shared_ptr<ChatService> chats,
            std::shared_ptr<VoiceRoom> voice) {
            auto call = std::make_shared<GuestRoomCall>(guestEngine, [relay] {
                return std::make_shared<test::FakeGuestRoomTransport>(relay);
            });
            return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                std::move(voice));
        },
        nullptr, model.get());
    EXPECT_EQ(session.callChoices(), model.get());
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_EQ(microphone.loudness(), -1);

    EXPECT_TRUE(eventually([&] {
        return session.voiceRoom()->isDeafened() && session.guestRooms()->isDeafened();
    }));
    session.voiceRoom()->setDeafened(false);
    EXPECT_TRUE(eventually([&] { return !session.guestRooms()->isDeafened(); }));
    session.voiceRoom()->setMuted(true);
    EXPECT_TRUE(eventually([&] { return session.guestRooms()->isMuted(); }));
    session.guestRooms()->setMuted(false);
    EXPECT_TRUE(eventually([&] { return !session.voiceRoom()->isMuted(); }));

    session.voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return desk.key->isListening; }));
    EXPECT_TRUE(eventually([&] {
        return session.voiceRoom()->talking() == KannuEnums::Talking::Closed;
    }));
    emit desk.key->pressed();
    EXPECT_TRUE(eventually([&] {
        return session.voiceRoom()->talking() == KannuEnums::Talking::Held;
    }));
    EXPECT_EQ(microphone.loudness(), 41);
    session.voiceRoom()->leave();
    ASSERT_TRUE(eventually([&] { return !desk.key->isListening; }));
    EXPECT_EQ(microphone.loudness(), -1);

    session.guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] { return desk.key->isListening; }));
    EXPECT_TRUE(eventually([&] {
        return session.guestRooms()->talking() == KannuEnums::Talking::Closed;
    }));
    emit desk.key->pressed();
    EXPECT_TRUE(eventually([&] {
        return session.guestRooms()->talking() == KannuEnums::Talking::Held;
    }));
    EXPECT_EQ(microphone.loudness(), 42);

    session.voiceRoom()->setDeafened(true);
    session.signOut();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_FALSE(model->isPushToTalk());
    EXPECT_FALSE(model->hasMuteKeys());
    EXPECT_FALSE(model->choices()->state().isDeafened);
    EXPECT_TRUE(model->choices()->state().volumes.empty());
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
}

TEST(CallChoicesModel, aStartWithNoAccountForgetsTheChoices) {
    Desk desk;
    auto model = desk.model();
    model->setVolume("mia", 60);
    ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    auto service = std::make_shared<test::FakeChatService>();
    SessionModel session([service] { return service; }, 5ms, {}, {}, nullptr, model.get());
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_TRUE(model->choices()->state().volumes.empty());
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
}

}  // namespace
}  // namespace kannu::models
