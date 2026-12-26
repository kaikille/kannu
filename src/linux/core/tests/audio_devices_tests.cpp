#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "fake_audio_device_source.h"
#include "kannu/audio_devices.h"

namespace kannu {
namespace {

using Kind = AudioDevices::Kind;

const AudioDevice builtIn{"alsa_input.pci", "Built-in microphone"};
const AudioDevice headsetIn{"alsa_input.usb-headset", "Headset"};
const AudioDevice monitor{"alsa_output.hdmi", "Monitor"};
const AudioDevice headsetOut{"alsa_output.usb-headset", "Headset"};

const AudioDeviceList withHeadset{{builtIn, headsetIn}, {monitor, headsetOut}};
const AudioDeviceList withoutHeadset{{builtIn}, {monitor}};

TEST(AudioDevices, theSystemsDefaultHoldsUntilADeviceIsPicked) {
    AudioDevices devices(std::make_shared<test::FakeAudioDeviceSource>(withHeadset));
    EXPECT_EQ(devices.state().microphone.used(), "");
    EXPECT_TRUE(devices.state().microphone.present.empty());

    devices.refresh();
    EXPECT_EQ(devices.state().microphone.present, withHeadset.microphones);
    EXPECT_EQ(devices.state().speaker.present, withHeadset.speakers);
    EXPECT_EQ(devices.state().microphone.used(), "");
    EXPECT_FALSE(devices.state().microphone.isMissing);

    devices.choose(Kind::microphone, headsetIn);
    EXPECT_EQ(devices.state().microphone.used(), headsetIn.id);
    EXPECT_EQ(devices.state().speaker.used(), "");
}

TEST(AudioDevices, thePickIsTheSameDeviceInAnotherPlaceOfTheList) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(withHeadset);
    AudioDevices devices(source, headsetIn, headsetOut);
    source->plug(AudioDeviceList{{headsetIn, builtIn}, {headsetOut, monitor}});
    devices.refresh();
    EXPECT_EQ(devices.state().microphone.used(), headsetIn.id);
    EXPECT_EQ(devices.state().speaker.used(), headsetOut.id);
}

TEST(AudioDevices, theDefaultStandsInForADeviceThatIsGoneAndThePickReturnsWithIt) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(withHeadset);
    AudioDevices devices(source, headsetIn, headsetOut);
    devices.refresh();
    EXPECT_FALSE(devices.state().microphone.isMissing);

    source->plug(withoutHeadset);
    devices.refresh();
    const auto gone = devices.state();
    EXPECT_TRUE(gone.microphone.isMissing);
    EXPECT_EQ(gone.microphone.used(), "");
    EXPECT_EQ(gone.microphone.chosen, headsetIn);
    EXPECT_TRUE(gone.speaker.isMissing);

    source->plug(withHeadset);
    devices.refresh();
    EXPECT_FALSE(devices.state().microphone.isMissing);
    EXPECT_EQ(devices.state().microphone.used(), headsetIn.id);
    EXPECT_EQ(devices.state().speaker.used(), headsetOut.id);
}

TEST(AudioDevices, aCallGoesWithoutWhereNoDeviceIsThere) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(AudioDeviceList{{}, {monitor}});
    AudioDevices devices(source);
    EXPECT_FALSE(devices.state().microphone.hasNone);
    devices.refresh();
    EXPECT_TRUE(devices.state().microphone.hasNone);
    EXPECT_FALSE(devices.state().speaker.hasNone);
    source->plug(withHeadset);
    devices.refresh();
    EXPECT_FALSE(devices.state().microphone.hasNone);
}

TEST(AudioDevices, anotherPickEndsTheWaitForADeviceThatIsGone) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(withoutHeadset);
    AudioDevices devices(source, headsetIn);
    devices.refresh();
    ASSERT_TRUE(devices.state().microphone.isMissing);

    devices.choose(Kind::microphone, builtIn);
    EXPECT_FALSE(devices.state().microphone.isMissing);
    EXPECT_EQ(devices.state().microphone.used(), builtIn.id);
    devices.choose(Kind::microphone, {});
    EXPECT_FALSE(devices.state().microphone.isMissing);

    source->plug(withHeadset);
    devices.refresh();
    EXPECT_EQ(devices.state().microphone.used(), "");
}

TEST(AudioDevices, aRememberedPickIsUsedBeforeTheFirstReading) {
    AudioDevices devices(std::make_shared<test::FakeAudioDeviceSource>(withHeadset), headsetIn);
    EXPECT_EQ(devices.state().microphone.used(), headsetIn.id);
    EXPECT_FALSE(devices.state().microphone.isMissing);
}

TEST(AudioDevices, aSoundSystemThatDoesNotAnswerChangesNothing) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(withHeadset);
    AudioDevices devices(source, headsetIn);
    devices.refresh();
    const auto before = devices.state();
    source->plug(std::nullopt);
    EXPECT_THROW(devices.refresh(), Error);
    EXPECT_EQ(devices.state(), before);
}

TEST(AudioDevices, aDeviceKeepsTheNameItWasLastSeenWith) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(
        AudioDeviceList{{{headsetIn.id, "Desk headset"}}, {}});
    AudioDevices devices(source, headsetIn);
    devices.refresh();
    EXPECT_EQ(devices.state().microphone.chosen.name, "Desk headset");
    source->plug(withoutHeadset);
    devices.refresh();
    EXPECT_EQ(devices.state().microphone.chosen.name, "Desk headset");
}

TEST(AudioDevices, aPickThatDidNotOpenInACallIsRefusedUntilItOpensOrTheCallEnds) {
    auto source = std::make_shared<test::FakeAudioDeviceSource>(withHeadset);
    AudioDevices devices(source, headsetIn, headsetOut);
    devices.refresh();
    const auto followed = devices.state();
    int heard = 0;
    auto hearing = devices.changes([&](const AudioDevices::State&) { ++heard; });
    const auto refused = [&] {
        const auto state = devices.state();
        return std::pair(state.microphone.isRefused, state.speaker.isRefused);
    };
    // Nothing runs yet, then the default does in the microphone's place.
    const int call = 0, test = 0;
    devices.report(&call, followed, {{}, headsetOut.id});
    EXPECT_EQ(refused(), std::pair(false, false));
    EXPECT_EQ(heard, 0);
    devices.report(&call, followed, {"", headsetOut.id});
    EXPECT_EQ(refused(), std::pair(true, false));
    EXPECT_EQ(devices.state().microphone.used(), headsetIn.id);
    EXPECT_EQ(heard, 1);
    devices.refresh();
    EXPECT_EQ(refused(), std::pair(true, false));
    devices.report(&call, devices.state(), {headsetIn.id, headsetOut.id});
    EXPECT_EQ(refused(), std::pair(false, false));
    devices.report(&call, followed, {headsetIn.id, ""});
    EXPECT_EQ(refused(), std::pair(false, true));
    devices.report(&call, followed, {});
    EXPECT_EQ(refused(), std::pair(false, false));

    // A call whose microphone is closed runs none while a test of it does. Neither speaks for the
    // other.
    devices.report(&test, followed, {"", headsetOut.id});
    heard = 0;
    devices.report(&call, followed, {{}, ""});
    EXPECT_EQ(refused(), std::pair(true, true));
    EXPECT_EQ(heard, 1);
    devices.report(&test, followed, {"", headsetOut.id});
    devices.report(&call, followed, {{}, ""});
    EXPECT_EQ(heard, 1);
    devices.ended(&test);
    EXPECT_EQ(refused(), std::pair(false, true));
    devices.ended(&call);
    EXPECT_EQ(refused(), std::pair(false, false));

    // One that is gone is missing and not refused, and the default opens where it is the pick.
    source->plug(withoutHeadset);
    devices.refresh();
    devices.report(&call, devices.state(), {"", ""});
    EXPECT_EQ(refused(), std::pair(false, false));
    // What ran before the pick says nothing about it.
    source->plug(withHeadset);
    devices.refresh();
    devices.choose(Kind::microphone, {});
    const auto before = devices.state();
    devices.choose(Kind::microphone, headsetIn);
    devices.report(&call, before, {"", headsetOut.id});
    EXPECT_EQ(refused(), std::pair(false, false));
    devices.report(&call, devices.state(), {"", headsetOut.id});
    EXPECT_EQ(refused(), std::pair(true, false));
    devices.choose(Kind::microphone, builtIn);
    EXPECT_EQ(refused(), std::pair(false, false));
    // Nor does the old refusal come back as another engine reports.
    devices.report(&test, devices.state(), {{}, ""});
    EXPECT_EQ(refused(), std::pair(false, true));
}

TEST(AudioDevices, everyPickAndEveryReadingIsHeard) {
    AudioDevices devices(std::make_shared<test::FakeAudioDeviceSource>(withHeadset));
    std::vector<AudioDevices::State> heard;
    auto hearing = devices.changes([&](const AudioDevices::State& state) { heard.push_back(state); });
    devices.refresh();
    devices.choose(Kind::speaker, headsetOut);
    ASSERT_EQ(heard.size(), 2u);
    EXPECT_EQ(heard.back().speaker.used(), headsetOut.id);
    hearing.reset();
    devices.refresh();
    EXPECT_EQ(heard.size(), 2u);
}

}  // namespace
}  // namespace kannu
