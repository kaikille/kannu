#include <gtest/gtest.h>

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QTemporaryDir>
#include <QThreadPool>

#include "eventually.h"
#include "fake_audio_device_source.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/session_model.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeChatService;
using Phase = KannuEnums::Phase;

// A session of Alice's, with both kinds of room, over a service that every start gets again.
struct Device {
    std::unique_ptr<SessionModel> session() {
        return std::make_unique<SessionModel>(
            [this]() -> std::shared_ptr<ChatService> {
                ++starts;
                if (openingFails) throw Error(Error::Code::storageBusy, "busy");
                return service;
            },
            5ms, [] { return std::make_shared<test::FakeCallEngine>(); },
            [relay = std::make_shared<test::FakeGuestRelay>()](
                const Account& account, std::shared_ptr<ChatService> chats,
                std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(
                    std::make_shared<test::FakeCallEngine>(),
                    [relay] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            },
            &devices);
    }

    std::unique_ptr<SessionModel> ready() {
        service->setAccounts({test::testAccount("alice")});
        service->setMembers({"alice", "mia"}, "group");
        auto model = session();
        model->load();
        EXPECT_TRUE(eventually([&] { return model->phase() == Phase::Ready; }));
        return model;
    }

    std::atomic<int> starts = 0;
    std::atomic<bool> openingFails = false;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    QTemporaryDir folder;
    QString settingsFile = folder.filePath("settings.ini");
    std::shared_ptr<test::FakeAudioDeviceSource> source =
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"usb", "Alice's headset"}}, {}});
    AudioDevicesModel devices{source, settingsFile, 5ms};
};

TEST(SignOut, theRoomIsLeftFirstAndNothingOfTheAccountStays) {
    Device device;
    auto session = device.ready();
    QPointer<ChatListModel> chats = session->chatList();
    QPointer<ConversationModel> chat = session->conversation("group");
    QPointer<VoiceRoomModel> voice = session->voiceRoom();
    const std::weak_ptr<VoiceRoom> room = voice->room();
    voice->join("group");
    ASSERT_TRUE(eventually([&] { return voice->joinedGroupId() == "group"; }));

    std::atomic<bool> wasInARoom = true;
    std::atomic<bool> mayGoOn = false;
    device.service->onSignOut([&] {
        wasInARoom = room.lock()->state().joinedGroupId.has_value();
        while (!mayGoOn) std::this_thread::sleep_for(1ms);
    });
    session->signOut();
    EXPECT_EQ(session->phase(), Phase::SigningOut);
    EXPECT_EQ(session->chatList(), nullptr);
    EXPECT_EQ(session->conversation("group"), nullptr);
    EXPECT_EQ(session->newGroup(), nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_TRUE(!chats && !chat);
    EXPECT_TRUE(eventually([&] { return !wasInARoom; }));
    EXPECT_TRUE(session->isWorking());
    // A second press changes nothing.
    session->signOut();
    mayGoOn = true;

    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_EQ(device.service->signedOut(), std::vector<std::string>{"alice"});
    EXPECT_EQ(device.service->closeCount(), 1);
    EXPECT_EQ(device.starts, 2);
    EXPECT_EQ(session->accountId(), "");
    EXPECT_EQ(session->voiceRoom(), nullptr);
    EXPECT_EQ(session->guestRooms(), nullptr);
    EXPECT_EQ(session->chatList(), nullptr);
    EXPECT_FALSE(session->hasSignOutNotice());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_FALSE(voice);
    EXPECT_TRUE(eventually([&] { return room.expired(); }));
    EXPECT_TRUE(eventually([&] { return !device.service->unreadSignOut(); }));

    session->createAccount();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
    EXPECT_NE(session->voiceRoom(), nullptr);
}

TEST(SignOut, aGuestRoomIsLeftFirstToo) {
    Device device;
    auto session = device.ready();
    const std::shared_ptr<GuestRooms> rooms = session->guestRooms()->rooms();
    session->guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] { return session->guestRooms()->joinedGroupId() == "group"; }));
    std::atomic<bool> wasInARoom = true;
    device.service->onSignOut(
        [&] { wasInARoom = rooms->state().joinedGroupId.has_value(); });
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_FALSE(wasInARoom);
}

TEST(SignOut, aFailureWithTheAccountStillThereGoesBackToTheChats) {
    Device device;
    auto session = device.ready();
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
    EXPECT_EQ(session->error(), KannuEnums::ErrorCode::Other);
    EXPECT_EQ(session->accountId(), "alice");
    EXPECT_NE(session->voiceRoom(), nullptr);
    EXPECT_NE(session->chatList(), nullptr);
    EXPECT_EQ(device.starts, 1);
    EXPECT_FALSE(session->isWorking());
}

TEST(SignOut, whatWasNotDoneIsShownUntilItIsRead) {
    Device device;
    auto session = device.ready();
    SignOutResult result;
    result.groupsNotLeft = 2;
    result.isKeyPackageLeft = true;
    device.service->setSignOutResult(result);
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    ASSERT_TRUE(session->hasSignOutNotice());
    EXPECT_EQ(session->signOutNotice().groupsNotLeft, 2);
    EXPECT_TRUE(session->signOutNotice().isKeyPackageLeft);
    EXPECT_TRUE(session->signOutNotice().isRemoved);
    EXPECT_FALSE(session->isSignOutUnfinished());

    // The app ends before it was read.
    session = device.session();
    session->load();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_TRUE(session->hasSignOutNotice());
    session->signOutWasRead();
    EXPECT_FALSE(session->hasSignOutNotice());
    EXPECT_TRUE(eventually([&] { return !device.service->unreadSignOut(); }));
}

TEST(SignOut, whatWasNotDoneIsShownAlsoWhenTheStorageDoesNotOpenAgain) {
    Device device;
    auto session = device.ready();
    SignOutResult result;
    result.areDevicesNotReached = true;
    device.service->setSignOutResult(result);
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Unavailable; }));
    EXPECT_EQ(session->accountId(), "");
    EXPECT_TRUE(session->hasSignOutNotice());
    EXPECT_TRUE(session->signOutNotice().areDevicesNotReached);
}

TEST(SignOut, oneThatStoppedHalfwayIsOfferedAgain) {
    Device device;
    device.service->setUnreadSignOut(SignOutResult::interrupted());
    auto session = device.ready();
    EXPECT_TRUE(session->isSignOutUnfinished());
    EXPECT_FALSE(session->hasSignOutNotice());
    session->signOutWasRead();
    EXPECT_FALSE(session->isSignOutUnfinished());
    EXPECT_TRUE(eventually([&] { return !device.service->unreadSignOut(); }));

    device.service->setUnreadSignOut(SignOutResult::interrupted());
    session = device.session();
    session->load();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
    session->signOut();
    EXPECT_FALSE(session->isSignOutUnfinished());
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_FALSE(session->hasSignOutNotice());
}

TEST(SignOut, theSettingsFileGoesWithTheAccount) {
    Device device;
    auto session = device.ready();
    device.devices.setShown(true);
    ASSERT_TRUE(eventually([&] { return device.devices.microphones().size() == 2; }));
    device.devices.chooseMicrophone("usb");
    ASSERT_TRUE(eventually([&] { return device.devices.microphone() == "usb"; }));
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_TRUE(eventually([&] { return device.devices.microphone().isEmpty(); }));
    EXPECT_FALSE(QFile::exists(device.settingsFile));
}

TEST(SignOutModel, theQuestionNamesTheChatsWithoutAnotherAdmin) {
    auto service = std::make_shared<FakeChatService>();
    service->setOnlyAdminChats({.titles = {{ChatTitle::Kind::named, "Book club", {}}},
                                .isComplete = true});
    SignOutModel model(test::testAccount("alice"), service);
    EXPECT_FALSE(model.isChecked());
    ASSERT_TRUE(eventually([&] { return model.isChecked(); }));
    EXPECT_TRUE(model.isComplete());
    ASSERT_EQ(model.onlyAdminOf().size(), 1);
    EXPECT_EQ(model.onlyAdminOf().at(0).toMap().value("titleName").toString(), "Book club");
}

TEST(SignOutModel, chatsThatCannotBeReadAreSaidToBeUnchecked) {
    auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    SignOutModel model(test::testAccount("alice"), service);
    ASSERT_TRUE(eventually([&] { return model.isChecked(); }));
    EXPECT_FALSE(model.isComplete());
}

TEST(SecretKeyModel, theKeyIsShownWhenAskedForAndCopiedAsASecret) {
    auto service = std::make_shared<FakeChatService>();
    service->setSecretKey("nsec1alice");
    SecretKeyModel model(test::testAccount("alice"), service);
    EXPECT_EQ(model.secretKey(), "");
    QGuiApplication::clipboard()->setText("before");
    model.copy();
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "before");

    model.show();
    ASSERT_TRUE(eventually([&] { return model.secretKey() == "nsec1alice"; }));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "before");
    model.copy();
    const QString held = model.secretKey();
    model.hide();
    EXPECT_EQ(model.secretKey(), "");
    // What a view still holds of it is wiped, and what was copied is not.
    EXPECT_FALSE(held.contains("nsec1"));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "nsec1alice");
    EXPECT_EQ(QGuiApplication::clipboard()->mimeData()->data("x-kde-passwordManagerHint"),
              "secret");
}

TEST(SecretKeyModel, aKeyReadAfterItWasHiddenIsNotShown) {
    auto service = std::make_shared<FakeChatService>();
    SecretKeyModel model(test::testAccount("alice"), service);
    int changes = 0;
    QObject::connect(&model, &SecretKeyModel::secretKeyChanged, [&] { ++changes; });
    model.show();
    model.hide();
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    EXPECT_EQ(changes, 0);

    service->setFailure(Error(Error::Code::other, "no"));
    model.show();
    EXPECT_TRUE(eventually([&] { return model.error() == KannuEnums::ErrorCode::Other; }));
}

}  // namespace
}  // namespace kannu::models
