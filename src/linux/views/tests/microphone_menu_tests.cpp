#include <QAccessible>

#include "fake_audio_device_source.h"
#include "kannu/models/audio_devices_model.h"
#include "rooms_window.h"

// When the others hear this person, how the microphone sounds and its test, in the menu beside the
// buttons of a room. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::longName;

const char* const menu = "Microphone, speaker and push to talk";
const char* const automatic = "Find speech automatically";
const char* const threshold = "How loud a sound has to be to go out";
const char* const delay = "How long the others hear you after you let go of the key";

class MicrophoneMenu : public test::RoomsWindow {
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

    void openMenu() {
        ASSERT_TRUE(reach(menu));
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return focused() == "System default"; }));
    }
    void enter() {
        open();
        joinRoom("hiking");
        openChat(longName, "hiking");
        openMenu();
    }
    bool showsExactly(const QString& text) const {
        return eventually([&] { return texts().contains(text); });
    }
    // Among the buttons, the boxes and the sliders of the menu.
    QQuickItem* control(const QString& name) const {
        const auto found = items([&](QQuickItem* item) {
            return (item->inherits("QQuickAbstractButton") || item->inherits("QQuickSlider")) &&
                   textOf(item) == name;
        });
        return found.size() == 1 ? found.front() : nullptr;
    }
    bool isChecked(const QString& box) const {
        QQuickItem* found = control(box);
        return found && found->property("checked").toBool();
    }
    void toggle(const QString& box) {
        ASSERT_TRUE(reach(box));
        press(Qt::Key_Space);
    }
    QQuickItem* bar() const {
        const auto found = items([](QQuickItem* item) {
            return QByteArray(item->metaObject()->className()).startsWith("MicrophoneBar");
        });
        return found.size() == 1 ? found.front() : nullptr;
    }
    QColor barColor() const {
        return bar()->childItems().front()->property("color").value<QColor>();
    }
    // How much of the bar is filled, from 0 to 1.
    double filled() const {
        QQuickItem* const found = bar();
        return found ? found->childItems().front()->width() / found->width() : -1;
    }
    // Where on the window a slider of these ends would have its handle, as a part of its scale.
    static double place(QQuickItem* slider, double x) {
        auto* const handle = slider->property("handle").value<QQuickItem*>();
        const double left = slider->mapToScene({0, 0}).x() +
                            slider->property("leftPadding").toDouble() + handle->width() / 2;
        const double length = slider->property("availableWidth").toDouble() - handle->width();
        return (x - left) / length;
    }

    models::AudioDevicesModel twoDevices{
        std::make_shared<test::FakeAudioDeviceSource>(
            AudioDeviceList{{{"one", "One"}}, {{"loud", "Loud"}}}),
        folder.filePath("settings.ini"), std::chrono::milliseconds(50)};
};

TEST_F(MicrophoneMenu, speechIsFoundUnlessThePersonSetsHowLoudItMustBe) {
    enter();
    EXPECT_TRUE(isChecked(automatic));
    EXPECT_TRUE(showsExactly("The others hear you while you speak."));
    EXPECT_EQ(control(threshold), nullptr);
    EXPECT_EQ(control(delay), nullptr);

    toggle(automatic);
    EXPECT_TRUE(eventually([&] { return !choices.findsSpeech() && control(threshold); }));
    EXPECT_FALSE(isChecked(automatic));
    EXPECT_TRUE(showsExactly("The others hear what is louder than this."));
    EXPECT_TRUE(showsExactly("-50 dB"));
    ASSERT_TRUE(reach(threshold));
    press(Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return choices.quietest() == 49; }));
    EXPECT_TRUE(showsExactly("-49 dB"));
    for (int i = 0; i < 40; ++i) press(Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return choices.quietest() == 20; }));
    for (int i = 0; i < 90; ++i) press(Qt::Key_Left);
    EXPECT_TRUE(eventually([&] { return choices.quietest() == 100; }));
    EXPECT_TRUE(showsExactly("The others hear all that your microphone picks up."));
    choices.setQuietest(70);
    EXPECT_TRUE(showsExactly("-70 dB"));
}

TEST_F(MicrophoneMenu, pushToTalkHasADelayAndTwoSoundsInPlaceOfThat) {
    enter();
    toggle("Push to talk");
    ASSERT_TRUE(eventually([&] { return control(delay) != nullptr; }));
    EXPECT_EQ(control(automatic), nullptr);
    EXPECT_FALSE(says("while you speak"));
    EXPECT_TRUE(showsExactly("0.2 s"));
    ASSERT_TRUE(reach(delay));
    press(Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return choices.releaseDelay() == 300; }));
    EXPECT_TRUE(showsExactly("0.3 s"));
    for (int i = 0; i < 20; ++i) press(Qt::Key_Right);
    EXPECT_TRUE(eventually([&] { return choices.releaseDelay() == 2000; }));
    EXPECT_TRUE(showsExactly("2.0 s"));

    EXPECT_TRUE(isChecked("Sound when the key goes down"));
    EXPECT_TRUE(isChecked("Sound when the key comes up"));
    toggle("Sound when the key goes down");
    EXPECT_TRUE(eventually([&] { return !choices.hasKeyDownSound(); }));
    EXPECT_TRUE(choices.hasKeyUpSound());
    toggle("Sound when the key comes up");
    EXPECT_TRUE(eventually([&] { return !choices.hasKeyUpSound(); }));
    EXPECT_FALSE(isChecked("Sound when the key goes down"));
    EXPECT_FALSE(isChecked("Sound when the key comes up"));
    toggle("Push to talk");
    EXPECT_TRUE(eventually([&] { return control(automatic) && !control(delay); }));
}

TEST_F(MicrophoneMenu, theBarHasTheScaleOfTheSlider) {
    engine->setOwnLoudness(60, false);
    choices.setFindsSpeech(false);
    enter();
    ASSERT_TRUE(eventually([&] { return bar() != nullptr; }));
    ASSERT_TRUE(eventually([&] { return control(threshold) != nullptr; }));
    EXPECT_EQ(choices.quietest(), 50);
    EXPECT_TRUE(eventually([&] { return std::abs(filled() - 0.5) < 0.01; })) << filled();
    const auto end = [&] {
        const QQuickItem* fill = bar()->childItems().front();
        return place(control(threshold), fill->mapToScene({fill->width(), 0}).x());
    };
    EXPECT_TRUE(eventually([&] { return std::abs(end() - 0.5) < 0.02; })) << end();
    const auto edge = [&](double x) {
        return place(control(threshold), bar()->mapToScene({x, 0}).x());
    };
    EXPECT_NEAR(edge(0), 0, 0.01);
    EXPECT_NEAR(edge(bar()->width()), 1, 0.01);
    const QColor green("#27ae60");
    EXPECT_NE(barColor(), green);
    engine->setOwnLoudness(30);
    EXPECT_TRUE(eventually([&] { return std::abs(filled() - 0.875) < 0.01; })) << filled();
    EXPECT_TRUE(eventually([&] { return std::abs(end() - 0.875) < 0.02; })) << end();
    EXPECT_EQ(textOf(bar()), "The microphone's sound goes out");
    EXPECT_EQ(barColor(), green);
    engine->setOwnLoudness(127, false);
    EXPECT_TRUE(eventually([&] { return filled() == 0; }));
    EXPECT_EQ(textOf(bar()), "The microphone's sound does not go out");
    engine->setOwnLoudness({}, false);
    EXPECT_TRUE(eventually([&] { return bar() == nullptr; }));
}

TEST_F(MicrophoneMenu, theBarMovesNothing) {
    engine->setOwnLoudness({}, false);
    enter();
    const auto places = [&] {
        std::map<std::string, std::vector<double>> found;
        for (QQuickItem* item : items([](QQuickItem* item) {
                 return item->inherits("QQuickAbstractButton") || item->inherits("QQuickLabel");
             })) {
            const QRectF at = item->mapRectToScene({0, 0, item->width(), item->height()});
            found[textOf(item).toStdString()] = {at.x(), at.y(), at.width(), at.height()};
        }
        return found;
    };
    // Once the menu is laid out.
    auto before = places();
    ASSERT_TRUE(eventually([&] {
        QTest::qWait(50);
        return places() == std::exchange(before, places());
    }));
    ASSERT_EQ(bar(), nullptr);
    engine->setOwnLoudness(25);
    ASSERT_TRUE(eventually([&] { return filled() > 0.9; }));
    QTest::qWait(50);
    EXPECT_EQ(places(), before);
}

TEST_F(MicrophoneMenu, noiseSuppressionIsASwitch) {
    enter();
    EXPECT_TRUE(isChecked("Noise suppression"));
    EXPECT_TRUE(engine->suppressesNoise());
    toggle("Noise suppression");
    EXPECT_TRUE(eventually([&] { return !engine->suppressesNoise(); }));
    EXPECT_FALSE(isChecked("Noise suppression"));
}

TEST_F(MicrophoneMenu, theTestMovesNeitherItsButtonNorWhatIsBelow) {
    enter();
    const auto places = [&] {
        std::vector<QPointF> found;
        for (const char* name :
             {"Test the microphone", "Stop the test", "Keys for mute and deafen outside Kannu"})
            if (QQuickItem* item = control(name)) found.push_back(item->mapToScene({0, 0}));
        return found;
    };
    ASSERT_TRUE(reach("Test the microphone"));
    QTest::qWait(100);
    const auto before = places();
    ASSERT_EQ(before.size(), 2);
    press(Qt::Key_Space);
    for (const auto state : {SayBack::waiting, SayBack::keeping, SayBack::playing}) {
        testEngine->setSayBack(state);
        QTest::qWait(100);
        EXPECT_EQ(places(), before) << int(state);
    }
    press(Qt::Key_Space);
    QTest::qWait(100);
    EXPECT_EQ(places(), before);
}

TEST_F(MicrophoneMenu, theTestTellsOfAMicrophoneThatGivesNothing) {
    testEngine->setOwnLoudness(127, false);
    enter();
    ASSERT_TRUE(reach("Test the microphone"));
    press(Qt::Key_Space);
    EXPECT_TRUE(showsExactly("Say something, then pause to hear it."));
    QTest::qWait(100);
    const QPointF before = control("Stop the test")->mapToScene({0, 0});
    // After 3 seconds.
    EXPECT_TRUE(showsExactly(
        "Your microphone gives no sound at all. It may be switched off, or it is another one that "
        "you want."));
    QTest::qWait(100);
    EXPECT_EQ(control("Stop the test")->mapToScene({0, 0}), before);
    testEngine->setOwnLoudness(60, false);
    EXPECT_TRUE(showsExactly("Say something, then pause to hear it."));
}

TEST_F(MicrophoneMenu, theTestSaysHowFarItIs) {
    enter();
    EXPECT_TRUE(showsExactly(
        "Hear yourself as the others would. In a room, nobody hears you meanwhile, and you hear "
        "nobody."));
    testEngine->setOwnLoudness(40);
    ASSERT_TRUE(reach("Test the microphone"));
    press(Qt::Key_Space);
    EXPECT_TRUE(showsExactly("Say something, then pause to hear it."));
    EXPECT_TRUE(focused() == "Stop the test");
    EXPECT_TRUE(eventually([&] { return std::abs(filled() - 0.75) < 0.01; })) << filled();
    testEngine->setSayBack(SayBack::keeping);
    EXPECT_TRUE(showsExactly("Kannu listens until you pause."));
    testEngine->setSayBack(SayBack::playing);
    EXPECT_TRUE(showsExactly("This is how the others hear you."));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return control("Test the microphone") != nullptr; }));
    EXPECT_EQ(testEngine->stopCount(), 1);

    testEngine->setStartFailure(Error(Error::Code::microphoneUnavailable, "none"));
    press(Qt::Key_Space);
    EXPECT_TRUE(showsExactly("Kannu found no microphone. Connect one, then try again."));
    testEngine->setStartFailure({});
    testEngine->setSayBack(SayBack::waiting);
    press(Qt::Key_Space);
    EXPECT_TRUE(showsExactly("Say something, then pause to hear it."));
    press(Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return !choices.choices()->state().isTesting; }));
    EXPECT_FALSE(choices.microphone()->isShown());
}

TEST_F(MicrophoneMenu, opensBeforeAJoin) {
    open();
    openChat(longName, "hiking");
    openMenu();
    EXPECT_TRUE(twoDevices.isShown());
    EXPECT_EQ(bar(), nullptr);
    testEngine->setOwnLoudness(40);
    ASSERT_TRUE(reach("Test the microphone"));
    press(Qt::Key_Space);
    EXPECT_TRUE(showsExactly("Say something, then pause to hear it."));
    EXPECT_TRUE(eventually([&] { return bar() != nullptr; }));
    press(Qt::Key_Escape);
    EXPECT_TRUE(eventually([&] { return !twoDevices.isShown() && focused() == menu; }));
    EXPECT_TRUE(eventually([&] { return !choices.choices()->state().isTesting; }));
}

}  // namespace
}  // namespace kannu
