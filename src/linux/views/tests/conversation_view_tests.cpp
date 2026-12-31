#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QtTest/qtestmouse.h>

#include <cmath>

#include "gate.h"
#include "kannu/configuration.h"
#include "kannu/guest_signal.h"
#include "rooms_window.h"

namespace kannu {
namespace {

using test::eventually;
using Texts = std::vector<std::string>;

class ConversationView : public test::RoomsWindow {
protected:
    // Opens a chat whose one message of the person's own did not go out.
    void openUnsent(Delivery delivery) {
        ChatMessage mine = message("moi");
        mine.id = "m1";
        mine.isOwn = true;
        mine.delivery = delivery;
        conversations["family"].messages.push_back(mine);
        service->setConversation("family", conversations["family"]);
        open();
        openChat("Family", "family");
        ASSERT_TRUE(shows("Not sent"));
    }
    // The same on the message's choices.
    void openChoices(Delivery delivery) {
        openUnsent(delivery);
        ASSERT_TRUE(reach("Not sent"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows("Send again"));
    }
    // The buttons a screen reader calls that.
    std::vector<QQuickItem*> buttons(const QString& name) const {
        return items([&](QQuickItem* item) {
            QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
            return read && read->role() == QAccessible::Button &&
                   read->text(QAccessible::Name) == name;
        });
    }
    // Everything on the screen that speaks of guest rooms, to the eye or to a screen reader.
    QStringList ofGuestRooms() const {
        QStringList found;
        for (QQuickItem* item : items([](QQuickItem*) { return true; })) {
            QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
            for (const QString& text :
                 {textOf(item), read ? read->text(QAccessible::Description) : QString()})
                if (text.contains("guest", Qt::CaseInsensitive)) found << text;
        }
        found.removeDuplicates();
        return found;
    }
    // Another member's older app opens a guest room in the group.
    void openGuestRoom(const std::string& person, const std::string& group) {
        const GuestKey key = GuestKey::make();
        const auto notice = GuestRoomNotice::open(GuestRoom::codeOf(key), key.secretHex());
        GroupMessage message;
        message.id = "guest room of " + person;
        message.senderId = person;
        message.kind = notice.kind();
        message.content = notice.content();
        message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
        service->pushEvent(GroupEvent{"alice", group, message});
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

// Read from the picture, since a style may draw a button's own text under the label put on it.
TEST_F(ConversationView, aMessageThatDidNotGoOutSaysSoInRedAlone) {
    QAccessible::setActive(true);
    openUnsent(Delivery::failed);
    const QImage drawn = window->grabWindow();
    const auto found = buttons("Not sent");
    QAccessible::setActive(false);
    ASSERT_EQ(found.size(), 1u);
    const QSizeF size(found.front()->width(), found.front()->height());
    const double ratio = drawn.devicePixelRatio();
    const QRectF place = found.front()->mapRectToScene({{0, 0}, size});
    const QRect area = QRectF(place.topLeft() * ratio, place.size() * ratio).toAlignedRect();
    ASSERT_TRUE(drawn.rect().contains(area));
    const QColor red("#da4453");
    ASSERT_GT(drawn.pixelColor(area.topLeft()).red(), red.red());
    // Darker letters under the red ones would take the red channel below the red's own.
    int leastRed = 255, leastGreen = 255;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor pixel = drawn.pixelColor(x, y);
            leastRed = std::min(leastRed, pixel.red());
            leastGreen = std::min(leastGreen, pixel.green());
        }
    EXPECT_GE(leastRed, red.red() - 5);
    EXPECT_LE(leastGreen, red.green() + 60);
}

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

// Stands in for the browser while it lives.
class OpenedPages : public QObject {
    Q_OBJECT

public:
    OpenedPages() {
        for (const char* scheme : {"http", "https"})
            QDesktopServices::setUrlHandler(scheme, this, "open");
    }
    ~OpenedPages() override {
        for (const char* scheme : {"http", "https"}) QDesktopServices::unsetUrlHandler(scheme);
    }

    QStringList pages;

public slots:
    void open(const QUrl& url) { pages << QString::fromLatin1(url.toEncoded()); }
};

class MessageLinksInView : public ConversationView {
protected:
    // Opens a chat of one message.
    void openChatOf(const std::string& text) {
        ChatMessage only = message(text);
        only.id = "m1";
        conversations["family"].messages = {only};
        service->setConversation("family", conversations["family"]);
        open();
        ASSERT_TRUE(eventually([&] { return showsList() && says("Family"); }));
        ASSERT_TRUE(reach("Family"));
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return body() != nullptr; }));
    }
    QQuickItem* body() const {
        const auto found = items([](QQuickItem* item) {
            return item->inherits("QQuickTextArea") && item->property("readOnly").toBool();
        });
        return found.empty() ? nullptr : found.front();
    }
    std::vector<QQuickItem*> links() const {
        return items([](QQuickItem* item) {
            QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
            return read && read->role() == QAccessible::Link;
        });
    }
    // Where a character of the message begins in its field.
    QRectF placeOf(int position) const {
        QRectF place;
        QMetaObject::invokeMethod(body(), "positionToRectangle", Q_RETURN_ARG(QRectF, place),
                                  Q_ARG(int, position));
        return place;
    }
    // A point on it in the window.
    QPoint at(int position) const {
        return body()->mapToScene(placeOf(position).center() + QPointF(2, 0)).toPoint();
    }

    OpenedPages opened;
};

TEST_F(MessageLinksInView, anAddressOpensAtAClickAndTheTextAroundItDoesNot) {
    openChatOf("see https://example.com/pää and (http://a.fi/x). thanks");
    ASSERT_EQ(body()->property("text").toString(),
              "see https://example.com/pää and (http://a.fi/x). thanks");
    QTest::mouseClick(window, Qt::LeftButton, {}, at(1));
    QTest::mouseClick(window, Qt::LeftButton, {}, at(29));
    EXPECT_EQ(opened.pages, QStringList());
    QTest::mouseClick(window, Qt::LeftButton, {}, at(8));
    EXPECT_EQ(opened.pages, QStringList{"https://example.com/p%C3%A4%C3%A4"});
    QTest::mouseClick(window, Qt::LeftButton, {}, at(38));
    EXPECT_EQ(opened.pages.last(), "http://a.fi/x");
    QTest::mousePress(window, Qt::LeftButton, {}, at(8));
    QTest::mouseMove(window, at(20));
    QTest::mouseRelease(window, Qt::LeftButton, {}, at(20));
    EXPECT_FALSE(body()->property("selectedText").toString().isEmpty());
    EXPECT_EQ(opened.pages.size(), 2);
}

TEST_F(MessageLinksInView, thePointerIsAHandOnAnAddressOnly) {
    openChatOf("see https://example.com/a now");
    for (const auto& [position, shape] : {std::pair(1, Qt::IBeamCursor),
                                         std::pair(8, Qt::PointingHandCursor),
                                         std::pair(27, Qt::IBeamCursor)}) {
        QTest::mouseMove(window, at(position));
        EXPECT_TRUE(eventually([&] { return window->cursor().shape() == shape; })) << position;
    }
}

TEST_F(MessageLinksInView, theKeyboardGoesToEachAddressAndOpensIt) {
    openChatOf("https://a.fi/x and https://b.fi/y");
    const auto selected = [&] { return body()->property("selectedText").toString(); };
    ASSERT_EQ(links().size(), 2u);
    ASSERT_TRUE(reach("https://a.fi/x"));
    EXPECT_EQ(selected(), "https://a.fi/x");
    press(Qt::Key_Return);
    press(Qt::Key_Tab);
    ASSERT_EQ(focused(), "https://b.fi/y");
    EXPECT_EQ(selected(), "https://b.fi/y");
    press(Qt::Key_Enter);
    EXPECT_EQ(opened.pages, (QStringList{"https://a.fi/x", "https://b.fi/y"}));
    press(Qt::Key_Tab);
    EXPECT_EQ(selected(), "");
}

TEST_F(MessageLinksInView, anAddressOutOfSightIsScrolledToAsItGetsTheKeyboard) {
    openChatOf("https://a.fi/x" + std::string(80, '\n') + "https://b.fi/y");
    ASSERT_EQ(links().size(), 2u);
    const auto isInSight = [](const QQuickItem* link) {
        const QQuickItem* view = link;
        while (!view->inherits("QQuickListView")) view = view->parentItem();
        const QRectF at = link->mapRectToItem(view, {0, 0, link->width(), link->height()});
        return at.height() > 0 && at.top() >= 0 && at.bottom() <= view->height();
    };
    ASSERT_TRUE(eventually([&] { return isInSight(links()[1]); }));
    ASSERT_FALSE(isInSight(links()[0]));
    ASSERT_TRUE(reach("https://a.fi/x"));
    EXPECT_TRUE(isInSight(links()[0]));
    press(Qt::Key_Tab);
    ASSERT_EQ(focused(), "https://b.fi/y");
    EXPECT_TRUE(isInSight(links()[1]));
}

// What a screen reader is told of where it stands.
TEST_F(MessageLinksInView, theItemOfAnAddressStandsOnItAlsoOnceTheLinesWrapAnew) {
    const std::string address = "https://example.com/" + std::string(60, 'a');
    openChatOf("see this one: " + address + " now");
    // The lines of the address, one below another, or none while the item is elsewhere.
    const auto lines = [&] {
        if (links().size() != 1) return 0;
        const QQuickItem* link = links().front();
        const QRectF area = link->mapRectToItem(body(), {0, 0, link->width(), link->height()});
        QRectF letters;
        for (int i = 14; i < 14 + int(address.size()); ++i) letters |= placeOf(i);
        const QPointF first = area.topLeft() - letters.topLeft();
        const QPointF last = area.bottomRight() - letters.bottomRight();
        // The letters' places are where each begins, so the last one's width is left out.
        const bool isOnIt = std::abs(first.y()) < 1 && std::abs(last.y()) < 1 &&
                            std::abs(first.x()) < 1 && last.x() > -2 && last.x() < 14;
        return isOnIt ? int(std::round(letters.height() / placeOf(14).height())) : 0;
    };
    int before = 0;
    ASSERT_TRUE(eventually([&] { return (before = lines()) > 0; }));
    window->resize(360, 640);
    EXPECT_TRUE(eventually([&] { return lines() > before; }));
}

// A new text of a field begins with the format of the one before it.
TEST_F(MessageLinksInView, whatTakesTheAddressesPlaceIsNoLink) {
    openChatOf("https://a.fi/x");
    ASSERT_EQ(links().size(), 1u);
    auto& family = conversations["family"];
    family.messages.front().content = std::string("moi https://a.fi/y");
    service->pushConversation(family);
    ASSERT_TRUE(shows("moi https://a.fi/y"));
    ASSERT_EQ(links().size(), 1u);
    QTest::mouseClick(window, Qt::LeftButton, {}, at(1));
    EXPECT_EQ(opened.pages, QStringList());
    QTest::mouseClick(window, Qt::LeftButton, {}, at(8));
    EXPECT_EQ(opened.pages, QStringList{"https://a.fi/y"});
    family.messages.front().content = std::string("moi vaan");
    service->pushConversation(family);
    ASSERT_TRUE(shows("moi vaan"));
    EXPECT_TRUE(links().empty());
    QTest::mouseClick(window, Qt::LeftButton, {}, at(5));
    EXPECT_EQ(opened.pages.size(), 1);
}

TEST_F(MessageLinksInView, theDateStandsAboveADaysFirstMessage) {
    auto& family = conversations["family"];
    family.messages = {message("one"), message("two"), message("three")};
    const QDateTime noon(QDate(2026, 12, 23), QTime(12, 0));
    family.messages[0].sentAt = Timestamp(noon.toSecsSinceEpoch());
    family.messages[1].sentAt = Timestamp(noon.addSecs(60).toSecsSinceEpoch());
    family.messages[2].sentAt = Timestamp(noon.addDays(1).toSecsSinceEpoch());
    service->setConversation("family", family);
    open();
    ASSERT_TRUE(eventually([&] { return showsList() && says("Family"); }));
    ASSERT_TRUE(reach("Family"));
    press(Qt::Key_Space);
    ASSERT_TRUE(shows("three"));
    const auto topOf = [&](const QString& text) {
        const auto found = items([&](QQuickItem* item) {
            return item->property("text").toString() == text && item->property("font").isValid();
        });
        return found.size() == 1 ? found.front()->mapToScene({0, 0}).y() : -1;
    };
    const auto date = [&](int days) {
        return QLocale().toString(noon.addDays(days).date(), QLocale::LongFormat);
    };
    EXPECT_GE(topOf(date(0)), 0);
    EXPECT_LT(topOf(date(0)), topOf("one"));
    EXPECT_LT(topOf("two"), topOf(date(1)));
    EXPECT_LT(topOf(date(1)), topOf("three"));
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

// First with guest rooms, which shows that what is looked for would be found.
TEST_F(ConversationView, withoutGuestRoomsAChatShowsNothingOfThem) {
    QAccessible::setActive(true);
    for (const bool has : {true, false}) {
        SCOPED_TRACE(has);
        hasGuestRooms = has;
        open();
        openChat("Family", "family");
        openGuestRoom("mia", "family");
        signal("bob", CallSignal::join(), "family");
        ASSERT_TRUE(shows("Bob"));
        if (has) {
            EXPECT_TRUE(shows(Configuration::guestPage));
        }
        EXPECT_EQ(!ofGuestRooms().isEmpty(), has) << ofGuestRooms().join(" | ").toStdString();
        joinRoom("family");
        EXPECT_TRUE(shows("Voice room: "));
        EXPECT_EQ(!ofGuestRooms().isEmpty(), has) << ofGuestRooms().join(" | ").toStdString();
        object.reset();
        session.reset();
    }
    QAccessible::setActive(false);
}

}  // namespace
}  // namespace kannu

#include "conversation_view_tests.moc"
