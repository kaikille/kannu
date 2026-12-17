#include <gtest/gtest.h>

#include "fake_chat_service.h"
#include "kannu/win/chat_models.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeChatService;
using test::TestDispatcher;
using namespace std::chrono_literals;

std::vector<std::string> ids(const ChatRows& rows) {
    std::vector<std::string> result;
    for (const auto& chat : rows.rows()) result.push_back(chat.id);
    return result;
}

TEST(ChatListModel, invitationsAreKeptApartFromChats) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(dispatcher, kannu::test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openChatFeeds() == 1; }));
    service->pushChats({kannu::test::testChat("a"), kannu::test::testChat("b", true),
                        kannu::test::testChat("c")});
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isLoaded(); }));
    EXPECT_EQ(ids(model.chats()), (std::vector<std::string>{"a", "c"}));
    EXPECT_EQ(ids(model.invitations()), std::vector<std::string>{"b"});
    EXPECT_EQ(model.titles().size(), 3u);
}

TEST(ChatListModel, aListMarmotIsStillPreparingIsTriedAgain) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setNotReadyCount(2);
    ChatListModel model(dispatcher, kannu::test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openChatFeeds() == 1; }));
    EXPECT_FALSE(model.error().has_value());
}

TEST(ChatListModel, acceptingAndDecliningReachTheService) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(dispatcher, kannu::test::testAccount("me"), service);
    model.accept("g1");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.answering().empty(); }));
    model.decline("g2");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.answering().empty(); }));
    EXPECT_EQ(service->accepted(), std::vector<std::string>{"g1"});
    EXPECT_EQ(service->declined(), std::vector<std::string>{"g2"});
}

TEST(ChatListModel, aRefusedAnswerIsShown) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    ChatListModel model(dispatcher, kannu::test::testAccount("me"), service);
    model.accept("g1");
    ASSERT_TRUE(dispatcher.eventually([&] { return model.error().has_value(); }));
    EXPECT_EQ(model.error(), Error::Code::other);
    EXPECT_EQ(model.errorDetail(), "no");
    EXPECT_TRUE(model.answering().empty());
    model.clearError();
    EXPECT_FALSE(model.error().has_value());
    EXPECT_TRUE(model.errorDetail().empty());
}

TEST(ChatListModel, aNewChatKeepsTheRowsBeforeIt) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(dispatcher, kannu::test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openChatFeeds() == 1; }));
    service->pushChats({kannu::test::testChat("a")});
    ASSERT_TRUE(dispatcher.eventually([&] { return model.isLoaded(); }));
    std::vector<RowChange> changes;
    model.chats().changed.connect([&](const RowChange& change) { changes.push_back(change); });
    service->pushChats({kannu::test::testChat("a"), kannu::test::testChat("b")});
    ASSERT_TRUE(dispatcher.eventually([&] { return model.chats().size() == 2; }));
    EXPECT_EQ(changes, (std::vector<RowChange>{RowChange{false, {}, 1}}));
}

TEST(Rows, aChangedRowIsReplacedInPlaceAndAGoneRowResetsTheList) {
    ChatRows rows;
    std::vector<RowChange> changes;
    rows.changed.connect([&](const RowChange& change) { changes.push_back(change); });
    rows.replace({kannu::test::testChat("a"), kannu::test::testChat("b")});
    Chat renamed = kannu::test::testChat("b");
    renamed.title.name = "Sauna";
    rows.replace({kannu::test::testChat("a"), renamed});
    rows.replace({renamed});
    rows.replace({renamed});
    EXPECT_EQ(changes, (std::vector<RowChange>{RowChange{false, {}, 2}, RowChange{false, {1}, 0},
                                               RowChange{true, {}, 0}}));
}

std::unique_ptr<ConversationModel> conversation(TestDispatcher& dispatcher,
                                                std::shared_ptr<FakeChatService> service) {
    return std::make_unique<ConversationModel>(dispatcher, kannu::test::testAccount("me"), "g1",
                                               service, 5ms);
}

TEST(ConversationModel, sendingTrimsTheDraftAndClearsIt) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation());
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    model->setDraft("  moi  \n");
    EXPECT_TRUE(model->canSend());
    model->send();
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return service->sentTexts() == std::vector<std::string>{"moi"}; }));
    EXPECT_TRUE(model->draft().empty());
}

TEST(ConversationModel, nothingIsSentBeforeMarmotAllowsIt) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation({}, false));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    model->setDraft("moi");
    EXPECT_FALSE(model->canSend());
    model->send();
    dispatcher.runDue();
    EXPECT_TRUE(service->sentTexts().empty());
    EXPECT_EQ(model->draft(), "moi");
}

TEST(ConversationModel, aFailedSendPutsTheTextBack) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation());
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    service->setFailure(Error(Error::Code::other, "offline"));
    model->setDraft("moi");
    model->send();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->error().has_value(); }));
    EXPECT_EQ(model->draft(), "moi");
    EXPECT_EQ(model->errorDetail(), "offline");
}

TEST(ConversationModel, onlyTheNewestTextMessageMovesTheReadMarker) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation(
        {kannu::test::testMessage("m1"), kannu::test::testMessage("m2")}));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->messages().size() == 2; }));
    model->appeared("m1");
    model->appeared("m2");
    model->appeared("m2");
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return service->readMarks() == std::vector<std::string>{"m2"}; }));
    dispatcher.runDue();
    EXPECT_EQ(service->readMarks().size(), 1u);
}

TEST(ConversationModel, aConversationOpensWithMarmotsFirstSnapshot) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    Conversation shown = kannu::test::testConversation({kannu::test::testMessage("m1")});
    shown.title = {ChatTitle::Kind::unnamedGroup, {}, 3};
    service->setConversation("g1", shown);
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    EXPECT_EQ(model->title().kind, ChatTitle::Kind::unnamedGroup);
    EXPECT_EQ(model->title().memberCount, 3);
    ASSERT_EQ(model->messages().size(), 1u);
    EXPECT_EQ(std::get<std::string>(model->messages().rows()[0].content), "hello");
}

}  // namespace
}  // namespace kannu::win
