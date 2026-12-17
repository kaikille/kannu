#include <gtest/gtest.h>

#include "fake_chat_service.h"
#include "kannu/win/group_models.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeChatService;
using test::TestDispatcher;

// Calls MemberEntry::add and waits for its answer.
bool add(TestDispatcher& dispatcher, MemberEntry& entry) {
    std::optional<bool> answer;
    entry.add([&](bool added) { answer = added; });
    EXPECT_TRUE(dispatcher.eventually([&] { return answer.has_value(); }));
    return answer.value_or(false);
}

std::vector<std::string> memberIds(const std::vector<Member>& members) {
    std::vector<std::string> ids;
    for (const auto& member : members) ids.push_back(member.id);
    return ids;
}

TEST(GroupModels, aKeyIsAddedOnceAndNeverYourOwn) {
    TestDispatcher dispatcher;
    MemberEntry entry(dispatcher, kannu::test::testAccount("me"),
                      std::make_shared<FakeChatService>());
    entry.setReference("hello");
    EXPECT_FALSE(add(dispatcher, entry));
    EXPECT_EQ(entry.problem(), MemberProblem::notAKey);
    entry.setReference("npub1me");
    EXPECT_FALSE(add(dispatcher, entry));
    EXPECT_EQ(entry.problem(), MemberProblem::isYourself);
    entry.setReference(" npub1bob ");
    EXPECT_TRUE(add(dispatcher, entry));
    EXPECT_TRUE(entry.reference().empty());
    EXPECT_EQ(entry.problem(), MemberProblem::none);
    entry.setReference("npub1bob");
    EXPECT_FALSE(add(dispatcher, entry));
    EXPECT_EQ(entry.problem(), MemberProblem::alreadyListed);
    EXPECT_EQ(memberIds(entry.members().rows()), std::vector<std::string>{"bob"});
    entry.remove("bob");
    EXPECT_TRUE(entry.members().rows().empty());
}

TEST(GroupModels, creatingAGroupAddsTheKeyStillInTheField) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    NewGroupModel model(dispatcher, kannu::test::testAccount("me"), service);
    EXPECT_FALSE(model.canCreate());
    model.setName(" Sauna ");
    model.entry().setReference("npub1bob");
    model.create();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.createdGroupId().empty(); }));
    const auto created = service->createdGroups();
    ASSERT_EQ(created.size(), 1u);
    EXPECT_EQ(created[0].name, "Sauna");
    EXPECT_EQ(memberIds(created[0].members), std::vector<std::string>{"bob"});
    EXPECT_EQ(model.createdGroupId(), "group-1");
    EXPECT_TRUE(model.notAdded().empty());
    EXPECT_TRUE(model.isDone());
}

TEST(GroupModels, aTypoInTheFieldStopsTheCreation) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    NewGroupModel model(dispatcher, kannu::test::testAccount("me"), service);
    model.setName("Sauna");
    model.entry().setReference("bob");
    model.create();
    ASSERT_TRUE(
        dispatcher.eventually([&] { return model.entry().problem() == MemberProblem::notAKey; }));
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isCreating(); }));
    EXPECT_TRUE(service->createdGroups().empty());
}

TEST(GroupModels, noGroupIsCreatedWhenNobodyNamedCanBeAdded) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setMemberOutcomes({MemberOutcome::Status::notReachable});
    NewGroupModel model(dispatcher, kannu::test::testAccount("me"), service);
    model.setName("Sauna");
    model.entry().setReference("npub1bob");
    model.create();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.notAdded().empty(); }));
    EXPECT_TRUE(model.createdGroupId().empty());
    EXPECT_FALSE(model.isDone());
    EXPECT_EQ(model.notAdded()[0],
              (NotAdded{"bob", "npub1bob", MemberOutcome::Status::notReachable}));
}

TEST(GroupModels, anInvitationReportsWhoCouldNotBeAdded) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setMemberOutcomes(
        {MemberOutcome::Status::added, MemberOutcome::Status::needsAppUpdate});
    InviteModel model(dispatcher, kannu::test::testAccount("me"), "g1", service);
    EXPECT_FALSE(model.canInvite());
    model.entry().setReference("npub1bob");
    EXPECT_TRUE(add(dispatcher, model.entry()));
    model.entry().setReference("npub1carol");
    model.invite();
    ASSERT_TRUE(dispatcher.eventually([&] { return !model.notAdded().empty(); }));
    ASSERT_EQ(service->invited().size(), 1u);
    EXPECT_EQ(memberIds(service->invited()[0]), (std::vector<std::string>{"bob", "carol"}));
    EXPECT_EQ(model.notAdded()[0].memberId, "carol");
    EXPECT_EQ(model.notAdded()[0].status, MemberOutcome::Status::needsAppUpdate);
    EXPECT_FALSE(model.isDone());
}

}  // namespace
}  // namespace kannu::win
