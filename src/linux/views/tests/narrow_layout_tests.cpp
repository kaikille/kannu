#include <QDateTime>
#include <QSignalSpy>
#include <QThreadPool>
#include <QWheelEvent>

#include "app_window.h"
#include "fake_call_engine.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/guest_rooms_model.h"
#include "kannu/models/voice_room_model.h"

// The chat list and the chat taking turns in a narrow window, and what has to fit in one. ctest
// runs it once in each style.
namespace kannu {
namespace {

using test::eventually;

const char* const longName = "The Saturday morning hiking club of northern Uusimaa and friends";

class NarrowLayout : public test::AppWindow {
protected:
    NarrowLayout() {
        service->setAccounts({test::testAccount("alice")});
        service->setChats({chat("family", "Family"), chat("hiking", longName)});
        for (const char* group : {"family", "hiking"}) {
            Conversation conversation;
            conversation.title = {ChatTitle::Kind::named, group, 3};
            conversation.memberCount = 3;
            conversation.canSend = conversation.canInvite = true;
            conversation.messages = {message(std::string("first in ") + group)};
            service->setConversation(group, conversation);
            conversations[group] = conversation;
            service->setMembers({"alice", "bob", "mia", "zoe", "leo", "eve", "dan", "kim"}, group);
        }
    }

    std::unique_ptr<models::SessionModel> makeSession() override {
        return std::make_unique<models::SessionModel>(
            [this] { return service; }, std::chrono::milliseconds(5), [this] { return engine; },
            [this](const Account& account, std::shared_ptr<ChatService> chats,
                   std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(guestEngine, [this] {
                    return std::make_shared<test::FakeGuestRoomTransport>(relay);
                });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            });
    }

    static ChatMessage message(const std::string& text) {
        ChatMessage message;
        message.id = text;
        message.senderId = message.senderName = "Mia";
        message.content = text;
        return message;
    }

    bool showsList() const { return says("Chats"); }
    // By its newest message.
    bool showsChat(const QString& name) const { return says("first in " + name); }
    // From the list, whose rows the arrow keys go through.
    void openChat(const QString& row, const QString& name) {
        ASSERT_TRUE(eventually([&] { return showsList() && says(row); }));
        const auto isOnRow = [&] { return focused() == "Family" || focused() == longName; };
        for (int i = 0; i < 20 && !isOnRow(); ++i) press(Qt::Key_Tab);
        ASSERT_TRUE(isOnRow()) << "no way to the chats";
        if (focused() != row) press(row == longName ? Qt::Key_Down : Qt::Key_Up);
        ASSERT_EQ(focused(), row);
        EXPECT_TRUE(window->activeFocusItem()->property("visualFocus").toBool());
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return showsChat(name); }));
    }
    // One with more messages than a window shows.
    void openLongChat(const QSize& size = {360, 640}, const std::string& text = "line ",
                      const std::string& newest = "the newest") {
        Conversation& hiking = conversations["hiking"];
        hiking.messages.clear();
        for (int i = 0; i < 30; ++i)
            hiking.messages.push_back(message(text + std::to_string(i)));
        hiking.messages.push_back(message(newest));
        service->setConversation("hiking", hiking);
        open(size);
        ASSERT_TRUE(eventually([&] { return showsList() && says(longName); }));
        for (int i = 0; i < 20 && focused() != longName; ++i)
            press(focused() == "Family" ? Qt::Key_Down : Qt::Key_Tab);
        ASSERT_EQ(focused(), longName);
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return messages() != nullptr; }));
    }
    void arrives(const std::string& text) {
        Conversation& hiking = conversations["hiking"];
        hiking.messages.push_back(message(text));
        service->pushConversation(hiking);
        const auto count = int(hiking.messages.size());
        EXPECT_TRUE(eventually([&] { return messages()->property("count").toInt() == count; }));
        QTest::qWait(50);
        QThreadPool::globalInstance()->waitForDone();
    }
    QQuickItem* messages() const {
        for (QQuickItem* item : items([](auto* i) { return i->inherits("QQuickListView"); }))
            if (item->property("showsNewest").isValid()) return item;
        return nullptr;
    }
    // Whether the whole of that message is.
    bool isInView(const QString& text) const {
        const auto found = items([&](auto* i) { return i->property("text").toString() == text; });
        if (!messages() || found.empty()) return false;
        const QRectF at =
            found.front()->mapRectToItem(messages(), {0, 0, 1, found.front()->height()});
        return at.top() >= 0 && at.bottom() <= messages()->height();
    }
    QString draft() const {
        const auto fields = items([](QQuickItem* item) {
            return item->property("placeholderText").toString() == "Message";
        });
        return fields.empty() ? "none" : fields.front()->property("text").toString();
    }
    bool isWriting() const {
        QQuickItem* item = window->activeFocusItem();
        return item && item->property("placeholderText").toString() == "Message";
    }
    void joinRoom(const QString& group) {
        auto* voice = session->voiceRoom();
        voice->join(group);
        ASSERT_TRUE(eventually([&] { return voice->joinedGroupId() == group; }));
    }
    // Seven, who all share their screens.
    void letPeopleJoin() {
        for (const char* person : {"bob", "mia", "zoe", "leo", "eve", "dan", "kim"}) {
            const std::size_t before = engine->offered().size();
            GroupMessage join;
            join.id = join.senderId = person;
            join.kind = CallSignal::join().kind();
            join.content = CallSignal::join().content("00000000000000b0");
            join.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
            service->pushEvent(GroupEvent{"alice", "hiking", join});
            ASSERT_TRUE(eventually([&] { return engine->offered().size() == before + 1; }));
            engine->reportScreen(true, engine->offered().back());
        }
        ASSERT_TRUE(eventually([&] { return session->voiceRoom()->showsScreen(); }));
    }

    // Makes a guest room in the group, with a guest of each name.
    void letGuestsCome(const std::vector<std::string>& names) {
        auto* guests = session->guestRooms();
        guests->make("hiking");
        ASSERT_TRUE(eventually([&] {
            return guests->joinedGroupId() == "hiking" && !guests->isWorking();
        }));
        const QString link = guests->links().value("hiking").toString();
        const GuestRoom room =
            GuestRoom::open(*GuestRoomCode::read(link.section('#', -1).toStdString()));
        for (const std::string& name : names) {
            visitors[name] = std::make_unique<GuestRoomCall>(
                std::make_shared<test::FakeCallEngine>(),
                [this] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
            visitors[name]->join(room, GuestRoomCall::Role::guest, name);
        }
        ASSERT_TRUE(eventually([&] {
            return guests->participants()->count() == static_cast<int>(names.size());
        }));
    }
    // Goes through all that takes the keyboard, on and back.
    void expectAllToShowAsTheyGetTheKeyboard() {
        const QQuickItem* const first = window->activeFocusItem();
        for (const Qt::Key next : {Qt::Key_Tab, Qt::Key_Backtab}) {
            int stops = 0;
            do {
                EXPECT_TRUE(eventually([&] { return bool(showsFocused()); }))
                    << showsFocused().message();
                press(next);
                QCoreApplication::processEvents();
            } while (window->activeFocusItem() != first && ++stops < 60);
            EXPECT_TRUE(stops > 8 && stops < 60) << stops;
        }
    }

    std::map<std::string, Conversation> conversations;
    std::map<std::string, std::unique_ptr<GuestRoomCall>> visitors;
    std::shared_ptr<test::FakeCallEngine> engine = std::make_shared<test::FakeCallEngine>();
    std::shared_ptr<test::FakeCallEngine> guestEngine = std::make_shared<test::FakeCallEngine>();
    std::shared_ptr<test::FakeGuestRelay> relay = std::make_shared<test::FakeGuestRelay>();
};

TEST_F(NarrowLayout, theListAndTheChatTakeTurns) {
    open({639, 640});
    openChat("Family", "family");
    EXPECT_FALSE(showsList());
    ASSERT_TRUE(eventually([&] { return isWriting(); })) << focused().toStdString();
    type("hei");

    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    EXPECT_FALSE(showsChat("family"));
    EXPECT_EQ(focused(), "Family");
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return showsChat("family"); }));
    EXPECT_TRUE(eventually([&] { return isWriting(); }));
    EXPECT_EQ(draft(), "hei");

    ASSERT_TRUE(reach("Back"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    EXPECT_EQ(focused(), "Family");
    openChat(longName, "hiking");
    EXPECT_EQ(draft(), "");
}

TEST_F(NarrowLayout, aWideWindowShowsBoth) {
    open({640, 640});
    openChat("Family", "family");
    EXPECT_TRUE(showsList());
    EXPECT_FALSE(says("Back"));
    for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    press(Qt::Key_Escape);
    QCoreApplication::processEvents();
    EXPECT_TRUE(showsList() && showsChat("family"));
    EXPECT_TRUE(isWriting()) << focused().toStdString();
    window->resize(360, 640);
    ASSERT_TRUE(eventually([&] { return !showsList(); }));
    EXPECT_TRUE(showsChat("family"));
}

TEST_F(NarrowLayout, theChatWrittenInIsShownAsTheWindowGetsNarrow) {
    open({360, 640});
    openChat("Family", "family");
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    window->resize(960, 640);
    ASSERT_TRUE(eventually([&] { return showsChat("family"); }));
    for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    type("hei");
    window->resize(360, 640);
    ASSERT_TRUE(eventually([&] { return showsList() != showsChat("family"); }));
    EXPECT_TRUE(showsChat("family"));
    EXPECT_TRUE(isWriting());
}

TEST_F(NarrowLayout, aDialogKeepsTheKeyboardAsTheWindowGetsNarrow) {
    struct Case {
        const char* button;
        const char* text;
        bool isInChat;
    };
    for (const Case& dialog :
         {Case{"Invite", "Ask each person", true}, Case{"New group", "People", false},
          Case{"Your key", "Public key", false}}) {
        SCOPED_TRACE(dialog.button);
        open({960, 640});
        openChat("Family", "family");
        ASSERT_TRUE(reach(dialog.button));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows(dialog.text));
        press(Qt::Key_Tab);
        press(Qt::Key_Tab);
        const QPointer before = window->activeFocusItem();
        ASSERT_TRUE(before);

        window->resize(360, 640);
        ASSERT_TRUE(eventually([&] { return !showsList(); }));
        QCoreApplication::processEvents();
        EXPECT_EQ(window->activeFocusItem(), before) << focused().toStdString();
        type("secret");
        EXPECT_EQ(draft(), "");
        press(Qt::Key_Escape);
        ASSERT_TRUE(eventually([&] { return !says(dialog.text); }));
        // Back to the button that opened it, where the chat list has not taken that along.
        EXPECT_TRUE(eventually([&] {
            return dialog.isInChat ? focused() == dialog.button : isWriting();
        })) << focused().toStdString();
        EXPECT_TRUE(service->sentTexts().empty());
        object.reset();
    }
}

TEST_F(NarrowLayout, theKeyboardStaysOnItsChatAsChatsMove) {
    open({960, 640});
    openChat("Family", "family");
    ASSERT_EQ(focused(), "Family");
    service->pushChats({chat("weekend", "Weekend"), chat("hiking", longName), chat("family", "Family")});
    ASSERT_TRUE(shows("Weekend"));
    EXPECT_EQ(focused(), "Family");
    press(Qt::Key_Up);
    EXPECT_EQ(focused(), longName);
    // This time its own chat moves.
    service->pushChats({chat("hiking", longName), chat("weekend", "Next weekend"), chat("family", "Family")});
    ASSERT_TRUE(shows("Next weekend"));
    EXPECT_EQ(focused(), longName);
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return showsChat("hiking"); }));
}

TEST_F(NarrowLayout, backLeadsToARowScrolledOutOfTheList) {
    std::vector<Chat> chats;
    for (int i = 0; i < 40; ++i)
        chats.push_back(chat("chat" + std::to_string(i), "Chat " + std::to_string(i)));
    chats.push_back(chat("hiking", longName));
    service->setChats(chats);
    open({360, 640});
    joinRoom("hiking");
    const QString bar = QString("Voice room: ") + longName;
    ASSERT_TRUE(eventually([&] { return !items([&](auto* i) { return textOf(i) == bar; }).empty(); }));
    ASSERT_TRUE(reach(bar));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return showsChat("hiking"); }));
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    EXPECT_EQ(focused(), longName);
    const QQuickItem* row = window->activeFocusItem();
    const double top = row->mapToScene({0, 0}).y();
    EXPECT_TRUE(top > 0 && top + row->height() < window->height()) << top;
    press(Qt::Key_Up);
    EXPECT_EQ(focused(), "Chat 39");
}

TEST_F(NarrowLayout, resizingKeepsTheChatAndItsDraft) {
    open({960, 640});
    openChat("Family", "family");
    for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    type("hei");

    window->resize(360, 640);
    ASSERT_TRUE(eventually([&] { return !showsList(); }));
    EXPECT_TRUE(showsChat("family"));
    EXPECT_TRUE(isWriting());
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));

    window->resize(960, 640);
    ASSERT_TRUE(eventually([&] { return showsList() && showsChat("family"); }));
    EXPECT_EQ(draft(), "hei");
}

TEST_F(NarrowLayout, theKeyboardComesAlongAsTheListGoes) {
    open({960, 640});
    openChat("Family", "family");
    ASSERT_EQ(focused(), "Family");
    window->resize(360, 640);
    ASSERT_TRUE(eventually([&] { return !showsList(); }));
    EXPECT_TRUE(eventually([&] { return isWriting(); })) << focused().toStdString();
}

TEST_F(NarrowLayout, escapeClosesADialogBeforeTheChat) {
    open({360, 640});
    openChat("Family", "family");
    ASSERT_TRUE(reach("Invite"));
    press(Qt::Key_Space);
    ASSERT_TRUE(shows("Ask each person"));
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return !says("Ask each person"); }));
    EXPECT_TRUE(showsChat("family"));
    EXPECT_FALSE(showsList());
}

TEST_F(NarrowLayout, aChatBehindTheListIsNotRead) {
    open({360, 640});
    openChat("Family", "family");
    const std::string first = "first in family", second = "second in family";
    ASSERT_TRUE(eventually([&] { return service->readMarks() == std::vector{first}; }));
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));

    Conversation& family = conversations["family"];
    family.messages.push_back(message(second));
    service->pushConversation(family);
    ASSERT_TRUE(eventually([&] {
        const auto isSecond = [](QQuickItem* item) {
            return item->property("text").toString() == "second in family";
        };
        return !items(isSecond, true).empty();
    })) << "the chat is there behind the list";
    const QSignalSpy frames(window, &QQuickWindow::frameSwapped);
    window->update();
    ASSERT_TRUE(eventually([&] { return frames.count() > 0; }));
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_EQ(service->readMarks(), std::vector{first});
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return service->readMarks() == std::vector{first, second}; }));
}

TEST_F(NarrowLayout, aRoomIsJoinedOnlyWhereTheAccountMayWrite) {
    Conversation chat = conversations["family"];
    chat.canSend = false;
    service->setConversation("family", chat);
    open();
    openChat("Family", "family");
    const auto isOn = [&](const QString& text) {
        const auto found = items([&](QQuickItem* item) {
            return item->inherits("QQuickButton") && item->property("text").toString() == text;
        });
        return found.size() == 1 && found.front()->isEnabled();
    };
    // Off until Marmot has loaded the group, on, and off again after a removal.
    for (const bool mayWrite : {false, true, false}) {
        chat.canSend = mayWrite;
        service->pushConversation(chat);
        EXPECT_TRUE(eventually([&] {
            return isOn("Join") == mayWrite && isOn("Make a guest room") == mayWrite;
        })) << mayWrite;
        ASSERT_TRUE(says("Join") && says("Make a guest room"));
        const auto fields = items([](QQuickItem* item) {
            return item->property("placeholderText").toString() == "Message";
        });
        ASSERT_EQ(fields.size(), 1u);
        EXPECT_TRUE(fields.front()->isEnabled());
    }
}

TEST_F(NarrowLayout, theBarOfTheRoomFollows) {
    open({360, 640});
    joinRoom("hiking");
    const QString bar = QString("Voice room: ") + longName;
    ASSERT_TRUE(eventually([&] { return !items([&](auto* i) { return textOf(i) == bar; }).empty(); }));
    openChat("Family", "family");
    ASSERT_TRUE(reach(bar)) << "under a chat of another group";
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return showsChat("hiking"); }));
    EXPECT_FALSE(showsList());
    EXPECT_TRUE(items([&](auto* i) { return textOf(i) == bar; }).empty())
        << "its own bar is above the messages";

    window->resize(960, 640);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    EXPECT_EQ(items([&](auto* i) { return textOf(i) == bar; }).size(), 1u);
}

TEST_F(NarrowLayout, aNewMessageMovesNobodyWhoReadsOlderOnes) {
    openLongChat();
    ASSERT_TRUE(eventually([&] { return isInView("the newest"); })) << "it opened elsewhere";
    const auto place = [&] { return messages()->property("contentY").toDouble(); };
    arrives("one more");
    EXPECT_TRUE(eventually([&] { return isInView("one more"); }));
    EXPECT_TRUE(eventually([&] { return service->readMarks().back() == "one more"; }));

    messages()->setProperty("contentY", place() - 100);
    const double older = place();
    arrives("not seen yet");
    EXPECT_EQ(place(), older);
    EXPECT_FALSE(isInView("not seen yet"));
    EXPECT_EQ(service->readMarks().back(), "one more");
    window->resize(380, 600);
    QTest::qWait(50);
    EXPECT_FALSE(isInView("not seen yet"));

    for (int i = 0; i < 20 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    type("mine");
    press(Qt::Key_Return);
    EXPECT_TRUE(eventually([&] { return isInView("not seen yet"); }));
    EXPECT_TRUE(eventually([&] { return service->readMarks().back() == "not seen yet"; }));
    arrives("mine");
    EXPECT_TRUE(eventually([&] { return isInView("mine"); }));
}

TEST_F(NarrowLayout, aNewestMessageTallerThanTheOthersIsShownWhole) {
    const auto tall = [](const char* word) {
        return QString("%1 ").arg(word).repeated(40).toStdString() + "end";
    };
    for (const QSize size : {QSize(960, 640), QSize(360, 640)}) {
        SCOPED_TRACE(testing::Message() << size.width() << " wide");
        openLongChat(size, "line ", tall("newest"));
        for (const std::string& newest : {tall("newest"), std::string("one more"), tall("second"),
                                          tall("third"), std::string("the last")}) {
            if (newest != tall("newest")) arrives(newest);
            ASSERT_TRUE(eventually([&] { return isInView(QString::fromStdString(newest)); }))
                << newest;
            ASSERT_TRUE(eventually([&] {
                const auto marks = service->readMarks();
                return !marks.empty() && marks.back() == newest;
            })) << newest;
        }
        for (int i = 0; i < 14; ++i)
            conversations["hiking"].messages.push_back(message("more " + std::to_string(i)));
        arrives(tall("fourth"));
        const QString fourth = QString::fromStdString(tall("fourth"));
        ASSERT_TRUE(eventually([&] { return isInView(fourth); })) << "fifteen at once";
        window->resize(size.width() == 360 ? 700 : 500, 500);
        QTest::qWait(50);
        ASSERT_TRUE(eventually([&] { return isInView(fourth); })) << "another size";
        window->resize(size);

        // Sent from far up, which leads back to the end.
        messages()->setProperty("contentY", messages()->property("originY"));
        QTest::qWait(50);
        ASSERT_FALSE(isInView(fourth));
        for (int i = 0; i < 20 && !isWriting(); ++i) press(Qt::Key_Tab);
        ASSERT_TRUE(isWriting());
        type("mine");
        press(Qt::Key_Return);
        ASSERT_TRUE(eventually([&] { return isInView(fourth); }));
        arrives("mine");
        ASSERT_TRUE(eventually([&] { return isInView("mine"); }));
        object.reset();
    }
}

// Hidden, since the offscreen platform draws a minimised window too.
TEST_F(NarrowLayout, aMessageIsReadOnlyOnceTheWindowShowsIt) {
    openLongChat();
    ASSERT_TRUE(eventually([&] {
        return service->readMarks() == std::vector<std::string>{"the newest"};
    }));
    window->hide();
    const QSignalSpy frames(window, &QQuickWindow::frameSwapped);
    // The word of an earlier frame can come late from the thread that draws.
    const auto* rows = messages()->property("model").value<QAbstractItemModel*>();
    ASSERT_TRUE(rows);
    const auto late = QObject::connect(rows, &QAbstractItemModel::rowsInserted, window,
                                       &QQuickWindow::frameSwapped);
    arrives("in a hidden window");
    QObject::disconnect(late);
    ASSERT_TRUE(isInView("in a hidden window"));
    EXPECT_EQ(frames.count(), 1);
    EXPECT_EQ(service->readMarks(), std::vector<std::string>{"the newest"});
    window->show();
    EXPECT_TRUE(eventually([&] { return service->readMarks().back() == "in a hidden window"; }));
}

TEST_F(NarrowLayout, theNewestMessageStaysInViewAsTheLinesWrapAnew) {
    openLongChat({900, 640}, QString("word ").repeated(40).toStdString());
    ASSERT_TRUE(eventually([&] { return isInView("the newest"); }));
    window->resize(700, 640);
    QTest::qWait(50);
    EXPECT_TRUE(eventually([&] { return isInView("the newest"); }));
}

// As when Marmot has the names of those a line is about only later.
TEST_F(NarrowLayout, theNewestMessageStaysInViewAsItGetsTaller) {
    openLongChat();
    ASSERT_TRUE(eventually([&] { return isInView("the newest"); }));
    Conversation& hiking = conversations["hiking"];
    const std::string taller = QString("word ").repeated(60).toStdString();
    hiking.messages.back().content = taller;
    service->pushConversation(hiking);
    ASSERT_TRUE(eventually([&] { return says(QString::fromStdString(taller)); }));
    QTest::qWait(50);
    EXPECT_TRUE(eventually([&] { return isInView(QString::fromStdString(taller)); }));

    hiking.messages.push_back(message("one more"));
    service->pushConversation(hiking);
    EXPECT_TRUE(eventually([&] { return isInView("one more"); }));
}

TEST_F(NarrowLayout, theNewestMessageStaysInViewAsARoomGrows) {
    openLongChat();
    joinRoom("hiking");
    const auto isInView = [&] { return this->isInView("the newest"); };
    ASSERT_TRUE(eventually(isInView));
    session->voiceRoom()->startScreenShare();
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->isSharingScreen(); }));
    letPeopleJoin();
    EXPECT_TRUE(eventually(isInView));

    for (int i = 0; i < 10; ++i) window->resize(360, 640 - 20 * i);
    EXPECT_TRUE(eventually(isInView));
}

TEST_F(NarrowLayout, theRoomScrollsToWhatHasTheKeyboardAndNoFurther) {
    for (const QSize size : {QSize(960, 640), QSize(360, 640), QSize(360, 400)}) {
        SCOPED_TRACE(testing::Message() << size.width() << " by " << size.height());
        open(size);
        joinRoom("hiking");
        letPeopleJoin();
        openChat(longName, "hiking");
        expectAllToShowAsTheyGetTheKeyboard();
        object.reset();
    }
}

TEST_F(NarrowLayout, aListInTheRoomScrollsAlone) {
    open({960, 640});
    letGuestsCome({"Ann", "Ben", "Cy", "Dee", "Eli", "Fay", "Gus"});
    openChat(longName, "hiking");
    ASSERT_TRUE(shows("Gus"));
    expectAllToShowAsTheyGetTheKeyboard();
}

TEST_F(NarrowLayout, twoFingersOnAWholePictureScrollTheRoom) {
    open({360, 400});
    joinRoom("hiking");
    letPeopleJoin();
    engine->sendPicture({640, 320, std::make_shared<std::vector<std::uint8_t>>(640 * 320 * 4)},
                        engine->offered().front());
    openChat(longName, "hiking");
    QQuickItem* picture = nullptr;
    ASSERT_TRUE(eventually([&] {
        const auto found = items([](auto* i) { return i->inherits("kannu::views::ScreenView"); });
        picture = found.empty() ? nullptr : found.front();
        return picture && !picture->property("pictureRect").toRectF().isEmpty();
    }));
    QQuickItem* room = nullptr;
    ASSERT_TRUE(eventually([&] {
        room = picture;
        while (room && !(room->inherits("QQuickFlickable") &&
                         room->property("contentHeight").toDouble() > room->height()))
            room = room->parentItem();
        return room != nullptr;
    }));
    const double end = room->property("contentHeight").toDouble() - room->height();
    room->setProperty("contentY", end);
    QCoreApplication::processEvents();
    const auto zoomed = [&] { return picture->property("pictureRect").toRectF().width(); };
    const double whole = zoomed();
    const QRectF seen =
        picture->mapRectToScene({0, 0, picture->width(), picture->height()})
            .intersected(room->mapRectToScene({0, 0, room->width(), room->height()}));
    ASSERT_GT(seen.height(), 20);
    ulong time = 1000;
    const auto turn = [&](int pixels, int angle, Qt::ScrollPhase phase) {
        QWheelEvent event(seen.center(), window->mapToGlobal(seen.center()), {0, pixels},
                          {0, angle}, Qt::NoButton, {}, phase, false,
                          phase == Qt::NoScrollPhase ? Qt::MouseEventNotSynthesized
                                                     : Qt::MouseEventSynthesizedBySystem);
        event.setTimestamp(time += 16);
        QCoreApplication::sendEvent(window, &event);
    };
    const auto scroll = [&] {
        turn(0, 0, Qt::ScrollBegin);
        for (int i = 0; i < 4; ++i) turn(15, 60, Qt::ScrollUpdate);
        turn(0, 0, Qt::ScrollEnd);
    };
    const auto at = [&] { return room->property("contentY").toDouble(); };
    // The room rolls on after the fingers left.
    const auto settle = [&] {
        double before = 0;
        do {
            before = at();
            QTest::qWait(100);
        } while (at() != before);
    };
    scroll();
    EXPECT_TRUE(eventually([&] { return at() < end - 1; }));
    EXPECT_EQ(zoomed(), whole);

    settle();
    room->setProperty("contentY", end);
    turn(0, 120, Qt::NoScrollPhase);
    EXPECT_GT(zoomed(), whole);
    scroll();
    settle();
    EXPECT_EQ(at(), end) << "the picture is what moves";
}

TEST_F(NarrowLayout, theKeyboardGoesOnFromAGuestWhoLeaves) {
    open({960, 640});
    letGuestsCome({"Ann", "Ben"});
    openChat(longName, "hiking");
    ASSERT_TRUE(shows("Ann"));
    ASSERT_TRUE(reach("Mute guest"));
    const std::string first =
        session->guestRooms()->participantRows().rows().front().name.value();
    visitors.at(first)->leave();
    ASSERT_TRUE(eventually([&] { return !says(QString::fromStdString(first)); }));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    const QQuickItem* next = window->activeFocusItem();
    ASSERT_NE(next, nullptr);
    EXPECT_NE(next, window->contentItem());
    EXPECT_TRUE(next->isVisible());
    EXPECT_FALSE(focused().isEmpty()) << next->metaObject()->className();
}

// At the smallest window there is, with all a chat can show at once.
TEST_F(NarrowLayout, everythingFitsAndTheMessagesStayInView) {
    open({360, 400});
    joinRoom("hiking");
    letPeopleJoin();
    session->voiceRoom()->startScreenShare();
    ASSERT_TRUE(eventually([&] {
        return session->voiceRoom()->showsScreen() && session->voiceRoom()->isSharingScreen();
    }));

    const auto expectAllToFit = [&](const char* where) {
        QCoreApplication::processEvents();
        for (QQuickItem* item : items([](QQuickItem* item) {
                 return item->inherits("QQuickAbstractButton") || item->inherits("QQuickText");
             })) {
            const QRectF at = item->mapRectToScene({0, 0, item->width(), item->height()});
            EXPECT_GE(at.left(), 0) << where << ": " << textOf(item).toStdString();
            EXPECT_LE(at.right(), window->width()) << where << ": " << textOf(item).toStdString();
        }
        for (QQuickItem* item : items([&](QQuickItem* item) {
                 return item->property("text").toString() == longName;
             }))
            EXPECT_GT(item->width(), 180) << where;
    };
    expectAllToFit("the list");
    openChat(longName, "hiking");
    expectAllToFit("the chat");
    const auto newest = items([](QQuickItem* item) {
        return item->property("text").toString() == "first in hiking";
    });
    ASSERT_FALSE(newest.empty());
    const QRectF at = newest.front()->mapRectToScene({0, 0, 1, newest.front()->height()});
    const auto field = items([](QQuickItem* item) {
        return item->property("placeholderText").toString() == "Message";
    });
    ASSERT_EQ(field.size(), 1u);
    EXPECT_LT(at.bottom(), field.front()->mapToScene({0, 0}).y());
    const auto lists = items([](QQuickItem* item) { return item->inherits("QQuickListView"); });
    ASSERT_EQ(lists.size(), 1u);
    EXPECT_GE(lists.front()->height(), 119);
    EXPECT_GE(at.top(), lists.front()->mapToScene({0, 0}).y());

    press(Qt::Key_Escape);
    openChat("Family", "family");
    expectAllToFit("a chat of another group");
}

}  // namespace
}  // namespace kannu
