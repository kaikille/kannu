#include <QSignalSpy>
#include <QThreadPool>
#include <QWheelEvent>

#include "rooms_window.h"

// The chat list and the chat taking turns in a narrow window, and what has to fit in one. ctest
// runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::longName;

class NarrowLayout : public test::RoomsWindow {
protected:
    // One with more messages than a window shows.
    void openLongChat(const QSize& size = {360, 640}, const std::string& text = "line ",
                      const std::string& newest = "the newest") {
        Conversation& hiking = conversations["hiking"];
        hiking.messages.clear();
        for (int i = 0; i < 30; ++i)
            hiking.messages.push_back(message(text + std::to_string(i)));
        hiking.messages.push_back(message(newest));
        openLongChat(size, hiking);
    }
    void openLongChat(const QSize& size, const Conversation& hiking) {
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
    int shownCount() const { return messages()->property("count").toInt(); }
    // Sixty messages, with older ones in the store.
    Conversation withOlder(const std::string& first) {
        Conversation hiking = conversations["hiking"];
        hiking.messages = {message(first)};
        for (int i = 1; i < 59; ++i) hiking.messages.push_back(message("line " + std::to_string(i)));
        hiking.messages.push_back(message("the newest"));
        hiking.hasOlder = true;
        return hiking;
    }
    static std::vector<ChatMessage> older(const std::string& name, int count) {
        std::vector<ChatMessage> page;
        for (int i = 0; i < count; ++i) page.push_back(message(name + " " + std::to_string(i)));
        return page;
    }
    // Where the message begins under the date it may have above it, from the top of the view, or
    // nothing when the list has not laid it out.
    std::optional<double> placeOf(const std::string& id) const {
        const auto found = items(
            [&](auto* i) { return i->property("messageId").toString().toStdString() == id; });
        if (found.empty()) return std::nullopt;
        const double date = found.front()->property("dayHeight").toDouble();
        return found.front()->mapToItem(messages(), {0, date}).y();
    }
    // Scrolls to that far below the beginning of the message.
    void goTo(const std::string& id, double into) {
        const auto* rows = messages()->property("model").value<models::RowList*>();
        QMetaObject::invokeMethod(messages(), "positionViewAtIndex",
                                  Q_ARG(int, rows->indexOf(QString::fromStdString(id))),
                                  Q_ARG(int, 0));
        messages()->setProperty("contentY", messages()->property("contentY").toDouble() + into);
    }
    // The buttons and texts that reach past a side of the window, once the layout has settled.
    std::string pastTheSides() const {
        std::string past;
        eventually([&] {
            past.clear();
            for (QQuickItem* item : items([](QQuickItem* item) {
                     return item->inherits("QQuickAbstractButton") || item->inherits("QQuickText");
                 })) {
                const QRectF at = item->mapRectToScene({0, 0, item->width(), item->height()});
                if (at.left() < 0 || at.right() > window->width())
                    past += textOf(item).toStdString() + " to " + std::to_string(at.right()) + "\n";
            }
            return past.empty();
        });
        return past;
    }
    void settle() {
        QTest::qWait(50);
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(50);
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
    EXPECT_EQ(focusedChat(), longName);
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

TEST_F(NarrowLayout, scrollingUpToTheFirstMessageShowsOlderOnesAndMovesNobody) {
    const std::string tall = QString("word ").repeated(900).toStdString();
    struct Reader {
        const char* where;
        std::string first;
        double into;
    };
    for (const Reader& reader : {Reader{"at the top of a short one", "line 0", 0},
                                 Reader{"inside a tall one", tall, 700}}) {
        SCOPED_TRACE(reader.where);
        Conversation hiking = withOlder(reader.first);
        const auto pages = std::vector{older("b", 50), older("a", 45)};
        service->setOlderPages(pages);
        const int reads = service->olderReads();
        openLongChat({360, 640}, hiking);
        ASSERT_TRUE(eventually([&] { return isInView("the newest"); }));
        settle();
        EXPECT_EQ(service->olderReads(), reads) << "nobody has scrolled yet";

        goTo(reader.first, reader.into);
        int count = 60;
        std::string first = reader.first;
        for (const auto& page : pages) {
            count += static_cast<int>(page.size());
            const auto place = placeOf(first);
            ASSERT_TRUE(place);
            ASSERT_TRUE(eventually([&] { return shownCount() == count; })) << first;
            settle();
            ASSERT_TRUE(placeOf(first)) << first;
            EXPECT_NEAR(*placeOf(first), *place, 0.5) << first;
            EXPECT_EQ(shownCount(), count) << "read on with the first one out of view";

            // A new message moves the reader no more than the older ones did.
            hiking.messages.insert(hiking.messages.begin(), page.begin(), page.end());
            hiking.messages.push_back(message("new under " + first));
            hiking.hasOlder = count == 110;
            service->pushConversation(hiking);
            ASSERT_TRUE(eventually([&] { return shownCount() == count + 1; }));
            settle();
            EXPECT_NEAR(*placeOf(first), *place, 0.5) << first;
            ++count;

            first = page.front().id;
            goTo(first, 0);
            EXPECT_TRUE(isInView(QString::fromStdString(first)));
        }
        settle();
        const int last = service->olderReads();
        goTo(first, 100);
        goTo(first, 0);
        settle();
        EXPECT_EQ(service->olderReads(), last) << "after the first message of the chat";
        object.reset();
    }
}

TEST_F(NarrowLayout, olderMessagesThatFailAreReadAgainOnceTheFirstComesBackIntoView) {
    service->setOlderFailure(Error(Error::Code::other, "busy"));
    conversations["hiking"] = withOlder("line 0");
    openLongChat({360, 640}, conversations["hiking"]);
    ASSERT_TRUE(eventually([&] { return isInView("the newest"); }));
    for (int reads : {1, 2}) {
        goTo("line 0", 0);
        settle();
        EXPECT_EQ(service->olderReads(), reads);
        arrives("new " + std::to_string(reads));
        settle();
        EXPECT_EQ(service->olderReads(), reads) << "the first is still in view";
        goTo("line 9", 0);
        settle();
    }
}

TEST_F(NarrowLayout, olderMessagesAppearOnceTheScrollingRests) {
    const Conversation hiking = withOlder("line 0");
    service->setOlderPages({older("a", 50)});
    openLongChat({360, 640}, hiking);
    ASSERT_TRUE(eventually([&] { return isInView("the newest"); }));
    goTo("line 0", 200);
    settle();
    ASSERT_EQ(service->olderReads(), 0);

    ulong time = 1000;
    const auto turn = [&](int pixels, Qt::ScrollPhase phase) {
        const QPointF at = messages()->mapToScene({100, 100});
        QWheelEvent event(at, window->mapToGlobal(at), {0, pixels}, {0, pixels * 4}, Qt::NoButton,
                          {}, phase, false, Qt::MouseEventSynthesizedBySystem);
        event.setTimestamp(time += 16);
        QCoreApplication::sendEvent(window, &event);
    };
    turn(0, Qt::ScrollBegin);
    for (int i = 0; i < 12; ++i) turn(15, Qt::ScrollUpdate);
    ASSERT_TRUE(messages()->property("moving").toBool());
    ASSERT_TRUE(eventually([&] { return service->olderReads() == 1; }));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    EXPECT_EQ(shownCount(), 60);
    ASSERT_TRUE(messages()->property("moving").toBool());

    std::optional<double> place;
    const auto* rows = messages()->property("model").value<models::RowList*>();
    ASSERT_TRUE(rows);
    QObject::connect(rows, &models::RowList::updating, window,
                     [&] { place = placeOf("line 0"); });
    turn(0, Qt::ScrollEnd);
    ASSERT_TRUE(eventually([&] { return shownCount() == 110; }));
    EXPECT_FALSE(messages()->property("moving").toBool());
    settle();
    ASSERT_TRUE(place);
    EXPECT_NEAR(*placeOf("line 0"), *place, 0.5);
}

// Marmot gives the newest 200 messages, so in a longer chat each new one drops the oldest.
TEST_F(NarrowLayout, aDroppedMessageMovesNobodyWhoReadsOlderOnes) {
    const std::string tall = QString("word ").repeated(900).toStdString();
    // How far into the message at an index the view begins.
    struct Reader {
        const char* where;
        std::string oldest;
        int index;
        std::function<double(double, double)> into;
    };
    const auto atItsTop = [](double, double) { return 0.0; };
    const std::vector<Reader> readers{
        {"at the very top", "line 0", 0, atItsTop},
        {"halfway through one taller than the view", tall, 0,
         [](double height, double) { return height / 2; }},
        {"just before its end", tall, 0,
         [](double height, double view) { return height - view - 40; }},
        {"with its end halfway up", tall, 0,
         [](double height, double view) { return height - view / 2; }},
        {"further down", "line 0", 100, atItsTop},
    };
    for (const Reader& reader : readers) {
        SCOPED_TRACE(reader.where);
        Conversation& hiking = conversations["hiking"];
        hiking.messages = {message(reader.oldest)};
        for (int i = 1; i < 199; ++i)
            hiking.messages.push_back(message("line " + std::to_string(i)));
        hiking.messages.push_back(message("the newest"));
        const std::size_t earlier = service->readMarks().size();
        openLongChat({360, 640}, hiking);
        ASSERT_TRUE(eventually([&] {
            return isInView("the newest") && service->readMarks().size() > earlier;
        }));
        const auto marks = service->readMarks();

        const auto at = [&](int index) -> std::optional<QRectF> {
            const QString text = QString::fromStdString(hiking.messages[std::size_t(index)].id);
            const auto found = items([&](auto* i) { return i->property("shown") == text; }, true);
            if (found.empty()) return std::nullopt;
            return found.front()->mapRectToItem(messages(), {0, 0, 1, found.front()->height()});
        };
        QMetaObject::invokeMethod(messages(), "positionViewAtIndex", Q_ARG(int, reader.index),
                                  Q_ARG(int, 0));
        ASSERT_TRUE(eventually([&] { return at(reader.index).has_value(); }));
        const double view = messages()->height();
        if (reader.oldest == tall) ASSERT_GT(at(0)->height(), 3 * view);
        messages()->setProperty("contentY", messages()->property("contentY").toDouble()
                                                + reader.into(at(reader.index)->height(), view));
        QTest::qWait(50);

        for (const char* newer : {"one more", "a second", "a third"}) {
            // The next message, or the one read further down.
            const int kept = std::max(reader.index, 1);
            const auto before = at(kept);
            hiking.messages.erase(hiking.messages.begin());
            hiking.messages.push_back(message(newer));
            service->pushConversation(hiking);
            ASSERT_TRUE(eventually([&] {
                const auto* rows = messages()->property("model").value<QAbstractItemModel*>();
                return rows->index(199, 0).data(models::MessageRows::Text) == newer;
            }));
            QTest::qWait(50);
            QThreadPool::globalInstance()->waitForDone();
            EXPECT_FALSE(messages()->property("showsNewest").toBool()) << newer;
            EXPECT_EQ(service->readMarks(), marks) << newer;
            const auto now = at(kept - 1);
            ASSERT_TRUE(now) << newer;
            EXPECT_NEAR(now->top(), reader.index > 0 ? before->top() : 0, 0.5) << newer;
        }
        object.reset();
    }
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
    watch("bob");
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
        watch("bob");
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
    watch("bob");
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
    watch("bob");
    session->voiceRoom()->startScreenShare();
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->isSharingScreen(); }));

    const auto expectAllToFit = [&](const char* where) {
        QCoreApplication::processEvents();
        EXPECT_EQ(pastTheSides(), "") << where;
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

TEST_F(NarrowLayout, thePersonsVolumeAndTheMissingKeyFit) {
    open({360, 640});
    letGuestsCome({"Ann", "Alexandrina Wolfeschlegelsteinha"});
    choices.setPushToTalk(true);
    ASSERT_TRUE(eventually([&] { return choices.key() == KannuEnums::TalkKey::Ready; }));
    talkKey->answer(models::TalkKey::Access::none, {}, true);
    for (const auto& row : session->guestRooms()->participantRows().rows())
        session->guestRooms()->setVolume(QString::fromStdString(row.id), 200);
    openChat(longName, "hiking");
    ASSERT_TRUE(shows("200 %"));
    ASSERT_TRUE(shows("Choose a key"));
    EXPECT_EQ(pastTheSides(), "");
}

}  // namespace
}  // namespace kannu
