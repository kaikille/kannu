#include <gtest/gtest.h>

#include <QThreadPool>

#include "eventually.h"
#include "fake_chat_service.h"
#include "gate.h"
#include "kannu/models/chat_list_model.h"
#include "kannu/models/conversation_model.h"

namespace kannu::models {
namespace {

using test::eventually;
using test::FakeChatService;
using namespace std::chrono_literals;

std::vector<std::string> ids(const ChatRows& rows) {
    std::vector<std::string> result;
    for (const auto& chat : rows.rows()) result.push_back(chat.id);
    return result;
}

TEST(ChatListModel, invitationsAreKeptApartFromChats) {
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(eventually([&] { return service->openChatFeeds() == 1; }));
    service->pushChats({test::testChat("a"), test::testChat("b", true), test::testChat("c")});
    ASSERT_TRUE(eventually([&] { return model.isLoaded(); }));
    EXPECT_EQ(ids(model.chatRows()), (std::vector<std::string>{"a", "c"}));
    EXPECT_EQ(ids(model.invitationRows()), std::vector<std::string>{"b"});
    const QModelIndex first = model.chats()->index(0);
    EXPECT_EQ(first.data(ChatRows::ChatId).toString(), "a");
    EXPECT_EQ(first.data(ChatRows::TitleKind).value<KannuEnums::TitleKind>(),
              KannuEnums::TitleKind::Named);
}

TEST(ChatListModel, aListMarmotIsStillPreparingIsTriedAgain) {
    auto service = std::make_shared<FakeChatService>();
    service->setNotReadyCount(2);
    ChatListModel model(test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(eventually([&] { return service->openChatFeeds() == 1; }));
    EXPECT_EQ(model.error(), KannuEnums::ErrorCode::None);
}

TEST(ChatListModel, acceptingAndDecliningReachTheService) {
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(test::testAccount("me"), service);
    model.accept("g1");
    ASSERT_TRUE(eventually([&] { return model.answering().isEmpty(); }));
    model.decline("g2");
    ASSERT_TRUE(eventually([&] { return model.answering().isEmpty(); }));
    EXPECT_EQ(service->accepted(), std::vector<std::string>{"g1"});
    EXPECT_EQ(service->declined(), std::vector<std::string>{"g2"});
}

TEST(ChatListModel, aRefusedAnswerIsShown) {
    auto service = std::make_shared<FakeChatService>();
    service->setFailure(Error(Error::Code::other, "no"));
    ChatListModel model(test::testAccount("me"), service);
    model.accept("g1");
    ASSERT_TRUE(eventually([&] { return model.error() != KannuEnums::ErrorCode::None; }));
    EXPECT_EQ(model.error(), KannuEnums::ErrorCode::Other);
    EXPECT_EQ(model.errorDetail(), "no");
    EXPECT_TRUE(model.answering().isEmpty());
}

TEST(ChatListModel, aNewChatKeepsTheRowsBeforeIt) {
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(eventually([&] { return service->openChatFeeds() == 1; }));
    service->pushChats({test::testChat("a")});
    ASSERT_TRUE(eventually([&] { return model.isLoaded(); }));
    int resets = 0;
    int inserted = 0;
    QObject::connect(model.chats(), &QAbstractItemModel::modelReset, [&] { ++resets; });
    QObject::connect(model.chats(), &QAbstractItemModel::rowsInserted,
                     [&](const QModelIndex&, int first, int last) { inserted += last - first + 1; });
    service->pushChats({test::testChat("a"), test::testChat("b")});
    ASSERT_TRUE(eventually([&] { return model.chats()->count() == 2; }));
    EXPECT_EQ(resets, 0);
    EXPECT_EQ(inserted, 1);
}

TEST(ChatListModel, aChatThatMovesIsNoNewOne) {
    auto service = std::make_shared<FakeChatService>();
    ChatListModel model(test::testAccount("me"), service, 5ms);
    model.observe();
    ASSERT_TRUE(eventually([&] { return service->openChatFeeds() == 1; }));
    const auto push = [&](const std::vector<std::string>& names) {
        std::vector<Chat> chats;
        for (const auto& name : names) chats.push_back(test::testChat(name));
        service->pushChats(chats);
        return eventually([&] { return ids(model.chatRows()) == names; });
    };
    ASSERT_TRUE(push({"a", "b", "c", "d"}));
    int resets = 0;
    QObject::connect(model.chats(), &QAbstractItemModel::modelReset, [&] { ++resets; });
    const QPersistentModelIndex b = model.chats()->index(1);
    using Names = std::vector<std::string>;
    for (const Names& names : {Names{"d", "a", "b", "c"}, Names{"c", "b", "a", "d"},
                               Names{"b", "x", "d", "y", "z", "c"}, Names{"z", "y", "b"}}) {
        ASSERT_TRUE(push(names));
        EXPECT_EQ(b.data(ChatRows::ChatId).toString(), "b");
        EXPECT_EQ(model.chats()->indexOf("b"), b.row());
        EXPECT_EQ(model.chats()->idAt(b.row()), "b");
    }
    EXPECT_EQ(model.chats()->indexOf("a"), -1);
    EXPECT_EQ(model.chats()->idAt(-1), "");
    EXPECT_EQ(resets, 0);
    // An id for two rows tells neither apart, before or after.
    ASSERT_TRUE(push({"b", "e", "e"}));
    EXPECT_EQ(resets, 1);
    EXPECT_TRUE(push({"e", "b"}));
    EXPECT_EQ(resets, 2);
}

std::unique_ptr<ConversationModel> conversation(std::shared_ptr<FakeChatService> service) {
    return std::make_unique<ConversationModel>(test::testAccount("me"), "g1", service, 5ms);
}

TEST(ConversationModel, sendingTrimsTheDraftAndClearsIt) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(test::testConversation());
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    model->setDraft("  moi  \n");
    EXPECT_TRUE(model->canSend());
    model->send();
    EXPECT_TRUE(eventually([&] { return service->sentTexts() == std::vector<std::string>{"moi"}; }));
    EXPECT_TRUE(model->draft().isEmpty());
}

TEST(ConversationModel, nothingIsSentBeforeMarmotAllowsIt) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(test::testConversation({}, false));
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    model->setDraft("moi");
    EXPECT_FALSE(model->canSend());
    model->send();
    QCoreApplication::processEvents();
    EXPECT_TRUE(service->sentTexts().empty());
    EXPECT_EQ(model->draft(), "moi");
}

TEST(ConversationModel, aRoomIsJoinedWhereTheAccountMayWriteAlsoWithoutADraft) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return service->openConversationFeeds() == 1; }));
    EXPECT_FALSE(model->canJoinRoom());
    for (const bool mayWrite : {false, true, false}) {
        service->pushConversation(test::testConversation({}, mayWrite));
        EXPECT_TRUE(eventually(
            [&] { return model->isLoaded() && model->canJoinRoom() == mayWrite; }));
        EXPECT_FALSE(model->canSend());
    }
}

TEST(ConversationModel, aFailedSendPutsTheTextBack) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(test::testConversation());
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    service->setFailure(Error(Error::Code::other, "offline"));
    model->setDraft("moi");
    model->send();
    ASSERT_TRUE(eventually([&] { return model->error() != KannuEnums::ErrorCode::None; }));
    EXPECT_EQ(model->draft(), "moi");
    EXPECT_EQ(model->errorDetail(), "offline");
}

ChatMessage notSent(const std::string& id, const std::string& text,
                    Delivery delivery = Delivery::failed) {
    ChatMessage message = test::testMessage(id, text);
    message.isOwn = true;
    message.delivery = delivery;
    return message;
}

TEST(ConversationModel, whatWasTypedIsThereAsTheChatIsOpenedAgain) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    model->setDraft("moi");
    model = conversation(service);
    EXPECT_EQ(model->draft(), "moi");
    EXPECT_TRUE(eventually(
        [&] { return service->draft("g1", test::testAccount("me")) == "moi"; }));
}

TEST(ConversationModel, theStoredDraftIsThereAsTheAppStarts) {
    auto service = std::make_shared<FakeChatService>();
    service->setDraft("moi", "g1");
    auto model = conversation(service);
    model->observe();
    EXPECT_TRUE(eventually([&] { return model->draft() == "moi"; }));
}

TEST(ConversationModel, aMessageThatWasNotSentIsSentAgainInItsPlace) {
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", test::testConversation({notSent("m1", "moi")}));
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    EXPECT_FALSE(model->canSendAgain("m2"));
    ASSERT_TRUE(model->canSendAgain("m1"));
    model->sendAgain("m1");
    EXPECT_FALSE(model->canSendAgain("m1"));
    EXPECT_TRUE(eventually([&] {
        return service->writes() == std::vector<std::string>{"stored moi", "discarded m1",
                                                             "sent moi", "stored "};
    }));
    EXPECT_TRUE(model->canSendAgain("m1"));
}

TEST(ConversationModel, nothingIsSentAgainWhereTheAccountMayNotWrite) {
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", test::testConversation({notSent("m1", "moi")}, false));
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    EXPECT_FALSE(model->canSendAgain("m1"));
    EXPECT_TRUE(model->canDiscard("m1"));
    model->discard("m1");
    EXPECT_TRUE(eventually(
        [&] { return service->writes() == std::vector<std::string>{"discarded m1"}; }));
}

TEST(ConversationModel, theNextErrorIsShownOnceTheFirstIsClosed) {
    auto service = std::make_shared<FakeChatService>();
    service->setConversation("g1", test::testConversation({notSent("m1", "moi")}));
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    service->setDiscardFailure(Error(Error::Code::notReady, ""));
    model->discard("m1");
    ASSERT_TRUE(eventually([&] { return model->error() == KannuEnums::ErrorCode::NotReady; }));
    service->setFailure(Error(Error::Code::other, "offline"));
    model->setDraft("hei");
    model->send();
    ASSERT_TRUE(eventually([&] { return model->draft() == "hei"; }));
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::NotReady);
    model->clearError();
    // A dialog closes in between, since an open one takes no other error.
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
    EXPECT_TRUE(eventually([&] { return model->errorDetail() == "offline"; }));
    model->clearError();
    QCoreApplication::processEvents();
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
}

TEST(ConversationModel, onlyTheNewestTextMessageMovesTheReadMarker) {
    auto service = std::make_shared<FakeChatService>();
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return service->openConversationFeeds() == 1; }));
    service->pushConversation(
        test::testConversation({test::testMessage("m1"), test::testMessage("m2")}));
    ASSERT_TRUE(eventually([&] { return model->messages()->count() == 2; }));
    model->endAppeared();
    model->endAppeared();
    EXPECT_TRUE(eventually([&] { return service->readMarks() == std::vector<std::string>{"m2"}; }));
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_EQ(service->readMarks().size(), 1u);
    service->pushConversation(test::testConversation(
        {test::testMessage("m1"), test::testMessage("m2"), test::testMessage("m3")}));
    ASSERT_TRUE(eventually([&] { return model->messages()->count() == 3; }));
    model->endAppeared();
    EXPECT_TRUE(eventually(
        [&] { return service->readMarks() == std::vector<std::string>{"m2", "m3"}; }));
}

TEST(ConversationModel, aConversationOpensWithMarmotsFirstSnapshot) {
    auto service = std::make_shared<FakeChatService>();
    Conversation shown = test::testConversation({test::testMessage("m1")});
    shown.title = {ChatTitle::Kind::unnamedGroup, {}, 3};
    service->setConversation("g1", shown);
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    EXPECT_EQ(model->titleKind(), KannuEnums::TitleKind::UnnamedGroup);
    EXPECT_EQ(model->titleMemberCount(), 3);
    const QModelIndex row = model->messages()->index(0);
    EXPECT_EQ(row.data(MessageRows::Text).toString(), "hello");
    EXPECT_EQ(row.data(MessageRows::Delivery).value<KannuEnums::Delivery>(),
              KannuEnums::Delivery::None);
}

TEST(ConversationModel, theDateStandsAboveTheFirstMessageOfADayAlsoAsOlderOnesAreRead) {
    constexpr Timestamp day = 86400;
    const auto sent = [](const char* id, Timestamp sentAt) {
        ChatMessage message = test::testMessage(id);
        message.sentAt = sentAt;
        return message;
    };
    auto service = std::make_shared<FakeChatService>();
    service->setConversation(
        "g1", test::testConversation({sent("m2", 10 * day), sent("m3", 13 * day)}));
    auto model = conversation(service);
    model->observe();
    ASSERT_TRUE(eventually([&] { return model->isLoaded(); }));
    const auto starts = [&] {
        std::vector<bool> starts;
        for (int i = 0; i < model->messages()->count(); ++i)
            starts.push_back(
                model->messages()->index(i).data(MessageRows::StartsDay).toBool());
        return starts;
    };
    EXPECT_EQ(starts(), (std::vector{true, true}));
    EXPECT_EQ(model->messages()->roleNames().value(MessageRows::StartsDay), "startsDay");
    service->pushConversation(test::testConversation(
        {sent("m1", 10 * day), sent("m2", 10 * day), sent("m3", 13 * day)}));
    ASSERT_TRUE(eventually([&] { return model->messages()->count() == 3; }));
    EXPECT_EQ(starts(), (std::vector{true, false, true}));
}

// Older messages

std::vector<ChatMessage> texts(int count, const std::string& name = "t") {
    std::vector<ChatMessage> texts;
    for (int i = 0; i < count; ++i) texts.push_back(test::testMessage(name + std::to_string(i)));
    return texts;
}

Conversation withOlder(int count) {
    Conversation conversation = test::testConversation(texts(count));
    conversation.hasOlder = true;
    return conversation;
}

// Lets everything run that is under way.
void settle() {
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
}

std::unique_ptr<ConversationModel> opened(const std::shared_ptr<FakeChatService>& service,
                                          const Conversation& conversation) {
    service->setConversation("g1", conversation);
    auto model = models::conversation(service);
    model->observe();
    EXPECT_TRUE(eventually([&] { return model->isLoaded(); }));
    return model;
}

std::vector<std::string> ids(const MessageRows& rows) {
    std::vector<std::string> result;
    for (const auto& message : rows.rows()) result.push_back(message.id);
    return result;
}

TEST(ConversationModel, aChatThatOpensOnVoiceRoomEventsReadsBackToAScreenfulOfMessages) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({{}, {}, texts(25, "a"), texts(15, "b"), texts(60, "c")});
    auto model = opened(service, withOlder(3));
    ASSERT_TRUE(eventually([&] { return model->messages()->count() == 43; }));
    settle();
    EXPECT_EQ(service->olderReads(), 4);
}

TEST(ConversationModel, aFullScreenReadsOlderMessagesOnlyWhenAskedAndStopsAtTheFirst) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({texts(10, "b"), texts(5, "a")});
    auto model = opened(service, withOlder(ConversationModel::screenful));
    settle();
    EXPECT_EQ(service->olderReads(), 0);
    model->loadOlder();
    model->loadOlder();
    settle();
    // The two pages, and the read that finds nothing older.
    EXPECT_EQ(service->olderReads(), 3);
    EXPECT_EQ(model->messages()->count(), ConversationModel::screenful + 15);
    EXPECT_EQ(model->messageRows().rows().front().id, "a0");
    model->loadOlder();
    settle();
    EXPECT_EQ(service->olderReads(), 3);
}

TEST(ConversationModel, olderMessagesWaitUntilTheViewRests) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({texts(50, "a")});
    auto model = opened(service, withOlder(ConversationModel::screenful));
    int resets = 0;
    std::vector<std::pair<int, int>> inserted;
    QObject::connect(model->messages(), &QAbstractItemModel::modelReset, [&] { ++resets; });
    QObject::connect(model->messages(), &QAbstractItemModel::rowsInserted,
                     [&](const QModelIndex&, int first, int last) {
                         inserted.emplace_back(first, last);
                     });
    model->setIsMoving(true);
    model->loadOlder();
    settle();
    EXPECT_EQ(service->olderReads(), 1);
    EXPECT_EQ(model->messageRows().rows().front().id, "t0");
    // A new one is shown meanwhile.
    Conversation next = withOlder(ConversationModel::screenful);
    next.messages.insert(next.messages.begin(), test::testMessage("a0"));
    next.messages.push_back(test::testMessage("new"));
    service->pushConversation(next);
    ASSERT_TRUE(eventually([&] { return ids(model->messageRows()).back() == "new"; }));
    EXPECT_EQ(model->messageRows().rows().front().id, "t0");
    model->setIsMoving(false);
    EXPECT_EQ(model->messageRows().rows().front().id, "a0");
    EXPECT_EQ(resets, 0);
    using Inserted = std::vector<std::pair<int, int>>;
    EXPECT_EQ(inserted, (Inserted{{40, 40}, {0, 0}}));
}

TEST(ConversationModel, messagesThatCannotBeReadAreSaidOnceUntilTheyCan) {
    auto service = std::make_shared<FakeChatService>();
    auto model = opened(service, test::testConversation());
    const auto push = [&](int count, std::optional<Error> failure) {
        Conversation conversation = test::testConversation(texts(count));
        conversation.failure = std::move(failure);
        service->pushConversation(conversation);
        EXPECT_TRUE(eventually([&] { return model->messages()->count() == count; }));
    };
    const Error busy(Error::Code::other, "busy");
    for (int count : {1, 2}) {
        push(count, busy);
        EXPECT_EQ(model->errorDetail(), "busy");
        model->clearError();
        // The window moves on and they still cannot be read.
        push(count + 5, busy);
        settle();
        EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
        push(0, std::nullopt);
    }
}

TEST(ConversationModel, olderMessagesThatFailAreSaidOnceUntilTheyCanBeRead) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderFailure(Error(Error::Code::other, "busy"));
    auto model = opened(service, withOlder(50));
    for (int round : {1, 2}) {
        model->loadOlder();
        settle();
        EXPECT_EQ(model->errorDetail(), "busy") << round;
        model->clearError();
        model->loadOlder();
        settle();
        EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None) << round;
        service->setOlderFailure({});
        service->setOlderPages({texts(50, "a" + std::to_string(round)), {}});
        model->loadOlder();
        settle();
        service->setOlderFailure(Error(Error::Code::other, "busy"));
    }
    EXPECT_EQ(service->olderReads(), 6);
}

TEST(ConversationModel, olderMessagesThatFailTooAreNotSaidAgain) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderFailure(Error(Error::Code::other, "busy"));
    Conversation conversation = withOlder(50);
    conversation.failure = Error(Error::Code::other, "busy");
    auto model = opened(service, conversation);
    EXPECT_EQ(model->errorDetail(), "busy");
    model->clearError();
    model->loadOlder();
    settle();
    EXPECT_EQ(service->olderReads(), 1);
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
}

TEST(ConversationModel, aChatThatWasLeftReadsNoFurther) {
    auto service = std::make_shared<FakeChatService>();
    service->setOlderPages({{}, {}, {}});
    test::Gate reading;
    reading.shut();
    service->onLoadOlder([&] { reading.pass(); });
    auto model = opened(service, withOlder(3));
    ASSERT_TRUE(eventually([&] { return reading.holdsOne(); }));
    model.reset();
    reading.open();
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_EQ(service->olderReads(), 1);
}

}  // namespace
}  // namespace kannu::models
