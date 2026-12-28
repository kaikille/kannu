#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include "eventually.h"
#include "fake_audio_device_source.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/session_model.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeAudioDeviceSource;

const AudioDevice builtIn{"alsa_input.pci", "Built-in microphone"};
const AudioDevice headset{"alsa_input.usb", "Headset"};
const AudioDevice speakers{"alsa_output.pci", "Speakers"};
const AudioDevice headphones{"alsa_output.usb", "Headset"};

const AudioDeviceList everything{{builtIn, headset}, {speakers, headphones}};
const AudioDeviceList withoutHeadset{{builtIn}, {speakers}};

struct Desk {
    std::unique_ptr<AudioDevicesModel> model() {
        return std::make_unique<AudioDevicesModel>(source, folder.filePath("settings.ini"), 5ms);
    }

    QTemporaryDir folder;
    std::shared_ptr<FakeAudioDeviceSource> source =
        std::make_shared<FakeAudioDeviceSource>(everything);
};

QStringList names(const QVariantList& devices) {
    QStringList names;
    for (const auto& device : devices) names.append(device.toMap().value("name").toString());
    return names;
}

TEST(AudioDevicesModel, theListsAreReadWhileTheyAreShown) {
    Desk desk;
    auto model = desk.model();
    EXPECT_EQ(names(model->microphones()), QStringList{""});
    QCoreApplication::processEvents();
    EXPECT_EQ(desk.source->readings(), 0);

    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return model->microphones().size() == 3; }));
    EXPECT_EQ(names(model->microphones()), (QStringList{"", "Built-in microphone", "Headset"}));
    EXPECT_EQ(names(model->speakers()), (QStringList{"", "Speakers", "Headset"}));
    desk.source->plug(withoutHeadset);
    EXPECT_TRUE(eventually([&] { return model->microphones().size() == 2; }));

    model->setShown(false);
    // The reading that was under way, if any.
    QThread::msleep(20);
    QCoreApplication::processEvents();
    const int readings = desk.source->readings();
    QThread::msleep(30);
    QCoreApplication::processEvents();
    EXPECT_EQ(desk.source->readings(), readings);
}

TEST(AudioDevicesModel, aPickIsKeptForTheNextStart) {
    Desk desk;
    {
        auto model = desk.model();
        model->setShown(true);
        ASSERT_TRUE(eventually([&] { return model->microphones().size() == 3; }));
        model->chooseMicrophone("alsa_input.usb");
        ASSERT_TRUE(eventually([&] { return model->microphone() == "alsa_input.usb"; }));
        EXPECT_EQ(model->speaker(), "");
    }
    // The headset now stands first.
    desk.source->plug(AudioDeviceList{{headset, builtIn}, {headphones, speakers}});
    auto model = desk.model();
    EXPECT_EQ(model->microphone(), "alsa_input.usb");
    EXPECT_EQ(model->devices()->state().microphone.used(), "alsa_input.usb");
    EXPECT_EQ(names(model->microphones()), (QStringList{"", "Headset"}));
    EXPECT_FALSE(model->microphones().last().toMap().value("isMissing").toBool());

    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return model->microphones().size() == 3; }));
    EXPECT_EQ(model->microphone(), "alsa_input.usb");
    model->chooseMicrophone("");
    ASSERT_TRUE(eventually([&] { return model->microphone().isEmpty(); }));
    EXPECT_EQ(desk.model()->microphone(), "");
}

TEST(AudioDevicesModel, aPickThatIsGoneIsNamedAndReturns) {
    Desk desk;
    auto model = desk.model();
    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return model->speakers().size() == 3; }));
    model->chooseSpeaker("alsa_output.usb");
    ASSERT_TRUE(eventually([&] { return model->speaker() == "alsa_output.usb"; }));
    EXPECT_EQ(model->missingSpeaker(), "");

    desk.source->plug(withoutHeadset);
    ASSERT_TRUE(eventually([&] { return model->missingSpeaker() == "Headset"; }));
    EXPECT_EQ(model->missingMicrophone(), "");
    EXPECT_EQ(model->speaker(), "alsa_output.usb");
    EXPECT_EQ(names(model->speakers()), (QStringList{"", "Speakers", "Headset"}));
    EXPECT_TRUE(model->speakers().last().toMap().value("isMissing").toBool());
    EXPECT_EQ(model->devices()->state().speaker.used(), "");
    // It stays the pick after a restart without the headset.
    auto restarted = desk.model();
    restarted->setShown(true);
    EXPECT_TRUE(eventually([&] { return restarted->missingSpeaker() == "Headset"; }));

    desk.source->plug(everything);
    ASSERT_TRUE(eventually([&] { return model->missingSpeaker().isEmpty(); }));
    EXPECT_EQ(model->devices()->state().speaker.used(), "alsa_output.usb");
}

TEST(AudioDevicesModel, aKindWithNoDeviceIsTold) {
    Desk desk;
    auto model = desk.model();
    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return model->speakers().size() == 3; }));
    EXPECT_FALSE(model->hasNoMicrophone());
    desk.source->plug(AudioDeviceList{{}, {speakers}});
    ASSERT_TRUE(eventually([&] { return model->hasNoMicrophone(); }));
    EXPECT_FALSE(model->hasNoSpeaker());
    desk.source->plug(AudioDeviceList{{builtIn}, {}});
    ASSERT_TRUE(eventually([&] { return model->hasNoSpeaker(); }));
    EXPECT_FALSE(model->hasNoMicrophone());
}

TEST(AudioDevicesModel, aPickThatDidNotOpenIsNamed) {
    Desk desk;
    auto model = desk.model();
    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return model->speakers().size() == 3; }));
    model->chooseSpeaker("alsa_output.usb");
    ASSERT_TRUE(eventually([&] { return model->speaker() == "alsa_output.usb"; }));
    model->devices()->report(&desk, model->devices()->state(), {"", ""});
    ASSERT_TRUE(eventually([&] { return model->refusedSpeaker() == "Headset"; }));
    EXPECT_EQ(model->refusedMicrophone(), "");
    EXPECT_EQ(model->missingSpeaker(), "");
    EXPECT_FALSE(model->speakers().last().toMap().value("isMissing").toBool());
    model->devices()->report(&desk, model->devices()->state(), {});
    EXPECT_TRUE(eventually([&] { return model->refusedSpeaker().isEmpty(); }));
}

TEST(AudioDevicesModel, aSoundSystemThatDoesNotAnswerIsAskedAgain) {
    Desk desk;
    desk.source->plug(std::nullopt);
    auto model = desk.model();
    model->setShown(true);
    ASSERT_TRUE(eventually([&] { return desk.source->readings() > 1; }));
    EXPECT_EQ(model->error(), KannuEnums::ErrorCode::None);
    desk.source->plug(everything);
    EXPECT_TRUE(eventually([&] { return model->microphones().size() == 3; }));
}

TEST(AudioDevicesModel, theDevicesAreFollowedInEitherRoomAndNotOutside) {
    Desk desk;
    auto devices = desk.model();
    auto service = std::make_shared<test::FakeChatService>();
    service->setAccounts({test::testAccount("alice")});
    service->setMembers({"alice", "mia"}, "group");
    auto relay = std::make_shared<test::FakeGuestRelay>();
    SessionModel session(
        [service] { return service; }, 5ms, [] { return std::make_shared<test::FakeCallEngine>(); },
        [relay](const Account& account, std::shared_ptr<ChatService> chats,
                std::shared_ptr<VoiceRoom> voice) {
            auto call = std::make_shared<GuestRoomCall>(
                std::make_shared<test::FakeCallEngine>(),
                [relay] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
            return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                std::move(voice));
        },
        devices.get());
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_EQ(desk.source->readings(), 0);

    session.voiceRoom()->join("group");
    ASSERT_TRUE(eventually([&] { return desk.source->readings() > 1; }));
    session.voiceRoom()->leave();
    ASSERT_TRUE(eventually([&] { return session.voiceRoom()->joinedGroupId().isEmpty(); }));

    session.guestRooms()->make("group");
    ASSERT_TRUE(eventually([&] { return session.guestRooms()->joinedGroupId() == "group"; }));
    const int readings = desk.source->readings();
    EXPECT_TRUE(eventually([&] { return desk.source->readings() > readings + 1; }));
}

TEST(AudioDevicesModel, aStartWithNoAccountForgetsThePicks) {
    Desk desk;
    auto devices = desk.model();
    devices->setShown(true);
    ASSERT_TRUE(eventually([&] { return devices->microphones().size() == 3; }));
    devices->chooseMicrophone("alsa_input.usb");
    ASSERT_TRUE(eventually([&] { return devices->microphone() == "alsa_input.usb"; }));
    const QString file = desk.folder.filePath("settings.ini");
    EXPECT_TRUE(QFile::exists(file));
    auto service = std::make_shared<test::FakeChatService>();
    SessionModel session([service] { return service; }, 5ms, {}, {}, devices.get());
    session.load();
    ASSERT_TRUE(eventually([&] { return session.phase() == KannuEnums::Phase::Ready; }));
    EXPECT_TRUE(eventually([&] { return devices->microphone().isEmpty(); }));
    EXPECT_FALSE(QFile::exists(file));
}

}  // namespace
}  // namespace kannu::models
