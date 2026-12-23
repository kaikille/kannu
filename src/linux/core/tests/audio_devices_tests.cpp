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
