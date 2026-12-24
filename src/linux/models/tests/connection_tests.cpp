#include <gtest/gtest.h>

#include "eventually.h"
#include "fake_chat_service.h"
#include "kannu/models/connection_model.h"
#include "kannu/models/session_model.h"

namespace kannu::models {
namespace {

using test::eventually;
using test::FakeChatService;
using namespace std::chrono_literals;

TEST(ConnectionModel, tellsOfALossAndOfItsEnd) {
    auto service = std::make_shared<FakeChatService>();
    ConnectionModel model(service, 5ms);
    int changes = 0;
    QObject::connect(&model, &ConnectionModel::isLostChanged, [&] { ++changes; });
    ASSERT_TRUE(eventually([&] { return service->connectionLooks() > 5; }));
    EXPECT_FALSE(model.isLost());
    service->setIsConnected(false);
    EXPECT_TRUE(eventually([&] { return model.isLost(); }));
    service->setIsConnected(true);
    EXPECT_TRUE(eventually([&] { return !model.isLost(); }));
    EXPECT_EQ(changes, 2);
}

TEST(ConnectionModel, aLookThatFailsChangesNothingAndTheNextOneComes) {
    auto service = std::make_shared<FakeChatService>();
    service->setConnectionFailure(Error(Error::Code::other, "no"));
    ConnectionModel model(service, 5ms);
    ASSERT_TRUE(eventually([&] { return service->connectionLooks() > 5; }));
    EXPECT_FALSE(model.isLost());
    service->setIsConnected(false);
    service->setConnectionFailure({});
    EXPECT_TRUE(eventually([&] { return model.isLost(); }));
}

TEST(ConnectionModel, isThereWhileAnAccountIsSignedIn) {
    auto service = std::make_shared<FakeChatService>();
    SessionModel session([service] { return service; }, 5ms);
    EXPECT_EQ(session.connection(), nullptr);
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Welcome; }));
    EXPECT_EQ(session.connection(), nullptr);
    session.createAccount();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_NE(session.connection(), nullptr);
    session.signOut();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Welcome; }));
    EXPECT_EQ(session.connection(), nullptr);
}

}  // namespace
}  // namespace kannu::models
