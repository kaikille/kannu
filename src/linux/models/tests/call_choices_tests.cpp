#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "fake_talk_key.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/session_model.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeTalkKey;
using Key = KannuEnums::TalkKey;

struct Desk {
    std::unique_ptr<CallChoicesModel> model(std::chrono::milliseconds keepDelay = 5ms) {
        auto made = std::make_unique<FakeTalkKey>();
        key = made.get();
        return std::make_unique<CallChoicesModel>(std::move(made), file, keepDelay);
    }

    QTemporaryDir folder;
    const QString file = folder.filePath("Kannu/call-choices.ini");
    // Of the newest model.
    FakeTalkKey* key = nullptr;
};

void settle() {
    QThread::msleep(20);
    QCoreApplication::processEvents();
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
        ASSERT_TRUE(eventually([&] { return model->isPushToTalk() && !model->hasChimes(); }));
        ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    }
    constexpr auto others = QFile::ReadGroup | QFile::ReadOther;
    EXPECT_FALSE(QFile::permissions(desk.file) & others);
    auto model = desk.model();
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_FALSE(model->hasChimes());
    EXPECT_EQ(model->choices()->state().volumes,
              (std::map<std::string, int>{{"bob", 0}, {"mia", 140}}));

    model->setVolume("mia", CallChoices::normalVolume);
    model.reset();
    EXPECT_EQ(desk.model()->choices()->state().volumes, (std::map<std::string, int>{{"bob", 0}}));
    EXPECT_FALSE(QFile::permissions(desk.file) & others);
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
    model->setInCall(true);
    emit desk.key->pressed();
    settle();
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
    model.reset();
    EXPECT_FALSE(desk.model()->choices()->state().isKeyHeld);
}

TEST(CallChoicesModel, theKeyIsListenedForOnlyWhereACallCanUseIt) {
    Desk desk;
    auto model = desk.model();
    model->setInCall(true);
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
    model->setInCall(false);
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_FALSE(model->choices()->state().isKeyHeld);
    EXPECT_EQ(model->key(), Key::Off);

    model->setInCall(true);
    EXPECT_TRUE(desk.key->isListening);
    model->setPushToTalk(false);
    EXPECT_TRUE(eventually([&] { return !desk.key->isListening; }));
}

TEST(CallChoicesModel, whatTheDesktopSaysOfTheKeyIsShown) {
    Desk desk;
    auto model = desk.model();
    desk.key->isGiven = false;
    model->setPushToTalk(true);
    model->setInCall(true);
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

// Both kinds of room of a session follow the one choice, and signing out forgets it.
TEST(CallChoicesModel, bothRoomsOfTheSessionFollowIt) {
    auto service = std::make_shared<test::FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    service->setMembers({"alice", "mia"}, "group");
    auto relay = std::make_shared<test::FakeGuestRelay>();
    Desk desk;
    auto model = desk.model();
    model->setPushToTalk(true);
    model->setVolume("mia", 60);
    ASSERT_TRUE(eventually([&] { return QFile::exists(desk.file); }));
    SessionModel session(
        [service] { return service; }, 5ms, [] { return std::make_shared<test::FakeCallEngine>(); },
        [relay](const Account& account, std::shared_ptr<ChatService> chats,
                std::shared_ptr<VoiceRoom> voice) {
            auto call = std::make_shared<GuestRoomCall>(
                std::make_shared<test::FakeCallEngine>(),
                [relay] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
            return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                std::move(voice));
        },
        nullptr, model.get());
    EXPECT_EQ(session.callChoices(), model.get());
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_FALSE(desk.key->isListening);

    session.voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return desk.key->isListening; }));
    EXPECT_TRUE(eventually([&] {
        return session.voiceRoom()->talking() == KannuEnums::Talking::Closed;
    }));
    emit desk.key->pressed();
    EXPECT_TRUE(eventually([&] {
        return session.voiceRoom()->talking() == KannuEnums::Talking::Held;
    }));
    session.voiceRoom()->leave();
    ASSERT_TRUE(eventually([&] { return !desk.key->isListening; }));

    session.guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] { return desk.key->isListening; }));
    EXPECT_TRUE(eventually([&] {
        return session.guestRooms()->talking() == KannuEnums::Talking::Closed;
    }));
    emit desk.key->pressed();
    EXPECT_TRUE(eventually([&] {
        return session.guestRooms()->talking() == KannuEnums::Talking::Held;
    }));

    session.signOut();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Welcome; }));
    EXPECT_FALSE(desk.key->isListening);
    EXPECT_FALSE(model->isPushToTalk());
    EXPECT_TRUE(model->choices()->state().volumes.empty());
    settle();
    EXPECT_FALSE(QFile::exists(desk.file));
}

}  // namespace
}  // namespace kannu::models
