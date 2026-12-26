#include <QAccessible>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>

#include "fake_guest_room_transport.h"
#include "gate.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/guest_rooms_model.h"
#include "voice_room_scene.h"

// The people in the voice room and whose screen is shown, by mouse, by keyboard and as a screen
// reader hears it. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::FakeCallEngine;
using test::FakeGuestRelay;
using test::FakeGuestRoomTransport;
using test::Gate;
using test::testAccount;

class VoiceRoomBar : public test::VoiceRoomScene {
protected:
    void SetUp() override {
        VoiceRoomScene::SetUp();
        window.resize(500, 600);
        bar = make("VoiceRoomBar", {{"groupId", "group"}, {"canJoinRoom", true}, {"width", 500}});
        ASSERT_TRUE(bar);
    }

    std::string share(const std::string& accountId) {
        const std::string link = join(accountId);
        engine->reportScreen(true, link);
        return link;
    }

    // The visible button of that text, null while there is none.
    static QQuickItem* button(QQuickItem* item, const QString& text) {
        if (item->inherits("QQuickButton") && item->isVisible() && item->property("text") == text)
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = button(child, text)) return found;
        return nullptr;
    }
    static QQuickItem* label(QQuickItem* item, const QString& text) {
        if (item->inherits("QQuickLabel") && item->isVisible() && item->property("text") == text)
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = label(child, text)) return found;
        return nullptr;
    }
    static QString heard(QQuickItem* item) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    // The visible item a screen reader calls that.
    static QQuickItem* named(QQuickItem* item, const QString& name) {
        if (item->isVisible() && heard(item) == name) return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = named(child, name)) return found;
        return nullptr;
    }
    // What a screen reader calls each mark that is shown.
    static QStringList marks(QQuickItem* item) {
        QStringList names;
        if (QByteArray(item->metaObject()->className()).startsWith("SpeakingMark")) {
            QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
            if (read && !read->state().invisible) names.append(heard(item));
        }
        for (QQuickItem* child : item->childItems()) names += marks(child);
        return names;
    }
    // The button that watches a person's screen and stops it, null while there is none to see.
    QQuickItem* watching(const QString& name) const { return watching(bar.get(), name); }
    static QQuickItem* watching(QQuickItem* item, const QString& name) {
        if (item->inherits("QQuickButton") && item->isVisible() &&
            (heard(item) == "Watch the screen of " + name ||
             heard(item) == "Stop watching the screen of " + name))
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = watching(child, name)) return found;
        return nullptr;
    }
    static bool isWatched(QQuickItem* button) {
        return button->property("text").toString() == "Stop watching";
    }
    // Whether something a person can press has the keyboard, and not only the pane around it.
    bool holdsKeyboard() const {
        QQuickItem* at = window.activeFocusItem();
        return at && at->activeFocusOnTab() && at->isVisible();
    }
    // Whether the button of that name is whole in the part of the list that is shown.
    bool isInSight(const QString& name) const {
        QQuickItem* button = watching(name);
        QQuickItem* view = button;
        while (view && !view->inherits("QQuickFlickable")) view = view->parentItem();
        if (!view) return false;
        const qreal top = button->mapToItem(view, QPointF(0, 0)).y();
        return top >= -0.5 && top + button->height() <= view->height() + 0.5;
    }

    std::unique_ptr<QQuickItem> bar;
};

TEST_F(VoiceRoomBar, aLinkThatMayComeBackIsNotCalledFailed) {
    const std::string mias = join("mia");
    QQuickItem* const list = bar.get();
    ASSERT_TRUE(eventually([&] { return label(list, "Connecting") != nullptr; }));
    const QColor plain = label(list, "Connecting")->property("color").value<QColor>();
    engine->report(CallLinkState::connected, mias);
    EXPECT_TRUE(eventually([&] { return label(list, "Connected") != nullptr; }));
    engine->report(CallLinkState::failed, mias);
    ASSERT_TRUE(eventually([&] { return label(list, "Connecting again") != nullptr; }));
    EXPECT_EQ(label(list, "Connecting again")->property("color").value<QColor>(), plain);

    engine->report(CallLinkState::failed, join("zoe"));
    ASSERT_TRUE(eventually([&] { return label(list, "Could not connect") != nullptr; }));
    EXPECT_NE(label(list, "Could not connect")->property("color").value<QColor>(), plain);
}

TEST_F(VoiceRoomBar, whoSpeaksHasAMarkThatMovesNothingAndIsNotAnnounced) {
    // A button has a name for a reader only while there is one.
    QAccessible::setActive(true);
    const std::string mias = join("mia");
    engine->report(CallLinkState::connected, mias);
    ASSERT_TRUE(eventually([&] { return label(bar.get(), "Connected") != nullptr; }));
    QQuickItem* const name = label(bar.get(), "Mia");
    QQuickItem* const mute = named(bar.get(), "Mute");
    ASSERT_TRUE(name);
    ASSERT_TRUE(mute);
    QCoreApplication::processEvents();
    const auto places = [&] {
        return std::pair(name->mapRectToScene(name->boundingRect()),
                         mute->mapRectToScene(mute->boundingRect()));
    };
    const auto before = places();
    EXPECT_EQ(marks(bar.get()), QStringList());

    static int told;
    told = 0;
    const auto earlier =
        QAccessible::installUpdateHandler([](QAccessibleEvent*) { ++told; });
    engine->setLoudness(20, mias);
    EXPECT_TRUE(eventually([&] { return marks(bar.get()) == QStringList("Speaking"); }));
    engine->setOwnLoudness(20);
    EXPECT_TRUE(eventually([&] {
        return marks(bar.get()) == QStringList({"You are speaking", "Speaking"});
    }));
    QCoreApplication::processEvents();
    EXPECT_EQ(places(), before);
    engine->setLoudness(127, mias);
    engine->setOwnLoudness(std::nullopt);
    EXPECT_TRUE(eventually([&] { return marks(bar.get()).isEmpty(); }));
    EXPECT_EQ(told, 0);
    // A change that a reader does hear of.
    voice.setMuted(true);
    EXPECT_TRUE(eventually([&] { return told > 0; }));
    QAccessible::installUpdateHandler(earlier);
    QAccessible::setActive(false);
}

TEST_F(VoiceRoomBar, aMutedPersonIsCalledMuted) {
    const std::string mias = join("mia");
    engine->report(CallLinkState::connected, mias);
    engine->setLoudness(127, mias);
    ASSERT_TRUE(eventually([&] { return label(bar.get(), "Connected") != nullptr; }));
    engine->setArrives(false, true, mias);
    EXPECT_TRUE(eventually([&] { return label(bar.get(), "Muted") != nullptr; }));
    EXPECT_EQ(label(bar.get(), "Connected"), nullptr);
    engine->setArrives(true, true, mias);
    EXPECT_TRUE(eventually([&] { return label(bar.get(), "Connected") != nullptr; }));
}

TEST_F(VoiceRoomBar, theKeyboardStaysOnAPersonAsOthersJoin) {
    share("mia");
    share("zoe");
    ASSERT_TRUE(eventually([&] { return watching("Mia") && watching("Zoe"); }));
    EXPECT_FALSE(isWatched(watching("Mia")));
    QQuickItem* zoe = watching("Zoe");
    zoe->forceActiveFocus(Qt::TabFocusReason);
    share("bob");
    ASSERT_TRUE(eventually([&] { return watching("Bob") != nullptr; }));
    EXPECT_TRUE(zoe->hasActiveFocus());

    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return isWatched(zoe); }));
    EXPECT_FALSE(isWatched(watching("Mia")));
    EXPECT_FALSE(isWatched(watching("Bob")));
    EXPECT_TRUE(zoe->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return !isWatched(zoe); }));
    EXPECT_FALSE(voice.isWatching());
}

TEST_F(VoiceRoomBar, aClickThatComesTooLateChangesNothing) {
    share("mia");
    const std::string zoes = share("zoe");
    share("bob");
    ASSERT_TRUE(eventually([&] { return watching("Bob") && watching("Zoe"); }));
    watch("bob");
    ASSERT_TRUE(eventually([&] { return isWatched(watching("Bob")); }));
    QQuickItem* zoe = watching("Zoe");
    // The room hears that the share ended before the view does.
    engine->reportScreen(false, zoes);
    QTest::mouseClick(&window, Qt::LeftButton, {},
                      zoe->mapToScene({zoe->width() / 2, zoe->height() / 2}).toPoint());
    ASSERT_TRUE(eventually([&] { return watching("Zoe") == nullptr; }));
    EXPECT_FALSE(isWatched(zoe));
    EXPECT_TRUE(isWatched(watching("Bob")));
}

TEST_F(VoiceRoomBar, aWatchCanBeEndedWhileNoPictureComes) {
    const std::string mias = share("mia");
    ASSERT_TRUE(eventually([&] { return watching("Mia") != nullptr; }));
    watch("mia");
    ASSERT_TRUE(eventually([&] { return isWatched(watching("Mia")); }));
    engine->reportScreen(false, mias);
    ASSERT_TRUE(eventually([&] { return !voice.isWatchedScreenOn(); }));
    ASSERT_NE(watching("Mia"), nullptr);
    EXPECT_TRUE(isWatched(watching("Mia")));
}

TEST_F(VoiceRoomBar, theKeyboardGoesOnWhenItsButtonOrItsPersonGoes) {
    const std::string mias = share("mia");
    share("zoe");
    ASSERT_TRUE(eventually([&] { return watching("Mia") && watching("Zoe"); }));
    watching("Mia")->forceActiveFocus(Qt::TabFocusReason);
    engine->reportScreen(false, mias);
    ASSERT_TRUE(eventually([&] { return watching("Mia") == nullptr; }));
    EXPECT_TRUE(eventually([&] { return holdsKeyboard(); }));

    engine->reportScreen(true, mias);
    ASSERT_TRUE(eventually([&] { return watching("Mia") && watching("Zoe"); }));
    watching("Zoe")->forceActiveFocus(Qt::TabFocusReason);
    signal("zoe", CallSignal::leave());
    ASSERT_TRUE(eventually([&] { return voice.participants()->count() == 1; }));
    EXPECT_TRUE(eventually([&] { return holdsKeyboard(); }));
}

TEST_F(VoiceRoomBar, whileARoomOpensNoOtherIsAskedFor) {
    service->setMembers({"alice", "bob"}, "other");
    const auto rooms = std::make_shared<GuestRooms>(
        testAccount("alice"), service,
        std::make_shared<GuestRoomCall>(std::make_shared<FakeCallEngine>(),
                                        [relay = std::make_shared<FakeGuestRelay>()] {
                                            return std::make_shared<FakeGuestRoomTransport>(relay);
                                        }));
    models::GuestRoomsModel guests(rooms);
    const auto others = add("VoiceRoomBar", {{"voice", QVariant::fromValue(&voice)},
                                             {"groupId", "other"},
                                             {"canJoinRoom", true},
                                             {"width", 500}});
    const auto guestRoom = add("GuestRoomBar", {{"voice", QVariant::fromValue(&voice)},
                                                {"guests", QVariant::fromValue(&guests)},
                                                {"groupId", "other"},
                                                {"canJoinRoom", true},
                                                {"width", 500}});
    ASSERT_TRUE(others && guestRoom);
    QQuickItem* join = button(others.get(), "Join");
    QQuickItem* make = button(guestRoom.get(), "Make a guest room");
    ASSERT_TRUE(join && make);
    EXPECT_TRUE(join->isEnabled());
    EXPECT_TRUE(make->isEnabled());

    Gate starting;
    starting.shut();
    engine->onStart([&] { starting.pass(); });
    voice.join("other");
    EXPECT_TRUE(eventually([&] { return !join->isEnabled() && !make->isEnabled(); }));

    const auto notice = GuestRoomNotice::open(
        *GuestRoomCode::read("8nkyge6kca"),
        "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef");
    GroupMessage message;
    message.id = "guest room";
    message.senderId = "bob";
    message.kind = notice.kind();
    message.content = notice.content();
    message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
    service->pushEvent(GroupEvent{"alice", "other", message});
    QQuickItem* enter = nullptr;
    EXPECT_TRUE(eventually([&] { return (enter = button(guestRoom.get(), "Join")) != nullptr; }));
    EXPECT_TRUE(enter && !enter->isEnabled());

    starting.open();
    EXPECT_TRUE(eventually([&] { return enter && enter->isEnabled(); }));
    EXPECT_EQ(voice.joinedGroupId(), "other");
}

// Five or more people scroll, and the row with the keyboard is in sight.
TEST_F(VoiceRoomBar, aFullRoomIsScrolledToWhatHasTheKeyboard) {
    QStringList shown;
    std::vector<std::string> members{"alice"};
    for (int i = 0; i < 8; ++i) {
        shown << QString("Person %1").arg(i);
        members.push_back("person " + std::to_string(i));
    }
    service->setMembers(members, "group");
    for (int i = 0; i < 4; ++i) share(members[i + 1]);
    ASSERT_TRUE(eventually([&] { return watching(shown[3]) != nullptr; }));
    const qreal four = bar->height();
    for (int i = 4; i < 8; ++i) share(members[i + 1]);
    ASSERT_TRUE(eventually([&] { return watching(shown[7]) != nullptr; }));
    EXPECT_TRUE(eventually([&] { return bar->height() > four; }));
    EXPECT_LT(bar->height(), four * 1.4);

    EXPECT_TRUE(isInSight(shown[0]));
    EXPECT_FALSE(isInSight(shown[7]));
    watching(shown[7])->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_TRUE(eventually([&] { return isInSight(shown[7]); }));
    watching(shown[0])->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_TRUE(eventually([&] { return isInSight(shown[0]); }));
}

TEST_F(VoiceRoomBar, theRowWithTheKeyboardStaysInSightAsOthersJoinAboveIt) {
    service->setMembers({"alice", "bob", "dan", "eve", "kim", "mia", "zoe"}, "group");
    for (const char* id : {"dan", "eve", "kim", "mia", "zoe"}) share(id);
    ASSERT_TRUE(eventually([&] { return watching("Zoe") != nullptr; }));
    watching("Zoe")->forceActiveFocus(Qt::TabFocusReason);
    ASSERT_TRUE(eventually([&] { return isInSight("Zoe"); }));
    share("bob");
    ASSERT_TRUE(eventually([&] { return watching("Bob") != nullptr; }));
    EXPECT_TRUE(eventually([&] { return isInSight("Zoe"); }));
    EXPECT_TRUE(watching("Zoe")->hasActiveFocus());
}

}  // namespace
}  // namespace kannu
