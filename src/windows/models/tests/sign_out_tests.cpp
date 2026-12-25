#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <new>
#include <string_view>
#include <thread>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "gate.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/win/session_model.h"
#include "test_dispatcher.h"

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

namespace kannu::win {
namespace {

using kannu::test::FakeChatService;
using kannu::test::Gate;
using kannu::test::testAccount;
using test::TestDispatcher;

// A session of Alice's, with both kinds of room, over a service that every start gets again.
struct Device {
    // A test that fails leaves its gates shut.
    ~Device() {
        opening.open();
        leaving.open();
        dispatcher.finish();
    }

    std::unique_ptr<SessionModel> session() {
        return std::make_unique<SessionModel>(
            dispatcher,
            [this]() -> std::shared_ptr<ChatService> {
                ++starts;
                opening.pass();
                if (openingFails) throw Error(openingError, "broken");
                return service;
            },
            timing,
            [] { return std::make_shared<kannu::test::FakeCallEngine>(); },
            [relay = std::make_shared<kannu::test::FakeGuestRelay>()](
                const Account& account, std::shared_ptr<ChatService> chats,
                std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(
                    std::make_shared<kannu::test::FakeCallEngine>(), [relay] {
                        return std::make_shared<kannu::test::FakeGuestRoomTransport>(relay);
                    });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            });
    }

    std::unique_ptr<SessionModel> ready() {
        service->setAccounts({testAccount("alice")});
        service->setMembers({"alice", "mia"}, "group");
        auto model = session();
        model->load();
        EXPECT_TRUE(reaches(*model, Phase::ready));
        return model;
    }

    bool reaches(const SessionModel& model, Phase phase) {
        return dispatcher.eventually([&] { return model.phase() == phase; });
    }

    // Whether signing out goes on with a new key.
    bool hasNewKey(const SessionModel& model) {
        return dispatcher.eventually([&] {
            return model.phase() == Phase::ready && model.account()->id == "created";
        });
    }

    // How often the group was told of something.
    long told(std::uint64_t kind) {
        const auto sent = service->sentEvents();
        return std::count_if(sent.begin(), sent.end(),
                             [&](const auto& event) { return event.kind == kind; });
    }

    // As eventually, with the app's thread waiting meanwhile.
    static bool meanwhile(const std::function<bool()>& condition) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!condition()) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

    SessionTiming timing{std::chrono::milliseconds(5), std::chrono::milliseconds(5),
                         std::chrono::milliseconds(100)};
    Gate opening;
    Gate leaving;
    TestDispatcher dispatcher;
    std::atomic<int> starts = 0;
    std::atomic<bool> openingFails = false;
    Error::Code openingError = Error::Code::other;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
};

TEST(SignOut, theRoomIsLeftFirstAndNothingOfTheAccountStays) {
    Device device;
    const auto session = device.ready();
    const std::weak_ptr<VoiceRoom> room = session->voiceRoom()->room();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(device.dispatcher.eventually(
        [&] { return session->voiceRoom()->joinedGroupId() == "group"; }));

    std::atomic<bool> wasInARoom = true;
    std::atomic<bool> mayGoOn = false;
    device.service->onSignOut([&] {
        wasInARoom = room.lock()->state().joinedGroupId.has_value();
        while (!mayGoOn) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    session->signOut();
    EXPECT_EQ(session->phase(), Phase::signingOut);
    EXPECT_EQ(session->chatList(), nullptr);
    EXPECT_EQ(session->conversation("group"), nullptr);
    EXPECT_EQ(session->newGroup(), nullptr);
    EXPECT_EQ(session->signOutQuestion(), nullptr);
    EXPECT_EQ(session->secretKey(), nullptr);
    EXPECT_TRUE(device.dispatcher.eventually([&] { return !wasInARoom; }));
    EXPECT_TRUE(session->isWorking());
    // A second press changes nothing.
    session->signOut();
    // With a new key the screens would be the next account's.
    device.service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    mayGoOn = true;

    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(device.service->signedOut(), std::vector<std::string>{"alice"});
    EXPECT_EQ(device.service->closeCount(), 1);
    EXPECT_EQ(device.starts, 2);
    EXPECT_FALSE(session->account().has_value());
    EXPECT_EQ(session->voiceRoom(), nullptr);
    EXPECT_EQ(session->guestRooms(), nullptr);
    EXPECT_TRUE(room.expired());
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_TRUE(device.dispatcher.eventually(
        [&] { return !device.service->unreadSignOut().has_value(); }));

    EXPECT_EQ(session->errorDetail(), "no keyring");
    device.service->setCreationFailure({});
    session->createAccount();
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_NE(session->voiceRoom(), nullptr);
}

TEST(SignOut, aGuestRoomIsLeftFirst) {
    Device device;
    const auto session = device.ready();
    session->guestRooms()->make("group");
    ASSERT_TRUE(device.dispatcher.eventually(
        [&] { return session->guestRooms()->joinedGroupId() == "group"; }));
    std::atomic<long> closed = 0;
    device.service->onSignOut([&] { closed = device.told(GuestRoomNotice::closedKind); });
    session->signOut();
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_EQ(closed, 1);
}

TEST(SignOut, noGuestRoomStillBeingMadeOutlivesTheAccount) {
    for (const bool isMadeFirst : {true, false}) {
        SCOPED_TRACE(isMadeFirst);
        Device device;
        const auto session = device.ready();
        const auto rooms = session->guestRooms()->rooms();
        std::atomic<long> open = -1;
        device.service->onSignOut([&] {
            open = device.told(GuestRoomNotice::openKind) -
                   device.told(GuestRoomNotice::closedKind);
        });
        device.dispatcher.hold();
        session->guestRooms()->make("group");
        session->signOut();
        if (isMadeFirst) {
            device.dispatcher.runFirstKept();
            EXPECT_EQ(device.told(GuestRoomNotice::openKind), 1);
        }
        device.dispatcher.letGo();
        ASSERT_TRUE(device.hasNewKey(*session));
        EXPECT_EQ(open, 0);
        EXPECT_FALSE(rooms->state().joinedGroupId.has_value());
    }
}

TEST(SignOut, aLeaveStillOnItsWayIsSentFirst) {
    Device device;
    const auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(device.dispatcher.eventually(
        [&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    std::atomic<bool> hasBegun = false;
    device.service->onSignOut([&] { hasBegun = true; });
    device.service->onSending([&] { device.leaving.pass(); });
    device.leaving.shut();
    session->voiceRoom()->leave();
    ASSERT_TRUE(device.meanwhile([&] { return device.leaving.holdsOne(); }));
    session->signOut();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(hasBegun);
    device.leaving.open();
    EXPECT_TRUE(device.hasNewKey(*session));
}

// "Close anyway" may end the program while the rooms are still being left.
TEST(SignOut, theNextStartKnowsOfOneThatEndsWhileARoomIsLeft) {
    Device device;
    const auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(device.dispatcher.eventually(
        [&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    device.service->onSending([&] { device.leaving.pass(); });
    device.leaving.shut();
    session->signOut();
    ASSERT_TRUE(device.meanwhile([&] { return device.leaving.holdsOne(); }));
    EXPECT_EQ(device.service->unreadSignOut(), SignOutResult::interrupted());
    device.leaving.open();
    EXPECT_TRUE(device.hasNewKey(*session));
}

TEST(SignOut, oneThatCannotBeginChangesNothing) {
    Device device;
    device.service->setSignOutFailure(Error(Error::Code::other, "the disk is full"), true);
    const auto session = device.ready();
    session->voiceRoom()->join("group");
    ASSERT_TRUE(device.dispatcher.eventually(
        [&] { return session->voiceRoom()->joinedGroupId() == "group"; }));
    const auto sent = device.service->sentEvents().size();
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
    EXPECT_EQ(session->errorDetail(), "the disk is full");
    device.dispatcher.finish();
    device.dispatcher.runDue();
    EXPECT_EQ(session->voiceRoom()->joinedGroupId(), "group");
    EXPECT_EQ(device.service->sentEvents().size(), sent);
    EXPECT_FALSE(device.service->unreadSignOut().has_value());

    device.service->setSignOutFailure({});
    session->signOut();
    EXPECT_FALSE(session->error().has_value());
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_FALSE(session->error().has_value());
}

TEST(SignOut, windowsShuttingDownWaitsUntilTheStorageIsOpenAgain) {
    Device device;
    const auto session = device.ready();
    device.service->onSignOut([&] { device.leaving.pass(); });
    device.leaving.shut();
    device.opening.shut();
    session->signOut();
    ASSERT_TRUE(device.meanwhile([&] { return device.leaving.holdsOne(); }));
    std::atomic<bool> isDone = false;
    EXPECT_TRUE(session->leaveRoom([&] { isDone = true; }));
    device.leaving.open();
    // The app's thread waits for it, so nothing of it may need that thread.
    ASSERT_TRUE(device.meanwhile([&] { return device.opening.holdsOne(); }));
    EXPECT_EQ(device.service->closeCount(), 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(isDone);
    device.opening.open();
    ASSERT_TRUE(device.meanwhile([&] { return isDone.load(); }));

    // The app's thread has not heard of the end yet.
    EXPECT_EQ(session->phase(), Phase::signingOut);
    isDone = false;
    EXPECT_TRUE(session->leaveRoom([&] { isDone = true; }));
    EXPECT_TRUE(device.meanwhile([&] { return isDone.load(); }));
    EXPECT_TRUE(device.hasNewKey(*session));
}

TEST(SignOut, aClosedWindowStaysUntilTheStorageIsOpenAgain) {
    Device device;
    const auto session = device.ready();
    EXPECT_FALSE(session->closeOnceSignedOut());
    device.service->onSignOut([&] { device.leaving.pass(); });
    device.leaving.shut();
    device.opening.shut();
    session->signOut();
    EXPECT_FALSE(session->isClosing());
    int changes = 0;
    session->changed.connect([&] { ++changes; });
    EXPECT_TRUE(session->closeOnceSignedOut());
    EXPECT_TRUE(session->isClosing());
    EXPECT_EQ(changes, 1);
    EXPECT_TRUE(session->closeOnceSignedOut());
    EXPECT_EQ(changes, 1);

    device.leaving.open();
    ASSERT_TRUE(device.dispatcher.eventually([&] { return device.opening.holdsOne(); }));
    EXPECT_TRUE(session->closeOnceSignedOut());
    EXPECT_FALSE(session->isReadyToClose());
    device.opening.open();
    EXPECT_TRUE(device.dispatcher.eventually([&] { return session->isReadyToClose(); }));
    EXPECT_FALSE(session->closeOnceSignedOut());
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(SignOut, aClosedWindowStaysWhereTheAccountOrItsDataIsStillHere) {
    enum class Left { nothing, aChat, data, theAccount, aStorageThatDoesNotOpen };
    for (const auto left : {Left::nothing, Left::aChat, Left::data, Left::theAccount,
                            Left::aStorageThatDoesNotOpen}) {
        SCOPED_TRACE(int(left));
        Device device;
        const auto session = device.ready();
        SignOutResult result;
        if (left == Left::aChat) result.groupsNotLeft = 1;
        if (left == Left::data) result.isRemoved = false;
        device.service->setSignOutResult(result);
        if (left == Left::theAccount)
            device.service->setSignOutFailure(Error(Error::Code::other, "no"));
        device.openingFails = left == Left::aStorageThatDoesNotOpen;
        session->signOut();
        EXPECT_TRUE(session->closeOnceSignedOut());
        ASSERT_TRUE(device.dispatcher.eventually(
            [&] { return session->phase() != Phase::signingOut; }));
        const bool closes = left == Left::nothing || left == Left::aChat;
        EXPECT_EQ(session->isReadyToClose(), closes);
        EXPECT_EQ(session->isClosing(), closes);
        EXPECT_EQ(device.service->creations(), 0);
        // The next start tells it.
        if (left == Left::aChat) {
            EXPECT_EQ(device.service->unreadSignOut(), result);
        }
        if (left != Left::data) continue;
        session->signOutWasRead();
        EXPECT_FALSE(session->isReadyToClose()) << "it was asked for before the sign-out ended";
    }
}

TEST(SignOut, aStorageThatAnotherKannuTookIsWaitedFor) {
    Device device;
    device.timing.storageWait = std::chrono::seconds(10);
    const auto session = device.ready();
    device.openingError = Error::Code::storageBusy;
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(device.dispatcher.eventually([&] { return session->isWaitingForStorage(); }));
    EXPECT_EQ(session->phase(), Phase::signingOut);
    EXPECT_TRUE(session->closeOnceSignedOut());
    // It is being opened already.
    device.opening.shut();
    const int starts = device.starts;
    session->load();
    device.dispatcher.finish();
    EXPECT_EQ(device.starts, starts);
    device.openingFails = false;
    device.opening.open();
    EXPECT_TRUE(device.dispatcher.eventually([&] { return session->isReadyToClose(); }));
    EXPECT_FALSE(session->isWaitingForStorage());
}

TEST(SignOut, oneThatTakesLongCanBeCutShort) {
    Device device;
    device.timing.signOutPatience = std::chrono::minutes(10);
    const auto session = device.ready();
    device.service->onSignOut([&] { device.leaving.pass(); });
    device.leaving.shut();
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    session->signOut();
    device.dispatcher.skip(std::chrono::minutes(9));
    device.dispatcher.runDue();
    EXPECT_FALSE(session->isSignOutSlow());
    device.dispatcher.skip(std::chrono::minutes(1));
    device.dispatcher.runDue();
    EXPECT_TRUE(session->isSignOutSlow());
    device.leaving.open();
    ASSERT_TRUE(device.reaches(*session, Phase::ready));

    // The wait of one that has ended says nothing of the next.
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    session->signOut();
    EXPECT_FALSE(session->isSignOutSlow());
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
    device.dispatcher.skip(std::chrono::minutes(6));
    device.leaving.shut();
    session->signOut();
    device.dispatcher.skip(std::chrono::minutes(6));
    device.dispatcher.runDue();
    EXPECT_FALSE(session->isSignOutSlow());
    device.leaving.open();
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
}

TEST(SignOut, aClosedWindowStaysWhileTheClipboardAloneHoldsAKey) {
    enum class Copied { nothing, thisKey, replacedMeanwhile, anEarlierKey };
    for (const auto copied : {Copied::nothing, Copied::thisKey, Copied::replacedMeanwhile,
                              Copied::anEarlierKey}) {
        SCOPED_TRACE(int(copied));
        Device device;
        const auto session = device.ready();
        if (copied != Copied::nothing) session->secretKey()->wasCopied();
        if (copied == Copied::anEarlierKey) {
            session->signOut();
            ASSERT_TRUE(device.reaches(*session, Phase::welcome));
            session->signOutWasRead();
            ASSERT_TRUE(device.hasNewKey(*session));
        }
        const int creations = device.service->creations();
        device.service->onSignOut([&] { device.leaving.pass(); });
        device.leaving.shut();
        session->signOut();
        EXPECT_TRUE(session->closeOnceSignedOut());
        if (copied == Copied::replacedMeanwhile) session->copiedKeyIsGone();
        device.leaving.open();
        ASSERT_TRUE(device.reaches(*session, Phase::welcome));
        const bool closes = copied == Copied::nothing || copied == Copied::replacedMeanwhile;
        EXPECT_EQ(session->isReadyToClose(), closes);
        EXPECT_EQ(device.service->creations(), creations);
        if (closes) continue;
        // Neither reading it nor copying something else closes the window later.
        EXPECT_TRUE(session->isKeyOnlyCopied());
        session->copiedKeyIsGone();
        EXPECT_FALSE(session->isReadyToClose());
        session->signOutWasRead();
        EXPECT_FALSE(session->isReadyToClose());
        EXPECT_EQ(session->phase(), Phase::welcome);
        EXPECT_FALSE(session->isWorking());
    }
}

TEST(SignOut, theCopiedKeyIsTheLastOneUntilItIsRead) {
    for (const bool isCopiedOver : {false, true}) {
        SCOPED_TRACE(isCopiedOver);
        Device device;
        const auto session = device.ready();
        EXPECT_EQ(session->copiedKey(), CopiedKey::none);
        session->secretKey()->wasCopied();
        EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
        EXPECT_FALSE(session->isKeyOnlyCopied()) << "the account still has it";

        // What the storage says once it is open again takes nothing back.
        session->signOut();
        EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
        ASSERT_TRUE(device.reaches(*session, Phase::welcome));
        ASSERT_TRUE(device.dispatcher.eventually(
            [&] { return !device.service->unreadSignOut().has_value(); }));
        EXPECT_TRUE(session->isKeyOnlyCopied());
        EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
        EXPECT_FALSE(session->signOutNotice().has_value());
        EXPECT_EQ(device.service->creations(), 0);

        int changes = 0;
        session->changed.connect([&] { ++changes; });
        if (isCopiedOver) session->copiedKeyIsGone();
        else session->signOutWasRead();
        EXPECT_FALSE(session->isKeyOnlyCopied());
        EXPECT_GT(changes, 0);
        ASSERT_TRUE(device.hasNewKey(*session));
        session->secretKey()->wasCopied();
        EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
        EXPECT_FALSE(session->isKeyOnlyCopied());
    }
}

TEST(SignOut, theCopiedKeyIsSaidAlsoWhenTheStorageDoesNotOpenAgain) {
    Device device;
    const auto session = device.ready();
    session->secretKey()->wasCopied();
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::unavailable));
    EXPECT_TRUE(session->isKeyOnlyCopied());
    device.openingFails = false;
    session->load();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_TRUE(session->isKeyOnlyCopied()) << "nobody has read it";
    session->signOutWasRead();
    EXPECT_FALSE(session->isKeyOnlyCopied());
}

TEST(SignOut, aKeyCopiedEarlierIsNotTheNextAccounts) {
    Device device;
    const auto session = device.ready();
    const auto signOut = [&] {
        session->signOut();
        ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    };
    session->secretKey()->wasCopied();
    signOut();
    session->signOutWasRead();
    EXPECT_EQ(session->copiedKey(), CopiedKey::earlierAccount);
    EXPECT_FALSE(session->isKeyOnlyCopied());
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_EQ(session->copiedKey(), CopiedKey::earlierAccount);
    EXPECT_FALSE(session->secretKey()->isCopied());
    signOut();
    EXPECT_TRUE(session->isKeyOnlyCopied()) << "the clipboard still holds the only copy of a key";
    EXPECT_EQ(session->copiedKey(), CopiedKey::earlierAccount);
    session->signOutWasRead();

    // Another key takes its place on the clipboard.
    ASSERT_TRUE(device.hasNewKey(*session));
    session->secretKey()->wasCopied();
    EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
    signOut();
    EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
    session->signOutWasRead();

    // The fake makes the same account again, which is as signing in with the pasted key.
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_EQ(session->copiedKey(), CopiedKey::thisAccount);
    EXPECT_TRUE(session->secretKey()->isCopied());
}

TEST(SignOut, aFailureWithTheAccountStillThereGoesBackToTheChats) {
    Device device;
    const auto session = device.ready();
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
    EXPECT_EQ(session->errorDetail(), "no");
    EXPECT_EQ(session->account()->id, "alice");
    EXPECT_NE(session->voiceRoom(), nullptr);
    EXPECT_NE(session->chatList(), nullptr);
    EXPECT_EQ(device.starts, 1);
    EXPECT_FALSE(session->isWorking());
    // Nor does a clipboard that changes later make a key.
    session->secretKey()->wasCopied();
    session->copiedKeyIsGone();
    EXPECT_EQ(session->phase(), Phase::ready);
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
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signOutNotice(), result);
    EXPECT_FALSE(session->isSignOutUnfinished());

    // The app ends before it was read.
    session = device.session();
    session->load();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signOutNotice(), result);
    session->signOutWasRead();
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_TRUE(device.dispatcher.eventually(
        [&] { return !device.service->unreadSignOut().has_value(); }));
    EXPECT_EQ(session->phase(), Phase::welcome) << "another key may have been to follow";
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(SignOut, whatWasNotDoneIsReadBeforeTheNewKey) {
    Device device;
    const auto session = device.ready();
    SignOutResult result;
    result.groupsNotLeft = 1;
    device.service->setSignOutResult(result);
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signOutNotice(), result);
    EXPECT_FALSE(session->isWorking());
    EXPECT_EQ(device.service->creations(), 0);
    session->signOutWasRead();
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_EQ(session->phase(), Phase::loading);
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_EQ(device.service->creations(), 1);
}

TEST(SignOut, noKeyIsMadeOverWhatIsLeftOfTheAccount) {
    for (const bool isReadMeanwhile : {false, true}) {
        SCOPED_TRACE(isReadMeanwhile);
        Device device;
        const auto session = device.ready();
        SignOutResult result;
        result.isRemoved = false;
        device.service->setSignOutResult(result);
        device.openingFails = isReadMeanwhile;
        session->signOut();
        ASSERT_TRUE(device.reaches(*session,
                                   isReadMeanwhile ? Phase::unavailable : Phase::welcome));
        ASSERT_EQ(session->signOutNotice(), result);
        session->signOutWasRead();
        EXPECT_FALSE(session->signOutNotice().has_value());
        device.openingFails = false;
        session->load();
        ASSERT_TRUE(device.reaches(*session, Phase::welcome));
        EXPECT_FALSE(session->isWorking());
        EXPECT_EQ(device.service->creations(), 0);
    }
}

TEST(SignOut, whatWasNotDoneIsShownAlsoWhenTheStorageDoesNotOpenAgain) {
    Device device;
    const auto session = device.ready();
    SignOutResult result;
    result.areDevicesNotReached = true;
    device.service->setSignOutResult(result);
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::unavailable));
    EXPECT_FALSE(session->account().has_value());
    EXPECT_EQ(session->signOutNotice(), result);

    // Read with the storage closed, it is not told again once the storage opens.
    session->signOutWasRead();
    EXPECT_FALSE(session->signOutNotice().has_value());
    device.openingFails = false;
    session->load();
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_TRUE(device.dispatcher.eventually(
        [&] { return !device.service->unreadSignOut().has_value(); }));
}

TEST(SignOut, oneThatStoppedIsOfferedAgainAtTheNextStart) {
    Device device;
    device.service->setUnreadSignOut(SignOutResult::interrupted());
    auto session = device.ready();
    EXPECT_TRUE(session->isSignOutUnfinished());
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_TRUE(device.service->unreadSignOut().has_value());

    session->signOutWasRead();
    EXPECT_FALSE(session->isSignOutUnfinished());
    EXPECT_EQ(session->phase(), Phase::ready);
    EXPECT_TRUE(device.dispatcher.eventually(
        [&] { return !device.service->unreadSignOut().has_value(); }));

    device.service->setUnreadSignOut(SignOutResult::interrupted());
    session = device.session();
    session->load();
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
    ASSERT_TRUE(session->isSignOutUnfinished());
    session->signOut();
    EXPECT_FALSE(session->isSignOutUnfinished());
    EXPECT_TRUE(device.hasNewKey(*session));
}

TEST(SignOut, aMarkThatIsNotOfTheAccountAsksNothing) {
    // Kannu ended after it had made another account, or as one signs in, with the mark still there.
    SignOutResult done;
    done.groupsNotLeft = 1;
    for (const bool isSigningIn : {false, true}) {
        SCOPED_TRACE(isSigningIn);
        Device device;
        device.service->setAccounts({testAccount("alice")});
        device.service->setUnreadSignOut(isSigningIn ? SignOutResult::interrupted() : done);
        if (isSigningIn) device.service->setPending(kannu::test::testSignIn());
        const auto session = device.session();
        session->load();
        ASSERT_TRUE(device.reaches(*session, isSigningIn ? Phase::signingIn : Phase::ready));
        EXPECT_FALSE(session->isSignOutUnfinished());
        EXPECT_FALSE(session->signOutNotice().has_value());
        EXPECT_TRUE(device.dispatcher.eventually(
            [&] { return !device.service->unreadSignOut().has_value(); }));
    }
}

TEST(SignOut, eachOneIsToldForItself) {
    Device device;
    const auto session = device.ready();
    SignOutResult result;
    result.areDevicesNotReached = true;
    device.service->setSignOutResult(result);
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::unavailable));
    session->signOutWasRead();
    device.openingFails = false;
    session->load();
    ASSERT_TRUE(device.hasNewKey(*session));
    ASSERT_FALSE(session->signOutNotice().has_value());

    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signOutNotice(), result);
}

TEST(SignOut, whatTheNextOpeningDeletedIsNoLongerSaid) {
    Device device;
    const auto session = device.ready();
    SignOutResult result;
    result.isRemoved = false;
    device.service->setSignOutResult(result);
    device.openingFails = true;
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::unavailable));
    ASSERT_EQ(session->signOutNotice(), result);
    device.service->setUnreadSignOut(SignOutResult());
    device.openingFails = false;
    session->load();
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_FALSE(session->signOutNotice().has_value());
}

TEST(SignOut, whatWasStillBeingPublishedGoesWithTheAccount) {
    Device device;
    device.service->setSetupStates({AccountSetupState::recoveryRequired});
    const auto session = device.ready();
    ASSERT_TRUE(device.dispatcher.eventually([&] { return session->pendingSetup().has_value(); }));
    device.service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    session->signOut();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_FALSE(session->pendingSetup().has_value());
}

TEST(SignOut, aCancelledSignInOpensTheStorageAgain) {
    Device device;
    device.service->setAccounts({testAccount("imported")});
    device.service->setPending(kannu::test::testSignIn());
    const auto session = device.session();
    session->load();
    ASSERT_TRUE(device.reaches(*session, Phase::signingIn));
    ASSERT_TRUE(device.dispatcher.eventually([&] { return !session->signIn()->isWorking(); }));
    session->signIn()->cancel();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signIn(), nullptr);
    EXPECT_EQ(device.service->closeCount(), 1);
    EXPECT_EQ(device.starts, 2);
    EXPECT_EQ(device.service->creations(), 0);
}

void useOtherKey(Device& device, SessionModel& session, const std::string& key = "nsec1another") {
    const auto question = session.signOutQuestion();
    std::shared_ptr<const std::string> accepted;
    question->otherKeyAccepted.connect([&] { accepted = question->takeOtherKey(); });
    question->checkOtherKey(key);
    ASSERT_TRUE(device.dispatcher.eventually([&] { return accepted != nullptr; }));
    EXPECT_EQ(question->takeOtherKey(), nullptr);
    session.useOtherKey(std::move(accepted));
    EXPECT_EQ(session.phase(), Phase::signingOut);
}

TEST(OtherKey, oneThatCannotBeUsedDeletesNothing) {
    Device device;
    device.service->setSecretKey("nsec1alices");
    const auto session = device.ready();
    const auto question = session->signOutQuestion();
    question->otherKeyAccepted.connect([] { ADD_FAILURE(); });
    using Code = Error::Code;
    for (const auto& [key, code] : {std::pair("npub1mia", Code::invalidSecretKey),
                                    std::pair(" nsec1alices ", Code::accountAlreadyOnDevice)}) {
        SCOPED_TRACE(key);
        question->checkOtherKey(key);
        EXPECT_FALSE(question->error().has_value());
        EXPECT_TRUE(question->isCheckingKey());
        ASSERT_TRUE(device.dispatcher.eventually([&] { return !question->isCheckingKey(); }));
        EXPECT_EQ(question->error(), code);
        session->useOtherKey(question->takeOtherKey());
        EXPECT_EQ(session->phase(), Phase::ready);
    }
    EXPECT_TRUE(device.service->signedOut().empty());
}

TEST(OtherKey, itSignsInOnceTheAccountIsGone) {
    Device device;
    const auto session = device.ready();
    Gate signingIn;
    signingIn.shut();
    device.service->onSignIn([&] { signingIn.pass(); });
    useOtherKey(device, *session);
    ASSERT_TRUE(device.dispatcher.eventually([&] { return signingIn.holdsOne(); }));
    EXPECT_EQ(device.service->signedOut(), std::vector<std::string>{"alice"});
    EXPECT_EQ(device.starts, 2);
    EXPECT_TRUE(device.service->unreadSignOut().has_value()) << "a start now would make a new key";
    EXPECT_EQ(session->phase(), Phase::signingOut) << "the welcome screen shows meanwhile";
    signingIn.open();
    ASSERT_TRUE(device.reaches(*session, Phase::signingIn));
    EXPECT_NE(session->signIn(), nullptr);
    EXPECT_EQ(device.service->signIns(), 1);
    EXPECT_EQ(device.service->creations(), 0);
    EXPECT_FALSE(device.service->unreadSignOut().has_value());
}

TEST(OtherKey, whatWasNotDoneIsReadBeforeTheSignIn) {
    Device device;
    const auto session = device.ready();
    SignOutResult result;
    result.groupsNotLeft = 1;
    device.service->setSignOutResult(result);
    std::atomic<bool> isMarked = false;
    device.service->onSignIn([&] { isMarked = device.service->unreadSignOut().has_value(); });
    useOtherKey(device, *session);
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->signOutNotice(), result);
    EXPECT_FALSE(session->isWorking());
    EXPECT_EQ(device.service->signIns(), 0);
    session->signOutWasRead();
    EXPECT_FALSE(session->signOutNotice().has_value());
    EXPECT_EQ(session->phase(), Phase::loading);
    ASSERT_TRUE(device.reaches(*session, Phase::signingIn));
    EXPECT_TRUE(isMarked) << "a start before the sign-in would make a new key";
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(OtherKey, theCopiedKeyIsTakenCareOfBeforeTheSignIn) {
    for (const bool isCopiedOver : {false, true}) {
        SCOPED_TRACE(isCopiedOver);
        Device device;
        const auto session = device.ready();
        session->secretKey()->wasCopied();
        useOtherKey(device, *session);
        ASSERT_TRUE(device.reaches(*session, Phase::welcome));
        EXPECT_TRUE(session->isKeyOnlyCopied());
        EXPECT_EQ(device.service->signIns(), 0);
        if (isCopiedOver) session->copiedKeyIsGone();
        else session->signOutWasRead();
        ASSERT_TRUE(device.reaches(*session, Phase::signingIn));
        EXPECT_EQ(device.service->signIns(), 1);
    }
}

TEST(OtherKey, aFailedSignOutForgetsIt) {
    Device device;
    const auto session = device.ready();
    device.service->setSignOutFailure(Error(Error::Code::other, "no"));
    useOtherKey(device, *session);
    ASSERT_TRUE(device.reaches(*session, Phase::ready));
    EXPECT_EQ(session->account()->id, "alice");
    // Nor does a clipboard that changes later bring it back.
    session->secretKey()->wasCopied();
    session->copiedKeyIsGone();
    EXPECT_EQ(session->phase(), Phase::ready);
    device.service->setSignOutFailure({});
    session->signOut();
    ASSERT_TRUE(device.hasNewKey(*session));
    EXPECT_EQ(device.service->signIns(), 0);
}

TEST(OtherKey, aFailedSignInMakesNoNewKey) {
    Device device;
    auto session = device.ready();
    device.service->setSignInFailure(Error(Error::Code::other, "no"));
    useOtherKey(device, *session);
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(session->errorDetail(), "no");
    EXPECT_FALSE(session->isWorking());

    session = device.session();
    session->load();
    ASSERT_TRUE(device.reaches(*session, Phase::welcome));
    EXPECT_EQ(device.service->creations(), 0);
}

TEST(OtherKey, itWaitsForTheStorageToOpen) {
    for (const bool isAccountStillThere : {false, true}) {
        SCOPED_TRACE(isAccountStillThere);
        Device device;
        const auto session = device.ready();
        device.openingFails = true;
        useOtherKey(device, *session);
        ASSERT_TRUE(device.reaches(*session, Phase::unavailable));
        if (isAccountStillThere) {
            device.service->setAccounts({testAccount("alice")});
            device.service->setUnreadSignOut(SignOutResult::interrupted());
        }
        device.openingFails = false;
        session->load();
        ASSERT_TRUE(device.reaches(*session,
                                   isAccountStillThere ? Phase::ready : Phase::signingIn));
        EXPECT_EQ(session->isSignOutUnfinished(), isAccountStillThere);
        if (!isAccountStillThere) continue;
        session->signOut();
        ASSERT_TRUE(device.hasNewKey(*session));
        EXPECT_EQ(device.service->signIns(), 0);
    }
}

TEST(OtherKey, aClosedWindowGoesOnceTheSignInHasBegun) {
    for (const bool fails : {false, true}) {
        SCOPED_TRACE(fails);
        Device device;
        const auto session = device.ready();
        if (fails) device.service->setSignInFailure(Error(Error::Code::other, "no"));
        device.service->onSignIn([&] { device.leaving.pass(); });
        device.leaving.shut();
        useOtherKey(device, *session);
        EXPECT_TRUE(session->closeOnceSignedOut());
        ASSERT_TRUE(device.dispatcher.eventually([&] { return device.leaving.holdsOne(); }));
        EXPECT_FALSE(session->isReadyToClose()) << "the other key is not on the device yet";
        device.leaving.open();
        ASSERT_TRUE(device.reaches(*session, fails ? Phase::welcome : Phase::signingIn));
        EXPECT_EQ(session->isReadyToClose(), !fails);
    }
}

TEST(OtherKey, itIsWipedFromTheMemoryItWasKeptIn) {
    const std::string key = "nsec1anotherkeythatnomemorymayholdasitisgivenback";
    enum class End { signedIn, refused, forgotten };
    for (const auto end : {End::signedIn, End::refused, End::forgotten}) {
        SCOPED_TRACE(int(end));
        Device device;
        auto session = device.ready();
        // What the test hands over is moved on, never copied.
        std::string typed = key;
        const auto question = session->signOutQuestion();
        if (end == End::refused) device.service->setFailure(Error(Error::Code::other, "no"));
        if (end == End::forgotten)
            device.service->setSignOutFailure(Error(Error::Code::other, "no"));
        soughtInFreedMemory = key;
        foundInFreedMemory = 0;
        question->checkOtherKey(std::move(typed));
        ASSERT_TRUE(device.dispatcher.eventually([&] { return !question->isCheckingKey(); }));
        EXPECT_EQ(question->error().has_value(), end == End::refused);
        session->useOtherKey(question->takeOtherKey());
        const auto last = end == End::signedIn ? Phase::signingIn : Phase::ready;
        ASSERT_TRUE(device.dispatcher.eventually(
            [&] { return session->phase() == last && !session->isWorking(); }));
        session.reset();
        device.dispatcher.finish();
        device.dispatcher.runDue();
        soughtInFreedMemory = {};
        EXPECT_EQ(foundInFreedMemory.exchange(0), 0);
    }
}

TEST(SignOutModel, namesTheChatsWithNoOtherAdmin) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    const OnlyAdminChats chats{{{ChatTitle::Kind::named, "Tekken", {}}}, true};
    service->setOnlyAdminChats(chats);
    SignOutModel model(dispatcher, testAccount("alice"), service);
    EXPECT_FALSE(model.onlyAdminChats().has_value());
    ASSERT_TRUE(dispatcher.eventually([&] { return model.onlyAdminChats().has_value(); }));
    EXPECT_EQ(model.onlyAdminChats(), chats);
}

TEST(SignOutModel, saysWhenTheChatsCouldNotBeRead) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    SignOutModel model(dispatcher, testAccount("alice"), service);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.onlyAdminChats().has_value(); }));
    EXPECT_FALSE(model.onlyAdminChats()->isComplete);
}

TEST(SecretKeyModel, showsTheKeyOnlyWhileItIsWanted) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    service->setSecretKey("nsec1secret");
    SecretKeyModel model(dispatcher, testAccount("alice"), service,
                         std::make_shared<CopiedSecret>());
    int changes = 0;
    model.changed.connect([&] { ++changes; });
    EXPECT_EQ(model.secretKey(), "");
    model.show();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.secretKey().empty(); }));
    EXPECT_EQ(model.secretKey(), "nsec1secret");
    model.hide();
    EXPECT_EQ(model.secretKey(), "");
    EXPECT_EQ(changes, 2);

    // Hidden before it was read.
    model.show();
    model.hide();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    dispatcher.runDue();
    EXPECT_EQ(model.secretKey(), "");
}

TEST(SecretKeyModel, aFailureIsShown) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    SecretKeyModel model(dispatcher, testAccount("alice"), service,
                         std::make_shared<CopiedSecret>());
    model.show();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.error().has_value(); }));
    EXPECT_EQ(model.secretKey(), "");
}

TEST(SecretKeyModel, saysThatItIsCopiedUntilSomethingElseIs) {
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    const auto copied = std::make_shared<CopiedSecret>();
    int changes = 0;
    {
        SecretKeyModel alice(dispatcher, testAccount("alice"), service, copied);
        alice.changed.connect([&] { ++changes; });
        EXPECT_FALSE(alice.isCopied());
        alice.wasCopied();
        alice.wasCopied();
        EXPECT_TRUE(alice.isCopied());
        EXPECT_EQ(changes, 1);
        copied->setAccountId({});
        EXPECT_FALSE(alice.isCopied());
        EXPECT_EQ(changes, 2);
        alice.wasCopied();
    }
    // Also from an earlier time it was shown.
    EXPECT_TRUE(SecretKeyModel(dispatcher, testAccount("alice"), service, copied).isCopied());
    SecretKeyModel(dispatcher, testAccount("mia"), service, copied).wasCopied();
    EXPECT_EQ(copied->accountId(), "mia");
    EXPECT_EQ(changes, 3) << "a model that is gone hears of nothing";
}

TEST(SecretKeyModel, theKeyIsWipedFromTheMemoryItWasReadInto) {
    const std::string key = "nsec1akeythatnomemorymayholdasitisgivenback";
    TestDispatcher dispatcher;
    const auto service = std::make_shared<FakeChatService>();
    service->setSecretKey(key);
    soughtInFreedMemory = key;
    { const std::string proof = key; }
    EXPECT_EQ(foundInFreedMemory.exchange(0), 1) << "it is not looked for";
    // It is read while the person looks at it, after they hid it and after they went on.
    enum class At { shown, hidden, gone };
    for (const auto at : {At::shown, At::hidden, At::gone}) {
        SCOPED_TRACE(int(at));
        auto model = std::make_unique<SecretKeyModel>(dispatcher, testAccount("alice"), service,
                                                      std::make_shared<CopiedSecret>());
        dispatcher.hold();
        model->show();
        if (at == At::hidden) model->hide();
        if (at == At::gone) model.reset();
        dispatcher.letGo();
        dispatcher.finish();
        dispatcher.runDue();
        if (model) {
            EXPECT_EQ(model->secretKey(), at == At::shown ? std::string_view(key) : "");
        }
        model.reset();
        EXPECT_EQ(foundInFreedMemory.exchange(0), 0);
    }
    soughtInFreedMemory = {};
}

}  // namespace
}  // namespace kannu::win
