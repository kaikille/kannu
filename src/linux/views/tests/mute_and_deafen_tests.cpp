#include "fake_audio_device_source.h"
#include "kannu/models/audio_devices_model.h"
#include "rooms_window.h"

// Mute and deafen by their buttons and by the keys of the window, in a room and before one, and the
// switch for the keys outside Kannu. ctest runs it once in each style.
namespace kannu {
namespace {

using Access = models::TalkKey::Access;
using test::eventually;
using test::longName;

class MuteAndDeafen : public test::RoomsWindow {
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

    // Whether that is how both stand, in the app and on every button that is shown.
    bool are(bool isMuted, bool isDeafened) const {
        return eventually([&] {
            const auto* voice = session->voiceRoom();
            const bool isClosed = isMuted || isDeafened;
            return voice->isMuted() == isMuted && voice->isDeafened() == isDeafened &&
                   count(isClosed ? "Mute" : "Unmute") == 0 &&
                   count(isDeafened ? "Deafen" : "Undeafen") == 0;
        });
    }
    // The buttons of that name on the screen.
    int count(const QString& name) const {
        return int(items([&](QQuickItem* item) {
                       return item->inherits("QQuickToolButton") && item->property("text") == name;
                   }).size());
    }
    void pressButton(const QString& name) {
        ASSERT_TRUE(reach(name));
        press(Qt::Key_Space);
    }
    void pressKeys(Qt::Key letter) {
        QTest::keyClick(window, letter, Qt::ControlModifier | Qt::ShiftModifier);
    }
    static void settle() {
        QTest::qWait(50);
        QCoreApplication::processEvents();
    }
    // The keys do nothing.
    void expectNoKeys() {
        pressKeys(Qt::Key_M);
        pressKeys(Qt::Key_D);
        settle();
        EXPECT_TRUE(are(false, false));
    }

    models::AudioDevicesModel twoDevices{
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"one", "One"}}, {{"loud", "Loud"}}}),
        folder.filePath("settings.ini"), std::chrono::milliseconds(50)};
};

TEST_F(MuteAndDeafen, unmutingEndsBothAndDeafenLeavesMuteAlone) {
    open();
    joinRoom("hiking");
    pressButton("Deafen");
    EXPECT_TRUE(are(false, true));
    EXPECT_TRUE(engine->isMuted());
    pressButton("Unmute");
    EXPECT_TRUE(are(false, false));
    EXPECT_TRUE(eventually([&] { return !engine->isMuted(); }));

    pressButton("Mute");
    EXPECT_TRUE(are(true, false));
    pressButton("Deafen");
    EXPECT_TRUE(are(true, true));
    pressButton("Undeafen");
    EXPECT_TRUE(are(true, false));
}

TEST_F(MuteAndDeafen, bothCanBeSetBeforeAJoinAndHold) {
    open();
    openChat(longName, "hiking");
    ASSERT_TRUE(eventually([&] { return count("Mute") == 1 && count("Deafen") == 1; }));
    pressButton("Deafen");
    pressButton("Unmute");
    pressButton("Mute");
    EXPECT_TRUE(are(true, false));

    joinRoom("hiking");
    EXPECT_TRUE(are(true, false));
    EXPECT_TRUE(engine->isMuted());
    // In the room, and in the bar under the list.
    EXPECT_TRUE(eventually([&] { return count("Unmute") == 2 && count("Deafen") == 2; }));
    session->voiceRoom()->leave();
    EXPECT_TRUE(eventually([&] { return count("Unmute") == 1 && count("Deafen") == 1; }));
}

// A room that could be joined from another one says nothing of this device's microphone.
TEST_F(MuteAndDeafen, besideJoinTheyAreShownOnlyOutsideOfEveryRoom) {
    open();
    openChat("Family", "family");
    ASSERT_TRUE(eventually([&] { return count("Mute") == 1; }));
    joinRoom("hiking");
    ASSERT_TRUE(shows("Voice room: nobody else is here yet"));
    EXPECT_EQ(count("Mute"), 1);
    EXPECT_EQ(count("Deafen"), 1);
    session->voiceRoom()->leave();
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId().isEmpty(); }));

    letGuestsCome({"Ann"});
    EXPECT_TRUE(eventually([&] { return count("Mute") == 1 && count("Deafen") == 1; }));
    pressButton("Deafen");
    EXPECT_TRUE(eventually([&] { return session->guestRooms()->isDeafened(); }));
    EXPECT_TRUE(are(false, true));
}

TEST_F(MuteAndDeafen, theKeysWorkWhereverAButtonIsShown) {
    open();
    ASSERT_TRUE(shows("Pick a chat"));
    expectNoKeys();

    openChat("Family", "family");
    for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
    ASSERT_TRUE(isWriting());
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(true, false));
    pressKeys(Qt::Key_D);
    EXPECT_TRUE(are(true, true));
    pressKeys(Qt::Key_D);
    EXPECT_TRUE(are(true, false));
    pressKeys(Qt::Key_D);
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(false, false));
    EXPECT_EQ(draft(), "");

    // In a room from every place of the window, an open menu and a dialog included.
    joinRoom("hiking");
    ASSERT_TRUE(reach("Microphone, speaker and push to talk"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return focused() == "System default"; }));
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(true, false));
    press(Qt::Key_Escape);
    pressButton("New group");
    ASSERT_TRUE(shows("Cancel"));
    pressKeys(Qt::Key_D);
    EXPECT_TRUE(are(true, true));
}

TEST_F(MuteAndDeafen, aHeldKeyCountsOnce) {
    open();
    joinRoom("hiking");
    const auto keys = Qt::ControlModifier | Qt::ShiftModifier;
    QTest::simulateEvent(window, true, Qt::Key_M, keys, {}, false);
    for (int i = 0; i < 3; ++i) QTest::simulateEvent(window, true, Qt::Key_M, keys, {}, true);
    QTest::simulateEvent(window, false, Qt::Key_M, keys, {}, false);
    settle();
    EXPECT_TRUE(are(true, false));
}

TEST_F(MuteAndDeafen, besideTheListOfANarrowWindowTheKeysWaitForARoom) {
    open({360, 640});
    openChat("Family", "family");
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(true, false));
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(false, false));
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return showsList(); }));
    expectNoKeys();
    joinRoom("hiking");
    pressKeys(Qt::Key_M);
    EXPECT_TRUE(are(true, false));
}

TEST_F(MuteAndDeafen, theMenuTurnsTheKeysOutsideKannuOn) {
    const QString box = "Keys for mute and deafen outside Kannu";
    open();
    joinRoom("hiking");
    ASSERT_TRUE(reach("Microphone, speaker and push to talk"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return focused() == "System default"; }));
    EXPECT_TRUE(shows("Ctrl+Shift+M mutes and Ctrl+Shift+D deafens."));
    pressButton(box);
    EXPECT_TRUE(eventually([&] { return choices.hasMuteKeys(); }));
    EXPECT_TRUE(shows("Mute: F9. Deafen: F10."));
    EXPECT_FALSE(says("Choose the keys"));

    talkKey->answer(Access::ready, {"", "F9", ""}, true);
    EXPECT_TRUE(shows("Mute: F9. Deafen: no key."));
    talkKey->answer(Access::ready, {}, true);
    EXPECT_TRUE(eventually([&] { return texts().contains("No keys are set."); }));
    pressButton("Choose the keys");
    EXPECT_EQ(talkKey->choosings, 1);
    talkKey->answer(Access::ready, {}, false);
    EXPECT_TRUE(shows("Set them for Kannu in your desktop's settings for shortcuts."));
    EXPECT_FALSE(says("Choose the keys"));
    talkKey->answer(Access::asking);
    EXPECT_TRUE(shows("Your desktop asks which keys you want."));
    talkKey->answer(Access::unavailable);
    EXPECT_TRUE(shows("This desktop gives Kannu no keys for them."));

    // One button for all of the keys.
    pressButton("Push to talk");
    ASSERT_TRUE(eventually([&] { return choices.isPushToTalk(); }));
    talkKey->answer(Access::ready, {"F8", "F9", "F10"}, true);
    EXPECT_TRUE(shows("Choose the keys"));
    EXPECT_FALSE(says("Change the key"));
    pressButton(box);
    EXPECT_TRUE(eventually([&] { return !choices.hasMuteKeys(); }));
    EXPECT_FALSE(says("Choose the keys"));
}

}  // namespace
}  // namespace kannu
