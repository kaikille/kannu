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
#include "gate.h"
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
            5ms, [this] { return voiceEngine = std::make_shared<test::FakeCallEngine>(); },
            [this](const Account& account, std::shared_ptr<ChatService> chats,
                   std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(
                    guestEngine,
                    [this] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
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
    std::shared_ptr<test::FakeGuestRelay> relay = std::make_shared<test::FakeGuestRelay>();
    std::shared_ptr<test::FakeCallEngine> guestEngine = std::make_shared<test::FakeCallEngine>();
    // Of the newest account.
    std::shared_ptr<test::FakeCallEngine> voiceEngine;
    QTemporaryDir folder;
    QString settingsFile = folder.filePath("settings.ini");
    std::shared_ptr<test::FakeAudioDeviceSource> source =
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"usb", "Alice's headset"}}, {}});
    AudioDevicesModel devices{source, settingsFile, 5ms};
};

// Whether signing out goes on with a new key.
bool hasNewKey(const SessionModel& session) {
    return eventually(
        [&] { return session.phase() == Phase::Ready && session.accountId() == "created"; });
}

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
    // With a new key the screens would be the next account's.
    device.service->setCreationFailure(Error(Error::Code::other, "no keyring"));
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

    EXPECT_EQ(session->error(), KannuEnums::ErrorCode::Other);
    device.service->setCreationFailure({});
    session->createAccount();
    ASSERT_TRUE(hasNewKey(*session));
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
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_FALSE(wasInARoom);
}

// Gives the application's thread pool this many threads, for as long as this is there.
struct Threads {
    explicit Threads(int count) { QThreadPool::globalInstance()->setMaxThreadCount(count); }
    ~Threads() { QThreadPool::globalInstance()->setMaxThreadCount(usual); }
    const int usual = QThreadPool::globalInstance()->maxThreadCount();
};

void hold(test::Gate& gate) {
    QThreadPool::globalInstance()->start([&gate] { gate.pass(); });
}

// Whether the account goes while a room's call is held.
bool goesMeanwhile(Device& device) {
    for (int i = 0; i < 20 && device.service->signedOut().empty(); ++i) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    return !device.service->signedOut().empty();
}

TEST(SignOut, aRoomWhoseEventIsBeingSentIsWaitedFor) {
    for (const bool isGuestRoom : {false, true})
        for (const bool isRefused : {false, true}) {
            SCOPED_TRACE(std::string(isGuestRoom ? "a guest room" : "a voice room") +
                         (isRefused ? ", its leave refused" : ""));
            Device device;
            auto session = device.ready();
            test::Gate sending;
            sending.shut();
            std::atomic<int> sent = 0;
            // The first event alone is held, not what takes it back.
            device.service->onSending([&] {
                if (++sent == 1) return sending.pass();
                if (isRefused) throw Error(Error::Code::other, "no");
            });
            if (isGuestRoom)
                session->guestRooms()->make("group");
            else
                session->voiceRoom()->join("group");
            ASSERT_TRUE(eventually([&] { return sending.holdsOne(); }));
            session->signOut();
            EXPECT_TRUE(eventually([&] { return sent == 2; }));
            EXPECT_FALSE(goesMeanwhile(device));
            EXPECT_EQ(session->phase(), Phase::SigningOut);
            sending.open();
            ASSERT_TRUE(hasNewKey(*session));
            EXPECT_EQ(device.service->signedOut(), std::vector<std::string>{"alice"});
            EXPECT_EQ(sent, 2);
        }
}

// A guest can be in the room and hear, whether or not a relay has taken the join yet.
TEST(SignOut, aGuestRoomWhoseJoinWaitsForItsRelayIsSilentAtOnce) {
    Device device;
    auto session = device.ready();
    device.relay->setHolds(true);
    session->guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] {
        return device.guestEngine->startCount() == 1 && device.relay->waitingCount() == 1;
    }));
    int stops = 0;
    device.service->onSignOut([&] { stops = device.guestEngine->stopCount(); });
    session->signOut();
    EXPECT_TRUE(eventually([&] { return device.guestEngine->stopCount() == 1; }));
    EXPECT_FALSE(goesMeanwhile(device));
    device.relay->setHolds(false);
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_GE(stops, 1);
    EXPECT_EQ(device.guestEngine->startCount(), 1);
    EXPECT_EQ(device.relay->subscriberCount(), 0);
}

TEST(SignOut, aRoomWithoutAThreadYetIsWaitedForToo) {
    for (const bool isGuestRoom : {false, true}) {
        SCOPED_TRACE(isGuestRoom ? "a guest room" : "a voice room");
        Device device;
        auto session = device.ready();
        test::Gate first, second, entering;
        for (test::Gate* gate : {&first, &second, &entering}) gate->shut();
        const auto enter = [&] { entering.pass(); };
        isGuestRoom ? device.guestEngine->onStart(enter) : device.service->onMembers(enter);
        const Threads two(2);
        hold(first);
        hold(second);
        if (isGuestRoom)
            session->guestRooms()->make("group");
        else
            session->voiceRoom()->join("group");
        session->signOut();
        first.open();
        ASSERT_TRUE(eventually([&] { return entering.holdsOne(); }));
        second.open();
        EXPECT_FALSE(goesMeanwhile(device));
        entering.open();
        ASSERT_TRUE(hasNewKey(*session));
        EXPECT_TRUE(device.service->sentEvents().empty()) << "it was joined after its leave";
    }
}

TEST(SignOut, aJoinIsNotSentWhileTheRoomBeforeItIsLeft) {
    Device device;
    auto session = device.ready();
    const std::shared_ptr<VoiceRoom> voice = session->voiceRoom()->room();
    session->guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] {
        return session->guestRooms()->joinedGroupId() == "group" &&
               !session->guestRooms()->isWorking();
    }));
    test::Gate asking;
    asking.shut();
    device.service->onMembers([&] { asking.pass(); });
    device.relay->setHolds(true);
    session->voiceRoom()->join("group");
    ASSERT_TRUE(eventually(
        [&] { return asking.holdsOne() && device.relay->waitingCount() == 1; }));
    session->signOut();
    // The guest room's leave waits for its relay, and the join is given up already.
    EXPECT_TRUE(eventually([&] { return !voice->state().isJoining; }));
    asking.open();
    EXPECT_FALSE(goesMeanwhile(device));
    device.relay->setHolds(false);
    ASSERT_TRUE(hasNewKey(*session));
    for (const auto& event : device.service->sentEvents())
        EXPECT_NE(event.kind, CallSignal::join().kind());
}

TEST(SignOut, noRoomIsHeardWhileTheOneBeforeItStillWaitsForItsRelays) {
    for (const bool toGuestRoom : {false, true})
        for (const bool isJoined : {true, false}) {
            SCOPED_TRACE(std::string(toGuestRoom ? "into a guest room" : "into a voice room") +
                         (isJoined ? "" : ", its join held"));
            Device device;
            auto session = device.ready();
            const auto voice = session->voiceRoom()->room();
            const auto guests = session->guestRooms()->rooms()->room();
            const auto enter = [&](bool isGuestRoom) {
                if (isGuestRoom)
                    session->guestRooms()->make("group");
                else
                    session->voiceRoom()->join("group");
            };
            const auto isIn = [&](bool isGuestRoom, bool isJoining) {
                if (isGuestRoom) {
                    const auto state = guests->state();
                    return state.room && state.isJoining == isJoining;
                }
                const auto state = voice->state();
                return state.joinedGroupId && state.isJoining == isJoining;
            };
            // Holds what is sent to the group, and to the guests.
            test::Gate group;
            device.service->onSending([&] { group.pass(); });
            const auto hold = [&](bool isGuestRoom) {
                isGuestRoom ? device.relay->setHolds(true) : group.shut();
            };
            enter(!toGuestRoom);
            ASSERT_TRUE(eventually([&] {
                return isIn(!toGuestRoom, false) && !session->guestRooms()->isWorking();
            }));

            hold(!toGuestRoom);
            if (!isJoined) hold(toGuestRoom);
            enter(toGuestRoom);
            ASSERT_TRUE(eventually([&] {
                return isIn(toGuestRoom, !isJoined) &&
                       (toGuestRoom ? group.holdsOne() : device.relay->waitingCount() > 0);
            }));
            const auto& engine = toGuestRoom ? device.guestEngine : device.voiceEngine;
            EXPECT_EQ(engine->startCount(), 1);
            EXPECT_EQ(engine->stopCount(), 0);
            session->signOut();
            EXPECT_TRUE(eventually([&] { return engine->stopCount() == 1; }));
            EXPECT_FALSE(goesMeanwhile(device));
            group.open();
            device.relay->setHolds(false);
            ASSERT_TRUE(hasNewKey(*session));
        }
}

// The voice room's leave is still being sent as telling the group that the guest room closed fails.
TEST(SignOut, aRoomThatCannotBeLeftHidesNoOtherLeave) {
    Device device;
    auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    test::Gate leaving, entering;
    leaving.shut();
    entering.shut();
    device.service->onSending([&] { leaving.pass(); });
    device.guestEngine->onStart([&] { entering.pass(); });
    session->guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] { return leaving.holdsOne() && entering.holdsOne(); }));
    std::atomic<int> refused = 0;
    device.service->onSending([&] {
        if (++refused > 1) throw Error(Error::Code::other, "no");
    });
    entering.open();
    ASSERT_TRUE(eventually([&] {
        return session->guestRooms()->joinedGroupId() == "group" &&
               !session->guestRooms()->isWorking();
    }));
    session->signOut();
    EXPECT_TRUE(eventually([&] { return refused == 2; }));
    EXPECT_FALSE(goesMeanwhile(device));
    leaving.open();
    EXPECT_TRUE(hasNewKey(*session));
}

TEST(SignOut, waitingForAJoinTakesNoThreadFromIt) {
    Device device;
    auto session = device.ready();
    test::Gate busy;
    busy.shut();
    const Threads one(1);
    hold(busy);
    const std::shared_ptr<VoiceRoom> voice = session->voiceRoom()->room();
    const std::shared_ptr<GuestRooms> guests = session->guestRooms()->rooms();
    session->voiceRoom()->join("group");
    session->guestRooms()->make("group");
    session->signOut();
    busy.open();
    EXPECT_TRUE(hasNewKey(*session));
    EXPECT_FALSE(voice->state().joinedGroupId);
    EXPECT_FALSE(guests->state().joinedGroupId);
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
    ASSERT_TRUE(hasNewKey(*session));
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
    // Nor does a clipboard that changes later make a key.
    auto* key = session->secretKey();
    key->show();
    ASSERT_TRUE(eventually([&] { return !key->secretKey().isEmpty(); }));
    key->copy();
    EXPECT_EQ(session->phase(), Phase::Ready);
    EXPECT_FALSE(session->isWorking());
    EXPECT_EQ(device.service->creations(), 0);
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
    EXPECT_EQ(session->phase(), Phase::Welcome) << "another key may have been to follow";
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(SignOut, whatWasNotDoneIsReadBeforeTheNewKey) {
    Device device;
    auto session = device.ready();
    SignOutResult result;
    result.groupsNotLeft = 1;
    device.service->setSignOutResult(result);
    session->signOut();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    ASSERT_TRUE(session->hasSignOutNotice());
    EXPECT_FALSE(session->isWorking());
    EXPECT_EQ(device.service->creations(), 0);
    session->signOutWasRead();
    EXPECT_FALSE(session->hasSignOutNotice());
    EXPECT_EQ(session->phase(), Phase::Loading);
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_EQ(device.service->creations(), 1);
}

TEST(SignOut, noKeyIsMadeOverWhatIsLeftOfTheAccount) {
    for (const bool isReadMeanwhile : {false, true}) {
        SCOPED_TRACE(isReadMeanwhile);
        Device device;
        auto session = device.ready();
        SignOutResult result;
        result.isRemoved = false;
        device.service->setSignOutResult(result);
        device.openingFails = isReadMeanwhile;
        session->signOut();
        const Phase next = isReadMeanwhile ? Phase::Unavailable : Phase::Welcome;
        ASSERT_TRUE(eventually([&] { return session->phase() == next; }));
        ASSERT_TRUE(session->hasSignOutNotice());
        session->signOutWasRead();
        EXPECT_FALSE(session->hasSignOutNotice());
        device.openingFails = false;
        session->load();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
        EXPECT_FALSE(session->isWorking());
        EXPECT_EQ(device.service->creations(), 0);
    }
}

TEST(SignOut, aWindowThatClosesGetsNoNewKey) {
    for (const bool hasNotice : {false, true}) {
        SCOPED_TRACE(hasNotice);
        Device device;
        auto session = device.ready();
        SignOutResult result;
        result.groupsNotLeft = hasNotice;
        device.service->setSignOutResult(result);
        session->signOut();
        session->closeOnceSignedOut();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
        EXPECT_EQ(session->hasSignOutNotice(), hasNotice);
        session->signOutWasRead();
        EXPECT_EQ(session->phase(), Phase::Welcome);
        EXPECT_FALSE(session->isWorking());
        EXPECT_EQ(device.service->creations(), 0);
    }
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
        const Phase next = changes ? Phase::Welcome : Phase::Ready;
        ASSERT_TRUE(eventually([&] { return session->phase() == next; }));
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
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_FALSE(session->hasSignOutNotice());
}

TEST(SignOut, theCopiedKeyIsTheLastOneUntilItIsRead) {
    for (const bool isCopiedOver : {false, true}) {
        SCOPED_TRACE(isCopiedOver);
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
        EXPECT_EQ(device.service->creations(), 0);

        int changes = 0;
        QObject::connect(session.get(), &SessionModel::signOutChanged, [&] { ++changes; });
        if (isCopiedOver) QGuiApplication::clipboard()->setText("something else");
        else session->signOutWasRead();
        EXPECT_FALSE(session->isKeyOnlyCopied());
        EXPECT_GT(changes, 0);
        ASSERT_TRUE(hasNewKey(*session));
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
    copyKey();
    signOut();
    std::vector<CopiedKey> said;
    QObject::connect(session.get(), &SessionModel::copiedKeyChanged,
                     [&] { said.push_back(session->copiedKey()); });
    session->signOutWasRead();
    EXPECT_EQ(said, std::vector{CopiedKey::EarlierAccount});
    EXPECT_FALSE(session->isKeyOnlyCopied());
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_EQ(session->copiedKey(), CopiedKey::EarlierAccount);
    auto* key = session->secretKey();
    EXPECT_FALSE(key->isCopied());
    signOut();
    EXPECT_TRUE(session->isKeyOnlyCopied()) << "Kannu still holds the only copy of a key";
    EXPECT_EQ(session->copiedKey(), CopiedKey::EarlierAccount);
    session->signOutWasRead();

    // Another key takes its place on the clipboard.
    ASSERT_TRUE(hasNewKey(*session));
    said.clear();
    copyKey();
    EXPECT_EQ(said, std::vector{CopiedKey::ThisAccount});
    signOut();
    EXPECT_EQ(session->copiedKey(), CopiedKey::ThisAccount);
    session->signOutWasRead();

    // The fake makes the same account again, which is as signing in with the pasted key.
    said.clear();
    ASSERT_TRUE(hasNewKey(*session));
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
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_TRUE(eventually([&] { return device.devices.microphone().isEmpty(); }));
    EXPECT_FALSE(QFile::exists(device.settingsFile));
}

const QString otherKey = "nsec1other";

// Through the question, as a person does.
void useOtherKey(SessionModel& session, const QString& key = otherKey) {
    auto* question = session.signOutQuestion();
    auto isAccepted = std::make_shared<bool>(false);
    QObject::connect(question, &SignOutModel::otherKeyAccepted, [=] { *isAccepted = true; });
    question->checkOtherKey(key);
    ASSERT_TRUE(eventually([&] { return *isAccepted; }));
    session.useOtherKey();
    EXPECT_EQ(session.phase(), Phase::SigningOut);
}

TEST(OtherKey, oneThatCannotBeUsedDeletesNothing) {
    Device device;
    device.service->setSecretKey("nsec1alices");
    auto session = device.ready();
    auto* question = session->signOutQuestion();
    QObject::connect(question, &SignOutModel::otherKeyAccepted, [] { ADD_FAILURE(); });
    using Code = KannuEnums::ErrorCode;
    for (const auto& [key, code] : {std::pair("npub1mia", Code::InvalidSecretKey),
                                    std::pair(" nsec1alices ", Code::AccountAlreadyOnDevice)}) {
        SCOPED_TRACE(key);
        question->checkOtherKey(key);
        EXPECT_EQ(question->error(), Code::None);
        EXPECT_TRUE(question->isCheckingKey());
        ASSERT_TRUE(eventually([&] { return !question->isCheckingKey(); }));
        EXPECT_EQ(question->error(), code);
        session->useOtherKey();
        EXPECT_EQ(session->phase(), Phase::Ready);
    }
    EXPECT_TRUE(device.service->signedOut().empty());
}

TEST(OtherKey, itSignsInOnceTheAccountIsGone) {
    Device device;
    auto session = device.ready();
    test::Gate signingIn;
    signingIn.shut();
    device.service->onSignIn([&] { signingIn.pass(); });
    useOtherKey(*session);
    ASSERT_TRUE(eventually([&] { return signingIn.holdsOne(); }));
    EXPECT_EQ(device.service->signedOut(), std::vector<std::string>{"alice"});
    EXPECT_EQ(device.starts, 2);
    EXPECT_TRUE(device.service->unreadSignOut()) << "a start now would make a new key";
    QCoreApplication::processEvents();
    EXPECT_EQ(session->phase(), Phase::SigningOut) << "the welcome screen shows meanwhile";
    signingIn.open();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::SigningIn; }));
    EXPECT_NE(session->signIn(), nullptr);
    EXPECT_EQ(device.service->signIns(), 1);
    EXPECT_EQ(device.service->creations(), 0);
    EXPECT_FALSE(device.service->unreadSignOut());
}

TEST(OtherKey, whatWasNotDoneIsReadBeforeTheSignIn) {
    Device device;
    auto session = device.ready();
    SignOutResult result;
    result.groupsNotLeft = 1;
    device.service->setSignOutResult(result);
    std::atomic<bool> isMarked = false;
    device.service->onSignIn([&] { isMarked = device.service->unreadSignOut().has_value(); });
    useOtherKey(*session);
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    ASSERT_TRUE(session->hasSignOutNotice());
    EXPECT_EQ(session->signOutNotice().groupsNotLeft, 1);
    EXPECT_FALSE(session->isWorking());
    EXPECT_EQ(device.service->signIns(), 0);
    session->signOutWasRead();
    EXPECT_FALSE(session->hasSignOutNotice());
    EXPECT_EQ(session->phase(), Phase::Loading);
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::SigningIn; }));
    EXPECT_TRUE(isMarked) << "a start before the sign-in would make a new key";
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(OtherKey, theCopiedKeyIsTakenCareOfBeforeTheSignIn) {
    for (const bool isCopiedOver : {false, true}) {
        SCOPED_TRACE(isCopiedOver);
        Device device;
        auto session = device.ready();
        auto* key = session->secretKey();
        key->show();
        ASSERT_TRUE(eventually([&] { return !key->secretKey().isEmpty(); }));
        key->copy();
        useOtherKey(*session);
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
        EXPECT_TRUE(session->isKeyOnlyCopied());
        EXPECT_EQ(device.service->signIns(), 0);
        if (isCopiedOver) QGuiApplication::clipboard()->setText("something else");
        else session->signOutWasRead();
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::SigningIn; }));
        EXPECT_EQ(device.service->signIns(), 1);
    }
}

TEST(OtherKey, aFailedSignOutForgetsIt) {
    Device device;
    auto session = device.ready();
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    useOtherKey(*session);
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Ready; }));
    EXPECT_EQ(session->accountId(), "alice");
    device.service->setSignOutFailure(std::nullopt);
    session->signOut();
    ASSERT_TRUE(hasNewKey(*session));
    EXPECT_EQ(device.service->signIns(), 0);
}

TEST(OtherKey, aFailedSignInMakesNoNewKey) {
    Device device;
    auto session = device.ready();
    device.service->setSignInFailure(Error(Error::Code::other, "no"));
    useOtherKey(*session);
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_EQ(session->error(), KannuEnums::ErrorCode::Other);
    EXPECT_FALSE(session->isWorking());

    session = device.session();
    session->load();
    ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Welcome; }));
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(OtherKey, itWaitsForTheStorageToOpen) {
    for (const bool isAccountStillThere : {false, true}) {
        SCOPED_TRACE(isAccountStillThere);
        Device device;
        auto session = device.ready();
        device.openingFails = true;
        useOtherKey(*session);
        ASSERT_TRUE(eventually([&] { return session->phase() == Phase::Unavailable; }));
        if (isAccountStillThere) {
            device.service->setAccounts({test::testAccount("alice")});
            device.service->setUnreadSignOut(SignOutResult::interrupted());
        }
        device.openingFails = false;
        session->load();
        const Phase next = isAccountStillThere ? Phase::Ready : Phase::SigningIn;
        ASSERT_TRUE(eventually([&] { return session->phase() == next; }));
        EXPECT_EQ(session->isSignOutUnfinished(), isAccountStillThere);
        if (!isAccountStillThere) continue;
        session->signOut();
        ASSERT_TRUE(hasNewKey(*session));
        EXPECT_EQ(device.service->signIns(), 0);
    }
}

TEST(OtherKey, itIsWipedFromTheMemoryItWasKeptIn) {
    const std::string key = "nsec1anotherkeythatnomemorymayholdasitisgivenback";
    enum class End { signedIn, refused, forgotten };
    for (const End end : {End::signedIn, End::refused, End::forgotten}) {
        SCOPED_TRACE(int(end));
        Device device;
        auto session = device.ready();
        soughtInFreedMemory = key;
        foundInFreedMemory = 0;
        if (end == End::refused) {
            device.service->setFailure(Error(Error::Code::other, "no"));
            auto* question = session->signOutQuestion();
            question->checkOtherKey(QString::fromStdString(key));
            ASSERT_TRUE(eventually([&] { return !question->isCheckingKey(); }));
            EXPECT_NE(question->error(), KannuEnums::ErrorCode::None);
        } else {
            if (end == End::forgotten)
                device.service->setSignOutFailure(Error(Error::Code::other, "no"));
            useOtherKey(*session, QString::fromStdString(key));
            const Phase last = end == End::forgotten ? Phase::Ready : Phase::SigningIn;
            ASSERT_TRUE(eventually([&] { return session->phase() == last; }));
        }
        session.reset();
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        soughtInFreedMemory = {};
        EXPECT_EQ(foundInFreedMemory.exchange(0), 0);
    }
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
