#include <gtest/gtest.h>

#include <algorithm>
#include <deque>

#include "fake_chat_service.h"

namespace kannu {
namespace {

using test::FakeChatService;
using Texts = std::vector<std::string>;

// Plays the app's thread and the ones beside it: what is to run waits until the test has it run.
class Threads {
public:
    ChatRunner runner() {
        return {[this](std::function<void()> work, std::function<void()> done) {
                    jobs_.push_back({std::move(work), std::move(done)});
                },
                [this](std::chrono::milliseconds, std::function<void()> work) {
                    later_.push_back(std::move(work));
                }};
    }
    std::size_t waiting() const { return jobs_.size(); }
    void runOne() {
        auto [work, done] = std::move(jobs_.front());
        jobs_.pop_front();
        work();
        done();
    }
    // While the ones before it take longer.
    void runNewest() {
        std::rotate(jobs_.begin(), jobs_.end() - 1, jobs_.end());
        runOne();
    }
    void run() {
        while (!jobs_.empty()) runOne();
    }
    // As if the pause after the last key had passed.
    void pass() {
        for (const auto& work : std::exchange(later_, {})) work();
        run();
    }

private:
    std::deque<std::pair<std::function<void()>, std::function<void()>>> jobs_;
    std::vector<std::function<void()>> later_;
};

class ChatWritingTest : public testing::Test {
protected:
    std::shared_ptr<ChatWriting> open(const std::string& groupId = "g1",
                                      const std::string& account = "me") {
        return service->writings().open(service, test::testAccount(account), groupId,
                                        threads.runner());
    }
    std::shared_ptr<ChatWriting> loaded() {
        auto writing = open();
        writing->load();
        threads.run();
        return writing;
    }
    static ChatMessage message(Delivery delivery, const std::string& text = "moi") {
        ChatMessage message = test::testMessage("m1", text);
        message.isOwn = true;
        message.delivery = delivery;
        return message;
    }
    // As the app closes. Whether there is something to wait for.
    bool finish() {
        return service->writings().finish([this] { ++finished; });
    }
    static Error offline() { return Error(Error::Code::other, "offline"); }

    Threads threads;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    int finished = 0;
};

TEST_F(ChatWritingTest, whatIsWrittenIsKeptOncePerAccountAndChat) {
    open()->setText("moi");
    EXPECT_EQ(open()->text(), "moi");
    EXPECT_EQ(open("g2")->text(), "");
    EXPECT_EQ(open("g1", "other")->text(), "");
}

TEST_F(ChatWritingTest, theStoredDraftIsThereInFrontOfWhatWasTypedMeanwhile) {
    service->setDraft("eilinen", "g1");
    const auto writing = open();
    writing->load();
    writing->setText("moi");
    threads.run();
    EXPECT_EQ(writing->text(), "eilinen\nmoi");
    EXPECT_EQ(service->writes(), Texts{"stored eilinen\nmoi"});
    writing->load();
    threads.run();
    EXPECT_EQ(writing->text(), "eilinen\nmoi") << "read a second time";
}

TEST_F(ChatWritingTest, theDraftIsStoredOnceNothingWasTypedForAPause) {
    const auto writing = loaded();
    writing->setText("m");
    writing->setText("mo");
    writing->setText("moi");
    threads.run();
    EXPECT_TRUE(service->writes().empty());
    threads.pass();
    EXPECT_EQ(service->writes(), Texts{"stored moi"});
}

TEST_F(ChatWritingTest, theDraftIsStoredAsTheChatIsLeft) {
    const auto writing = open();
    writing->setText("moi");
    writing->leave();
    threads.run();
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "moi");
}

TEST_F(ChatWritingTest, aDraftThatCouldNotBeReadIsNotStoredOver) {
    service->setDraft("eilinen", "g1");
    service->setDraftFailure(offline());
    const auto writing = loaded();
    service->setDraftFailure({});
    writing->setText("moi");
    threads.pass();
    EXPECT_TRUE(service->writes().empty());
    writing->leave();
    threads.run();
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "eilinen\nmoi");
}

TEST_F(ChatWritingTest, aNewerDraftIsStoredOnlyOnceTheOlderOneIs) {
    const auto writing = loaded();
    writing->setText("a");
    writing->leave();
    writing->setText("ab");
    writing->leave();
    writing->setText("abc");
    writing->leave();
    EXPECT_EQ(threads.waiting(), 1u);
    threads.run();
    EXPECT_EQ(service->writes(), (Texts{"stored a", "stored abc"}));
}

TEST_F(ChatWritingTest, aTextOnItsWayIsInTheStoredDraftUntilItIsSent) {
    const auto writing = loaded();
    writing->send("moi");
    EXPECT_EQ(writing->text(), "");
    writing->setText("hei");
    writing->leave();
    threads.runOne();
    EXPECT_EQ(service->writes(), Texts{"sent moi"});
    threads.runOne();
    EXPECT_EQ(service->writes().back(), "stored moi\nhei");
    threads.run();
    EXPECT_EQ(service->writes().back(), "stored hei");
    EXPECT_EQ(writing->text(), "hei");
}

TEST_F(ChatWritingTest, aTextThatWasNotSentComesBackInFrontOfWhatWasWrittenSince) {
    const auto writing = loaded();
    service->setFailure(offline());
    writing->send("moi");
    writing->setText("hei");
    threads.run();
    EXPECT_EQ(writing->text(), "moi\nhei");
    ASSERT_NE(writing->error(), nullptr);
    EXPECT_STREQ(writing->error()->what(), "offline");
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "moi\nhei");
}

TEST_F(ChatWritingTest, textsThatWereNotSentComeBackInTheOrderTheyWereWritten) {
    const auto writing = loaded();
    service->setFailure(offline());
    writing->send("yksi");
    writing->send("kaksi");
    writing->setText("kolme");
    threads.runOne();
    EXPECT_EQ(writing->text(), "kolme") << "the second one is still on its way";
    threads.run();
    EXPECT_EQ(writing->text(), "yksi\nkaksi\nkolme");
}

TEST_F(ChatWritingTest, aTextComesBackAlsoOnceTheChatWasLeftAndOpenedAgain) {
    service->setFailure(offline());
    open()->send("moi");
    threads.run();
    EXPECT_EQ(open()->text(), "moi");
    EXPECT_NE(open()->error(), nullptr);
}

TEST_F(ChatWritingTest, errorsAreToldOneAfterTheOtherAndTheSameOneOnce) {
    const auto writing = open();
    writing->tell(offline());
    writing->tell(Error(Error::Code::notReady, ""));
    writing->tell(offline());
    EXPECT_STREQ(writing->error()->what(), "offline");
    writing->closeError();
    EXPECT_EQ(writing->error()->code(), Error::Code::notReady);
    writing->closeError();
    EXPECT_EQ(writing->error(), nullptr);
    writing->tell(offline());
    EXPECT_NE(writing->error(), nullptr) << "again, once it was closed";
}

TEST_F(ChatWritingTest, onlyATextThatDidNotGoOutCanBeSentAgain) {
    const auto writing = loaded();
    EXPECT_TRUE(writing->canSendAgain(message(Delivery::failed)));
    EXPECT_TRUE(writing->canSendAgain(message(Delivery::lost)));
    EXPECT_FALSE(writing->canSendAgain(message(Delivery::pending)));
    EXPECT_FALSE(writing->canSendAgain(message(Delivery::sent)));
    EXPECT_FALSE(writing->canSendAgain(test::testMessage("m2")));
    ChatMessage deleted = message(Delivery::failed);
    deleted.content = DeletedMessage{};
    EXPECT_FALSE(writing->canSendAgain(deleted));
}

TEST_F(ChatWritingTest, aFailedMessageIsStoredThenTakenAwayThenSent) {
    const auto writing = loaded();
    writing->setText("hei");
    threads.pass();
    writing->sendAgain(message(Delivery::failed));
    EXPECT_FALSE(writing->canSendAgain(message(Delivery::failed)));
    EXPECT_FALSE(writing->canDiscard(message(Delivery::failed)));
    writing->sendAgain(message(Delivery::failed));
    threads.run();
    EXPECT_EQ(service->writes(), (Texts{"stored hei", "stored moi\nhei", "discarded m1",
                                        "sent moi", "stored hei"}));
    EXPECT_EQ(writing->text(), "hei");
    EXPECT_EQ(writing->error(), nullptr);
    EXPECT_TRUE(writing->canSendAgain(message(Delivery::failed)));
}

TEST_F(ChatWritingTest, aFailedMessageStaysWhereItsTextCannotBeStored) {
    const auto writing = loaded();
    service->setDraftFailure(Error(Error::Code::other, "full"));
    writing->sendAgain(message(Delivery::failed));
    threads.run();
    EXPECT_TRUE(service->writes().empty());
    EXPECT_EQ(writing->text(), "");
    EXPECT_STREQ(writing->error()->what(), "full");
    EXPECT_TRUE(writing->canSendAgain(message(Delivery::failed)));
}

TEST_F(ChatWritingTest, aFailedMessageStaysWhileMarmotMayStillPublishIt) {
    const auto writing = loaded();
    service->setDiscardFailure(Error(Error::Code::notReady, ""));
    writing->sendAgain(message(Delivery::failed));
    threads.run();
    EXPECT_EQ(service->writes(), (Texts{"stored moi", "stored "}));
    EXPECT_EQ(writing->text(), "");
    EXPECT_EQ(writing->error()->code(), Error::Code::notReady);
}

TEST_F(ChatWritingTest, theTextIsInTheFieldWhereTakingTheRowAwayMayHaveWorked) {
    const auto writing = loaded();
    service->setDiscardFailure(Error(Error::Code::other, "too late"));
    writing->sendAgain(message(Delivery::failed));
    threads.run();
    EXPECT_TRUE(service->sentTexts().empty());
    EXPECT_EQ(writing->text(), "moi");
    EXPECT_STREQ(writing->error()->what(), "too late");
}

TEST_F(ChatWritingTest, aMessageThatWentOutAfterAllIsNotSentTwice) {
    const auto writing = loaded();
    service->setDiscardAnswer(false);
    writing->sendAgain(message(Delivery::failed));
    threads.run();
    EXPECT_TRUE(service->sentTexts().empty());
    EXPECT_EQ(writing->text(), "");
    EXPECT_EQ(writing->error(), nullptr);
}

TEST_F(ChatWritingTest, theTextIsInTheFieldWhereSendingItAgainFails) {
    const auto writing = loaded();
    service->setFailure(offline());
    writing->sendAgain(message(Delivery::failed));
    writing->setText("hei");
    threads.run();
    EXPECT_EQ(writing->text(), "moi\nhei");
    EXPECT_STREQ(writing->error()->what(), "offline");
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "moi\nhei");
}

TEST_F(ChatWritingTest, aLostMessageStaysAndIsSentAgainOnceForEachTimeTheChatIsOpened) {
    const auto writing = loaded();
    const auto lost = message(Delivery::lost);
    EXPECT_FALSE(writing->canDiscard(lost));
    writing->sendAgain(lost);
    writing->sendAgain(lost);
    threads.run();
    EXPECT_EQ(service->writes(), Texts{"sent moi"});
    EXPECT_FALSE(writing->canSendAgain(lost));
    EXPECT_TRUE(open()->canSendAgain(lost));
}

TEST_F(ChatWritingTest, aLostMessageThatWasNotSentCanBeTriedAgain) {
    const auto writing = loaded();
    service->setFailure(offline());
    writing->sendAgain(message(Delivery::lost));
    threads.run();
    EXPECT_EQ(writing->text(), "") << "its row holds the text";
    EXPECT_NE(writing->error(), nullptr);
    EXPECT_TRUE(writing->canSendAgain(message(Delivery::lost)));
}

TEST_F(ChatWritingTest, aFailedMessageIsDeletedAndTheRefusalIsTold) {
    const auto writing = loaded();
    writing->discard(message(Delivery::sent));
    writing->discard(message(Delivery::lost));
    EXPECT_EQ(threads.waiting(), 0u);
    writing->discard(message(Delivery::failed));
    threads.run();
    EXPECT_EQ(service->writes(), Texts{"discarded m1"});
    service->setDiscardFailure(Error(Error::Code::notReady, ""));
    writing->discard(message(Delivery::failed));
    threads.run();
    EXPECT_EQ(writing->error()->code(), Error::Code::notReady);
}

TEST_F(ChatWritingTest, aClosingAppWaitsForNothingWhereAllIsStored) {
    service->setDraft("eilinen", "g1");
    EXPECT_FALSE(finish());
    const auto writing = open();
    writing->load();
    EXPECT_FALSE(finish()) << "a draft that is being read";
    threads.run();
    EXPECT_FALSE(finish()) << "a draft that was read";
    writing->setText("moi");
    threads.pass();
    EXPECT_FALSE(finish());
    EXPECT_EQ(threads.waiting(), 0u);
    EXPECT_EQ(finished, 0);
}

TEST_F(ChatWritingTest, aClosingAppStoresWhatWasJustTypedInEachChat) {
    service->setDraft("eilinen", "g1");
    const auto first = open("g1");
    const auto second = open("g2");
    first->setText("moi");
    second->setText("hei");
    ASSERT_TRUE(finish());
    threads.runNewest();
    EXPECT_EQ(finished, 0);
    threads.run();
    EXPECT_EQ(finished, 1);
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "eilinen\nmoi");
    EXPECT_EQ(service->draft("g2", test::testAccount("me")), "hei");
}

TEST_F(ChatWritingTest, aClosingAppStoresWhatWasTypedWhileAnOlderDraftIsStored) {
    const auto writing = loaded();
    writing->setText("moi");
    writing->leave();
    writing->setText("");
    EXPECT_TRUE(finish());
    threads.run();
    EXPECT_EQ(finished, 1);
    EXPECT_EQ(service->writes(), (Texts{"stored moi", "stored "}));
}

TEST_F(ChatWritingTest, aClosingAppWaitsForATextOnItsWayAndTakesItFromTheDraft) {
    const auto writing = loaded();
    writing->setText("moi");
    threads.pass();
    writing->send("moi");
    EXPECT_TRUE(finish());
    threads.runOne();
    EXPECT_EQ(service->sentTexts().size(), 1u);
    EXPECT_EQ(finished, 0) << "the draft still has it";
    threads.run();
    EXPECT_EQ(finished, 1);
    EXPECT_EQ(service->draft("g1", test::testAccount("me")), "");
}

TEST_F(ChatWritingTest, aTextThatTakesLongerThanTheClosingAppWaitsIsInTheDraft) {
    const auto writing = loaded();
    writing->send("moi");
    ASSERT_TRUE(finish());
    threads.runNewest();
    EXPECT_EQ(service->writes(), Texts{"stored moi"});
    EXPECT_EQ(finished, 0);
}

TEST_F(ChatWritingTest, aClosingAppWaitsForAMessageThatIsSentAgain) {
    const auto writing = loaded();
    writing->sendAgain(message(Delivery::lost));
    EXPECT_TRUE(finish());
    threads.run();
    EXPECT_EQ(finished, 1);
    EXPECT_EQ(service->writes(), Texts{"sent moi"});
}

TEST_F(ChatWritingTest, aClosingAppGoesThoughTheDraftCannotBeStored) {
    const auto writing = loaded();
    service->setDraftFailure(Error(Error::Code::other, "full"));
    writing->setText("moi");
    EXPECT_TRUE(finish());
    threads.run();
    EXPECT_EQ(finished, 1);
}

TEST_F(ChatWritingTest, whoeverListensHearsOfEachChangeUntilTheyGo) {
    const auto writing = loaded();
    int heard = 0;
    auto listener = writing->listen([&] { ++heard; });
    writing->setText("moi");
    EXPECT_EQ(heard, 1);
    writing->setText("moi");
    EXPECT_EQ(heard, 1);
    listener.reset();
    writing->setText("hei");
    EXPECT_EQ(heard, 1);
}

}  // namespace
}  // namespace kannu
