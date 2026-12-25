#include <QAccessible>
#include <QTemporaryDir>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>

#include "fake_guest_room_transport.h"
#include "fake_talk_key.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/call_choices_model.h"
#include "kannu/models/guest_rooms_model.h"
#include "voice_room_scene.h"

// How loud each person is, by mouse, by keyboard and as a screen reader hears it. ctest runs it
// once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::FakeCallEngine;
using test::FakeGuestRelay;
using test::FakeGuestRoomTransport;
using test::testAccount;

class VolumeControl : public test::VoiceRoomScene {
protected:
    void SetUp() override {
        QAccessible::setActive(true);
        VoiceRoomScene::SetUp();
        voice.room()->setChoices(choices.choices());
        window.resize(500, 600);
    }
    void TearDown() override { QAccessible::setActive(false); }

    void showVoiceRoom() {
        bar = make("VoiceRoomBar", {{"groupId", "group"},
                                    {"canJoinRoom", true},
                                    {"choices", QVariant::fromValue(&choices)},
                                    {"width", 500}});
        ASSERT_TRUE(bar);
    }

    // The visible items of that Qt Quick type in the window, its popups among them.
    std::vector<QQuickItem*> all(const char* type) const {
        std::vector<QQuickItem*> found;
        const std::function<void(QQuickItem*)> read = [&](QQuickItem* item) {
            if (!item->isVisible()) return;
            if (item->inherits(type)) found.push_back(item);
            for (QQuickItem* child : item->childItems()) read(child);
        };
        read(window.contentItem());
        return found;
    }
    static QString heard(QQuickItem* item) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    QQuickItem* button(const QString& name) const {
        for (QQuickItem* item : all("QQuickAbstractButton"))
            if (heard(item) == name) return item;
        return nullptr;
    }
    bool says(const QString& text) const {
        const auto labels = all("QQuickLabel");
        return std::any_of(labels.begin(), labels.end(),
                           [&](QQuickItem* label) { return label->property("text") == text; });
    }
    // Null while it is closed.
    QQuickItem* slider() const {
        const auto found = all("QQuickSlider");
        return found.empty() ? nullptr : found.front();
    }
    static double valueOf(QQuickItem* slider) { return slider->property("value").toDouble(); }
    void open(const QString& name) {
        ASSERT_TRUE(eventually([&] { return button(name) != nullptr; }));
        button(name)->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&window, Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return slider() && slider()->hasActiveFocus(); }));
    }

    QTemporaryDir folder;
    models::CallChoicesModel choices{std::make_unique<test::FakeTalkKey>(),
                                     folder.filePath("call-choices.ini")};
    std::unique_ptr<QQuickItem> bar;
};

TEST_F(VolumeControl, theArrowKeysMakeAPersonLouder) {
    const std::string mias = join("mia");
    showVoiceRoom();
    open("Volume of Mia: 100 %");
    EXPECT_EQ(heard(slider()), "Volume of Mia");
    QTest::keyClick(&window, Qt::Key_Right);
    QTest::keyClick(&window, Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return engine->volume(mias) == 110; }));
    EXPECT_TRUE(eventually([&] { return button("Volume of Mia: 110 %") != nullptr; }));
    choices.setVolume("mia", 195);
    ASSERT_TRUE(eventually([&] { return valueOf(slider()) == 195; }));
    QTest::keyClick(&window, Qt::Key_Right);
    QTest::keyClick(&window, Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return engine->volume(mias) == 200; }));
    QTest::keyClick(&window, Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return !slider(); }));
    ASSERT_TRUE(eventually([&] { return button("Volume of Mia: 200 %") != nullptr; }));
    EXPECT_TRUE(button("Volume of Mia: 200 %")->hasActiveFocus());
}

TEST_F(VolumeControl, theRowSaysAVolumeThatIsNotTheUsual) {
    join("mia");
    showVoiceRoom();
    ASSERT_TRUE(eventually([&] { return button("Volume of Mia: 100 %") != nullptr; }));
    EXPECT_FALSE(says("100 %"));
    choices.setVolume("mia", 65);
    EXPECT_TRUE(eventually([&] { return says("65 %"); }));
    choices.setVolume("mia", 100);
    EXPECT_TRUE(eventually([&] { return !says("65 %") && !says("100 %"); }));
}

TEST_F(VolumeControl, oneButtonLeadsBackToTheUsualVolume) {
    const std::string mias = join("mia");
    choices.setVolume("mia", 140);
    showVoiceRoom();
    open("Volume of Mia: 140 %");
    EXPECT_EQ(valueOf(slider()), 140);
    QTest::keyClick(&window, Qt::Key_Tab);
    ASSERT_TRUE(button("Back to 100 %"));
    ASSERT_TRUE(button("Back to 100 %")->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return engine->volume(mias) == 100 && valueOf(slider()) == 100; }));
    EXPECT_FALSE(button("Back to 100 %")->isEnabled());
    EXPECT_TRUE(slider()->hasActiveFocus());
}

TEST_F(VolumeControl, aHeldSliderIsMovedByNobodyElse) {
    const std::string mias = join("mia");
    showVoiceRoom();
    open("Volume of Mia: 100 %");
    const auto at = [&](double share) {
        return slider()->mapToScene({slider()->width() * share, slider()->height() / 2}).toPoint();
    };
    QTest::mousePress(&window, Qt::LeftButton, {}, at(0.5));
    QTest::mouseMove(&window, at(0.8));
    ASSERT_TRUE(eventually([&] { return valueOf(slider()) > 140; }));
    const double held = valueOf(slider());
    EXPECT_TRUE(eventually([&] { return engine->volume(mias) == held; }));
    choices.setVolume("mia", 30);
    ASSERT_TRUE(eventually([&] { return button("Volume of Mia: 30 %") != nullptr; }));
    EXPECT_EQ(valueOf(slider()), held);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, at(0.8));
    EXPECT_TRUE(eventually([&] { return valueOf(slider()) == engine->volume(mias); }));
}

TEST_F(VolumeControl, aGuestIsMadeQuieterForThisStay) {
    const auto relay = std::make_shared<FakeGuestRelay>();
    const auto guestEngine = std::make_shared<FakeCallEngine>();
    const auto transport = [relay] { return std::make_shared<FakeGuestRoomTransport>(relay); };
    models::GuestRoomsModel guests(std::make_shared<GuestRooms>(
        testAccount("alice"), service, std::make_shared<GuestRoomCall>(guestEngine, transport)));
    guests.make("group");
    ASSERT_TRUE(eventually([&] {
        return guests.joinedGroupId() == "group" && !guests.isWorking();
    }));
    const QString link = guests.links().value("group").toString();
    GuestRoomCall visitor(std::make_shared<FakeCallEngine>(), transport);
    // A guest picks their own name.
    visitor.join(GuestRoom::open(*GuestRoomCode::read(link.section('#', -1).toStdString())),
                 GuestRoomCall::Role::guest, "%1 %2 <b>");
    const auto room = make("GuestRoomBar", {{"guests", QVariant::fromValue(&guests)},
                                            {"groupId", "group"},
                                            {"canJoinRoom", true},
                                            {"width", 500}});
    ASSERT_TRUE(room);
    open("Volume of %1 %2 <b>: 100 %");
    QTest::keyClick(&window, Qt::Key_Left);
    EXPECT_TRUE(eventually([&] {
        const auto links = guestEngine->offered();
        return !links.empty() && guestEngine->volume(links.back()) == 95;
    }));
    EXPECT_TRUE(eventually([&] { return button("Volume of %1 %2 <b>: 95 %") != nullptr; }));
}

}  // namespace
}  // namespace kannu
