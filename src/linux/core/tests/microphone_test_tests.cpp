#include "kannu/microphone_test.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "fake_call_engine.h"
#include "shared_call_engine.h"

namespace kannu {
namespace {

using namespace std::chrono_literals;
using test::FakeCallEngine;
using Phase = MicrophoneTest::Phase;

template <typename Condition>
bool eventually(const Condition& condition, std::chrono::milliseconds within = 5s) {
    const auto end = std::chrono::steady_clock::now() + within;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

struct Tested {
    explicit Tested(MicrophoneTest::Timing timing = {1ms, 200ms, 1min})
        : test([this] {
              ++made;
              return std::make_unique<test::SharedCallEngine>(engine);
          },
              choices, timing) {
        engine->setOwnLoudness(60);
    }

    Phase phase() { return test.state().phase; }

    const std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    const std::shared_ptr<CallChoices> choices = std::make_shared<CallChoices>();
    std::atomic<int> made = 0;
    MicrophoneTest test;
};

TEST(MicrophoneTest, saysBackWhatArrivesOnALinkOfTheDeviceToItself) {
    Tested tested;
    EXPECT_EQ(tested.test.state(), MicrophoneTest::State{});
    EXPECT_EQ(tested.test.microphone(), MicrophoneLevel{});
    tested.test.start();
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    auto& asked = *tested.engine;
    ASSERT_EQ(asked.offered().size(), 1u);
    ASSERT_EQ(asked.answered().size(), 1u);
    const auto out = asked.offered().front();
    const auto [in, offer] = asked.answered().front();
    EXPECT_EQ(offer, "offer:" + out);
    EXPECT_EQ(asked.accepted(), (std::vector<std::pair<std::string, std::string>>{
                                    {out, "answer:" + in}}));
    // This stops the link's own sound, which heard at once would be an echo. The other way back
    // carries the same.
    EXPECT_EQ(asked.saidBack(), std::vector{in});
    EXPECT_FALSE(asked.isPlaying(out));
    EXPECT_TRUE(eventually(
        [&] { return tested.test.microphone() == (MicrophoneLevel{60, true}); }));
    for (const auto& [state, phase] :
         {std::pair(SayBack::keeping, Phase::keeping), {SayBack::playing, Phase::playing},
          {SayBack::waiting, Phase::waiting}}) {
        asked.setSayBack(state);
        EXPECT_TRUE(eventually([&, phase = phase] { return tested.phase() == phase; }));
    }
    tested.test.stop();
    EXPECT_EQ(tested.phase(), Phase::off);
    EXPECT_TRUE(eventually([&] { return !tested.choices->state().isTesting; }));
    EXPECT_EQ(asked.stopCount(), 1);
    EXPECT_EQ(tested.made, 1);
    EXPECT_EQ(tested.test.microphone(), MicrophoneLevel{});
}

TEST(MicrophoneTest, theCallIsSilentFromBeforeItsMicrophoneOpensUntilAfterItClosed) {
    Tested tested;
    std::atomic<bool> wasOpen = false;
    const auto look = [&] {
        if (!tested.choices->state().isTesting) wasOpen = true;
    };
    tested.engine->onStart(look);
    tested.engine->onStop(look);
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    tested.test.stop();
    EXPECT_TRUE(eventually([&] { return !tested.choices->state().isTesting; }));
    EXPECT_FALSE(wasOpen);
}

TEST(MicrophoneTest, followsTheChoicesAndTakesTheKeyAsHeld) {
    using Kind = CallSending::Kind;
    Tested tested;
    tested.choices->setSuppressesNoise(false);
    tested.choices->setPushToTalk(true);
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    EXPECT_FALSE(tested.engine->suppressesNoise());
    EXPECT_EQ(tested.engine->sending(), CallSending{});
    EXPECT_TRUE(tested.engine->isTalking());
    EXPECT_FALSE(tested.engine->isMuted());
    tested.choices->setPushToTalk(false);
    tested.choices->setSuppressesNoise(true);
    EXPECT_EQ(tested.engine->sending(), (CallSending{Kind::speech, 0}));
    EXPECT_TRUE(tested.engine->suppressesNoise());
}

TEST(MicrophoneTest, saysThatTheMicrophoneGivesNothing) {
    Tested tested;
    tested.engine->setOwnLoudness(127);
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    EXPECT_FALSE(tested.test.state().isSilent);
    EXPECT_TRUE(eventually([&] { return tested.test.state().isSilent; }));
    tested.engine->setOwnLoudness(90);
    EXPECT_TRUE(eventually([&] { return !tested.test.state().isSilent; }));
    // One that did not open.
    tested.engine->setOwnLoudness({});
    EXPECT_TRUE(eventually([&] { return tested.test.state().isSilent; }));
}

TEST(MicrophoneTest, saysWhyItDidNotStart) {
    Tested tested;
    const Error none(Error::Code::microphoneUnavailable, "no device to record from");
    tested.engine->setStartFailure(none);
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.test.state().failure == none; }));
    EXPECT_EQ(tested.phase(), Phase::off);
    EXPECT_FALSE(tested.choices->state().isTesting);
    tested.engine->setStartFailure({});
    tested.test.start();
    EXPECT_FALSE(tested.test.state().failure);
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
}

TEST(MicrophoneTest, endsByItself) {
    Tested tested({1ms, 200ms, 30ms});
    std::mutex mutex;
    std::vector<Phase> phases;
    const auto changes = tested.test.changes([&](const MicrophoneTest::State& state) {
        std::lock_guard lock(mutex);
        phases.push_back(state.phase);
    });
    tested.test.start();
    const auto end = [&] {
        std::lock_guard lock(mutex);
        return phases.size() == 3 && phases.back() == Phase::off;
    };
    EXPECT_TRUE(eventually(end));
    EXPECT_FALSE(tested.choices->state().isTesting);
    EXPECT_EQ(tested.engine->stopCount(), 1);
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.engine->startCount() == 2; }));
}

TEST(MicrophoneTest, oneThatIsStoppedDoesNotEndTheNext) {
    Tested tested;
    std::atomic<int> stops = 0;
    tested.engine->onStop([&] {
        if (stops++ == 0) tested.test.start();
    });
    tested.test.start();
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    tested.test.stop();
    EXPECT_TRUE(eventually([&] { return tested.engine->startCount() == 2; }));
    EXPECT_TRUE(eventually([&] { return tested.phase() == Phase::waiting; }));
    EXPECT_TRUE(tested.choices->state().isTesting);
}

}  // namespace
}  // namespace kannu
