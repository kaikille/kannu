#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>

#include "fake_audio_device_source.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "kannu/win/audio_devices_model.h"
#include "kannu/win/session_model.h"
#include "test_dispatcher.h"

namespace kannu::win {
namespace {

using kannu::test::FakeAudioDeviceSource;
using kannu::test::FakeChatService;
using std::chrono::milliseconds;
using test::TestDispatcher;
using Kind = AudioDevicesModel::Kind;
using Option = AudioDevicesModel::Option;

// As Windows names them.
const AudioDevice builtIn{"{0.0.1.00000000}.{a}", "Microphone Array (Realtek Audio)"};
const AudioDevice headset{"{0.0.1.00000000}.{b}", "Headset (Mia's Buds)"};
const AudioDevice speakers{"{0.0.0.00000000}.{c}", "Speakers (Realtek Audio)"};
const AudioDevice headphones{"{0.0.0.00000000}.{d}", "Headphones (Mia's Buds)"};

const AudioDeviceList everything{{builtIn, headset}, {speakers, headphones}};
const AudioDeviceList withoutHeadset{{builtIn}, {speakers}};

Option option(const AudioDevice& device, bool isMissing = false) {
    return {device.id, device.name, isMissing};
}

struct Desk {
    Desk() {
        static int count = 0;
        folder = std::filesystem::temp_directory_path() /
                 ("kannu-audio-devices-" +
                  std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                  "-" + std::to_string(++count));
        std::filesystem::create_directories(folder);
        file = folder / "marmot.audio-devices";
    }
    ~Desk() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    std::shared_ptr<AudioDevicesModel> model() {
        return std::make_shared<AudioDevicesModel>(dispatcher, source, file, milliseconds(5));
    }
    // With the lists read once and the headset picked for both.
    std::shared_ptr<AudioDevicesModel> modelWithHeadset() {
        auto picked = model();
        const auto shown = picked->show();
        EXPECT_TRUE(dispatcher.eventually(
            [&] { return picked->options(Kind::microphone).size() == 3; }));
        picked->choose(Kind::microphone, headset.id);
        picked->choose(Kind::speaker, headphones.id);
        return picked;
    }
    // Runs what is due for a while in which several readings would fit.
    void wait() {
        const auto until = TestDispatcher::Clock::now() + milliseconds(40);
        dispatcher.eventually([&] { return TestDispatcher::Clock::now() > until; });
    }

    std::filesystem::path folder;
    std::filesystem::path file;
    std::shared_ptr<FakeAudioDeviceSource> source =
        std::make_shared<FakeAudioDeviceSource>(everything);
    TestDispatcher dispatcher;
};

TEST(AudioDevicesModel, theListsAreReadWhileTheyAreShown) {
    Desk desk;
    auto model = desk.model();
    EXPECT_EQ(model->options(Kind::microphone), std::vector<Option>{{}});
    desk.wait();
    EXPECT_EQ(desk.source->readings(), 0);

    auto shown = model->show();
    ASSERT_TRUE(
        desk.dispatcher.eventually([&] { return model->options(Kind::microphone).size() == 3; }));
    EXPECT_EQ(model->options(Kind::microphone),
              (std::vector<Option>{{}, option(builtIn), option(headset)}));
    EXPECT_EQ(model->options(Kind::speaker),
              (std::vector<Option>{{}, option(speakers), option(headphones)}));
    desk.source->plug(withoutHeadset);
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return model->options(Kind::microphone).size() == 2; }));

    shown.reset();
    // The reading that was under way, if any.
    desk.wait();
    const int readings = desk.source->readings();
    desk.wait();
    EXPECT_EQ(desk.source->readings(), readings);
}

TEST(AudioDevicesModel, theListsAreFollowedWhileEitherOfTwoViewsShowsThem) {
    Desk desk;
    auto model = desk.model();
    const auto first = model->show();
    auto second = model->show();
    second.reset();
    desk.wait();
    const int readings = desk.source->readings();
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return desk.source->readings() > readings + 1; }));
}

TEST(AudioDevicesModel, aPickIsKeptForTheNextStart) {
    Desk desk;
    desk.modelWithHeadset()->choose(Kind::speaker, {});
    // The headset now stands first.
    desk.source->plug(AudioDeviceList{{headset, builtIn}, {headphones, speakers}});
    auto model = desk.model();
    EXPECT_EQ(model->chosen(Kind::microphone), headset.id);
    EXPECT_EQ(model->chosen(Kind::speaker), "");
    EXPECT_EQ(model->devices()->state().microphone.used(), headset.id);
    EXPECT_EQ(model->options(Kind::microphone), (std::vector<Option>{{}, option(headset)}));

    const auto shown = model->show();
    ASSERT_TRUE(
        desk.dispatcher.eventually([&] { return model->options(Kind::microphone).size() == 3; }));
    EXPECT_EQ(model->chosen(Kind::microphone), headset.id);
    model->choose(Kind::microphone, {});
    EXPECT_EQ(desk.model()->chosen(Kind::microphone), "");
}

TEST(AudioDevicesModel, aNameThatChangedIsKeptWithThePick) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    const auto shown = model->show();
    desk.source->plug(AudioDeviceList{{builtIn, {headset.id, "Headset (Buds)"}}, {speakers}});
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return model->options(Kind::microphone).back().name == "Headset (Buds)"; }));
    EXPECT_EQ(desk.model()->options(Kind::microphone).back().name, "Headset (Buds)");
}

TEST(AudioDevicesModel, aFileThatWasCutShortCountsAsNoPick) {
    Desk desk;
    desk.modelWithHeadset();
    std::filesystem::resize_file(desk.file, headset.id.size() + 5);
    auto model = desk.model();
    EXPECT_EQ(model->chosen(Kind::microphone), "");
    EXPECT_EQ(model->options(Kind::microphone), std::vector<Option>{{}});
}

TEST(AudioDevicesModel, aPickMadeRightAfterAnotherHolds) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    // Nothing that was posted for the first ones has run yet.
    model->choose(Kind::microphone, {});
    model->choose(Kind::microphone, headset.id);
    model->choose(Kind::microphone, {});
    EXPECT_EQ(model->chosen(Kind::microphone), "");
    desk.wait();
    EXPECT_EQ(model->chosen(Kind::microphone), "");
    EXPECT_EQ(model->devices()->state().microphone.used(), "");
}

TEST(AudioDevicesModel, aPickThatIsGoneIsNamedAndReturns) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    const auto shown = model->show();
    EXPECT_EQ(model->missing(Kind::speaker), "");

    desk.source->plug(withoutHeadset);
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return model->missing(Kind::speaker) == headphones.name; }));
    EXPECT_EQ(model->missing(Kind::microphone), headset.name);
    EXPECT_EQ(model->chosen(Kind::speaker), headphones.id);
    EXPECT_EQ(model->options(Kind::speaker),
              (std::vector<Option>{{}, option(speakers), option(headphones, true)}));
    EXPECT_EQ(model->devices()->state().speaker.used(), "");
    // It stays the pick after a restart without the headset.
    auto restarted = desk.model();
    const auto shownAgain = restarted->show();
    EXPECT_TRUE(desk.dispatcher.eventually(
        [&] { return restarted->missing(Kind::speaker) == headphones.name; }));

    desk.source->plug(everything);
    ASSERT_TRUE(
        desk.dispatcher.eventually([&] { return model->missing(Kind::speaker).empty(); }));
    EXPECT_EQ(model->devices()->state().speaker.used(), headphones.id);
}

TEST(AudioDevicesModel, aKindWithNoDeviceIsTold) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    const auto shown = model->show();
    EXPECT_FALSE(model->hasNone(Kind::microphone));
    desk.source->plug(AudioDeviceList{{}, {speakers}});
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return model->hasNone(Kind::microphone); }));
    EXPECT_FALSE(model->hasNone(Kind::speaker));
    desk.source->plug(AudioDeviceList{{builtIn}, {}});
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return model->hasNone(Kind::speaker); }));
    EXPECT_FALSE(model->hasNone(Kind::microphone));
}

TEST(AudioDevicesModel, aPickThatDidNotOpenIsNamed) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    model->choose(Kind::microphone, {});
    model->devices()->report(&desk, model->devices()->state(), {"", ""});
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return model->refused(Kind::speaker) == headphones.name; }));
    EXPECT_EQ(model->refused(Kind::microphone), "");
    EXPECT_EQ(model->missing(Kind::speaker), "");
    EXPECT_FALSE(model->options(Kind::speaker).back().isMissing);
    model->devices()->report(&desk, model->devices()->state(), {});
    EXPECT_TRUE(desk.dispatcher.eventually([&] { return model->refused(Kind::speaker).empty(); }));
}

TEST(AudioDevicesModel, aSoundSystemThatDoesNotAnswerIsAskedAgain) {
    Desk desk;
    desk.source->plug(std::nullopt);
    auto model = desk.model();
    const auto shown = model->show();
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return desk.source->readings() > 1; }));
    EXPECT_FALSE(model->error().has_value());
    desk.source->plug(everything);
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return model->options(Kind::microphone).size() == 3; }));
}

TEST(AudioDevicesModel, forgettingDeletesTheFile) {
    Desk desk;
    auto model = desk.modelWithHeadset();
    ASSERT_TRUE(std::filesystem::exists(desk.file));
    model->forget();
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(model->chosen(Kind::microphone), "");
    EXPECT_EQ(model->devices()->state().speaker.used(), "");
    desk.wait();
    EXPECT_FALSE(std::filesystem::exists(desk.file));
}

// A session with fakes, whose rooms use the desk's devices.
struct Session {
    explicit Session(Desk& desk) : devices(desk.model()) {
        service->setAccounts({kannu::test::testAccount("alice")});
        service->setMembers({"alice", "mia"}, "group");
        model = std::make_unique<SessionModel>(
            desk.dispatcher,
            [this]() -> std::shared_ptr<ChatService> {
                if (!storageOpens) throw Error(Error::Code::other, "no");
                return service;
            },
            SessionTiming{milliseconds(5), milliseconds(5), milliseconds(100)},
            [] { return std::make_shared<kannu::test::FakeCallEngine>(); },
            [relay = relay](const Account& account, std::shared_ptr<ChatService> chats,
                            std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(
                    std::make_shared<kannu::test::FakeCallEngine>(), [relay] {
                        return std::make_shared<kannu::test::FakeGuestRoomTransport>(relay);
                    });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            },
            devices);
        model->load();
        isLoaded =
            desk.dispatcher.eventually([&] { return model->phase() != Phase::loading; });
    }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<kannu::test::FakeGuestRelay> relay =
        std::make_shared<kannu::test::FakeGuestRelay>();
    std::shared_ptr<AudioDevicesModel> devices;
    std::unique_ptr<SessionModel> model;
    std::atomic<bool> storageOpens = true;
    bool isLoaded = false;
};

TEST(AudioDevicesModel, theDevicesAreFollowedInEitherRoomAndNotOutside) {
    Desk desk;
    Session session(desk);
    ASSERT_TRUE(session.isLoaded);
    const auto& voice = session.model->voiceRoom();
    const auto& guests = session.model->guestRooms();
    desk.wait();
    EXPECT_EQ(desk.source->readings(), 0);
    // The lists close with the room.
    std::vector<bool> told;
    session.devices->changed.connect(
        [&told, &devices = *session.devices] { told.push_back(devices.isInCall()); });

    voice->join("group");
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return desk.source->readings() > 1; }));
    voice->leave();
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return voice->joinedGroupId().empty(); }));
    desk.wait();
    ASSERT_FALSE(told.empty());
    EXPECT_TRUE(told.front());
    EXPECT_FALSE(told.back());
    const int between = desk.source->readings();
    desk.wait();
    EXPECT_EQ(desk.source->readings(), between);

    guests->make("group");
    ASSERT_TRUE(
        desk.dispatcher.eventually([&] { return guests->joinedGroupId() == "group"; }));
    EXPECT_TRUE(
        desk.dispatcher.eventually([&] { return desk.source->readings() > between + 1; }));
}

TEST(AudioDevicesModel, signingOutForgetsThePicksAndTheCall) {
    Desk desk;
    desk.modelWithHeadset();
    Session session(desk);
    ASSERT_TRUE(session.isLoaded);
    EXPECT_EQ(session.model->phase(), Phase::ready);
    EXPECT_EQ(session.devices->chosen(Kind::microphone), headset.id);
    session.model->voiceRoom()->join("group");
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return session.devices->options(Kind::microphone).size() == 3; }));

    // Then no start with no account follows, which forgets them too.
    session.storageOpens = false;
    session.model->signOut();
    ASSERT_TRUE(desk.dispatcher.eventually(
        [&] { return session.model->phase() == Phase::unavailable; }));
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(session.devices->chosen(Kind::microphone), "");
    desk.wait();
    const int readings = desk.source->readings();
    desk.wait();
    EXPECT_EQ(desk.source->readings(), readings);
}

TEST(AudioDevicesModel, aStartWithNoAccountForgetsThePicks) {
    Desk desk;
    desk.modelWithHeadset();
    auto service = std::make_shared<FakeChatService>();
    const auto devices = desk.model();
    SessionModel model(desk.dispatcher, [service] { return service; }, {}, {}, {}, devices);
    model.load();
    ASSERT_TRUE(desk.dispatcher.eventually([&] { return model.phase() == Phase::ready; }));
    EXPECT_FALSE(std::filesystem::exists(desk.file));
    EXPECT_EQ(devices->chosen(Kind::speaker), "");
}

}  // namespace
}  // namespace kannu::win
