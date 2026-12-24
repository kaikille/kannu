#include <QClipboard>
#include <QGuiApplication>

#include "gate.h"
#include "rooms_window.h"

namespace kannu {
namespace {

using test::eventually;
using Texts = std::vector<std::string>;

class ConversationView : public test::RoomsWindow {
protected:
    // Opens a chat whose one message of the person's own did not go out, on its choices.
    void openChoices(Delivery delivery) {
        ChatMessage mine = message("moi");
        mine.id = "m1";
        mine.isOwn = true;
        mine.delivery = delivery;
        conversations["family"].messages.push_back(mine);
        service->setConversation("family", conversations["family"]);
        open();
        openChat("Family", "family");
        ASSERT_TRUE(shows("Not sent"));
        ASSERT_TRUE(reach("Not sent"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows("Send again"));
    }
    // Goes down the menu to the choice of that text and takes it.
    void choose(const QString& text) {
        const auto isOn = [&] {
            return !items([&](QQuickItem* item) {
                        return item->property("highlighted").toBool() && textOf(item) == text;
                    }).empty();
        };
        for (int i = 0; i < 5 && !isOn(); ++i) press(Qt::Key_Down);
        ASSERT_TRUE(isOn()) << text.toStdString();
        press(Qt::Key_Return);
    }
};

TEST_F(ConversationView, aFailedMessageIsSentAgainFromTheKeyboard) {
    openChoices(Delivery::failed);
    EXPECT_TRUE(says("Copy"));
    EXPECT_TRUE(says("Delete"));
    choose("Send again");
    EXPECT_TRUE(eventually([&] {
        return service->writes() == Texts{"stored moi", "discarded m1", "sent moi", "stored "};
    }));
}

TEST_F(ConversationView, aFailedMessageIsDeletedFromTheKeyboard) {
    openChoices(Delivery::failed);
    choose("Delete");
    EXPECT_TRUE(eventually([&] { return service->writes() == Texts{"discarded m1"}; }));
}

TEST_F(ConversationView, aLostMessageIsCopiedAndCannotBeDeleted) {
    openChoices(Delivery::lost);
    EXPECT_FALSE(says("Delete"));
    choose("Copy");
    EXPECT_TRUE(eventually([&] { return QGuiApplication::clipboard()->text() == "moi"; }));
}

TEST_F(ConversationView, theChatListShowsADraftInPlaceOfTheLastMessage) {
    Chat family = chat("family", "Family");
    family.preview = ChatPreview{"Mia", false, std::string("terve"), 1'800'000'000};
    service->setChats({family});
    open();
    ASSERT_TRUE(shows("Mia: terve"));
    family.draft = "moi";
    service->pushChats({family});
    ASSERT_TRUE(shows("Draft: moi"));
    EXPECT_FALSE(says("Mia: terve"));
}

TEST_F(ConversationView, textsThatWereNotSentStayLinesOfTheirOwnInTheField) {
    open();
    openChat("Family", "family");
    for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    test::Gate sending;
    sending.shut();
    service->onSendText([&] { sending.pass(); });
    service->setFailure(Error(Error::Code::other, "offline"));
    type("moi");
    press(Qt::Key_Return);
    ASSERT_EQ(draft(), "");
    type("hei");
    sending.open();
    ASSERT_TRUE(shows("offline"));
    EXPECT_EQ(draft(), "moi\nhei");
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return isWriting(); }));
    service->setFailure({});
    type("!");
    press(Qt::Key_Return);
    ASSERT_TRUE(eventually([&] { return service->sentTexts() == Texts{"moi\nhei!"}; }));
}

}  // namespace
}  // namespace kannu
