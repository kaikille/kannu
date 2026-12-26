#include "rooms_window.h"

// Who is in the voice rooms, in the list of chats, and how the call is, in the bar under it. ctest
// runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::longName;

class RoomPeople : public test::RoomsWindow {
protected:
    void SetUp() override { QAccessible::setActive(true); }
    void TearDown() override {
        object.reset();
        session.reset();
        QAccessible::setActive(false);
    }

    static bool isA(QQuickItem* item, const char* view) {
        return QByteArray(item->metaObject()->className()).startsWith(view);
    }
    static QString heard(QQuickItem* item) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    // The lines under the chat, from the top, each with what is said of the person.
    QStringList people(const QString& chat) const {
        const auto rows = items([&](QQuickItem* item) {
            return item->inherits("QQuickItemDelegate") && heard(item).startsWith(chat);
        });
        if (rows.size() != 1) return {"no row"};
        std::map<double, QString> lines;
        for (QQuickItem* item : items([&](QQuickItem* item) {
                 return isA(item, "Person") && rows.front()->isAncestorOf(item);
             })) {
            QStringList line;
            for (QQuickItem* part : items([&](QQuickItem* part) {
                     return item->isAncestorOf(part) &&
                            (isA(part, "SpeakingMark") ? isSeen(part)
                                                       : !part->property("text").toString().isEmpty());
                 }))
                line << (isA(part, "SpeakingMark") ? "speaking" : part->property("text").toString());
            lines[item->mapToScene({0, 0}).y()] = line.join(", ");
        }
        QStringList found;
        for (const auto& [y, line] : lines) found << line;
        return found;
    }
    static bool isSeen(QQuickItem* mark) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(mark);
        return read && !read->state().invisible;
    }
    bool become(const QString& chat, const QStringList& expected) const {
        const bool are = eventually([&] { return people(chat) == expected; });
        if (!are) ADD_FAILURE() << people(chat).join(" | ").toStdString();
        return are;
    }
    QString row(const QString& chat) const {
        const auto rows = items([&](QQuickItem* item) {
            return item->inherits("QQuickItemDelegate") && heard(item).startsWith(chat);
        });
        return rows.empty() ? QString() : heard(rows.front());
    }
};

TEST_F(RoomPeople, theListNamesWhoIsInARoom) {
    open();
    ASSERT_TRUE(shows("Family"));
    EXPECT_TRUE(become("Family", {}));
    EXPECT_EQ(row("Family"), "Family");
    const auto heightOf = [&](const QString& chat) {
        return items([&](QQuickItem* item) {
                   return item->inherits("QQuickItemDelegate") && heard(item).startsWith(chat);
               }).front()->height();
    };
    const double before = heightOf("Family");

    signal("mia", CallSignal::join(), "family");
    EXPECT_TRUE(become("Family", {"Mia"}));
    signal("bob", CallSignal::join(), "family");
    EXPECT_TRUE(eventually([&] { return people("Family").size() == 2; }));
    EXPECT_TRUE(row("Family").startsWith("Family. In the room: ")) << row("Family").toStdString();
    EXPECT_TRUE(row("Family").contains("Mia") && row("Family").contains("Bob"));
    EXPECT_TRUE(become(longName, {}));
    EXPECT_GT(heightOf("Family"), before);

    signal("bob", CallSignal::leave(), "family");
    EXPECT_TRUE(become("Family", {"Mia"}));
    signal("mia", CallSignal::leave(), "family");
    EXPECT_TRUE(become("Family", {}));
    EXPECT_EQ(row("Family"), "Family");
    EXPECT_EQ(heightOf("Family"), before);
}

TEST_F(RoomPeople, inTheOwnRoomTheListShowsWhatTheyDo) {
    open();
    joinRoom("hiking");
    EXPECT_TRUE(become(longName, {"You"}));
    signal("mia", CallSignal::join());
    ASSERT_TRUE(eventually([&] { return engine->offered().size() == 1; }));
    const std::string mias = engine->offered().front();
    engine->report(CallLinkState::connected, mias);
    EXPECT_TRUE(become(longName, {"You", "Mia"}));
    EXPECT_EQ(row(longName), QString(longName) + ". In the room: You and Mia");
    EXPECT_TRUE(become("Family", {}));
    const auto lines = items([](QQuickItem* item) { return isA(item, "Person"); });
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0]->mapToScene({0, 0}).x(), lines[1]->mapToScene({0, 0}).x());

    engine->setLoudness(20, mias);
    engine->setOwnLoudness(20);
    EXPECT_TRUE(become(longName, {"You, speaking", "Mia, speaking"}));
    engine->setLoudness(127, mias);
    session->voiceRoom()->setMuted(true);
    engine->setArrives(false, true, mias);
    EXPECT_TRUE(become(longName, {"You, Muted", "Mia, Muted"}));
    session->voiceRoom()->setDeafened(true);
    signal("mia", CallSignal::here(true, 1));
    EXPECT_TRUE(become(longName, {"You, Deafened", "Mia, Deafened"}));

    session->voiceRoom()->leave();
    EXPECT_TRUE(become(longName, {"Mia"}));
}

TEST_F(RoomPeople, theBarSaysHowTheCallIs) {
    open();
    joinRoom("hiking");
    const auto says = [&](const QString& state) {
        return eventually([&] { return texts().contains(state); });
    };
    const auto bar = items([&](QQuickItem* item) {
        return heard(item) == QString("Voice room: ") + longName;
    });
    ASSERT_EQ(bar.size(), 1u);
    const auto described = [&] {
        return QAccessible::queryAccessibleInterface(bar.front())->text(QAccessible::Description);
    };
    EXPECT_TRUE(says("Voice room: nobody else is here yet"));
    signal("mia", CallSignal::join());
    EXPECT_TRUE(says("Voice room: connecting"));
    ASSERT_TRUE(eventually([&] { return engine->offered().size() == 1; }));
    const std::string mias = engine->offered().front();
    engine->report(CallLinkState::connected, mias);
    EXPECT_TRUE(says("Voice room: connected"));
    EXPECT_EQ(described(), "connected");
    const auto colour = [&](const QString& text) {
        return items([&](QQuickItem* item) { return item->property("text") == text; })
            .front()->property("color").value<QColor>();
    };
    const QColor plain = colour("Voice room: connected");
    // With push to talk its line comes below, and the state stays.
    choices.setPushToTalk(true);
    EXPECT_TRUE(says("Hold F8 to talk"));
    EXPECT_TRUE(texts().contains("Voice room: connected"));

    signal("bob", CallSignal::join());
    ASSERT_TRUE(eventually([&] { return engine->offered().size() == 2; }));
    engine->report(CallLinkState::failed, engine->offered().back());
    ASSERT_TRUE(says("Voice room: not connected to everyone"));
    EXPECT_NE(colour("Voice room: not connected to everyone"), plain);
    engine->report(CallLinkState::failed, mias);
    ASSERT_TRUE(says("Voice room: connecting again"));
    EXPECT_EQ(colour("Voice room: connecting again"), plain);
}

}  // namespace
}  // namespace kannu
