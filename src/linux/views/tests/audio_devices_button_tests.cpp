#include <gtest/gtest.h>

#include <QAccessible>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>

#include <chrono>

#include "eventually.h"
#include "fake_audio_device_source.h"
#include "kannu/models/audio_devices_model.h"

// The menu of microphones and speakers by mouse and by keyboard, in a window of the offscreen
// platform. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;

class AudioDevicesButton : public ::testing::Test {
protected:
    void SetUp() override {
        QQmlComponent component(&qml);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import Kannu.Views
            Item {
                id: scene
                required property var devices
                Column {
                    Button { objectName: "before"; text: "Before" }
                    AudioDevicesButton { objectName: "button"; devices: scene.devices }
                    Button { objectName: "after"; text: "After" }
                }
            })", QUrl(QStringLiteral("test.qml")));
        scene.reset(qobject_cast<QQuickItem*>(component.createWithInitialProperties(
            {{"devices", QVariant::fromValue(&devices)}, {"width", 500}, {"height", 500}})));
        ASSERT_TRUE(scene) << component.errorString().toStdString();
        window.resize(500, 500);
        scene->setParentItem(window.contentItem());
        window.show();
        window.requestActivate();
        ASSERT_TRUE(eventually([&] { return window.isActive(); }));
        button = scene->findChild<QQuickItem*>("button");
        ASSERT_NE(button, nullptr);
        button->forceActiveFocus(Qt::TabFocusReason);
    }

    bool isOpen() const { return devices.isShown(); }
    bool open() {
        QTest::keyClick(&window, Qt::Key_Space);
        return eventually([&] { return isOpen() && radio("Two <b>& Co</b>") != nullptr; });
    }
    void clickButton() {
        QTest::mouseClick(&window, Qt::LeftButton, {},
                          button->mapToScene({button->width() / 2, button->height() / 2}).toPoint());
    }

    // The microphone or the speaker of that name, the first in the window's order.
    QQuickItem* radio(const QString& name) const { return radio(window.contentItem(), name); }
    static QQuickItem* radio(QQuickItem* item, const QString& name) {
        if (item->inherits("QQuickRadioButton") &&
            item->property("contentItem").value<QQuickItem*>()->property("text") == name)
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = radio(child, name)) return found;
        return nullptr;
    }

    std::shared_ptr<test::FakeAudioDeviceSource> source =
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"one", "One"}, {"two", "Two <b>& Co</b>"}}, {{"loud", "Loud"}}});
    QTemporaryDir folder;
    models::AudioDevicesModel devices{source, folder.filePath("settings.ini"),
                                      std::chrono::milliseconds(50)};
    QQmlEngine qml;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> scene;
    QQuickItem* button = nullptr;
};

TEST_F(AudioDevicesButton, theKeyboardOpensPicksAndCloses) {
    ASSERT_TRUE(open());
    QQuickItem* two = radio("Two <b>& Co</b>");
    for (int tabs = 0; tabs < 8 && !two->hasActiveFocus(); ++tabs)
        QTest::keyClick(&window, Qt::Key_Tab);
    ASSERT_TRUE(two->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_EQ(devices.microphone(), "two");
    QTest::keyClick(&window, Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return !isOpen(); }));
    EXPECT_TRUE(button->hasActiveFocus());
}

TEST_F(AudioDevicesButton, tabStaysInTheOpenMenu) {
    ASSERT_TRUE(open());
    for (int tabs = 0; tabs < 12; ++tabs) {
        QTest::keyClick(&window, Qt::Key_Tab);
        for (const char* behind : {"before", "after"})
            EXPECT_FALSE(scene->findChild<QQuickItem*>(behind)->hasActiveFocus());
    }
}

TEST_F(AudioDevicesButton, aSecondClickOnTheButtonCloses) {
    clickButton();
    EXPECT_TRUE(eventually([&] { return isOpen(); }));
    clickButton();
    EXPECT_TRUE(eventually([&] { return !isOpen(); }));
    clickButton();
    EXPECT_TRUE(eventually([&] { return isOpen(); }));
}

// Near the bottom, as in the room's controls, the menu opens upwards.
TEST_F(AudioDevicesButton, theMenuNeverCoversALowButton) {
    button->parentItem()->setY(window.height() - button->parentItem()->height());
    const auto isClear = [&] {
        QQuickItem* loud = radio("Loud");
        if (!isOpen() || !loud || loud->height() == 0) return false;
        QQuickItem* menu = loud;
        while (menu->parentItem() && !menu->inherits("QQuickPopupItem")) menu = menu->parentItem();
        return menu->inherits("QQuickPopupItem") &&
               menu->mapRectToScene({0, 0, menu->width(), menu->height()}).bottom() <=
                   button->mapToScene({0, 0}).y() + 0.5;
    };
    clickButton();
    EXPECT_TRUE(eventually(isClear));
    source->plug(AudioDeviceList{
        {{"one", "One"}, {"two", "Two <b>& Co</b>"}, {"three", "Three"}},
        {{"loud", "Loud"}, {"quiet", "Quiet"}}});
    EXPECT_TRUE(eventually([&] { return radio("Three") != nullptr && isClear(); }));
    clickButton();
    EXPECT_TRUE(eventually([&] { return !isOpen(); }));
    EXPECT_EQ(devices.speaker(), "");
}

TEST_F(AudioDevicesButton, aDevicesNameIsShownAndReadAsItIs) {
    ASSERT_TRUE(open());
    QQuickItem* two = radio("Two <b>& Co</b>");
    auto* content = two->property("contentItem").value<QQuickItem*>();
    EXPECT_EQ(content->property("text"), "Two <b>& Co</b>");
    EXPECT_EQ(content->property("textFormat").toInt(), int(Qt::PlainText));
    QAccessibleInterface* read = QAccessible::queryAccessibleInterface(two);
    ASSERT_NE(read, nullptr);
    EXPECT_EQ(read->text(QAccessible::Name), "Microphone: Two <b>& Co</b>");
    EXPECT_EQ(QAccessible::queryAccessibleInterface(radio("Loud"))->text(QAccessible::Name),
              "Speaker: Loud");
}

}  // namespace
}  // namespace kannu
