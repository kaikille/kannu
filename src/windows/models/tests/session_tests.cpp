#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <future>
#include <iterator>
#include <set>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/call_signal.h"
#include "kannu/guest_signal.h"
#include "kannu/win/session_model.h"
#include "temporary_folder.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeChatService;
using test::TestDispatcher;

SessionTiming quick() {
    using std::chrono::milliseconds;
    return {milliseconds(5), milliseconds(5), milliseconds(100)};
}

std::unique_ptr<SessionModel> session(TestDispatcher& dispatcher,
                                      std::shared_ptr<FakeChatService> service) {
    return std::make_unique<SessionModel>(
        dispatcher, [service] { return service; }, quick());
}

bool loaded(TestDispatcher& dispatcher, SessionModel& model) {
    model.load();
    return dispatcher.eventually([&] { return model.phase() != Phase::loading; });
}

// A device whose first start could not make a key, on the screen that asks.
std::unique_ptr<SessionModel> askingSession(TestDispatcher& dispatcher,
                                            std::shared_ptr<FakeChatService> service) {
    service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    auto model = session(dispatcher, service);
    EXPECT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::welcome);
    service->setCreationFailure({});
    model->clearError();
    return model;
}

TEST(SessionModel, aDeviceWithNoAccountGetsANewKeyWithoutAsking) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSetupStates({AccountSetupState::localReady, AccountSetupState::publishing,
                             AccountSetupState::networkReady});
    auto model = session(dispatcher, service);
    bool wasAsked = false;
    model->changed.connect([&] { wasAsked = wasAsked || model->phase() == Phase::welcome; });
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_FALSE(wasAsked);
    ASSERT_EQ(model->phase(), Phase::ready);
    EXPECT_EQ(model->account()->id, "created");
    EXPECT_EQ(service->creations(), 1);
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return model->pendingSetup() == AccountSetupState::publishing; }));
    EXPECT_TRUE(dispatcher.eventually([&] { return !model->pendingSetup().has_value(); }));
}

TEST(SessionModel, aKeyThatCannotBeMadeIsReportedOnTheWelcomeScreen) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::welcome);
    EXPECT_EQ(model->error(), Error::Code::other);
    EXPECT_FALSE(model->isWorking());
    service->setCreationFailure({});
    model->createAccount();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::ready; }));
    EXPECT_EQ(model->account()->id, "created");
}

// Each a start that finds an account, or may have one it cannot see.
TEST(SessionModel, noKeyIsMadeWhereAnAccountMayStillBe) {
    const Error failure(Error::Code::other, "no");
    struct Case {
        const char* name;
        std::function<void(FakeChatService&)> prepare;
        Phase phase;
    };
    const std::vector<Case> cases{
        {"the accounts cannot be read",
         [&](FakeChatService& service) { service.setAccountsFailure(failure); },
         Phase::unavailable},
        {"the keyring cannot be read, which fails the start",
         [&](FakeChatService& service) {
             service.setAccounts({kannu::test::testAccount("alice")});
             service.setFailure(failure);
         },
         Phase::unavailable},
        {"another Kannu holds the storage",
         [](FakeChatService& service) {
             service.setFailure(Error(Error::Code::storageBusy, "busy"));
         },
         Phase::unavailable},
        {"a sign-in is under way",
         [](FakeChatService& service) {
             service.setAccounts({kannu::test::testAccount("imported")});
             service.setPending(kannu::test::testSignIn());
         },
         Phase::signingIn},
        {"a sign-out stopped with the account still there",
         [](FakeChatService& service) {
             service.setAccounts({kannu::test::testAccount("alice")});
             service.setUnreadSignOut(SignOutResult::interrupted());
         },
         Phase::ready},
        {"a sign-out left something and nobody was told",
         [](FakeChatService& service) {
             service.setUnreadSignOut(SignOutResult::interrupted());
         },
         Phase::welcome},
    };
    for (const auto& each : cases) {
        SCOPED_TRACE(each.name);
        TestDispatcher dispatcher;
        auto service = std::make_shared<FakeChatService>();
        each.prepare(*service);
        auto model = session(dispatcher, service);
        ASSERT_TRUE(loaded(dispatcher, *model));
        EXPECT_EQ(model->phase(), each.phase);
        EXPECT_EQ(service->creations(), 0);
    }
}

TEST(SessionModel, aSignOutIsFollowedByANewKey) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    ASSERT_EQ(service->creations(), 1);
    std::set<Phase> phases;
    model->changed.connect([&] { phases.insert(model->phase()); });
    model->signOut();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::ready; }));
    EXPECT_EQ(phases, (std::set{Phase::loading, Phase::signingOut, Phase::ready}));
    EXPECT_EQ(service->signedOut().size(), 1u);
    EXPECT_EQ(service->creations(), 2);
    EXPECT_TRUE(dispatcher.eventually([&] { return !service->unreadSignOut().has_value(); }));
}

TEST(SessionModel, aStorageRootAnotherProcessKeepsIsReportedAndCanBeTriedAgain) {
    TestDispatcher dispatcher;
    std::atomic<bool> isBusy = true;
    std::atomic<int> tries = 0;
    auto timing = quick();
    timing.storageWait = std::chrono::seconds(2);
    SessionModel model(
        dispatcher,
        [&]() -> std::shared_ptr<ChatService> {
            ++tries;
            if (isBusy) throw Error(Error::Code::storageBusy, "busy");
            return std::make_shared<FakeChatService>();
        },
        timing);
    model.load();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isWaitingForStorage(); }));
    EXPECT_EQ(model.phase(), Phase::loading);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.phase() == Phase::unavailable; }));
    EXPECT_GT(tries, 1);
    EXPECT_FALSE(model.isWaitingForStorage());
    EXPECT_EQ(model.unavailableError(), Error::Code::storageBusy);
    EXPECT_TRUE(model.unavailableDetail().empty());

    isBusy = false;
    model.load();
    EXPECT_EQ(model.phase(), Phase::loading);
    EXPECT_TRUE(dispatcher.eventually([&] { return model.phase() == Phase::ready; }));
}

TEST(SessionModel, aStorageRootAClosingKannuStillHoldsIsWaitedFor) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    std::atomic<int> tries = 0;
    auto timing = quick();
    timing.storageWait = std::chrono::seconds(30);
    SessionModel model(
        dispatcher,
        [&]() -> std::shared_ptr<ChatService> {
            if (++tries < 4) throw Error(Error::Code::storageBusy, "busy");
            return service;
        },
        timing);
    ASSERT_TRUE(loaded(dispatcher, model));
    EXPECT_EQ(model.phase(), Phase::ready);
    EXPECT_EQ(tries, 4);
    EXPECT_FALSE(model.isWaitingForStorage());
}

TEST(SessionModel, aStorageThatFailsToOpenIsClosedAndNotTriedAgainByItself) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::unavailable);
    EXPECT_EQ(model->unavailableDetail(), "no");
    EXPECT_EQ(service->closeCount(), 1);
}

TEST(SessionModel, anExistingAccountOpensWithoutTheWelcomeScreen) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({kannu::test::testAccount("alice")});
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::ready);
    EXPECT_EQ(model->account()->id, "alice");
}

TEST(SessionModel, anUnfinishedSignInResumesAfterARestart) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({kannu::test::testAccount("imported")});
    service->setPending(kannu::test::testSignIn());
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::signingIn);
    EXPECT_NE(model->signIn(), nullptr);
}

TEST(SessionModel, aBadSecretKeyStaysOnTheWelcomeScreenWithAnError) {
    TestDispatcher dispatcher;
    auto model = askingSession(dispatcher, std::make_shared<FakeChatService>());
    model->signInWithKey("npub1abc");
    ASSERT_TRUE(dispatcher.eventually([&] { return model->error().has_value(); }));
    EXPECT_EQ(model->error(), Error::Code::invalidSecretKey);
    EXPECT_EQ(model->phase(), Phase::welcome);
    model->clearError();
    EXPECT_FALSE(model->error().has_value());
}

TEST(SessionModel, aNewTryTakesTheLastErrorAway) {
    TestDispatcher dispatcher;
    auto model = askingSession(dispatcher, std::make_shared<FakeChatService>());
    model->signInWithKey("npub1abc");
    ASSERT_TRUE(dispatcher.eventually([&] { return model->error().has_value(); }));
    model->signInWithKey("nsec1abc");
    EXPECT_FALSE(model->error().has_value());
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::signingIn; }));
    EXPECT_FALSE(model->error().has_value());
}

TEST(SessionModel, aFinishedSignInEntersTheChats) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({kannu::test::testSignIn(1), kannu::test::testSignIn(2, true)});
    auto model = askingSession(dispatcher, service);
    model->signInWithKey("nsec1abc");
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::signingIn; }));
    service->setAccounts({kannu::test::testAccount("imported")});
    model->signIn()->run();
    EXPECT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::ready; }));
    EXPECT_EQ(model->account()->id, "imported");
    EXPECT_EQ(model->signIn(), nullptr);
}

TEST(SessionModel, makesTheOtherScreensOnlyOnceSignedIn) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = session(dispatcher, service);
    EXPECT_EQ(model->chatList(), nullptr);
    service->setAccounts({kannu::test::testAccount("alice")});
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_NE(model->chatList(), nullptr);
    EXPECT_NE(model->newGroup(), nullptr);
    EXPECT_NE(model->invite("g1"), nullptr);
    EXPECT_EQ(model->invite(""), nullptr);
    EXPECT_NE(model->conversation("g1"), nullptr);
    EXPECT_EQ(model->conversation(""), nullptr);
}

TEST(SessionModel, looksForARelayWhileAnAccountIsSignedIn) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = session(dispatcher, service);
    EXPECT_FALSE(model->connection());
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_TRUE(model->connection());
    service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    model->signOut();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::welcome; }));
    EXPECT_FALSE(model->connection());
}

TEST(SessionModel, comingBackToTheFrontTellsMarmotTheNetworkIsBack) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    model->becameActive();
    EXPECT_TRUE(dispatcher.eventually([&] { return service->restoredConnectivity() == 1; }));
}

SignInProgress::Step noticeStep() {
    return {SignInProgress::StepKind::deviceNotice, SignInProgress::Status::needsInput,
            {SignInProgress::Action::continueAnyway}, {}};
}

TEST(SignInModel, theChecksStopAtTheDeviceNoticeAndGoOnAfterTheAnswer) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({kannu::test::testSignIn(2, false, {noticeStep()}),
                               kannu::test::testSignIn(3), kannu::test::testSignIn(4, true)});
    SignInModel model(dispatcher, kannu::test::testSignIn(1), service);
    bool finished = false;
    model.finished.connect([&] { finished = true; });
    model.run();
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return model.progress().revision == 2 && !model.isWorking(); }));
    EXPECT_TRUE(model.needsUser());
    EXPECT_TRUE(model.showsDeviceNotice());
    EXPECT_FALSE(finished);
    ASSERT_EQ(model.progress().steps.size(), 1u);
    EXPECT_TRUE(needsAnswer(model.progress().steps[0]));
    model.performAction(SignInProgress::Action::continueAnyway,
                        SignInProgress::StepKind::deviceNotice);
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isReady(); }));
    EXPECT_EQ(service->commands(),
              (std::vector<SignInCommand>{{SignInCommand::Kind::acknowledgeDeviceNotice,
                                           SignInProgress::StepKind::deviceNotice}}));
    EXPECT_TRUE(finished);
}

TEST(SignInModel, anOlderUpdateDoesNotReplaceANewerOne) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({kannu::test::testSignIn(5, false, {noticeStep()})});
    SignInModel model(dispatcher, kannu::test::testSignIn(1), service);
    model.run();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.progress().revision == 5; }));
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return service->openSignInFeeds() == 1 && !model.isWorking(); }));
    service->pushSignIn(kannu::test::testSignIn(3));
    service->pushSignIn(kannu::test::testSignIn(6, false, {noticeStep()}));
    EXPECT_TRUE(dispatcher.eventually([&] { return model.progress().revision == 6; }));
}

TEST(SignInModel, aProposalWaitsForTheUser) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    SignInProgress proposed = kannu::test::testSignIn(2);
    proposed.proposal = SignInProgress::Proposal{SignInProgress::StepKind::inboxRelays,
                                                 {"wss://a", "wss://b"}, true};
    service->setSignInResults({proposed});
    SignInModel model(dispatcher, kannu::test::testSignIn(1), service);
    model.run();
    ASSERT_TRUE(dispatcher.eventually([&] { return model.progress().proposal.has_value(); }));
    EXPECT_EQ(model.progress().proposal->relays, (std::vector<std::string>{"wss://a", "wss://b"}));
    EXPECT_TRUE(model.needsUser());
}

TEST(SignInModel, cancellingRemovesTheAccountAndEndsTheSignIn) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    SignInModel model(dispatcher, kannu::test::testSignIn(), service);
    bool finished = false;
    model.finished.connect([&] { finished = true; });
    model.cancel();
    ASSERT_TRUE(dispatcher.eventually([&] { return finished; }));
    EXPECT_EQ(service->cancelledSignIns(), std::vector<std::string>{"imported"});
}

TEST(SignInModel, aNewTryTakesTheLastErrorAway) {
    for (const std::string pressed : {"continue", "try again", "cancel"}) {
        SCOPED_TRACE(pressed);
        TestDispatcher dispatcher;
        auto service = std::make_shared<FakeChatService>();
        service->setSignInResults({kannu::test::testSignIn(2, false, {noticeStep()})});
        SignInModel model(dispatcher, kannu::test::testSignIn(1), service);
        service->setFailure(Error(Error::Code::other, "no relay"));
        model.run();
        ASSERT_TRUE(dispatcher.eventually([&] { return model.error().has_value(); }));
        service->setFailure({});
        if (pressed == "continue")
            model.performAction(SignInProgress::Action::continueAnyway,
                                SignInProgress::StepKind::deviceNotice);
        else if (pressed == "try again")
            model.run();
        else
            model.cancel();
        EXPECT_FALSE(model.error().has_value());
        EXPECT_TRUE(model.isWorking());
        ASSERT_TRUE(dispatcher.eventually([&] { return !model.isWorking(); }));
        EXPECT_FALSE(model.error().has_value());
    }
}

TEST(SessionModel, anAccountGetsAVoiceRoomOnlyWithAnEngine) {
    TestDispatcher dispatcher;
    auto without = session(dispatcher, std::make_shared<FakeChatService>());
    ASSERT_TRUE(loaded(dispatcher, *without));
    EXPECT_EQ(without->voiceRoom(), nullptr);

    auto service = std::make_shared<FakeChatService>();
    SessionModel with(
        dispatcher, [service] { return service; }, quick(),
        [] { return std::make_shared<kannu::test::FakeCallEngine>(); });
    EXPECT_EQ(with.voiceRoom(), nullptr);
    ASSERT_TRUE(loaded(dispatcher, with));
    EXPECT_NE(with.voiceRoom(), nullptr);
}

TEST(SessionModel, theLogOfTheCallsGoesWithTheAccount) {
    const kannu::test::TemporaryFolder folder;
    const auto file = folder.path() / "marmot.voice.log";
    const auto kept = [&] {
        std::ifstream stream(file);
        return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({kannu::test::testAccount("alice")});
    service->setMembers({"alice"}, "group");
    SessionModel model(
        dispatcher, [service] { return service; }, quick(),
        [] { return std::make_shared<kannu::test::FakeCallEngine>(); }, {}, {}, {},
        std::make_shared<CallLog>(file));
    ASSERT_TRUE(loaded(dispatcher, model));
    model.voiceRoom()->join("group");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.voiceRoom()->joinedGroupId() == "group"; }));
    EXPECT_NE(kept().find("sent 4810"), std::string::npos) << kept();

    model.signOut();
    ASSERT_TRUE(dispatcher.eventually(
        [&] { return model.phase() == Phase::ready && model.account()->id != "alice"; }));
    EXPECT_EQ(kept(), "");
    // The next account's calls are kept again.
    service->setMembers({"created"}, "group");
    model.voiceRoom()->join("group");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.voiceRoom()->joinedGroupId() == "group"; }));
    EXPECT_NE(kept().find("sent 4810"), std::string::npos) << kept();
}

// A signed-in member of the group "group" with both kinds of room, over fakes.
struct Rooms {
    Rooms() {
        service->setAccounts({kannu::test::testAccount("alice")});
        service->setMembers({"alice"}, "group");
    }
    ~Rooms() { relay->setHolds(false); }

    std::unique_ptr<SessionModel> signedIn() {
        auto model = std::make_unique<SessionModel>(
            dispatcher, [this] { return service; }, quick(), engine, guestRooms());
        EXPECT_TRUE(loaded(dispatcher, *model));
        return model;
    }

    // From now on whatever tells the group something, or something of one kind, waits, as for
    // relays that do not answer.
    void hold(std::optional<std::uint64_t> kind = {}) {
        service->setHub(hub);
        hub->add(service, "alice");
        feed = service->groupEvents([this, kind](const GroupEvent& event) {
            const auto* message = std::get_if<GroupMessage>(&event.payload);
            if (kind && (!message || message->kind != *kind)) return;
            ++held;
            released.wait();
        });
    }
    void release() { gate.set_value(); }

    // How often the group was told of something, such as a voice room left.
    long told(std::uint64_t kind) {
        const auto events = service->sentEvents();
        return std::count_if(events.begin(), events.end(),
                             [&](const auto& event) { return event.kind == kind; });
    }

    SessionModel::GuestRoomsFactory guestRooms() {
        return [this](const Account& account, std::shared_ptr<ChatService> chats,
                      std::shared_ptr<VoiceRoom> voice) {
            voiceOfRooms = voice;
            auto call = std::make_shared<GuestRoomCall>(guestEngine, [relay = relay] {
                return std::make_shared<kannu::test::FakeGuestRoomTransport>(relay);
            });
            return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                std::move(voice));
        };
    }

    TestDispatcher dispatcher;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<kannu::test::FakeGuestRelay> relay =
        std::make_shared<kannu::test::FakeGuestRelay>();
    std::shared_ptr<kannu::test::FakeCallEngine> guestEngine =
        std::make_shared<kannu::test::FakeCallEngine>();
    std::shared_ptr<VoiceRoom> voiceOfRooms;
    std::promise<void> gate;
    std::shared_future<void> released = gate.get_future().share();
    std::atomic<int> held = 0;
    std::shared_ptr<kannu::test::FakeGroupHub> hub = std::make_shared<kannu::test::FakeGroupHub>();
    std::unique_ptr<Subscription> feed;
    std::shared_ptr<kannu::test::FakeCallEngine> voiceEngine =
        std::make_shared<kannu::test::FakeCallEngine>();
    SessionModel::EngineFactory engine = [this] { return voiceEngine; };
};

TEST(SessionModel, makesGuestRoomsOnlyWithTheirFactoryAndAnEngine) {
    Rooms rooms;
    const auto made = [service = rooms.service] { return service; };

    SessionModel withBoth(rooms.dispatcher, made, quick(), rooms.engine, rooms.guestRooms());
    EXPECT_EQ(withBoth.guestRooms(), nullptr);
    ASSERT_TRUE(loaded(rooms.dispatcher, withBoth));
    ASSERT_NE(withBoth.guestRooms(), nullptr);
    EXPECT_EQ(rooms.voiceOfRooms, withBoth.voiceRoom()->room());

    SessionModel withoutFactory(rooms.dispatcher, made, quick(), rooms.engine);
    ASSERT_TRUE(loaded(rooms.dispatcher, withoutFactory));
    EXPECT_EQ(withoutFactory.guestRooms(), nullptr);

    SessionModel withoutEngine(rooms.dispatcher, made, quick(), {}, rooms.guestRooms());
    ASSERT_TRUE(loaded(rooms.dispatcher, withoutEngine));
    EXPECT_EQ(withoutEngine.guestRooms(), nullptr);
}

// Asks the session to leave and counts what the group was told by the time it says it has.
struct Leave {
    Leave(SessionModel& model, Rooms& rooms) {
        isUnderWay = model.leaveRoom([this, &rooms] {
            voiceLeaves = rooms.told(CallSignal::leaveKind);
            closedRooms = rooms.told(GuestRoomNotice::closedKind);
            done.set_value();
        });
    }
    // With the app's thread waiting too, as while Windows shuts down.
    bool isDone(std::chrono::milliseconds limit = std::chrono::seconds(10)) {
        return ended.wait_for(limit) == std::future_status::ready;
    }

    bool isUnderWay = false;
    std::promise<void> done;
    std::future<void> ended = done.get_future();
    long voiceLeaves = 0;
    long closedRooms = 0;
};

TEST(SessionModel, aDeviceIsInOneRoomAtATimeAndCanLeaveEither) {
    Rooms rooms;
    const auto model = rooms.signedIn();
    auto& voice = *model->voiceRoom();
    auto& guests = *model->guestRooms();
    EXPECT_FALSE(Leave(*model, rooms).isUnderWay);

    voice.join("group");
    ASSERT_TRUE(rooms.dispatcher.eventually([&] { return voice.joinedGroupId() == "group"; }));
    guests.make("group");
    ASSERT_TRUE(rooms.dispatcher.eventually(
        [&] { return guests.joinedGroupId() == "group" && voice.joinedGroupId().empty(); }));
    voice.join("group");
    ASSERT_TRUE(rooms.dispatcher.eventually(
        [&] { return voice.joinedGroupId() == "group" && guests.joinedGroupId().empty(); }));

    Leave first(*model, rooms);
    EXPECT_TRUE(first.isUnderWay);
    ASSERT_TRUE(first.isDone());
    EXPECT_EQ(first.voiceLeaves, 2);
    EXPECT_TRUE(rooms.dispatcher.eventually([&] { return voice.joinedGroupId().empty(); }));

    guests.make("group");
    ASSERT_TRUE(rooms.dispatcher.eventually([&] { return guests.joinedGroupId() == "group"; }));
    Leave second(*model, rooms);
    EXPECT_TRUE(second.isUnderWay);
    ASSERT_TRUE(second.isDone());
    EXPECT_EQ(second.closedRooms, 2);
    EXPECT_EQ(rooms.relay->subscriberCount(), 0);
    EXPECT_TRUE(rooms.dispatcher.eventually([&] { return guests.link("group").empty(); }));
}

TEST(SessionModel, aLeaveJustPressedIsWaitedForAsTheAppCloses) {
    for (const std::string pressed : {"leave of the voice room", "leave", "end"}) {
        SCOPED_TRACE(pressed);
        Rooms rooms;
        const auto model = rooms.signedIn();
        auto& voice = *model->voiceRoom();
        auto& guests = *model->guestRooms();
        const bool isVoice = pressed == "leave of the voice room";
        isVoice ? voice.join("group") : guests.make("group");
        const auto joined = [&] {
            return isVoice ? voice.joinedGroupId() : guests.joinedGroupId();
        };
        ASSERT_TRUE(rooms.dispatcher.eventually([&] { return joined() == "group"; }));

        rooms.hold();
        isVoice ? voice.leave() : pressed == "leave" ? guests.leave() : guests.end();
        ASSERT_TRUE(rooms.dispatcher.eventually(
            [&] { return rooms.held == 1 && joined().empty(); }));
        Leave leave(*model, rooms);
        Leave again(*model, rooms);
        EXPECT_TRUE(leave.isUnderWay);
        EXPECT_TRUE(again.isUnderWay);
        EXPECT_FALSE(leave.isDone(std::chrono::milliseconds(50)));
        rooms.release();
        EXPECT_TRUE(leave.isDone());
        EXPECT_TRUE(again.isDone());
        EXPECT_EQ(leave.voiceLeaves + leave.closedRooms, 1);
    }
}

TEST(SessionModel, aRoomStillBeingJoinedIsLeftAsTheAppCloses) {
    Rooms rooms;
    const auto model = rooms.signedIn();
    model->guestRooms()->make("group");
    ASSERT_TRUE(rooms.dispatcher.eventually(
        [&] { return model->guestRooms()->joinedGroupId() == "group"; }));
    // The guest room this device goes out of and the join wait to be sent.
    rooms.hold();
    model->voiceRoom()->join("group");
    ASSERT_TRUE(rooms.dispatcher.eventually([&] {
        return rooms.held > 0 && model->voiceRoom()->room()->state().joinedGroupId == "group";
    }));
    Leave leave(*model, rooms);
    EXPECT_TRUE(leave.isUnderWay);
    EXPECT_FALSE(leave.isDone(std::chrono::milliseconds(50)));
    rooms.release();
    ASSERT_TRUE(leave.isDone());
    EXPECT_EQ(leave.voiceLeaves, 1);
    EXPECT_EQ(leave.closedRooms, 1);
    EXPECT_FALSE(model->voiceRoom()->room()->state().joinedGroupId.has_value());
}

// The room given up for the other one may still wait for its relays.
TEST(SessionModel, theMicrophoneGoesOffWhileTheOtherRoomIsStillBeingLeft) {
    for (const bool signsOut : {true, false}) {
        for (const bool isVoiceOn : {true, false}) {
            SCOPED_TRACE(signsOut);
            SCOPED_TRACE(isVoiceOn);
            Rooms rooms;
            const auto model = rooms.signedIn();
            auto& voice = *model->voiceRoom();
            auto& guests = *model->guestRooms();
            const auto isIn = [&](bool inVoice) {
                return (inVoice ? voice.joinedGroupId() : guests.joinedGroupId()) == "group";
            };
            const auto isHeld = [&] {
                return isVoiceOn ? rooms.relay->waitingCount() == 1 : rooms.held == 1;
            };
            isVoiceOn ? guests.make("group") : voice.join("group");
            ASSERT_TRUE(rooms.dispatcher.eventually([&] { return isIn(!isVoiceOn); }));
            isVoiceOn ? rooms.relay->setHolds(true) : rooms.hold(CallSignal::leaveKind);
            isVoiceOn ? voice.join("group") : guests.make("group");
            const auto on = isVoiceOn ? rooms.voiceEngine : rooms.guestEngine;
            ASSERT_TRUE(rooms.dispatcher.eventually(
                [&] { return isIn(isVoiceOn) && on->startCount() == 1 && isHeld(); }));

            std::optional<Leave> leave;
            if (signsOut)
                model->signOut();
            else
                leave.emplace(*model, rooms);
            EXPECT_TRUE(rooms.dispatcher.eventually([&] { return on->stopCount() == 1; }));
            EXPECT_TRUE(isHeld());
            isVoiceOn ? rooms.relay->setHolds(false) : rooms.release();
            if (signsOut)
                EXPECT_TRUE(rooms.dispatcher.eventually(
                    [&] { return model->phase() == Phase::ready; }));
            else
                EXPECT_TRUE(leave->isDone());
        }
    }
}

TEST(SessionModel, aRoomNobodyWasToldOfIsGivenUpAsTheAppCloses) {
    Rooms rooms;
    const auto model = rooms.signedIn();
    rooms.dispatcher.hold();
    model->guestRooms()->make("group");
    Leave leave(*model, rooms);
    EXPECT_TRUE(leave.isUnderWay);
    rooms.dispatcher.letGo();
    ASSERT_TRUE(leave.isDone());
    EXPECT_FALSE(model->guestRooms()->rooms()->state().joinedGroupId.has_value());
    EXPECT_EQ(rooms.relay->subscriberCount(), 0);
    EXPECT_EQ(rooms.told(GuestRoomNotice::openKind), 0);
}

TEST(SessionModel, aLeaveNobodyCouldBeToldOfEndsAllTheSame) {
    Rooms rooms;
    const auto model = rooms.signedIn();
    model->guestRooms()->make("group");
    ASSERT_TRUE(rooms.dispatcher.eventually(
        [&] { return model->guestRooms()->joinedGroupId() == "group"; }));
    rooms.service->setSendFailure(Error(Error::Code::other, "no relay"));
    Leave leave(*model, rooms);
    EXPECT_TRUE(leave.isUnderWay);
    EXPECT_TRUE(leave.isDone());
    EXPECT_FALSE(model->guestRooms()->rooms()->state().joinedGroupId.has_value());
}

// A closed window: what is written in the chat "group", and whether the app may go.
struct Closing {
    explicit Closing(Rooms& rooms) : rooms(rooms) {
        Conversation conversation;
        conversation.canSend = true;
        rooms.service->setConversation("group", conversation);
        model = rooms.signedIn();
        chat = model->conversation("group");
        chat->observe();
        EXPECT_TRUE(rooms.dispatcher.eventually([&] { return chat->isLoaded(); }));
    }
    bool finish() {
        return model->finish([this] { ++finished; });
    }
    std::string draft() { return rooms.service->draft("group", kannu::test::testAccount("alice")); }

    Rooms& rooms;
    std::unique_ptr<SessionModel> model;
    std::shared_ptr<ConversationModel> chat;
    int finished = 0;
};

TEST(SessionModel, theAppGoesAtOnceWithNothingOnItsWay) {
    Rooms rooms;
    Closing closing(rooms);
    EXPECT_FALSE(closing.finish());
    const auto noAccount = session(rooms.dispatcher, std::make_shared<FakeChatService>());
    EXPECT_FALSE(noAccount->finish([] {}));
    ASSERT_TRUE(loaded(rooms.dispatcher, *noAccount));
    EXPECT_FALSE(noAccount->finish([] {}));
}

TEST(SessionModel, theAppWaitsForTheDraftAndTheMessageOnItsWay) {
    Rooms rooms;
    rooms.service->onSendText([&] { rooms.released.wait(); });
    Closing closing(rooms);
    closing.chat->setDraft("moi");
    closing.chat->send();
    closing.chat->setDraft("hei");
    EXPECT_TRUE(closing.finish());
    ASSERT_TRUE(rooms.dispatcher.eventually([&] { return closing.draft() == "moi\nhei"; }));
    EXPECT_EQ(closing.finished, 0);
    rooms.release();
    EXPECT_TRUE(rooms.dispatcher.eventually([&] { return closing.finished == 1; }));
    EXPECT_EQ(closing.draft(), "hei");
}

TEST(SessionModel, theAppWaitsForTheLeaveAndForTheDraft) {
    Rooms rooms;
    Closing closing(rooms);
    auto& voice = *closing.model->voiceRoom();
    voice.join("group");
    ASSERT_TRUE(rooms.dispatcher.eventually([&] { return voice.joinedGroupId() == "group"; }));
    rooms.hold(CallSignal::leaveKind);
    closing.chat->setDraft("moi");
    EXPECT_TRUE(closing.finish());
    ASSERT_TRUE(rooms.dispatcher.eventually(
        [&] { return rooms.held == 1 && closing.draft() == "moi"; }));
    rooms.dispatcher.runDue();
    EXPECT_EQ(closing.finished, 0);
    rooms.release();
    EXPECT_TRUE(rooms.dispatcher.eventually([&] { return closing.finished == 1; }));
}

}  // namespace
}  // namespace kannu::win
