#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "fake_talk_key_source.h"
#include "kannu/win/call_choices_model.h"
#include "kannu/win/session_model.h"
#include "shared_call_engine.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeCallEngine;
using kannu::test::FakeChatService;
using std::chrono::milliseconds;
using test::FakeTalkKeySource;
using test::TestDispatcher;
using Listening = TalkKeySource::Listening;
using Use = CallChoicesModel::Use;

const TalkKey space{TalkKey::Device::keyboard, 0x39};
const TalkKey leftShift{TalkKey::Device::keyboard, 0x2A};
const TalkKey escape{TalkKey::Device::keyboard, 0x01};
const TalkKey sideButton{TalkKey::Device::mouse, 4};

struct Desk {
    Desk() {
        static int count = 0;
        folder = std::filesystem::temp_directory_path() /
                 ("kannu-call-choices-" +
                  std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                  "-" + std::to_string(++count));
        std::filesystem::create_directories(folder);
        file = folder / "marmot.call-choices";
    }
    ~Desk() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    std::shared_ptr<CallChoicesModel> model() {
        return std::make_shared<CallChoicesModel>(dispatcher, source, file, milliseconds(5), [this] {
            return std::make_unique<kannu::test::SharedCallEngine>(testEngine);
        });
    }
    // In a room, with push to talk on and a key.
    std::shared_ptr<CallChoicesModel> modelWithKey(const TalkKey& key = space) {
        auto picked = model();
        picked->setRoom([] { return MicrophoneLevel{}; });
        picked->setPushToTalk(true);
        type(key);
        EXPECT_EQ(picked->key(), key);
        return picked;
    }
    void type(const TalkKey& key) {
        source->press(key);
        source->release(key);
    }
    void write(const std::string& text) {
        std::ofstream(file, std::ios::binary) << text;
    }
    // Runs what is due for a while in which the choices would be kept.
    void wait() {
        waitFor(milliseconds(40));
    }
    // Longer than two looks at the microphone.
    void waitLong() { waitFor(milliseconds(120)); }
    void waitFor(milliseconds time) {
        const auto until = TestDispatcher::Clock::now() + time;
        dispatcher.eventually([&] { return TestDispatcher::Clock::now() > until; });
    }

    TestDispatcher dispatcher;
    std::shared_ptr<FakeTalkKeySource> source = std::make_shared<FakeTalkKeySource>();
    // Of the tests of the microphone.
    std::shared_ptr<FakeCallEngine> testEngine = std::make_shared<FakeCallEngine>();
    std::filesystem::path folder;
    std::filesystem::path file;
};

TEST(CallChoicesModel, theChoicesAreKeptForTheNextRun) {
    Desk desk;
    {
        auto model = desk.modelWithKey(sideButton);
        model->setVolume("mia", 150);
        model->setVolume("ben", 0);
        model->setChimes(false);
        ASSERT_TRUE(
            desk.dispatcher.eventually([&] { return std::filesystem::exists(desk.file); }));
        // The last one just before Kannu closes.
        model->setVolume("mia", 60);
    }
    auto model = desk.model();
    EXPECT_EQ(model->volume("mia"), 60);
    EXPECT_EQ(model->volume("ben"), 0);
    EXPECT_EQ(model->volume("ada"), 100);
    EXPECT_FALSE(model->hasChimes());
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_EQ(model->key(), sideButton);
    EXPECT_FALSE(model->pickingKey().has_value());

    model->setChimes(true);
    model->setPushToTalk(false);
    model.reset();
    model = desk.model();
    EXPECT_TRUE(model->hasChimes());
    EXPECT_FALSE(model->isPushToTalk());
    EXPECT_EQ(model->key(), sideButton);
}

TEST(CallChoicesModel, whenAndHowTheOthersHearIsKeptForTheNextRun) {
    Desk desk;
    const auto choices = [](const CallChoicesModel& model) {
        return std::tuple(model.findsSpeech(), model.quietest(), model.releaseDelay(),
                          model.hasKeyDownSound(), model.hasKeyUpSound(), model.suppressesNoise());
    };
    const std::tuple untouched(true, 50, milliseconds(200), true, true, true);
    const std::tuple chosen(false, 35, milliseconds(1200), false, false, false);
    {
        auto model = desk.model();
        EXPECT_EQ(choices(*model), untouched);
        int changes = 0;
        model->changed.connect([&] { ++changes; });
        const std::vector<std::function<void()>> picks{
            [&] { model->setFindsSpeech(false); },
            [&] { model->setQuietest(35); },
            [&] { model->setReleaseDelay(milliseconds(1200)); },
            [&] { model->setKeyDownSound(false); },
            [&] { model->setKeyUpSound(false); },
            [&] { model->setSuppressesNoise(false); },
        };
        for (std::size_t i = 0; i < picks.size(); ++i) {
            picks[i]();
            EXPECT_EQ(changes, int(i) + 1);
        }
        desk.wait();
        EXPECT_EQ(changes, int(picks.size()));
        EXPECT_EQ(choices(*model), chosen);
    }
    EXPECT_EQ(choices(*desk.model()), chosen);
    // What nobody could have chosen is taken to the nearest that can be.
    desk.write("quietest 900\nrelease-delay 90000\n");
    EXPECT_EQ(desk.model()->quietest(), CallChoices::everything);
    EXPECT_EQ(desk.model()->releaseDelay(), CallChoices::maxReleaseDelay);
    desk.write("quietest much\nrelease-delay\n");
    EXPECT_EQ(choices(*desk.model()), untouched);
}

TEST(CallChoicesModel, aTestIsNotKept) {
    Desk desk;
    auto model = desk.model();
    const auto menu = model->show();
    model->microphone()->startTest();
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return model->microphone()->test() == MicrophoneTest::Phase::waiting; }));
    ASSERT_TRUE(model->choices()->state().isTesting);
    desk.wait();
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    model.reset();
    EXPECT_EQ(desk.testEngine->stopCount(), 1);
    EXPECT_FALSE(desk.model()->choices()->state().isTesting);
}

TEST(CallChoicesModel, aDragIsNotKeptAtEachStep) {
    Desk desk;
    auto model = desk.model();
    for (int percent = 105; percent <= 200; percent += 5) model->setVolume("mia", percent);
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(model->volume("mia"), 200);
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return std::filesystem::exists(desk.file); }));
}

TEST(CallChoicesModel, laterChangesAreKeptWhileKannuRuns) {
    Desk desk;
    const auto isKept = [&](const std::string& line) {
        return desk.dispatcher.eventually([&] {
            std::ifstream stream(desk.file, std::ios::binary);
            for (std::string each; std::getline(stream, each);)
                if (each == line) return true;
            return false;
        });
    };
    auto model = desk.modelWithKey();
    EXPECT_TRUE(isKept("key keyboard 57"));
    desk.wait();
    model->pickKey();
    desk.type(sideButton);
    EXPECT_TRUE(isKept("key mouse 4"));
    model->setVolume("mia", 5);
    EXPECT_TRUE(isKept("volume mia 5"));
}

TEST(CallChoicesModel, aLineThatWasCutShortCountsAsNone) {
    Desk desk;
    desk.write("nonsense\nvolume ada\nvolume mia 150\nvolume ben 20");
    const auto model = desk.model();
    EXPECT_EQ(model->choices()->state().volumes, (std::map<std::string, int>{{"mia", 150}}));
}

TEST(CallChoicesModel, pushToTalkIsNotTakenUpWithoutItsKey) {
    Desk desk;
    desk.write("push-to-talk\n");
    EXPECT_FALSE(desk.model()->choices()->state().isPushToTalk);
    // Enter, which cannot be picked.
    desk.write("push-to-talk\nkey keyboard 28\n");
    EXPECT_FALSE(desk.model()->isPushToTalk());
    EXPECT_FALSE(desk.model()->key().has_value());
    desk.write("push-to-talk\nkey keyboard 57\n");
    EXPECT_TRUE(desk.model()->isPushToTalk());
}

TEST(CallChoicesModel, pushToTalkAsksForItsFirstKey) {
    Desk desk;
    auto model = desk.model();
    model->setRoom([] { return MicrophoneLevel{}; });
    EXPECT_FALSE(model->isPushToTalk());
    model->setPushToTalk(true);
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_EQ(model->pickingKey(), Use::talk);
    // Nobody is heard meanwhile.
    EXPECT_EQ(model->choices()->state().talking(), Talking::closed);
    desk.type(space);
    EXPECT_FALSE(model->pickingKey().has_value());
    EXPECT_TRUE(model->isPushToTalk());

    // The second time it has one.
    model->setPushToTalk(false);
    model->setPushToTalk(true);
    EXPECT_FALSE(model->pickingKey().has_value());
    EXPECT_EQ(model->key(), space);
}

TEST(CallChoicesModel, pushToTalkGoesOffWhenNoKeyIsPicked) {
    Desk desk;
    auto model = desk.model();
    // No key can be picked outside a room.
    model->setPushToTalk(true);
    EXPECT_FALSE(model->isPushToTalk());

    model->setRoom([] { return MicrophoneLevel{}; });
    model->setPushToTalk(true);
    desk.type(escape);
    EXPECT_FALSE(model->isPushToTalk());
    model->setPushToTalk(true);
    model->stopPickingKey();
    EXPECT_FALSE(model->isPushToTalk());
    model->setPushToTalk(true);
    model->setRoom({});
    EXPECT_FALSE(model->choices()->state().isPushToTalk);

    // With a key there was, Escape keeps both.
    model->setRoom([] { return MicrophoneLevel{}; });
    model->setPushToTalk(true);
    desk.type(space);
    model->pickKey();
    desk.type(escape);
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_EQ(model->key(), space);
}

TEST(CallChoicesModel, aKeyCanBePickedBeforeAJoinWhileTheMenuIsOpen) {
    Desk desk;
    auto model = desk.model();
    auto menu = model->show();
    EXPECT_EQ(model->show(), menu);
    model->setPushToTalk(true);
    EXPECT_EQ(model->pickingKey(), Use::talk);
    desk.type(space);
    EXPECT_EQ(model->key(), space);
    EXPECT_TRUE(model->isPushToTalk());
    // Neither does anything before a join.
    EXPECT_EQ(desk.source->listening, Listening::no);
    model->setMuteKeys(true);
    model->pickKey(Use::mute);
    desk.type(sideButton);
    EXPECT_EQ(model->key(Use::mute), sideButton);
    EXPECT_FALSE(model->switchesBy(sideButton));
    desk.type(sideButton);
    EXPECT_FALSE(model->choices()->state().isMuted);

    // The menu that closes ends a picking, and the key there was stays.
    model->pickKey();
    menu.reset();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return !model->pickingKey(); }));
    EXPECT_EQ(model->key(), space);
    EXPECT_EQ(desk.source->listening, Listening::no);
    model->pickKey();
    EXPECT_FALSE(model->pickingKey().has_value());
}

TEST(CallChoicesModel, theMenuThatClosesInARoomLeavesTheKeysOn) {
    Desk desk;
    auto model = desk.modelWithKey();
    auto menu = model->show();
    menu.reset();
    desk.wait();
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    desk.source->press(space);
    EXPECT_TRUE(model->choices()->state().isKeyHeld);
    // Nor does a menu that opens let go of it.
    menu = model->show();
    EXPECT_TRUE(model->choices()->state().isKeyHeld);
}

TEST(CallChoicesModel, theMenuThatClosesInARoomEndsThePicking) {
    Desk desk;
    auto model = desk.modelWithKey();
    auto menu = model->show();
    model->pickKey();
    ASSERT_EQ(model->pickingKey(), Use::talk);
    menu.reset();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return !model->pickingKey(); }));
    EXPECT_EQ(model->key(), space);
    EXPECT_TRUE(model->isPushToTalk());
}

TEST(CallChoicesModel, aMenuThatOpensAsAnotherClosesGoesOn) {
    Desk desk;
    auto model = desk.modelWithKey();
    auto menu = model->show();
    menu.reset();
    menu = model->show();
    model->pickKey();
    model->microphone()->startTest();
    desk.wait();
    EXPECT_EQ(model->pickingKey(), Use::talk);
    EXPECT_TRUE(desk.dispatcher.eventually(
        [&] { return model->microphone()->test() == MicrophoneTest::Phase::waiting; }));
}

TEST(MicrophoneModel, showsHowLoudItIsWhileTheMenuIsOpen) {
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    MicrophoneLevel level{62, false};
    int looks = 0;
    int tellings = 0;
    int changes = 0;
    microphone.levelChanged.connect([&] { ++tellings; });
    microphone.changed.connect([&] { ++changes; });
    const auto room = [&] {
        ++looks;
        return level;
    };
    choices->setRoom(room);
    desk.waitLong();
    EXPECT_EQ(looks, 0);
    EXPECT_EQ(microphone.level(), MicrophoneLevel{});

    auto menu = choices->show();
    EXPECT_EQ(microphone.level(), (MicrophoneLevel{62, false}));
    EXPECT_EQ(tellings, 1);
    for (const auto& next : {MicrophoneLevel{30, true}, MicrophoneLevel{}, MicrophoneLevel{30, true}}) {
        level = next;
        EXPECT_TRUE(desk.dispatcher.eventually([&] { return microphone.level() == next; }));
    }
    EXPECT_EQ(tellings, 4);
    choices->setRoom({});
    EXPECT_EQ(microphone.level(), MicrophoneLevel{});
    choices->setRoom(room);
    EXPECT_EQ(microphone.level(), level);
    EXPECT_EQ(changes, 0);

    menu.reset();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return microphone.level() == MicrophoneLevel{}; }));
    looks = 0;
    desk.waitLong();
    EXPECT_EQ(looks, 0);
}

TEST(MicrophoneModel, showsTheTestInPlaceOfTheRoomAndEndsItWithTheMenu) {
    using Phase = MicrophoneTest::Phase;
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    const auto isIn = [&](Phase phase) {
        return desk.dispatcher.eventually([&] { return microphone.test() == phase; });
    };
    desk.testEngine->setOwnLoudness(44);
    choices->setRoom([] { return MicrophoneLevel{90, false}; });
    auto menu = choices->show();
    EXPECT_EQ(microphone.level().loudness, 90);

    microphone.startTest();
    EXPECT_TRUE(isIn(Phase::waiting));
    EXPECT_TRUE(desk.dispatcher.eventually(
        [&] { return microphone.level() == MicrophoneLevel{44, true}; }));
    desk.testEngine->setSayBack(SayBack::keeping);
    EXPECT_TRUE(isIn(Phase::keeping));
    desk.testEngine->setSayBack(SayBack::playing);
    EXPECT_TRUE(isIn(Phase::playing));
    microphone.stopTest();
    EXPECT_TRUE(isIn(Phase::off));
    EXPECT_EQ(microphone.level().loudness, 90);

    desk.testEngine->setSayBack(SayBack::waiting);
    microphone.startTest();
    ASSERT_TRUE(isIn(Phase::waiting));
    menu.reset();
    EXPECT_TRUE(isIn(Phase::off));
    EXPECT_FALSE(choices->choices()->state().isTesting);
    EXPECT_EQ(desk.testEngine->stopCount(), 2);
}

TEST(MicrophoneModel, saysWhyATestDidNotStartUntilTheNextOrTheMenuCloses) {
    using Phase = MicrophoneTest::Phase;
    Desk desk;
    auto choices = desk.model();
    MicrophoneModel& microphone = *choices->microphone();
    auto menu = choices->show();
    desk.testEngine->setStartFailure(Error(Error::Code::microphoneUnavailable, "none"));
    const auto hasFailed = [&] {
        return microphone.error() == Error::Code::microphoneUnavailable;
    };
    microphone.startTest();
    EXPECT_TRUE(desk.dispatcher.eventually(hasFailed));
    EXPECT_EQ(microphone.test(), Phase::off);
    // The same once more is news again, also when it is over before the model hears that it began.
    microphone.startTest();
    EXPECT_FALSE(hasFailed());
    std::this_thread::sleep_for(milliseconds(100));
    EXPECT_TRUE(desk.dispatcher.eventually(hasFailed));
    menu.reset();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return !microphone.error().has_value(); }));

    menu = choices->show();
    desk.testEngine->setStartFailure({});
    microphone.startTest();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return microphone.test() == Phase::waiting; }));
    EXPECT_FALSE(microphone.error().has_value());
}

TEST(CallChoicesModel, theOthersHearAsLongAsTheKeyIsHeld) {
    Desk desk;
    auto model = desk.modelWithKey();
    const auto talking = [&] { return model->choices()->state().talking(); };
    EXPECT_EQ(talking(), Talking::closed);
    desk.source->press(space);
    EXPECT_EQ(talking(), Talking::held);
    desk.source->release(space);
    EXPECT_EQ(talking(), Talking::closed);
    desk.source->press(space);
    model->setRoom({});
    EXPECT_EQ(talking(), Talking::closed);

    model->setRoom([] { return MicrophoneLevel{}; });
    desk.source->press(space);
    ASSERT_EQ(talking(), Talking::held);
    const auto choices = model->choices();
    model.reset();
    EXPECT_FALSE(choices->state().isKeyHeld);
}

TEST(CallChoicesModel, theKeyIsListenedToOnlyInARoomWithPushToTalkOn) {
    Desk desk;
    auto model = desk.modelWithKey();
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    model->setPushToTalk(false);
    EXPECT_EQ(desk.source->listening, Listening::no);
    model->setPushToTalk(true);
    EXPECT_EQ(desk.source->listening, Listening::toKeyboard);
    model->setRoom({});
    EXPECT_EQ(desk.source->listening, Listening::no);
    model->setPushToTalk(false);
    model->setPushToTalk(true);
    EXPECT_EQ(desk.source->listening, Listening::no);
}

TEST(CallChoicesModel, neitherAVolumeNorTheKeyIsTheMenusToTell) {
    Desk desk;
    auto model = desk.modelWithKey();
    desk.wait();
    int changes = 0;
    model->changed.connect([&] { ++changes; });
    model->setVolume("mia", 50);
    desk.type(space);
    desk.wait();
    EXPECT_EQ(changes, 0);
    model->setChimes(false);
    EXPECT_EQ(changes, 1);
    model->pickKey();
    EXPECT_EQ(changes, 2);
    desk.type(sideButton);
    EXPECT_EQ(changes, 3);
    model->setPushToTalk(false);
    EXPECT_EQ(changes, 4);
}

TEST(CallChoicesModel, forgettingDeletesTheFile) {
    Desk desk;
    auto model = desk.modelWithKey();
    model->setChimes(false);
    model->setVolume("mia", 50);
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return std::filesystem::exists(desk.file); }));
    // Not kept yet.
    model->setVolume("ben", 50);
    model->forget();
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(model->choices()->state(), CallChoices::State());
    EXPECT_FALSE(model->key().has_value());
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.wait();
    model.reset();
    EXPECT_FALSE(std::filesystem::exists(desk.file));

    // Also one of which nothing could be read.
    desk.write("volume mia");
    desk.model()->forget();
    EXPECT_FALSE(std::filesystem::exists(desk.file));
}

TEST(CallChoicesModel, muteAndDeafenAreKeptForTheNextRun) {
    Desk desk;
    {
        auto model = desk.model();
        model->choices()->setMuted(true);
        ASSERT_TRUE(
            desk.dispatcher.eventually([&] { return std::filesystem::exists(desk.file); }));
        // Just before Kannu closes, so that nothing has run since.
        model->choices()->setDeafened(true);
    }
    auto model = desk.model();
    EXPECT_TRUE(model->choices()->state().isMuted);
    EXPECT_TRUE(model->choices()->state().isDeafened);
    model->choices()->setMuted(false);
    model.reset();
    model = desk.model();
    EXPECT_EQ(model->choices()->state(), CallChoices::State());
}

TEST(CallChoicesModel, theKeysForMuteAndDeafenSwitchInARoomAndStayForTheNextRun) {
    Desk desk;
    {
        auto model = desk.model();
        const auto state = [&] { return model->choices()->state(); };
        // Not before the person has turned them on.
        model->setRoom([] { return MicrophoneLevel{}; });
        model->pickKey(Use::mute);
        EXPECT_FALSE(model->pickingKey().has_value());
        model->setMuteKeys(true);
        EXPECT_FALSE(model->pickingKey().has_value());
        model->pickKey(Use::mute);
        desk.type(sideButton);
        model->pickKey(Use::deafen);
        desk.type(leftShift);
        EXPECT_FALSE(state().isMuted);
        EXPECT_FALSE(state().isDeafened);

        desk.source->press(sideButton);
        EXPECT_TRUE(state().isMuted);
        desk.source->release(sideButton);
        EXPECT_TRUE(state().isMuted);
        desk.type(sideButton);
        EXPECT_FALSE(state().isMuted);
        desk.source->press(leftShift);
        desk.source->press(leftShift);
        EXPECT_TRUE(state().isDeafened);
        desk.source->release(leftShift);
        desk.type(leftShift);
        EXPECT_FALSE(state().isDeafened);

        model->setRoom({});
        EXPECT_EQ(desk.source->listening, Listening::no);
    }
    auto model = desk.model();
    EXPECT_TRUE(model->hasMuteKeys());
    EXPECT_EQ(model->key(Use::mute), sideButton);
    EXPECT_EQ(model->key(Use::deafen), leftShift);
    EXPECT_FALSE(model->key().has_value());
    model->setRoom([] { return MicrophoneLevel{}; });
    EXPECT_EQ(desk.source->listening, Listening::toBoth);
    int changes = 0;
    model->changed.connect([&] { ++changes; });
    model->setMuteKeys(false);
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(desk.source->listening, Listening::no);
    desk.type(sideButton);
    EXPECT_FALSE(model->choices()->state().isMuted);
    // Turned on again they are as they were.
    model->setMuteKeys(true);
    EXPECT_EQ(model->key(Use::mute), sideButton);
    model->forget();
    EXPECT_FALSE(model->hasMuteKeys());
    EXPECT_FALSE(model->key(Use::mute).has_value());
    EXPECT_FALSE(model->key(Use::deafen).has_value());
    EXPECT_FALSE(std::filesystem::exists(desk.file));
}

TEST(CallChoicesModel, pickingAKeyForMuteLeavesPushToTalkOn) {
    Desk desk;
    auto model = desk.modelWithKey();
    model->setMuteKeys(true);
    model->pickKey(Use::mute);
    desk.type(space);
    EXPECT_EQ(model->pickingKey(), Use::mute);
    EXPECT_TRUE(model->isPushToTalk());
    desk.type(escape);
    EXPECT_FALSE(model->pickingKey().has_value());
    EXPECT_EQ(model->key(), space);
    EXPECT_FALSE(model->key(Use::mute).has_value());

    // Push to talk still waits for its first key, and a click asks for another one's.
    model->forget();
    model->setMuteKeys(true);
    model->setPushToTalk(true);
    model->pickKey(Use::deafen);
    EXPECT_FALSE(model->isPushToTalk());
    EXPECT_EQ(model->pickingKey(), Use::deafen);
}

TEST(CallChoicesModel, pushToTalkAsksForItsKeyInPlaceOfAnotherOnes) {
    Desk desk;
    auto model = desk.model();
    model->setRoom([] { return MicrophoneLevel{}; });
    model->setMuteKeys(true);
    model->pickKey(Use::mute);
    model->setPushToTalk(true);
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_EQ(model->pickingKey(), Use::talk);
    desk.type(space);
    EXPECT_EQ(model->key(), space);
    EXPECT_FALSE(model->key(Use::mute).has_value());
    EXPECT_TRUE(model->isPushToTalk());
}

TEST(CallChoicesModel, itTellsWhichKeysMuteAndDeafenByThemselves) {
    Desk desk;
    auto model = desk.modelWithKey();
    model->setMuteKeys(true);
    model->pickKey(Use::mute);
    desk.type(sideButton);
    model->pickKey(Use::deafen);
    desk.type(leftShift);
    EXPECT_TRUE(model->switchesBy(sideButton));
    EXPECT_TRUE(model->switchesBy(leftShift));
    // The one held to talk does neither.
    EXPECT_FALSE(model->switchesBy(space));
    model->setRoom({});
    EXPECT_FALSE(model->switchesBy(sideButton));
    model->setRoom([] { return MicrophoneLevel{}; });
    model->setMuteKeys(false);
    EXPECT_FALSE(model->switchesBy(leftShift));
}

TEST(CallChoicesModel, aKeyTheFileHasTwiceIsTheOneHeldToTalk) {
    Desk desk;
    desk.write("push-to-talk\nmute-keys\nkey keyboard 57\nmute-key keyboard 57\n"
               "deafen-key keyboard 28\n");
    const auto model = desk.model();
    EXPECT_TRUE(model->isPushToTalk());
    EXPECT_EQ(model->key(), space);
    EXPECT_FALSE(model->key(Use::mute).has_value());
    EXPECT_FALSE(model->key(Use::deafen).has_value());
}

// A session with fakes, whose rooms use the desk's choices.
struct Session {
    explicit Session(Desk& desk) : choices(desk.model()) {
        service->setAccounts({kannu::test::testAccount("alice")});
        service->setMembers({"alice", "mia"}, "group");
        model = std::make_unique<SessionModel>(
            desk.dispatcher,
            [this]() -> std::shared_ptr<ChatService> {
                if (!storageOpens) throw Error(Error::Code::other, "no");
                return service;
            },
            SessionTiming{milliseconds(5), milliseconds(5), milliseconds(100)},
            [this] { return voiceEngine; },
            [this](const Account& account, std::shared_ptr<ChatService> chats,
                   std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(guestEngine, [relay = relay] {
                    return std::make_shared<kannu::test::FakeGuestRoomTransport>(relay);
                });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            },
            nullptr, choices);
        model->load();
        isLoaded =
            desk.dispatcher.eventually([&] { return model->phase() != Phase::loading; });
    }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> voiceEngine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<FakeCallEngine> guestEngine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<kannu::test::FakeGuestRelay> relay =
        std::make_shared<kannu::test::FakeGuestRelay>();
    std::shared_ptr<CallChoicesModel> choices;
    std::unique_ptr<SessionModel> model;
    std::atomic<bool> storageOpens = true;
    bool isLoaded = false;
};

TEST(CallChoicesModel, eitherRoomFollowsTheKeyAndNothingListensOutside) {
    Desk desk;
    desk.write("push-to-talk\nkey keyboard 57\n");
    Session session(desk);
    ASSERT_TRUE(session.isLoaded);
    const auto& voice = session.model->voiceRoom();
    const auto& guests = session.model->guestRooms();
    desk.wait();
    EXPECT_TRUE(desk.source->asked.empty());

    voice->join("group");
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return desk.source->listening == Listening::toKeyboard; }));
    EXPECT_FALSE(session.voiceEngine->isTalking());
    desk.source->press(space);
    EXPECT_TRUE(session.voiceEngine->isTalking());
    desk.source->release(space);
    voice->leave();
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return desk.source->listening == Listening::no; }));

    guests->make("group");
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return desk.source->listening == Listening::toKeyboard; }));
    EXPECT_FALSE(session.guestEngine->isTalking());
    desk.source->press(space);
    EXPECT_TRUE(session.guestEngine->isTalking());
    guests->leave();
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return desk.source->listening == Listening::no; }));
}

TEST(CallChoicesModel, theMenuShowsTheMicrophoneOfTheRoomThisDeviceIsIn) {
    Desk desk;
    Session session(desk);
    ASSERT_TRUE(session.isLoaded);
    session.voiceEngine->setOwnLoudness(41);
    session.guestEngine->setOwnLoudness(27);
    const MicrophoneModel& microphone = *session.choices->microphone();
    const auto shows = [&](int loudness) {
        return desk.dispatcher.eventually([&] { return microphone.level().loudness == loudness; });
    };
    const auto menu = session.choices->show();
    session.model->voiceRoom()->join("group");
    EXPECT_TRUE(shows(41));
    session.model->guestRooms()->make("group");
    EXPECT_TRUE(shows(27));
    session.model->guestRooms()->leave();
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return microphone.level() == MicrophoneLevel{}; }));
}

TEST(CallChoicesModel, signingOutForgetsTheChoices) {
    Desk desk;
    desk.write("push-to-talk\nkey keyboard 57\nvolume mia 150\n");
    Session session(desk);
    ASSERT_TRUE(session.isLoaded);
    EXPECT_EQ(session.choices->volume("mia"), 150);
    session.model->voiceRoom()->join("group");
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return desk.source->listening == Listening::toKeyboard; }));

    // Then no start with no account follows, which forgets them too.
    session.storageOpens = false;
    session.model->signOut();
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return session.model->phase() == Phase::unavailable; }));
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(session.choices->volume("mia"), 100);
    EXPECT_FALSE(session.choices->isPushToTalk());
    EXPECT_EQ(desk.source->listening, Listening::no);
}

TEST(CallChoicesModel, aStartWithNoAccountForgetsTheChoices) {
    Desk desk;
    desk.write("volume mia 150\n");
    auto service = std::make_shared<FakeChatService>();
    const auto choices = desk.model();
    SessionModel model(desk.dispatcher, [service] { return service; }, {}, {}, {}, {}, choices);
    model.load();
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return model.phase() == Phase::ready; }));
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(choices->volume("mia"), 100);
}

}  // namespace
}  // namespace kannu::win
