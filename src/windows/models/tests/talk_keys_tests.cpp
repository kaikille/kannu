#include <gtest/gtest.h>

#include "fake_talk_key_source.h"
#include "kannu/win/talk_keys.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using std::chrono::milliseconds;
using test::FakeTalkKeySource;
using test::TestDispatcher;
using Device = TalkKey::Device;
using Listening = TalkKeySource::Listening;

const TalkKey space{Device::keyboard, 0x39};
const TalkKey leftShift{Device::keyboard, 0x2A};
const TalkKey leftControl{Device::keyboard, 0x1D};
const TalkKey rightControl{Device::keyboard, 0xE01D};
const TalkKey altGr{Device::keyboard, 0xE038};
const TalkKey escape{Device::keyboard, 0x01};
const TalkKey sideButton{Device::mouse, 4};

struct Desk {
    explicit Desk(std::optional<TalkKey> key = space, bool isWanted = true) {
        keys.setKey(key);
        keys.setWanted(isWanted);
        keys.heldChanged.connect([this] { turns.push_back(keys.isHeld()); });
    }
    // Runs what is due for a while in which several looks would fit.
    void wait() {
        const auto until = TestDispatcher::Clock::now() + milliseconds(40);
        dispatcher.eventually([&] { return TestDispatcher::Clock::now() > until; });
    }

    TestDispatcher dispatcher;
    std::shared_ptr<FakeTalkKeySource> source = std::make_shared<FakeTalkKeySource>();
    TalkKeys keys{dispatcher, source, milliseconds(5)};
    std::vector<bool> turns;
};

TEST(TalkKeys, theChosenKeyIsHeldUntilItComesUp) {
    Desk desk;
    desk.source->press(space);
    EXPECT_TRUE(desk.keys.isHeld());
    // The keyboard repeats it.
    desk.source->press(space);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld());
    desk.source->release(space);
    EXPECT_FALSE(desk.keys.isHeld());
    EXPECT_EQ(desk.turns, (std::vector<bool>{true, false}));
}

TEST(TalkKeys, noOtherKeyCounts) {
    Desk desk(rightControl);
    desk.source->press(leftControl);
    desk.source->press(space);
    EXPECT_FALSE(desk.keys.isHeld());
    desk.source->press(rightControl);
    desk.source->turned({leftControl, false});
    EXPECT_TRUE(desk.keys.isHeld());
    EXPECT_EQ(desk.turns, std::vector<bool>{true});
}

TEST(TalkKeys, otherKeysHeldWithItChangeNothing) {
    Desk desk;
    desk.source->press(leftShift);
    desk.source->press(space);
    EXPECT_TRUE(desk.keys.isHeld());
    desk.source->turned({leftShift, false});
    EXPECT_TRUE(desk.keys.isHeld());
    desk.source->release(space);
    EXPECT_FALSE(desk.keys.isHeld());
}

TEST(TalkKeys, itListensOnlyWhileItIsWantedAndHasAKey) {
    Desk desk(space, false);
    EXPECT_TRUE(desk.source->asked.empty());
    desk.keys.setWanted(true);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.keys.setKey(sideButton);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
    desk.keys.setKey(std::nullopt);
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.setKey(space);
    desk.keys.setWanted(false);
    EXPECT_EQ(desk.source->listening, Listening::no);
}

TEST(TalkKeys, itStopsListeningAsItGoes) {
    TestDispatcher dispatcher;
    const auto source = std::make_shared<FakeTalkKeySource>();
    {
        TalkKeys keys(dispatcher, source);
        keys.setKey(space);
        keys.setWanted(true);
    }
    EXPECT_EQ(source->listening, Listening::no);
    source->turned({space, true});
}

TEST(TalkKeys, leavingTheRoomLetsGo) {
    Desk desk;
    desk.source->press(space);
    desk.keys.setWanted(false);
    EXPECT_FALSE(desk.keys.isHeld());
    // One that was on its way.
    desk.source->turned({space, true});
    EXPECT_FALSE(desk.keys.isHeld());
}

TEST(TalkKeys, anotherKeyLetsGoOfTheFirst) {
    Desk desk;
    desk.source->press(space);
    desk.keys.setKey(leftShift);
    EXPECT_FALSE(desk.keys.isHeld());
}

TEST(TalkKeys, aLockedScreenLetsGo) {
    Desk desk;
    desk.source->press(space);
    desk.source->lost();
    EXPECT_FALSE(desk.keys.isHeld());
}

TEST(TalkKeys, aReleaseThatWasNotToldIsFound) {
    Desk desk;
    desk.source->press(space);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld());
    desk.source->releaseUnseen();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return !desk.keys.isHeld(); }));
}

TEST(TalkKeys, theKeyIsLookedForAsTheLastRepeatNamedIt) {
    Desk desk;
    desk.source->press(space);
    desk.source->press(space, 1000);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld());
}

TEST(TalkKeys, theKeyIsLookedAtOnlyWhileItIsHeld) {
    Desk desk;
    desk.wait();
    EXPECT_EQ(desk.source->looks, 0);
    desk.source->press(space);
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return desk.source->looks > 1; }));
    desk.source->release(space);
    const int looks = desk.source->looks;
    desk.wait();
    EXPECT_EQ(desk.source->looks, looks);
}

TEST(TalkKeys, thePickedKeyIsTheNextOnePressedAndReleased) {
    Desk desk;
    desk.keys.pick();
    EXPECT_TRUE(desk.keys.isPicking());
    EXPECT_EQ(desk.source->listening, Listening::toPick);
    // The key that pressed the button comes up.
    desk.source->release(space);
    EXPECT_TRUE(desk.keys.isPicking());
    desk.source->press(sideButton);
    EXPECT_TRUE(desk.keys.isPicking());
    desk.source->release(sideButton);
    EXPECT_FALSE(desk.keys.isPicking());
    EXPECT_EQ(desk.keys.key(), sideButton);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
    EXPECT_TRUE(desk.turns.empty());
}

TEST(TalkKeys, altGrIsNotTakenForTheControlItSends) {
    Desk desk;
    desk.keys.pick();
    desk.source->press(leftControl);
    desk.source->press(altGr);
    desk.source->turned({leftControl, false});
    desk.source->release(altGr);
    EXPECT_EQ(desk.keys.key(), altGr);
}

TEST(TalkKeys, escapeKeepsTheKeyThereWas) {
    Desk desk;
    desk.keys.pick();
    desk.source->press(leftShift);
    desk.source->press(escape);
    EXPECT_TRUE(desk.keys.isPicking());
    desk.source->release(escape);
    EXPECT_FALSE(desk.keys.isPicking());
    EXPECT_EQ(desk.keys.key(), space);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.source->turned({leftShift, false});
    EXPECT_EQ(desk.keys.key(), space);
}

TEST(TalkKeys, whatCannotBeHeldOrIsNeededElsewhereIsNotPicked) {
    Desk desk;
    desk.keys.pick();
    for (const TalkKey& key :
         {TalkKey{Device::keyboard, 0x1C}, TalkKey{Device::keyboard, 0xE01C},
          TalkKey{Device::keyboard, 0xE11D}, TalkKey{Device::keyboard, 0},
          TalkKey{Device::mouse, 1}, TalkKey{Device::mouse, 2}, TalkKey{Device::mouse, 6}}) {
        desk.source->press(key);
        desk.source->release(key);
        EXPECT_TRUE(desk.keys.isPicking()) << key.code;
    }
    desk.source->press({Device::mouse, 3});
    desk.source->release({Device::mouse, 3});
    EXPECT_EQ(desk.keys.key(), (TalkKey{Device::mouse, 3}));
}

TEST(TalkKeys, pickingEndsWithTheRoomAndNeedsOne) {
    Desk desk;
    desk.source->press(space);
    desk.keys.pick();
    EXPECT_FALSE(desk.keys.isHeld());
    desk.keys.setWanted(false);
    EXPECT_FALSE(desk.keys.isPicking());
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.pick();
    EXPECT_FALSE(desk.keys.isPicking());
    EXPECT_EQ(desk.source->listening, Listening::no);
}

}  // namespace
}  // namespace kannu::win
