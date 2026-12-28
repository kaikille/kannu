#include <gtest/gtest.h>

#include <atomic>
#include <fstream>
#include <iterator>
#include <set>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "gate.h"
#include "kannu/call_signal.h"
#include "kannu/models/conversation_model.h"
#include "kannu/models/session_model.h"
#include "kannu/models/voice_room_model.h"
#include "temporary_folder.h"

namespace kannu::models {
namespace {

using test::eventually;
using test::FakeChatService;
using Phase = KannuEnums::Phase;

std::unique_ptr<SessionModel> session(std::shared_ptr<FakeChatService> service) {
    return std::make_unique<SessionModel>([service] { return service; },
                                          std::chrono::milliseconds(5));
}

bool loaded(SessionModel& model) {
    model.load();
    return eventually([&] { return model.phase() != Phase::Loading; });
}

// A device whose first start could not make a key, on the screen that asks.
std::unique_ptr<SessionModel> askingSession(std::shared_ptr<FakeChatService> service) {
    service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    auto model = session(service);
    EXPECT_TRUE(loaded(*model));
    EXPECT_EQ(model->phase(), Phase::Welcome);
    service->setCreationFailure({});
    model->clearError();
    return model;
}

TEST(SessionModel, aDeviceWithNoAccountGetsANewKeyWithoutAsking) {
    auto service = std::make_shared<FakeChatService>();
    service->setSetupStates({AccountSetupState::localReady, AccountSetupState::publishing,
                             AccountSetupState::networkReady});
    auto model = session(service);
    std::vector<Phase> phases;
    QObject::connect(model.get(), &SessionModel::phaseChanged,
                     [&] { phases.push_back(model->phase()); });
    ASSERT_TRUE(loaded(*model));
    EXPECT_EQ(phases, std::vector<Phase>{Phase::Ready});
    EXPECT_EQ(model->accountId(), "created");
    EXPECT_EQ(service->creations(), 1);
    EXPECT_TRUE(eventually(
        [&] { return model->pendingSetup() == KannuEnums::SetupState::Publishing; }));
    EXPECT_TRUE(
        eventually([&] { return model->pendingSetup() == KannuEnums::SetupState::None; }));
}

TEST(SessionModel, aKeyThatCannotBeMadeIsReportedOnTheWelcomeScreen) {
    auto service = std::make_shared<FakeChatService>();
    service->setCreationFailure(Error(Error::Code::other, "no keyring"));
    auto model = session(service);
    ASSERT_TRUE(loaded(*model));
    EXPECT_EQ(model->phase(), Phase::Welcome);
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::Other);
    EXPECT_FALSE(model->isWorking());
    service->setCreationFailure({});
    model->createAccount();
    ASSERT_TRUE(eventually([&] { return model->phase() == Phase::Ready; }));
    EXPECT_EQ(model->accountId(), "created");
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
         Phase::Unavailable},
        {"the keyring cannot be read, which fails the start",
         [&](FakeChatService& service) {
             service.setAccounts({test::testAccount("alice")});
             service.setFailure(failure);
         },
         Phase::Unavailable},
        {"another Kannu holds the storage",
         [](FakeChatService& service) {
             service.setFailure(Error(Error::Code::storageBusy, "busy"));
         },
         Phase::Unavailable},
        {"a sign-in is under way",
         [](FakeChatService& service) {
             service.setAccounts({test::testAccount("imported")});
             service.setPending(test::testSignIn());
         },
         Phase::SigningIn},
        {"a sign-out stopped with the account still there",
         [](FakeChatService& service) {
             service.setAccounts({test::testAccount("alice")});
             service.setUnreadSignOut(SignOutResult::interrupted());
         },
         Phase::Ready},
        {"a sign-out left something and nobody was told",
         [](FakeChatService& service) {
             service.setUnreadSignOut(SignOutResult::interrupted());
         },
         Phase::Welcome},
    };
    for (const auto& each : cases) {
        SCOPED_TRACE(each.name);
        auto service = std::make_shared<FakeChatService>();
        each.prepare(*service);
        SessionModel model([service] { return service; }, std::chrono::milliseconds(5), {}, {},
                           nullptr, nullptr, {}, ConnectionWatch::interval,
                           std::chrono::milliseconds(50));
        ASSERT_TRUE(loaded(model));
        EXPECT_EQ(model.phase(), each.phase);
        EXPECT_EQ(service->creations(), 0);
    }
}

TEST(SessionModel, aSignOutIsFollowedByANewKey) {
    auto service = std::make_shared<FakeChatService>();
    auto model = session(service);
    ASSERT_TRUE(loaded(*model));
    ASSERT_EQ(service->creations(), 1);
    std::set<Phase> phases;
    QObject::connect(model.get(), &SessionModel::phaseChanged,
                     [&] { phases.insert(model->phase()); });
    model->signOut();
    ASSERT_TRUE(eventually([&] { return model->phase() == Phase::Ready; }));
    EXPECT_EQ(phases, (std::set{Phase::Loading, Phase::SigningOut, Phase::Ready}));
    EXPECT_EQ(service->signedOut().size(), 1u);
    EXPECT_EQ(service->creations(), 2);
    EXPECT_TRUE(eventually([&] { return !service->unreadSignOut(); }));
}

std::string textOf(const std::filesystem::path& file) {
    std::ifstream stream(file);
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

TEST(SessionModel, theLogOfTheCallsGoesWithTheAccount) {
    const test::TemporaryFolder folder;
    const auto file = folder.path() / "voice.log";
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    service->setMembers({"alice"}, "group");
    SessionModel model([service] { return service; }, std::chrono::milliseconds(5),
                       [] { return std::make_shared<test::FakeCallEngine>(); }, {}, nullptr,
                       nullptr, std::make_shared<CallLog>(file));
    ASSERT_TRUE(loaded(model));
    model.voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return model.voiceRoom()->joinedGroupId() == "group"; }));
    EXPECT_NE(textOf(file).find("sent 4810"), std::string::npos) << textOf(file);

    model.signOut();
    ASSERT_TRUE(eventually(
        [&] { return model.phase() == Phase::Ready && model.accountId() == "created"; }));
    EXPECT_EQ(textOf(file), "");
    // The next account's calls are kept again.
    service->setMembers({"created"}, "group");
    model.voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return model.voiceRoom()->joinedGroupId() == "group"; }));
    EXPECT_NE(textOf(file).find("sent 4810"), std::string::npos) << textOf(file);
}

// Such as after a sign-out that ended with the app.
TEST(SessionModel, aStartWithNoAccountEmptiesTheLogOfTheCalls) {
    const test::TemporaryFolder folder;
    const auto file = folder.path() / "voice.log";
    const auto log = std::make_shared<CallLog>(file);
    const auto start = [&](std::shared_ptr<FakeChatService> service) {
        SessionModel model([service] { return service; }, std::chrono::milliseconds(5), {}, {},
                           nullptr, nullptr, log);
        ASSERT_TRUE(loaded(model));
        EXPECT_EQ(model.phase(), Phase::Ready);
    };
    log->note("of an earlier account");
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    start(service);
    EXPECT_NE(textOf(file), "") << "Alice is still there";
    start(std::make_shared<FakeChatService>());
    EXPECT_EQ(textOf(file), "");
}

TEST(SessionModel, aStorageRootAnotherProcessHoldsIsReported) {
    SessionModel model(
        []() -> std::shared_ptr<ChatService> {
            throw Error(Error::Code::storageBusy, "busy");
        },
        std::chrono::milliseconds(5), {}, {}, nullptr, nullptr, {}, ConnectionWatch::interval,
        std::chrono::milliseconds(50));
    ASSERT_TRUE(loaded(model));
    EXPECT_EQ(model.phase(), Phase::Unavailable);
    EXPECT_EQ(model.unavailableError(), KannuEnums::ErrorCode::StorageBusy);
}

TEST(SessionModel, aStorageRootThatAClosingAppHoldsOpensOnceItIsFree) {
    auto service = std::make_shared<FakeChatService>();
    std::atomic<int> tries = 0;
    SessionModel model(
        [&]() -> std::shared_ptr<ChatService> {
            if (++tries < 3) throw Error(Error::Code::storageBusy, "busy");
            return service;
        },
        std::chrono::milliseconds(5), {}, {}, nullptr, nullptr, {}, ConnectionWatch::interval,
        std::chrono::seconds(1));
    ASSERT_TRUE(loaded(model));
    EXPECT_EQ(model.phase(), Phase::Ready);
    EXPECT_EQ(tries, 3);
}

TEST(SessionModel, anExistingAccountOpensWithoutTheWelcomeScreen) {
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    auto model = session(service);
    ASSERT_TRUE(loaded(*model));
    EXPECT_EQ(model->phase(), Phase::Ready);
    EXPECT_EQ(model->accountId(), "alice");
}

TEST(SessionModel, anUnfinishedSignInResumesAfterARestart) {
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("imported")});
    service->setPending(test::testSignIn());
    auto model = session(service);
    ASSERT_TRUE(loaded(*model));
    EXPECT_EQ(model->phase(), Phase::SigningIn);
    EXPECT_NE(model->signIn(), nullptr);
}

TEST(SessionModel, aCancelledSignInOpensTheStorageAgainSoThatItIsErased) {
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({test::testAccount("imported")});
    service->setPending(test::testSignIn());
    std::atomic<int> starts = 0;
    std::atomic<bool> openingFails = false;
    SessionModel model(
        [&]() -> std::shared_ptr<ChatService> {
            ++starts;
            if (openingFails) throw Error(Error::Code::other, "no");
            return service;
        },
        std::chrono::milliseconds(5));
    ASSERT_TRUE(loaded(model));
    ASSERT_EQ(model.phase(), Phase::SigningIn);
    ASSERT_TRUE(eventually([&] { return !model.signIn()->isWorking(); }));
    model.signIn()->cancel();
    ASSERT_TRUE(eventually([&] { return model.phase() == Phase::Welcome; }));
    EXPECT_EQ(model.signIn(), nullptr);
    EXPECT_EQ(service->closeCount(), 1);
    EXPECT_EQ(starts, 2);
    EXPECT_EQ(service->creations(), 0);

    service->setSignInResults({test::testSignIn(), test::testSignIn()});
    model.signInWithKey("nsec1imported");
    ASSERT_TRUE(eventually(
        [&] { return model.phase() == Phase::SigningIn && !model.signIn()->isWorking(); }));
    openingFails = true;
    model.signIn()->cancel();
    ASSERT_TRUE(eventually([&] { return model.phase() == Phase::Unavailable; }));
}

TEST(SessionModel, aBadSecretKeyStaysOnTheWelcomeScreenWithAnError) {
    auto model = askingSession(std::make_shared<FakeChatService>());
    model->signInWithKey("npub1abc");
    ASSERT_TRUE(eventually([&] { return model->error() != KannuEnums::ErrorCode::None; }));
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::InvalidSecretKey);
    EXPECT_EQ(model->phase(), Phase::Welcome);
    model->clearError();
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
}

TEST(SessionModel, aFinishedSignInEntersTheChats) {
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({test::testSignIn(1), test::testSignIn(2, true)});
    auto model = askingSession(service);
    model->signInWithKey("nsec1abc");
    ASSERT_TRUE(eventually([&] { return model->phase() == Phase::SigningIn; }));
    service->setAccounts({test::testAccount("imported")});
    model->signIn()->run();
    EXPECT_TRUE(eventually([&] { return model->phase() == Phase::Ready; }));
    EXPECT_EQ(model->accountId(), "imported");
}

TEST(SessionModel, makesTheOtherScreensOnlyOnceSignedIn) {
    auto service = std::make_shared<FakeChatService>();
    auto model = session(service);
    EXPECT_EQ(model->chatList(), nullptr);
    service->setAccounts({test::testAccount("alice")});
    ASSERT_TRUE(loaded(*model));
    EXPECT_NE(model->chatList(), nullptr);
    EXPECT_NE(model->newGroup(), nullptr);
    EXPECT_NE(model->invite("g1"), nullptr);
    QPointer<ConversationModel> first = model->conversation("g1");
    ASSERT_TRUE(first);
    EXPECT_EQ(first->parent(), model.get());
    EXPECT_EQ(model->conversation(""), nullptr);

    QPointer<ConversationModel> second = model->conversation("g2");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_FALSE(first);
    EXPECT_TRUE(second);
}

TEST(SessionModel, comingBackToTheFrontTellsMarmotTheNetworkIsBack) {
    auto service = std::make_shared<FakeChatService>();
    auto model = session(service);
    ASSERT_TRUE(loaded(*model));
    model->becameActive();
    EXPECT_TRUE(eventually([&] { return service->restoredConnectivity() == 1; }));
}

SignInProgress::Step noticeStep() {
    return {SignInProgress::StepKind::deviceNotice, SignInProgress::Status::needsInput,
            {SignInProgress::Action::continueAnyway}, {}};
}

// An app with a chat and a voice room, whose window is closed.
class ClosingTest : public testing::Test {
protected:
    void open(std::chrono::milliseconds limit = std::chrono::seconds(30)) {
        service->setAccounts({test::testAccount("alice")});
        service->setMembers({"alice"}, "group");
        Conversation conversation;
        conversation.canSend = true;
        service->setConversation("group", conversation);
        model = std::make_unique<SessionModel>(
            [this] { return service; }, std::chrono::milliseconds(5),
            [] { return std::make_shared<test::FakeCallEngine>(); },
            SessionModel::GuestRoomsFactory(), nullptr, nullptr, nullptr, ConnectionWatch::interval,
            limit);
        QObject::connect(model.get(), &SessionModel::finished, [this] { ++finished; });
        QObject::connect(model.get(), &SessionModel::endWanted, [this] { ++ended; });
        ASSERT_TRUE(loaded(*model));
        chat = model->conversation("group");
        chat->observe();
        ASSERT_TRUE(eventually([&] { return chat->isLoaded(); }));
    }
    std::string draft() { return service->draft("group", test::testAccount("alice")); }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    test::Gate gate;
    std::unique_ptr<SessionModel> model;
    ConversationModel* chat = nullptr;
    int finished = 0;
    int ended = 0;
};

TEST_F(ClosingTest, theAppGoesAtOnceWithNothingOnItsWay) {
    open();
    EXPECT_FALSE(model->finish());
    model->signOut();
    ASSERT_TRUE(eventually([&] { return model->phase() == Phase::Ready; }));
    EXPECT_FALSE(model->finish());
}

TEST_F(ClosingTest, theAppWaitsForTheDraftAndTheMessageOnItsWay) {
    open();
    gate.shut();
    service->onSendText([this] { gate.pass(); });
    chat->setDraft("moi");
    chat->send();
    chat->setDraft("hei");
    EXPECT_TRUE(model->finish());
    EXPECT_TRUE(model->finish()) << "closed once more";
    ASSERT_TRUE(eventually([&] { return draft() == "moi\nhei"; }));
    EXPECT_EQ(finished, 0);
    gate.open();
    EXPECT_TRUE(eventually([&] { return finished == 1; }));
    EXPECT_EQ(draft(), "hei");
    EXPECT_EQ(ended, 0);
}

TEST_F(ClosingTest, theAppWaitsForTheLeaveOfItsRoom) {
    open();
    auto* voice = model->voiceRoom();
    voice->join("group");
    ASSERT_TRUE(eventually([&] { return voice->joinedGroupId() == "group"; }));
    gate.shut();
    service->onSendEvent([this](const FakeChatService::SentEvent& event) {
        if (event.kind == CallSignal::leaveKind) gate.pass();
    });
    EXPECT_TRUE(model->finish());
    ASSERT_TRUE(eventually([&] { return gate.holdsOne(); }));
    QCoreApplication::processEvents();
    EXPECT_EQ(finished, 0);
    gate.open();
    EXPECT_TRUE(eventually([&] { return finished == 1; }));
    EXPECT_FALSE(model->finish());
}

TEST_F(ClosingTest, theAppWaitsForALeaveJustPressed) {
    open();
    auto* voice = model->voiceRoom();
    voice->join("group");
    ASSERT_TRUE(eventually([&] { return voice->joinedGroupId() == "group"; }));
    gate.shut();
    service->onSendEvent([this](const FakeChatService::SentEvent&) { gate.pass(); });
    voice->leave();
    ASSERT_TRUE(eventually([&] { return gate.holdsOne() && voice->joinedGroupId().isEmpty(); }));
    EXPECT_TRUE(model->finish());
    gate.open();
    EXPECT_TRUE(eventually([&] { return finished == 1; }));
}

TEST_F(ClosingTest, theAppWaitsOnlySoLongAndTheMessageIsInTheDraft) {
    open(std::chrono::milliseconds(200));
    gate.shut();
    service->onSendText([this] { gate.pass(); });
    chat->setDraft("moi");
    chat->send();
    EXPECT_TRUE(model->finish());
    EXPECT_TRUE(eventually([&] { return ended == 1; }));
    EXPECT_EQ(finished, 0);
    EXPECT_EQ(draft(), "moi");
}

TEST(SignInModel, theChecksStopAtTheDeviceNoticeAndGoOnAfterTheAnswer) {
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({test::testSignIn(2, false, {noticeStep()}), test::testSignIn(3),
                               test::testSignIn(4, true)});
    SignInModel model(test::testSignIn(1), service);
    bool finished = false;
    QObject::connect(&model, &SignInModel::finished, [&] { finished = true; });
    model.run();
    ASSERT_TRUE(eventually([&] { return model.progress().revision == 2 && !model.isWorking(); }));
    EXPECT_TRUE(model.needsUser());
    EXPECT_TRUE(model.showsDeviceNotice());
    EXPECT_FALSE(finished);
    const QVariantMap step = model.steps().at(0).toMap();
    EXPECT_EQ(step["kind"].value<KannuEnums::SignInStep>(), KannuEnums::SignInStep::DeviceNotice);
    EXPECT_TRUE(step["needsAnswer"].toBool());
    model.performAction(KannuEnums::SignInAction::ContinueAnyway,
                        KannuEnums::SignInStep::DeviceNotice);
    ASSERT_TRUE(eventually([&] { return model.isReady(); }));
    EXPECT_EQ(service->commands(),
              (std::vector<SignInCommand>{{SignInCommand::Kind::acknowledgeDeviceNotice,
                                           SignInProgress::StepKind::deviceNotice}}));
    EXPECT_TRUE(finished);
}

TEST(SignInModel, anOlderUpdateDoesNotReplaceANewerOne) {
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({test::testSignIn(5, false, {noticeStep()})});
    SignInModel model(test::testSignIn(1), service);
    model.run();
    ASSERT_TRUE(eventually([&] { return model.progress().revision == 5; }));
    ASSERT_TRUE(eventually([&] { return service->openSignInFeeds() == 1 && !model.isWorking(); }));
    service->pushSignIn(test::testSignIn(3));
    service->pushSignIn(test::testSignIn(6, false, {noticeStep()}));
    EXPECT_TRUE(eventually([&] { return model.progress().revision == 6; }));
}

TEST(SignInModel, aProposalShowsEachRelayAndWaitsForTheUser) {
    auto service = std::make_shared<FakeChatService>();
    SignInProgress proposed = test::testSignIn(2);
    proposed.proposal = SignInProgress::Proposal{SignInProgress::StepKind::inboxRelays,
                                                 {"wss://a", "wss://b"}, true};
    service->setSignInResults({proposed});
    SignInModel model(test::testSignIn(1), service);
    model.run();
    ASSERT_TRUE(eventually([&] { return model.hasProposal(); }));
    EXPECT_EQ(model.proposalStep(), KannuEnums::SignInStep::InboxRelays);
    EXPECT_EQ(model.proposalRelays(), (QStringList{"wss://a", "wss://b"}));
    EXPECT_TRUE(model.proposalIsInconclusive());
    EXPECT_TRUE(model.needsUser());
}

TEST(SignInModel, cancellingRemovesTheAccountAndEndsTheSignIn) {
    auto service = std::make_shared<FakeChatService>();
    SignInModel model(test::testSignIn(), service);
    bool finished = false;
    QObject::connect(&model, &SignInModel::finished, [&] { finished = true; });
    model.cancel();
    ASSERT_TRUE(eventually([&] { return finished; }));
    EXPECT_EQ(service->cancelledSignIns(), std::vector<std::string>{"imported"});
}

}  // namespace
}  // namespace kannu::models
