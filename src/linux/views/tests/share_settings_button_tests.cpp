#include <gtest/gtest.h>

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/qtestkeyboard.h>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "kannu/models/voice_room_model.h"

// The choice of how this device's screen is sent, by keyboard, in a window of the offscreen
// platform. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;

TEST(ShareSettingsButton, theKeyboardPicksBoth) {
    auto engine = std::make_shared<test::FakeCallEngine>();
    models::VoiceRoomModel voice(test::testAccount("alice"),
                                 std::make_shared<test::FakeChatService>(), engine);
    QQmlEngine qml;
    QQmlComponent component(&qml);
    component.setData("import Kannu.Views\nShareSettingsButton {}", QUrl("test.qml"));
    std::unique_ptr<QQuickItem> button(qobject_cast<QQuickItem*>(
        component.createWithInitialProperties({{"voice", QVariant::fromValue(&voice)}})));
    ASSERT_TRUE(button) << component.errorString().toStdString();
    QQuickWindow window;
    window.resize(500, 500);
    button->setParentItem(window.contentItem());
    window.show();
    window.requestActivate();
    ASSERT_TRUE(eventually([&] { return window.isActive(); }));

    button->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&window, Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return button->property("isOpen").toBool(); }));
    const auto pick = [&](const QString& start) {
        for (int tabs = 0; tabs < 10; ++tabs) {
            QTest::keyClick(&window, Qt::Key_Tab);
            QQuickItem* at = window.activeFocusItem();
            if (!at || !at->property("text").toString().startsWith(start)) continue;
            QTest::keyClick(&window, Qt::Key_Space);
            return true;
        }
        return false;
    };
    ASSERT_TRUE(pick("Lighter"));
    ASSERT_TRUE(pick("Sharp text"));
    const ShareSettings chosen{ShareSettings::Quality::lighter, ShareSettings::Priority::sharpness};
    EXPECT_TRUE(eventually([&] { return engine->shareSettings() == chosen; }));
}

}  // namespace
}  // namespace kannu
