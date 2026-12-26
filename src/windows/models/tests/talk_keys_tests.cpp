#include <gtest/gtest.h>

#include <algorithm>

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
using Use = TalkKeys::Use;
using Wanted = TalkKeys::Wanted;

const TalkKey space{Device::keyboard, 0x39};
const TalkKey leftShift{Device::keyboard, 0x2A};
const TalkKey leftControl{Device::keyboard, 0x1D};
const TalkKey rightControl{Device::keyboard, 0xE01D};
const TalkKey altGr{Device::keyboard, 0xE038};
const TalkKey escape{Device::keyboard, 0x01};
const TalkKey sideButton{Device::mouse, 4};

struct Desk {
    explicit Desk(std::optional<TalkKey> key = space, bool isWanted = true) {
        keys.setKey(Use::talk, key);
        keys.setWanted(Use::talk, isWanted ? Wanted::inRoom : Wanted::no);
        keys.heldChanged.connect([this](Use use) {
            use == Use::talk ? turns.push_back(keys.isHeld(use)) : switches.push_back(use);
        });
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
    // The other keys, each time one went down or came up.
    std::vector<Use> switches;
};

TEST(TalkKeys, theChosenKeyIsHeldUntilItComesUp) {
    Desk desk;
    desk.source->press(space);
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    // The keyboard repeats it.
    desk.source->press(space);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    desk.source->release(space);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
    EXPECT_EQ(desk.turns, (std::vector<bool>{true, false}));
}

TEST(TalkKeys, noOtherKeyCounts) {
    Desk desk(rightControl);
    desk.source->press(leftControl);
    desk.source->press(space);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
    desk.source->press(rightControl);
    desk.source->turned({leftControl, false});
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    EXPECT_EQ(desk.turns, std::vector<bool>{true});
}

TEST(TalkKeys, otherKeysHeldWithItChangeNothing) {
    Desk desk;
    desk.source->press(leftShift);
    desk.source->press(space);
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    desk.source->turned({leftShift, false});
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    desk.source->release(space);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
}

TEST(TalkKeys, itListensOnlyWhileItIsWantedAndHasAKey) {
    Desk desk(space, false);
    EXPECT_TRUE(desk.source->asked.empty());
    desk.keys.setWanted(Use::talk, Wanted::inRoom);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.keys.setKey(Use::talk, sideButton);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
    desk.keys.setKey(Use::talk, std::nullopt);
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.setKey(Use::talk, space);
    desk.keys.setWanted(Use::talk, Wanted::no);
    EXPECT_EQ(desk.source->listening, Listening::no);
}

TEST(TalkKeys, outsideARoomItListensOnlyToPick) {
    Desk desk(space, false);
    desk.keys.setWanted(Use::talk, Wanted::toPick);
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.pick(Use::talk);
    EXPECT_NE(desk.source->listening, Listening::no);
    desk.source->press(sideButton);
    desk.source->release(sideButton);
    EXPECT_EQ(desk.keys.key(Use::talk), sideButton);
    EXPECT_EQ(desk.source->listening, Listening::no);
    // One that was on its way.
    desk.source->turned({sideButton, true});
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));

    desk.keys.setWanted(Use::talk, Wanted::inRoom);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
    desk.source->press(sideButton);
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    // The room is left with the menu open.
    desk.keys.setWanted(Use::talk, Wanted::toPick);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
    EXPECT_EQ(desk.source->listening, Listening::no);
}

TEST(TalkKeys, itStopsListeningAsItGoes) {
    TestDispatcher dispatcher;
    const auto source = std::make_shared<FakeTalkKeySource>();
    {
        TalkKeys keys(dispatcher, source);
        keys.setKey(Use::talk, space);
        keys.setWanted(Use::talk, Wanted::inRoom);
    }
    EXPECT_EQ(source->listening, Listening::no);
    source->turned({space, true});
}

TEST(TalkKeys, leavingTheRoomLetsGo) {
    Desk desk;
    desk.source->press(space);
    desk.keys.setWanted(Use::talk, Wanted::no);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
    // One that was on its way.
    desk.source->turned({space, true});
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
}

TEST(TalkKeys, anotherKeyLetsGoOfTheFirst) {
    Desk desk;
    desk.source->press(space);
    desk.keys.setKey(Use::talk, leftShift);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
}

TEST(TalkKeys, aLockedScreenLetsGo) {
    Desk desk;
    desk.source->press(space);
    desk.source->lost();
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
}

TEST(TalkKeys, aReleaseThatWasNotToldIsFound) {
    Desk desk;
    desk.source->press(space);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
    desk.source->releaseUnseen();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return !desk.keys.isHeld(Use::talk); }));
}

TEST(TalkKeys, theKeyIsLookedForAsTheLastRepeatNamedIt) {
    Desk desk;
    desk.source->press(space);
    desk.source->press(space, 1000);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld(Use::talk));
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
    desk.keys.pick(Use::talk);
    EXPECT_EQ(desk.keys.picking(), Use::talk);
    EXPECT_EQ(desk.source->listening, Listening::toPick);
    // The key that pressed the button comes up.
    desk.source->release(space);
    EXPECT_EQ(desk.keys.picking(), Use::talk);
    desk.source->press(sideButton);
    EXPECT_EQ(desk.keys.picking(), Use::talk);
    desk.source->release(sideButton);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.keys.key(Use::talk), sideButton);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
    EXPECT_TRUE(desk.turns.empty());
}

TEST(TalkKeys, altGrIsNotTakenForTheControlItSends) {
    Desk desk;
    desk.keys.pick(Use::talk);
    desk.source->press(leftControl);
    desk.source->press(altGr);
    desk.source->turned({leftControl, false});
    desk.source->release(altGr);
    EXPECT_EQ(desk.keys.key(Use::talk), altGr);
}

TEST(TalkKeys, escapeKeepsTheKeyThereWas) {
    Desk desk;
    desk.keys.pick(Use::talk);
    desk.source->press(leftShift);
    desk.source->press(escape);
    EXPECT_EQ(desk.keys.picking(), Use::talk);
    desk.source->release(escape);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.keys.key(Use::talk), space);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.source->turned({leftShift, false});
    EXPECT_EQ(desk.keys.key(Use::talk), space);
}

TEST(TalkKeys, whatCannotBeHeldOrIsNeededElsewhereIsNotPicked) {
    Desk desk;
    desk.keys.pick(Use::talk);
    for (const TalkKey& key :
         {TalkKey{Device::keyboard, 0x1C}, TalkKey{Device::keyboard, 0xE01C},
          TalkKey{Device::keyboard, 0xE11D}, TalkKey{Device::keyboard, 0},
          TalkKey{Device::mouse, 1}, TalkKey{Device::mouse, 2}, TalkKey{Device::mouse, 6}}) {
        desk.source->press(key);
        desk.source->release(key);
        EXPECT_EQ(desk.keys.picking(), Use::talk) << key.code;
    }
    desk.source->press({Device::mouse, 3});
    desk.source->release({Device::mouse, 3});
    EXPECT_EQ(desk.keys.key(Use::talk), (TalkKey{Device::mouse, 3}));
}

TEST(TalkKeys, pickingEndsWithTheRoomAndNeedsOne) {
    Desk desk;
    desk.source->press(space);
    desk.keys.pick(Use::talk);
    EXPECT_FALSE(desk.keys.isHeld(Use::talk));
    desk.keys.setWanted(Use::talk, Wanted::no);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.pick(Use::talk);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.source->listening, Listening::no);
}

// All three keys, on two devices.
struct ThreeKeys : Desk {
    ThreeKeys() {
        keys.setWanted(Use::mute, Wanted::inRoom);
        keys.setWanted(Use::deafen, Wanted::inRoom);
        keys.setKey(Use::mute, sideButton);
        keys.setKey(Use::deafen, leftShift);
    }
};

TEST(TalkKeys, eachKeyTellsOfItsOwnUseOnceHoweverLongItIsHeld) {
    ThreeKeys desk;
    desk.source->press(sideButton);
    EXPECT_TRUE(desk.keys.isHeld(Use::mute));
    desk.source->press(leftShift);
    desk.source->press(leftShift);
    desk.wait();
    EXPECT_TRUE(desk.keys.isHeld(Use::deafen));
    desk.source->release(leftShift);
    EXPECT_FALSE(desk.keys.isHeld(Use::deafen));
    EXPECT_EQ(std::ranges::count(desk.switches, Use::deafen), 2);
    EXPECT_TRUE(desk.turns.empty());
    desk.source->press(space);
    EXPECT_EQ(desk.turns, std::vector<bool>{true});
}

TEST(TalkKeys, aKeyWhoseReleaseWentUnseenCountsAgainAtTheNextPress) {
    ThreeKeys desk;
    desk.source->press(leftShift);
    desk.source->releaseUnseen();
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return !desk.keys.isHeld(Use::deafen); }));
    desk.source->press(leftShift);
    EXPECT_TRUE(desk.keys.isHeld(Use::deafen));
    desk.source->lost();
    EXPECT_FALSE(desk.keys.isHeld(Use::deafen));
}

TEST(TalkKeys, itListensToTheDevicesOfTheKeysThatAreWanted) {
    ThreeKeys desk;
    EXPECT_EQ(desk.source->listening, Listening::toBoth);
    desk.keys.setWanted(Use::mute, Wanted::no);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.keys.setWanted(Use::talk, Wanted::no);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.source->press(space);
    desk.source->press(sideButton);
    EXPECT_TRUE(desk.turns.empty());
    EXPECT_TRUE(desk.switches.empty());
    desk.keys.setWanted(Use::deafen, Wanted::no);
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.keys.setWanted(Use::mute, Wanted::inRoom);
    EXPECT_EQ(desk.source->listening, Listening::toMouse);
}

TEST(TalkKeys, aKeyPickedForAnotherUseLeavesTheFirst) {
    ThreeKeys desk;
    desk.source->press(leftShift);
    desk.keys.pick(Use::mute);
    EXPECT_EQ(desk.keys.picking(), Use::mute);
    EXPECT_FALSE(desk.keys.isHeld(Use::deafen));
    desk.source->press(leftShift);
    desk.source->release(leftShift);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.keys.key(Use::mute), leftShift);
    EXPECT_FALSE(desk.keys.key(Use::deafen).has_value());
    EXPECT_EQ(desk.keys.key(Use::talk), space);
    // To talk too, from the one it muted with.
    desk.keys.pick(Use::talk);
    desk.source->press(leftShift);
    desk.source->release(leftShift);
    EXPECT_EQ(desk.keys.key(Use::talk), leftShift);
    EXPECT_FALSE(desk.keys.key(Use::mute).has_value());
}

TEST(TalkKeys, theKeyHeldToTalkIsNotTakenWhileItIsWanted) {
    ThreeKeys desk;
    desk.keys.pick(Use::mute);
    desk.source->press(space);
    desk.source->release(space);
    EXPECT_EQ(desk.keys.picking(), Use::mute);
    EXPECT_EQ(desk.keys.key(Use::talk), space);
    desk.keys.setWanted(Use::talk, Wanted::no);
    desk.source->press(space);
    desk.source->release(space);
    EXPECT_EQ(desk.keys.key(Use::mute), space);
    EXPECT_FALSE(desk.keys.key(Use::talk).has_value());
}

TEST(TalkKeys, askingAgainForTheKeyBeingPickedKeepsItsPress) {
    ThreeKeys desk;
    desk.keys.pick(Use::mute);
    desk.source->press(altGr);
    desk.keys.pick(Use::mute);
    desk.source->release(altGr);
    EXPECT_FALSE(desk.keys.picking().has_value());
    EXPECT_EQ(desk.keys.key(Use::mute), altGr);
}

TEST(TalkKeys, pickingGoesOverToTheUseAskedForLast) {
    ThreeKeys desk;
    desk.keys.pick(Use::mute);
    desk.source->press(altGr);
    desk.keys.pick(Use::deafen);
    EXPECT_EQ(desk.keys.picking(), Use::deafen);
    // One that was pressed for the first.
    desk.source->release(altGr);
    EXPECT_EQ(desk.keys.picking(), Use::deafen);
    EXPECT_EQ(desk.keys.key(Use::mute), sideButton);
    // The end of another's use does not end it.
    desk.keys.setWanted(Use::mute, Wanted::no);
    EXPECT_EQ(desk.keys.picking(), Use::deafen);
    desk.keys.setWanted(Use::deafen, Wanted::no);
    EXPECT_FALSE(desk.keys.picking().has_value());
}

}  // namespace
}  // namespace kannu::win
