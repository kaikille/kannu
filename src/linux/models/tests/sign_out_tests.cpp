#include <gtest/gtest.h>

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QTemporaryDir>
#include <QThreadPool>

#include <atomic>
#include <new>
#include <string_view>

#include "eventually.h"
#include "fake_audio_device_source.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/session_model.h"

namespace {

// What no memory may hold as it is given back, and how often it did.
std::string_view soughtInFreedMemory;
std::atomic<int> foundInFreedMemory = 0;

}  // namespace

// A text's memory is given back here.
void operator delete(void* memory, std::size_t size) noexcept {
    if (memory && !soughtInFreedMemory.empty() &&
        std::string_view(static_cast<const char*>(memory), size)
            .find(soughtInFreedMemory) != std::string_view::npos)
        ++foundInFreedMemory;
    ::operator delete(memory);
}

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeChatService;
using CopiedKey = KannuEnums::CopiedKey;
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

TEST(SignOut, itIsMarkedBeforeTheRoomIsLeft) {
    Device device;
    auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    std::atomic<int> marked = 0, sent = 0;
    device.service->onSending([&] {
        ++sent;
        if (device.service->unreadSignOut() == SignOutResult::interrupted()) ++marked;
    });
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_GT(sent, 0);
    EXPECT_EQ(marked, sent);
}

TEST(SignOut, oneThatCannotBeMarkedChangesNothing) {
    Device device;
    auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    device.service->setSignOutFailure(Error(Error::Code::other, "full"), true);
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
    EXPECT_NE(session->error(), KannuEnums::ErrorCode::None);
    EXPECT_TRUE(session->voiceRoom()->room()->state().joinedGroupId);
    EXPECT_FALSE(device.service->unreadSignOut());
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

TEST(SignOut, whatWasReadWhileTheStorageWasClosedDoesNotComeBack) {
    for (const bool changes : {false, true}) {
        Device device;
        auto session = device.ready();
        SignOutResult result;
        result.isKeyPackageLeft = true;
        device.service->setSignOutResult(result);
        device.openingFails = true;
        session->signOut();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Unavailable; }));
        ASSERT_TRUE(session->hasSignOutNotice());
        session->signOutWasRead();
        EXPECT_FALSE(session->hasSignOutNotice());

        // The next start may find that a file was not deleted, which nobody has read yet.
        result.isRemoved = !changes;
        device.service->setUnreadSignOut(result);
        device.openingFails = false;
        session->load();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
        EXPECT_EQ(session->hasSignOutNotice(), changes);
        if (changes) session->signOutWasRead();
        EXPECT_TRUE(eventually([&] { return !device.service->unreadSignOut(); }));
    }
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

TEST(SignOut, theCopiedKeyIsTheLastOneUntilItIsRead) {
    enum class End { read, copiedOver, newAccount };
    for (const End end : {End::read, End::copiedOver, End::newAccount}) {
        SCOPED_TRACE(int(end));
        Device device;
        auto session = device.ready();
        auto* key = session->secretKey();
        key->show();
        ASSERT_TRUE(eventually([&] { return !key->secretKey().isEmpty(); }));
        EXPECT_EQ(session->copiedKey(), CopiedKey::None);
        key->copy();
        EXPECT_EQ(session->copiedKey(), CopiedKey::ThisAccount);
        EXPECT_FALSE(session->isKeyOnlyCopied()) << "the account still has it";

        // What the storage says once it is open again takes nothing back.
        session->signOut();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
        ASSERT_TRUE(eventually([&] { return !device.service->unreadSignOut(); }));
        EXPECT_TRUE(session->isKeyOnlyCopied());
        EXPECT_EQ(session->copiedKey(), CopiedKey::ThisAccount);
        EXPECT_FALSE(session->hasSignOutNotice());

        int changes = 0;
        QObject::connect(session.get(), &SessionModel::signOutChanged, [&] { ++changes; });
        if (end == End::read) session->signOutWasRead();
        else QGuiApplication::clipboard()->setText("something else");
        EXPECT_FALSE(session->isKeyOnlyCopied());
        EXPECT_GT(changes, 0);
        if (end != End::newAccount) continue;
        session->createAccount();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
        auto* next = session->secretKey();
        next->show();
        ASSERT_TRUE(eventually([&] { return !next->secretKey().isEmpty(); }));
        next->copy();
        EXPECT_EQ(session->copiedKey(), CopiedKey::ThisAccount);
        EXPECT_FALSE(session->isKeyOnlyCopied());
    }
}

TEST(SignOut, aKeyCopiedEarlierIsNotTheNextAccounts) {
    Device device;
    auto session = device.ready();
    const auto copyKey = [&] {
        auto* key = session->secretKey();
        key->show();
        ASSERT_TRUE(eventually([&] { return !key->secretKey().isEmpty(); }));
        key->copy();
        EXPECT_TRUE(key->isCopied());
    };
    const auto signOut = [&] {
        session->signOut();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    };
    const auto isReady = [&] { return session->phase() == Phase::Ready; };
    copyKey();
    signOut();
    std::vector<CopiedKey> said;
    QObject::connect(session.get(), &SessionModel::copiedKeyChanged,
                     [&] { said.push_back(session->copiedKey()); });
    session->signOutWasRead();
    EXPECT_EQ(said, std::vector{CopiedKey::EarlierAccount});
    EXPECT_FALSE(session->isKeyOnlyCopied());

    session->createAccount();
    ASSERT_TRUE(eventually(isReady));
    EXPECT_EQ(session->copiedKey(), CopiedKey::EarlierAccount);
    auto* key = session->secretKey();
    EXPECT_FALSE(key->isCopied());
    signOut();
    EXPECT_TRUE(session->isKeyOnlyCopied()) << "Kannu still holds the only copy of a key";
    EXPECT_EQ(session->copiedKey(), CopiedKey::EarlierAccount);
    session->signOutWasRead();

    // Another key takes its place on the clipboard.
    session->createAccount();
    ASSERT_TRUE(eventually(isReady));
    said.clear();
    copyKey();
    EXPECT_EQ(said, std::vector{CopiedKey::ThisAccount});
    signOut();
    EXPECT_EQ(session->copiedKey(), CopiedKey::ThisAccount);
    session->signOutWasRead();

    // The fake makes the same account again, which is as signing in with the pasted key.
    said.clear();
    session->createAccount();
    ASSERT_TRUE(eventually(isReady));
    EXPECT_EQ(said, std::vector{CopiedKey::ThisAccount});
    EXPECT_TRUE(session->secretKey()->isCopied());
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
    CopiedSecret copied;
    SecretKeyModel model(test::testAccount("alice"), service, &copied);
    EXPECT_EQ(model.secretKey(), "");
    QGuiApplication::clipboard()->setText("before");
    model.copy();
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "before");

    model.show();
    ASSERT_TRUE(eventually([&] { return model.secretKey() == "nsec1alice"; }));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "before");
    EXPECT_FALSE(model.isCopied());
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

TEST(CopiedSecret, itIsHeldUntilSomethingElseIsCopied) {
    CopiedSecret copied;
    int changes = 0;
    QObject::connect(&copied, &CopiedSecret::accountIdChanged, [&] { ++changes; });
    EXPECT_EQ(copied.accountId(), std::nullopt);
    copied.copy("nsec1alice", "alice");
    copied.copy("nsec1alice", "alice");
    EXPECT_EQ(copied.accountId(), "alice");
    EXPECT_EQ(changes, 1);
    // Also the same text from elsewhere, which outlives Kannu.
    QGuiApplication::clipboard()->setText("nsec1alice");
    EXPECT_EQ(copied.accountId(), std::nullopt);
    EXPECT_EQ(changes, 2);
    copied.copy("nsec1alice", "alice");
    copied.copy("nsec1mia", "mia");
    EXPECT_EQ(copied.accountId(), "mia");
    EXPECT_EQ(changes, 4);
    QGuiApplication::clipboard()->clear();
    EXPECT_EQ(copied.accountId(), std::nullopt);
}

TEST(SecretKeyModel, aKeyReadAfterItWasHiddenIsNotShown) {
    auto service = std::make_shared<FakeChatService>();
    CopiedSecret copied;
    SecretKeyModel model(test::testAccount("alice"), service, &copied);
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

TEST(SecretKeyModel, theKeyIsWipedFromTheMemoryItWasReadInto) {
    const std::string key = "nsec1akeythatnomemorymayholdasitisgivenback";
    auto service = std::make_shared<FakeChatService>();
    service->setSecretKey(key);
    CopiedSecret copied;
    soughtInFreedMemory = key;
    { const std::string proof = key; }
    EXPECT_EQ(foundInFreedMemory.exchange(0), 1) << "it is not looked for";
    for (const bool isGone : {false, true}) {
        SCOPED_TRACE(isGone);
        auto model = std::make_unique<SecretKeyModel>(test::testAccount("alice"), service, &copied);
        model->show();
        if (isGone) model.reset();
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        if (!isGone) EXPECT_EQ(model->secretKey(), QString::fromStdString(key));
        EXPECT_EQ(foundInFreedMemory.exchange(0), 0);
    }
    soughtInFreedMemory = {};
}

}  // namespace
}  // namespace kannu::models
