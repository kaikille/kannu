#include <QAccessible>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>

#include "voice_room_scene.h"

// The people in the voice room and whose screen is shown, by mouse, by keyboard and as a screen
// reader hears it. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;

class VoiceRoomBar : public test::VoiceRoomScene {
protected:
    void SetUp() override {
        VoiceRoomScene::SetUp();
        window.resize(500, 600);
        bar = make("VoiceRoomBar", {{"groupId", "group"}, {"width", 500}});
        ASSERT_TRUE(bar);
    }

    std::string share(const std::string& accountId) {
        const std::string link = join(accountId);
        engine->reportScreen(true, link);
        return link;
    }

    static QString heard(QQuickItem* item) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    // The button that shows a person's screen, null while there is none to see.
    QQuickItem* showing(const QString& name) const { return showing(bar.get(), name); }
    static QQuickItem* showing(QQuickItem* item, const QString& name) {
        if (item->inherits("QQuickRadioButton") && item->isVisible() &&
            heard(item) == "Show the screen of " + name)
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = showing(child, name)) return found;
        return nullptr;
    }
    static bool isChecked(QQuickItem* button) { return button->property("checked").toBool(); }
    bool holdsKeyboard() const {
        QQuickItem* at = window.activeFocusItem();
        return at && at != window.contentItem() && at->isVisible();
    }

    std::unique_ptr<QQuickItem> bar;
};

TEST_F(VoiceRoomBar, theKeyboardStaysOnAPersonAsOthersJoin) {
    share("mia");
    share("zoe");
    ASSERT_TRUE(eventually([&] { return showing("Mia") && showing("Zoe"); }));
    EXPECT_TRUE(isChecked(showing("Mia")));
    QQuickItem* zoe = showing("Zoe");
    zoe->forceActiveFocus(Qt::TabFocusReason);
    share("bob");
    ASSERT_TRUE(eventually([&] { return showing("Bob") != nullptr; }));
    EXPECT_TRUE(zoe->hasActiveFocus());

    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return isChecked(zoe); }));
    EXPECT_FALSE(isChecked(showing("Mia")));
    EXPECT_FALSE(isChecked(showing("Bob")));
}

TEST_F(VoiceRoomBar, aClickThatComesTooLateLeavesTheShownScreenPicked) {
    share("mia");
    const std::string zoes = share("zoe");
    share("bob");
    ASSERT_TRUE(eventually([&] { return showing("Bob") && showing("Zoe"); }));
    ASSERT_TRUE(isChecked(showing("Bob")));
    QQuickItem* zoe = showing("Zoe");
    // The room hears that the share ended before the view does.
    engine->reportScreen(false, zoes);
    QTest::mouseClick(&window, Qt::LeftButton, {},
                      zoe->mapToScene({zoe->width() / 2, zoe->height() / 2}).toPoint());
    ASSERT_TRUE(eventually([&] { return showing("Zoe") == nullptr; }));
    EXPECT_FALSE(isChecked(zoe));
    EXPECT_TRUE(isChecked(showing("Bob")));
}

TEST_F(VoiceRoomBar, theKeyboardGoesOnWhenItsButtonOrItsPersonGoes) {
    const std::string mias = share("mia");
    share("zoe");
    ASSERT_TRUE(eventually([&] { return showing("Mia") && showing("Zoe"); }));
    showing("Zoe")->forceActiveFocus(Qt::TabFocusReason);
    engine->reportScreen(false, mias);
    ASSERT_TRUE(eventually([&] { return showing("Zoe") == nullptr; }));
    EXPECT_TRUE(holdsKeyboard());

    engine->reportScreen(true, mias);
    ASSERT_TRUE(eventually([&] { return showing("Mia") && showing("Zoe"); }));
    showing("Zoe")->forceActiveFocus(Qt::TabFocusReason);
    signal("zoe", CallSignal::leave());
    ASSERT_TRUE(eventually([&] { return voice.participants()->count() == 1; }));
    EXPECT_TRUE(eventually([&] { return holdsKeyboard(); }));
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
    ASSERT_TRUE(eventually([&] { return showing(shown[3]) != nullptr; }));
    const qreal four = bar->height();
    for (int i = 4; i < 8; ++i) share(members[i + 1]);
    ASSERT_TRUE(eventually([&] { return showing(shown[7]) != nullptr; }));
    EXPECT_TRUE(eventually([&] { return bar->height() > four; }));
    EXPECT_LT(bar->height(), four * 1.4);

    const auto isInSight = [&](const QString& name) {
        QQuickItem* button = showing(name);
        QQuickItem* view = button;
        while (view && !view->inherits("QQuickFlickable")) view = view->parentItem();
        if (!view) return false;
        const qreal top = button->mapToItem(view, QPointF(0, 0)).y();
        return top >= -0.5 && top + button->height() <= view->height() + 0.5;
    };
    EXPECT_TRUE(isInSight(shown[0]));
    EXPECT_FALSE(isInSight(shown[7]));
    showing(shown[7])->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_TRUE(eventually([&] { return isInSight(shown[7]); }));
    showing(shown[0])->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_TRUE(eventually([&] { return isInSight(shown[0]); }));
}

}  // namespace
}  // namespace kannu
