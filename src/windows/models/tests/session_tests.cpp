#include <gtest/gtest.h>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "kannu/win/session_model.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeChatService;
using test::TestDispatcher;

std::unique_ptr<SessionModel> session(TestDispatcher& dispatcher,
                                      std::shared_ptr<FakeChatService> service) {
    return std::make_unique<SessionModel>(
        dispatcher, [service] { return service; }, std::chrono::milliseconds(5));
}

bool loaded(TestDispatcher& dispatcher, SessionModel& model) {
    model.load();
    return dispatcher.eventually([&] { return model.phase() != Phase::loading; });
}

TEST(SessionModel, aDeviceWithNoAccountShowsTheWelcomeScreen) {
    TestDispatcher dispatcher;
    auto model = session(dispatcher, std::make_shared<FakeChatService>());
    ASSERT_TRUE(loaded(dispatcher, *model));
    EXPECT_EQ(model->phase(), Phase::welcome);
}

TEST(SessionModel, aStorageRootAnotherProcessHoldsIsReported) {
    TestDispatcher dispatcher;
    SessionModel model(dispatcher, []() -> std::shared_ptr<ChatService> {
        throw Error(Error::Code::storageBusy, "busy");
    });
    ASSERT_TRUE(loaded(dispatcher, model));
    EXPECT_EQ(model.phase(), Phase::unavailable);
    EXPECT_EQ(model.unavailableError(), Error::Code::storageBusy);
    EXPECT_TRUE(model.unavailableDetail().empty());
}

TEST(SessionModel, creatingAnAccountEntersTheChatsAndWatchesPublication) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSetupStates({AccountSetupState::localReady, AccountSetupState::publishing,
                             AccountSetupState::networkReady});
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
    model->createAccount();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->phase() == Phase::ready; }));
    EXPECT_EQ(model->account()->id, "created");
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return model->pendingSetup() == AccountSetupState::publishing; }));
    EXPECT_TRUE(dispatcher.eventually([&] { return !model->pendingSetup().has_value(); }));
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
    auto model = session(dispatcher, std::make_shared<FakeChatService>());
    ASSERT_TRUE(loaded(dispatcher, *model));
    model->signInWithKey("npub1abc");
    ASSERT_TRUE(dispatcher.eventually([&] { return model->error().has_value(); }));
    EXPECT_EQ(model->error(), Error::Code::invalidSecretKey);
    EXPECT_EQ(model->phase(), Phase::welcome);
    model->clearError();
    EXPECT_FALSE(model->error().has_value());
}

TEST(SessionModel, aFinishedSignInEntersTheChats) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setSignInResults({kannu::test::testSignIn(1), kannu::test::testSignIn(2, true)});
    auto model = session(dispatcher, service);
    ASSERT_TRUE(loaded(dispatcher, *model));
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

TEST(SessionModel, anAccountGetsAVoiceRoomOnlyWithAnEngine) {
    TestDispatcher dispatcher;
    auto without = session(dispatcher, std::make_shared<FakeChatService>());
    ASSERT_TRUE(loaded(dispatcher, *without));
    without->createAccount();
    ASSERT_TRUE(dispatcher.eventually([&] { return without->phase() == Phase::ready; }));
    EXPECT_EQ(without->voiceRoom(), nullptr);

    auto service = std::make_shared<FakeChatService>();
    SessionModel with(
        dispatcher, [service] { return service; }, std::chrono::milliseconds(5),
        [] { return std::make_shared<kannu::test::FakeCallEngine>(); });
    ASSERT_TRUE(loaded(dispatcher, with));
    EXPECT_EQ(with.voiceRoom(), nullptr);
    with.createAccount();
    ASSERT_TRUE(dispatcher.eventually([&] { return with.phase() == Phase::ready; }));
    EXPECT_NE(with.voiceRoom(), nullptr);
}

}  // namespace
}  // namespace kannu::win
