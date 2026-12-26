#include <QAccessible>
#include <QQmlProperty>

#include "fake_audio_device_source.h"
#include "kannu/models/audio_devices_model.h"
#include "rooms_window.h"

// Push to talk and the sounds of people who come and go, in the room and in the menu that turns
// them on. ctest runs it once in each style.
namespace kannu {
namespace {

using Access = models::TalkKey::Access;
using test::eventually;
using test::longName;

const char* const closedText = "Nobody hears you until you hold F8. The microphone is on.";
const char* const heardText = "The others hear you.";
const char* const lowIcon = "microphone-sensitivity-low";

class PushToTalk : public test::RoomsWindow {
protected:
    void SetUp() override {
        QAccessible::setActive(true);
        devices = &twoDevices;
    }
    void TearDown() override {
        object.reset();
        session.reset();
        QAccessible::setActive(false);
    }

    // The voice room of the open chat.
    void enter() {
        open();
        joinRoom("hiking");
        openChat(longName, "hiking");
    }
    void turnOn() {
        choices.setPushToTalk(true);
        ASSERT_TRUE(eventually([&] { return choices.key() == KannuEnums::TalkKey::Ready; }));
    }
    bool showsExactly(const QString& text) const {
        return eventually([&] { return texts().contains(text); });
    }
    static void settle() {
        QTest::qWait(50);
        QCoreApplication::processEvents();
    }
    static bool isA(QQuickItem* item, const char* view) {
        return QByteArray(item->metaObject()->className()).startsWith(view);
    }
    // On the mute buttons of the room and of the bar under the list.
    QStringList muteIcons() const {
        QStringList names;
        for (QQuickItem* item : items([](QQuickItem* item) { return isA(item, "MuteButton"); }))
            names << QQmlProperty::read(item, "icon.name").toString();
        return names;
    }
    static QString heard(QQuickItem* item) {
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    bool isChecked(const QString& box) const {
        const auto found = items([&](QQuickItem* item) {
            return item->inherits("QQuickCheckBox") && item->property("text") == box;
        });
        return found.size() == 1 && found.front()->property("checked").toBool();
    }

    models::AudioDevicesModel twoDevices{
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"one", "One"}}, {{"loud", "Loud"}}}),
        folder.filePath("settings.ini"), std::chrono::milliseconds(50)};
};

TEST_F(PushToTalk, theRoomSaysWhetherTheOthersHear) {
    enter();
    ASSERT_TRUE(shows("Voice room"));
    EXPECT_FALSE(says("hears you"));
    EXPECT_FALSE(says("The others hear you"));
    EXPECT_EQ(muteIcons(), QStringList(2, "audio-input-microphone"));

    turnOn();
    EXPECT_TRUE(showsExactly(closedText));
    EXPECT_TRUE(showsExactly("Hold F8 to talk"));
    EXPECT_EQ(muteIcons(), QStringList(2, lowIcon));
    EXPECT_FALSE(says("The others hear you"));

    emit talkKey->pressed();
    EXPECT_TRUE(showsExactly(heardText));
    EXPECT_TRUE(showsExactly("The others hear you"));
    EXPECT_EQ(muteIcons(), QStringList(2, "microphone-sensitivity-high"));
    EXPECT_FALSE(says("Nobody hears you"));

    emit talkKey->released();
    EXPECT_TRUE(showsExactly(closedText));
    EXPECT_FALSE(says("The others hear you"));

    session->voiceRoom()->setMuted(true);
    EXPECT_TRUE(showsExactly("Muted. F8 does nothing until you unmute."));
    EXPECT_TRUE(showsExactly("Muted"));
    emit talkKey->pressed();
    settle();
    EXPECT_EQ(muteIcons(), QStringList(2, "microphone-sensitivity-muted"));
    EXPECT_FALSE(says("The others hear you"));
}

TEST_F(PushToTalk, theKeyMovesNothingAndTellsAReaderNothing) {
    enter();
    letPeopleJoin();
    turnOn();
    ASSERT_TRUE(showsExactly(closedText));
    settle();
    const auto places = [&] {
        std::vector<QRectF> found;
        for (QQuickItem* item : items([](QQuickItem* item) {
                 return item->inherits("QQuickAbstractButton");
             }))
            found.push_back(item->mapRectToScene({0, 0, item->width(), item->height()}));
        return found;
    };
    const auto before = places();
    static int told;
    told = 0;
    const auto earlier = QAccessible::installUpdateHandler([](QAccessibleEvent*) { ++told; });
    emit talkKey->pressed();
    EXPECT_TRUE(showsExactly(heardText));
    settle();
    EXPECT_EQ(places(), before);
    EXPECT_EQ(told, 0);
    QAccessible::installUpdateHandler(earlier);
}

TEST_F(PushToTalk, withoutAKeyTheRoomSaysWhyNobodyHears) {
    talkKey->isGiven = false;
    enter();
    choices.setPushToTalk(true);
    EXPECT_TRUE(showsExactly(
        "Your desktop asks which key you want to hold. Nobody hears you before that."));
    EXPECT_TRUE(showsExactly("Nobody hears you"));
    EXPECT_FALSE(says("Choose a key"));

    talkKey->answer(Access::none, {}, true);
    EXPECT_TRUE(showsExactly("No key is set for push to talk, so nobody hears you."));
    ASSERT_TRUE(reach("Choose a key"));
    press(Qt::Key_Space);
    EXPECT_EQ(talkKey->choosings, 1);

    talkKey->answer(Access::none, {}, false);
    EXPECT_TRUE(shows("Set one for Kannu in your desktop's settings for shortcuts."));
    EXPECT_FALSE(says("Choose a key"));

    talkKey->answer(Access::unavailable);
    EXPECT_TRUE(shows("Turn push to talk off to be heard."));
    EXPECT_EQ(muteIcons(), QStringList(2, lowIcon));
}

TEST_F(PushToTalk, theMenuTurnsItAndTheSoundsOnAndOff) {
    enter();
    ASSERT_TRUE(reach("Microphone, speaker and push to talk"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return focused() == "System default"; }));
    EXPECT_FALSE(isChecked("Push to talk"));
    EXPECT_TRUE(isChecked("Sounds when people come and go"));

    ASSERT_TRUE(reach("Push to talk"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return choices.isPushToTalk(); }));
    EXPECT_TRUE(isChecked("Push to talk"));
    EXPECT_TRUE(showsExactly("The others hear you while you hold F8."));
    EXPECT_FALSE(says("Change the key"));
    talkKey->answer(Access::ready, {"F7"}, true);
    EXPECT_TRUE(showsExactly("The others hear you while you hold F7."));
    ASSERT_TRUE(reach("Change the key"));
    press(Qt::Key_Space);
    EXPECT_EQ(talkKey->choosings, 1);

    ASSERT_TRUE(reach("Sounds when people come and go"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return !choices.hasChimes(); }));
    EXPECT_FALSE(isChecked("Sounds when people come and go"));

    ASSERT_TRUE(reach("Push to talk"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return !choices.isPushToTalk() && !says("hold F7"); }));
}

TEST_F(PushToTalk, aGuestRoomSaysTheSame) {
    open();
    letGuestsCome({"Ann"});
    openChat(longName, "hiking");
    ASSERT_TRUE(shows("Guest room"));
    EXPECT_FALSE(says("The others hear you"));
    turnOn();
    EXPECT_TRUE(showsExactly(closedText));
    EXPECT_TRUE(showsExactly("Hold F8 to talk"));
    emit talkKey->pressed();
    EXPECT_TRUE(showsExactly(heardText));
    EXPECT_EQ(muteIcons(), QStringList(2, "microphone-sensitivity-high"));
    session->guestRooms()->setMuted(true);
    EXPECT_TRUE(showsExactly("Muted. F8 does nothing until you unmute."));
}

TEST_F(PushToTalk, theBarOfTheRoomKeepsItsNameForAReader) {
    enter();
    const auto named = [&] {
        return !items([&](QQuickItem* item) {
            return heard(item) == QString("Voice room: ") + longName;
        }).empty();
    };
    ASSERT_TRUE(eventually(named));
    turnOn();
    ASSERT_TRUE(showsExactly("Hold F8 to talk"));
    EXPECT_TRUE(named());
}

}  // namespace
}  // namespace kannu
