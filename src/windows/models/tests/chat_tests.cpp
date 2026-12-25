#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_chat_service.h"
#include "gate.h"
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

TEST(ConnectionModel, tellsOfALossAndOfItsEnd) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    ConnectionModel model(dispatcher, service, 5ms);
    int changes = 0;
    model.changed.connect([&] { ++changes; });
    ASSERT_TRUE(dispatcher.eventually([&] { return service->connectionLooks() > 5; }));
    EXPECT_FALSE(model.isLost());
    service->setIsConnected(false);
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isLost(); }));
    service->setIsConnected(true);
    EXPECT_TRUE(dispatcher.eventually([&] { return !model.isLost(); }));
    EXPECT_EQ(changes, 2);
}

TEST(ConnectionModel, aLookThatFailsChangesNothingAndTheNextOneComes) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setConnectionFailure(Error(Error::Code::other, "no"));
    ConnectionModel model(dispatcher, service, 5ms);
    ASSERT_TRUE(dispatcher.eventually([&] { return service->connectionLooks() > 5; }));
    EXPECT_FALSE(model.isLost());
    service->setIsConnected(false);
    service->setConnectionFailure({});
    EXPECT_TRUE(dispatcher.eventually([&] { return model.isLost(); }));
}

TEST(Rows, aChangedRowIsReplacedInPlaceAndARowGoneFromTheEndResetsTheList) {
    ChatRows rows;
    std::vector<RowChange> changes;
    rows.changed.connect([&](const RowChange& change) { changes.push_back(change); });
    rows.replace({kannu::test::testChat("a"), kannu::test::testChat("b")});
    Chat renamed = kannu::test::testChat("b");
    renamed.title.name = "Sauna";
    rows.replace({kannu::test::testChat("a"), renamed});
    rows.replace({kannu::test::testChat("a")});
    rows.replace({kannu::test::testChat("a")});
    EXPECT_EQ(changes, (std::vector<RowChange>{RowChange{false, {}, 2}, RowChange{false, {1}, 0},
                                               RowChange{true, {}, 0}}));
}

// A chat holds the newest 200 messages, so past them each one that comes takes the oldest out.
TEST(Rows, theOldestRowsGoAndOlderOnesComeWithoutAReset) {
    const auto rows = [](std::initializer_list<const char*> ids) {
        std::vector<MessageRow> messages;
        for (const auto* id : ids) messages.push_back({kannu::test::testMessage(id)});
        return messages;
    };
    const auto change = [&](std::vector<MessageRow> from, std::vector<MessageRow> to) {
        MessageRows list;
        list.replace(std::move(from));
        std::optional<RowChange> last;
        list.changed.connect([&](const RowChange& next) { last = next; });
        list.replace(std::move(to));
        return last;
    };
    EXPECT_EQ(change(rows({"1", "2", "3"}), rows({"2", "3", "4"})), (RowChange{false, {}, 1, 1}));
    EXPECT_EQ(change(rows({"1", "2", "3"}), rows({"3", "4", "5"})), (RowChange{false, {}, 2, 2}));
    EXPECT_EQ(change(rows({"1", "2", "3"}), rows({"2", "3"})), (RowChange{false, {}, 0, 1}));
    auto edited = rows({"2", "3", "4"});
    edited[1].content = DeletedMessage();
    EXPECT_EQ(change(rows({"1", "2", "3"}), edited), (RowChange{false, {1}, 1, 1}));
    EXPECT_EQ(change(rows({"3", "4"}), rows({"1", "2", "3", "4"})),
              (RowChange{false, {}, 0, 0, 2}));
    EXPECT_EQ(change(rows({"2", "3"}), rows({"1", "2", "3", "4"})), (RowChange{false, {}, 1, 0, 1}));
    EXPECT_EQ(change(rows({"3", "4"}), edited), (RowChange{false, {1}, 0, 0, 1}));
    const RowChange reset{true, {}, 0};
    EXPECT_EQ(change(rows({"1", "2"}), rows({"3", "4"})), reset) << "none stays";
    EXPECT_EQ(change(rows({"1", "3"}), rows({"1", "2", "3"})), reset) << "one between";
}

TEST(Rows, aListThatTakesInEveryChangeShowsTheRowsInTheirOrder) {
    using Ids = std::vector<std::string>;
    const Ids shown{"a", "b", "c", "d"};
    // Each order of each choice of these, two of them new.
    for (unsigned chosen = 0; chosen < 64; ++chosen) {
        Ids wanted;
        for (unsigned i = 0; i < 6; ++i)
            if (chosen & 1u << i) wanted.push_back(std::string(1, static_cast<char>('a' + i)));
        do {
            Ids list = shown;
            ChatRows rows;
            std::vector<Chat> before;
            for (const auto& id : shown) before.push_back(kannu::test::testChat(id));
            rows.replace(before);
            rows.changed.connect([&](const RowChange& change) {
                const auto now = ids(rows);
                if (change.reset) list.clear();
                list.erase(list.begin(),
                           list.begin() + static_cast<std::ptrdiff_t>(change.dropped));
                list.insert(list.begin(), now.begin(),
                            now.begin() + static_cast<std::ptrdiff_t>(change.prepended));
                const auto added = change.reset ? now.size() : change.appended;
                list.insert(list.end(), now.end() - static_cast<std::ptrdiff_t>(added), now.end());
            });
            std::vector<Chat> after;
            for (const auto& id : wanted) after.push_back(kannu::test::testChat(id));
            rows.replace(after);
            EXPECT_EQ(list, wanted);
        } while (std::ranges::next_permutation(wanted).found);
    }
}

TEST(Rows, aChatThatMovesUpLeavesTheOthersOnScreen) {
    using Ids = std::vector<std::string>;
    using Steps = std::vector<RowStep>;
    const Ids shown{"a", "b", "c", "d"};
    EXPECT_EQ(rowSteps(shown, {"c", "a", "b", "d"}, "b"), (Steps{{2, {}}, {0, "c"}}));
    // The keyboard is on the one that moves, so the others go down past it.
    EXPECT_EQ(rowSteps(shown, {"c", "a", "b", "d"}, "c"),
              (Steps{{0, {}}, {0, {}}, {1, "a"}, {2, "b"}}));
    EXPECT_EQ(rowSteps(shown, shown, "a"), Steps{});
}

TEST(Rows, theStepsReachEveryOrderAndLeaveTheKeptRowAlone) {
    using Ids = std::vector<std::string>;
    const Ids shown{"a", "b", "c", "d"};
    int orders = 0;
    // Each order of each choice of these, two of them new.
    for (unsigned chosen = 0; chosen < 64; ++chosen) {
        Ids wanted;
        for (unsigned i = 0; i < 6; ++i)
            if (chosen & 1u << i) wanted.push_back(std::string(1, static_cast<char>('a' + i)));
        do {
            ++orders;
            for (const std::string kept : {"a", "c", "e", ""}) {
                Ids list = shown;
                for (const auto& step : rowSteps(shown, wanted, kept)) {
                    const auto at = list.begin() + static_cast<std::ptrdiff_t>(step.index);
                    if (step.id) {
                        list.insert(at, *step.id);
                        continue;
                    }
                    ASSERT_NE(at, list.end());
                    EXPECT_FALSE(*at == kept && std::ranges::count(wanted, kept)) << kept;
                    list.erase(at);
                }
                EXPECT_EQ(list, wanted) << "kept " << kept;
            }
        } while (std::ranges::next_permutation(wanted).found);
    }
    EXPECT_EQ(orders, 1957);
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

// The message that began the day until an older one of the same day came is drawn anew, without the
// date.
TEST(ConversationModel, theDateMovesToAnOlderMessageOfTheSameDay) {
    constexpr Timestamp day = 86400;
    const auto sent = [](const char* id, Timestamp sentAt) {
        ChatMessage message = kannu::test::testMessage(id);
        message.sentAt = sentAt;
        return message;
    };
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(
        kannu::test::testConversation({sent("m2", 10 * day), sent("m3", 13 * day)}));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    const auto starts = [&] {
        std::vector<bool> starts;
        for (const auto& row : model->messages().rows()) starts.push_back(row.startsDay);
        return starts;
    };
    EXPECT_EQ(starts(), (std::vector{true, true}));
    std::optional<RowChange> last;
    model->messages().changed.connect([&](const RowChange& change) { last = change; });
    service->pushConversation(kannu::test::testConversation(
        {sent("m1", 10 * day), sent("m2", 10 * day), sent("m3", 13 * day)}));
    ASSERT_TRUE(dispatcher.eventually([&] { return last.has_value(); }));
    EXPECT_EQ(starts(), (std::vector{true, false, true}));
    EXPECT_EQ(last, (RowChange{false, {1}, 0, 0, 1}));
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

// Marmot gives a chat that was just opened before it has loaded the group.
TEST(ConversationModel, aRoomCanBeJoinedOnceTheGroupOfAnOpenedChatIsLoaded) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation({}, false));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    model->setDraft("moi");
    EXPECT_FALSE(model->canJoinRoom());
    EXPECT_FALSE(model->canSend());
    int changes = 0;
    model->changed.connect([&] { ++changes; });
    service->pushConversation(kannu::test::testConversation());
    ASSERT_TRUE(dispatcher.eventually([&] { return changes > 0; }));
    EXPECT_TRUE(model->canJoinRoom());
    EXPECT_EQ(model->draft(), "moi");
    EXPECT_TRUE(model->canSend());
}

TEST(ConversationModel, aRoomCanBeJoinedWithNoDraftUntilTheAccountIsTakenOut) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    EXPECT_FALSE(model->canJoinRoom());
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation());
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    EXPECT_TRUE(model->canJoinRoom());
    EXPECT_FALSE(model->canSend());
    int changes = 0;
    model->changed.connect([&] { ++changes; });
    service->pushConversation(kannu::test::testConversation({}, false));
    ASSERT_TRUE(dispatcher.eventually([&] { return changes > 0; }));
    EXPECT_FALSE(model->canJoinRoom());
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

ChatMessage notSent(const std::string& id, const std::string& text) {
    ChatMessage message = kannu::test::testMessage(id, text);
    message.isOwn = true;
    message.delivery = Delivery::failed;
    return message;
}

TEST(ConversationModel, whatWasTypedIsThereAsTheChatIsOpenedAgain) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    model->setDraft("moi");
    model = conversation(dispatcher, service);
    EXPECT_EQ(model->draft(), "moi");
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return service->draft("g1", kannu::test::testAccount("me")) == "moi"; }));
}

TEST(ConversationModel, theStoredDraftIsThereAsTheAppStarts) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setDraft("moi", "g1");
    auto model = conversation(dispatcher, service);
    model->observe();
    EXPECT_TRUE(dispatcher.eventually([&] { return model->draft() == "moi"; }));
}

TEST(ConversationModel, aMessageThatWasNotSentIsSentAgainInItsPlace) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", kannu::test::testConversation({notSent("m1", "moi")}));
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    EXPECT_FALSE(model->canSendAgain("m2"));
    ASSERT_TRUE(model->canSendAgain("m1"));
    model->sendAgain("m1");
    EXPECT_FALSE(model->canSendAgain("m1"));
    EXPECT_TRUE(dispatcher.eventually([&] {
        return service->writes() == std::vector<std::string>{"stored moi", "discarded m1",
                                                             "sent moi", "stored "};
    }));
    EXPECT_TRUE(model->canSendAgain("m1"));
}

TEST(ConversationModel, nothingIsSentAgainWhereTheAccountMayNotWrite) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", kannu::test::testConversation({notSent("m1", "moi")}, false));
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    EXPECT_FALSE(model->canSendAgain("m1"));
    EXPECT_TRUE(model->canDiscard("m1"));
    model->discard("m1");
    EXPECT_TRUE(dispatcher.eventually(
        [&] { return service->writes() == std::vector<std::string>{"discarded m1"}; }));
}

TEST(ConversationModel, theNextErrorIsShownOnceTheFirstIsClosed) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", kannu::test::testConversation({notSent("m1", "moi")}));
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    service->setDiscardFailure(Error(Error::Code::notReady, ""));
    model->discard("m1");
    ASSERT_TRUE(dispatcher.eventually([&] { return model->error() == Error::Code::notReady; }));
    service->setFailure(Error(Error::Code::other, "offline"));
    model->setDraft("hei");
    model->send();
    ASSERT_TRUE(dispatcher.eventually([&] { return model->draft() == "hei"; }));
    EXPECT_EQ(model->error(), Error::Code::notReady);
    model->clearError();
    EXPECT_EQ(model->error(), Error::Code::other);
    EXPECT_EQ(model->errorDetail(), "offline");
    model->clearError();
    EXPECT_FALSE(model->error().has_value());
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
    model->see({"m1", true});
    model->see({"m2", true});
    model->see({"m2", true});
    dispatcher.finish();
    EXPECT_EQ(service->readMarks(), std::vector<std::string>{"m2"});
    const SystemEvent notice{SystemEvent::Kind::groupRenamed, {}, {}, "Sauna"};
    service->pushConversation(kannu::test::testConversation(
        {kannu::test::testMessage("m1"), kannu::test::testMessage("m2"),
         kannu::test::testMessage("m3", notice)}));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->messages().size() == 3; }));
    model->see({"m3", true});
    dispatcher.finish();
    EXPECT_EQ(service->readMarks(), std::vector<std::string>{"m2"}) << "a notice of the group";
}

TEST(ConversationModel, aMessageIsReadOnlyOnceTheEndOfTheChatWasSeen) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(dispatcher, service);
    model->observe();
    ASSERT_TRUE(dispatcher.eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(kannu::test::testConversation({kannu::test::testMessage("m1")}));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->messages().size() == 1; }));
    model->see({std::nullopt, true});
    model->see({"m1", false});
    dispatcher.finish();
    EXPECT_TRUE(service->readMarks().empty()) << "further up, or in a minimised window";
    model->see({"m1", true});
    dispatcher.finish();
    EXPECT_EQ(service->readMarks(), std::vector<std::string>{"m1"});
    // What was seen of the end before a new message came says nothing about that one.
    service->pushConversation(kannu::test::testConversation(
        {kannu::test::testMessage("m1"), kannu::test::testMessage("m2")}));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->messages().size() == 2; }));
    model->see({"m1", true});
    model->see({"m2", false});
    dispatcher.finish();
    EXPECT_EQ(service->readMarks(), std::vector<std::string>{"m1"});
    model->see({"m2", true});
    dispatcher.finish();
    EXPECT_EQ(service->readMarks(), (std::vector<std::string>{"m1", "m2"}));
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

// Older messages

std::vector<ChatMessage> texts(int count, const std::string& name = "t") {
    std::vector<ChatMessage> texts;
    for (int i = 0; i < count; ++i)
        texts.push_back(kannu::test::testMessage(name + std::to_string(i)));
    return texts;
}

Conversation withOlder(int count) {
    Conversation conversation = kannu::test::testConversation(texts(count));
    conversation.hasOlder = true;
    return conversation;
}

// Lets everything run that is under way.
void settle(TestDispatcher& dispatcher) {
    for (int i = 0; i < 2; ++i) {
        dispatcher.finish();
        dispatcher.runDue();
    }
}

std::unique_ptr<ConversationModel> opened(TestDispatcher& dispatcher,
                                          const std::shared_ptr<FakeChatService>& service,
                                          const Conversation& conversation) {
    service->setConversation("g1", conversation);
    auto model = win::conversation(dispatcher, service);
    model->observe();
    EXPECT_TRUE(dispatcher.eventually([&] { return model->isLoaded(); }));
    return model;
}

const std::string& firstOf(const ConversationModel& model) {
    return model.messages().rows().front().id;
}

TEST(ConversationModel, aChatThatOpensOnVoiceRoomEventsReadsBackToAScreenfulOfMessages) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({{}, {}, texts(25, "a"), texts(15, "b"), texts(60, "c")});
    auto model = opened(dispatcher, service, withOlder(3));
    ASSERT_TRUE(dispatcher.eventually([&] { return model->messages().size() == 43; }));
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 4);
}

TEST(ConversationModel, aFullScreenReadsOlderMessagesOnlyWhenAskedAndStopsAtTheFirst) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({texts(10, "b"), texts(5, "a")});
    auto model = opened(dispatcher, service, withOlder(ConversationModel::screenful));
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 0);
    model->loadOlder();
    model->loadOlder();
    settle(dispatcher);
    // The two pages, and the read that finds nothing older.
    EXPECT_EQ(service->olderReads(), 3);
    EXPECT_EQ(model->messages().size(), std::size_t{ConversationModel::screenful} + 15);
    EXPECT_EQ(firstOf(*model), "a0");
    model->loadOlder();
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 3);
}

TEST(ConversationModel, aChatThatWasLeftReadsNoFurther) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({{}, {}, {}});
    kannu::test::Gate reading;
    reading.shut();
    service->onLoadOlder([&] { reading.pass(); });
    auto model = opened(dispatcher, service, withOlder(3));
    ASSERT_TRUE(dispatcher.eventually([&] { return reading.holdsOne(); }));
    model.reset();
    reading.open();
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 1);
}

TEST(ConversationModel, theFirstMessageReadsOlderOnesEachTimeItComesIntoSight) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderFailure(Error(Error::Code::other, "busy"));
    auto model = opened(dispatcher, service, withOlder(50));
    const auto see = [&](std::optional<std::string> first, bool isWindowShown = true) {
        model->see({.lastRow = {}, .isWindowShown = isWindowShown, .firstRow = std::move(first)});
        settle(dispatcher);
        return service->olderReads();
    };
    EXPECT_EQ(see("t0", false), 0) << "in a minimised window";
    EXPECT_EQ(see("t0"), 1);
    EXPECT_EQ(see("t0"), 1) << "still there";
    EXPECT_EQ(see({}), 1);
    EXPECT_EQ(see("t0"), 2);
    service->setOlderFailure({});
    service->setOlderPages({texts(50, "a"), texts(50, "b")});
    see({});
    EXPECT_EQ(see("t0"), 3);
    EXPECT_EQ(firstOf(*model), "a0");
    EXPECT_EQ(see("t0"), 3) << "no longer the first";
    EXPECT_EQ(see("a0"), 4);
}

TEST(ConversationModel, olderMessagesWaitUntilTheListRests) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({texts(50, "a")});
    auto model = opened(dispatcher, service, withOlder(ConversationModel::screenful));
    std::vector<RowChange> changes;
    model->messages().changed.connect([&](const RowChange& change) { changes.push_back(change); });
    ChatSight sight{.lastRow = {}, .isWindowShown = true, .firstRow = "t0", .isMoving = true};
    model->see(sight);
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 1);
    EXPECT_EQ(firstOf(*model), "t0");
    // A new one is shown meanwhile.
    Conversation next = withOlder(ConversationModel::screenful);
    next.messages.insert(next.messages.begin(), kannu::test::testMessage("a0"));
    next.messages.push_back(kannu::test::testMessage("new"));
    service->pushConversation(next);
    settle(dispatcher);
    EXPECT_EQ(firstOf(*model), "t0");
    sight.isMoving = false;
    model->see(sight);
    EXPECT_EQ(firstOf(*model), "a0");
    // The date goes from t0 to a0.
    EXPECT_EQ(changes, (std::vector<RowChange>{RowChange{false, {}, 1},
                                               RowChange{false, {1}, 0, 0, 1}}));
}

TEST(ConversationModel, messagesThatCannotBeReadAreSaidOnceUntilTheyCan) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    auto model = opened(dispatcher, service, kannu::test::testConversation());
    const auto push = [&](int count, std::optional<Error> failure) {
        Conversation conversation = kannu::test::testConversation(texts(count));
        conversation.failure = std::move(failure);
        service->pushConversation(conversation);
        settle(dispatcher);
    };
    const Error busy(Error::Code::other, "busy");
    for (int count : {1, 2}) {
        push(count, busy);
        EXPECT_EQ(model->errorDetail(), "busy");
        model->clearError();
        // The window moves on and they still cannot be read.
        push(count + 5, busy);
        EXPECT_FALSE(model->error().has_value());
        push(0, std::nullopt);
    }
}

TEST(ConversationModel, olderMessagesThatFailAreSaidOnceUntilTheyCanBeRead) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    const Error busy(Error::Code::other, "busy");
    service->setOlderFailure(busy);
    auto model = opened(dispatcher, service, withOlder(50));
    for (int round : {1, 2}) {
        model->loadOlder();
        settle(dispatcher);
        EXPECT_EQ(model->errorDetail(), "busy") << round;
        model->clearError();
        model->loadOlder();
        settle(dispatcher);
        EXPECT_FALSE(model->error().has_value()) << round;
        service->setOlderFailure({});
        service->setOlderPages({texts(50, "a" + std::to_string(round)), {}});
        model->loadOlder();
        settle(dispatcher);
        service->setOlderFailure(busy);
    }
    EXPECT_EQ(service->olderReads(), 6);
}

TEST(ConversationModel, olderMessagesThatFailTooAreNotSaidAgain) {
    TestDispatcher dispatcher;
    auto service = std::make_shared<FakeChatService>();
    service->setOlderFailure(Error(Error::Code::other, "busy"));
    Conversation conversation = withOlder(50);
    conversation.failure = Error(Error::Code::other, "busy");
    auto model = opened(dispatcher, service, conversation);
    EXPECT_EQ(model->errorDetail(), "busy");
    model->clearError();
    model->loadOlder();
    settle(dispatcher);
    EXPECT_EQ(service->olderReads(), 1);
    EXPECT_FALSE(model->error().has_value());
}

}  // namespace
}  // namespace kannu::win
