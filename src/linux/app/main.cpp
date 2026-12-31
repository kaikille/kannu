#include <cstdlib>
#include <memory>
#include <string>

#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>
#include <QStandardPaths>

#include "kannu/call_log.h"
#include "kannu/configuration.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/kannu_client.h"
#include "kannu/location_shares.h"
#include "kannu/models/audio_devices_model.h"
#include "kannu/models/call_choices_model.h"
#include "kannu/models/keyring_share_store.h"
#include "kannu/models/map_pictures.h"
#include "kannu/models/portal_talk_key.h"
#include "kannu/models/relay_guest_room_transport.h"
#include "kannu/models/relay_position_transport.h"
#include "kannu/models/session_model.h"
#include "kannu/voice_room.h"
#include "kannu/webrtc_call_engine.h"

Q_IMPORT_QML_PLUGIN(Kannu_ModelsPlugin)
Q_IMPORT_QML_PLUGIN(Kannu_ViewsPlugin)

namespace {

// A debug build started with --test-relay ws://127.0.0.1:7777 uses that relay alone.
std::string testRelay(const QStringList& arguments) {
#ifdef NDEBUG
    return {};
#else
    const auto at = arguments.indexOf("--test-relay");
    return at > 0 && at + 1 < arguments.size() ? arguments[at + 1].toStdString() : std::string();
#endif
}

// Where a debug build writes what its voice room and Marmot did. Null in a release build, which
// keeps no log.
std::shared_ptr<kannu::CallLog> callLog() {
#ifdef NDEBUG
    return {};
#else
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    return std::make_shared<kannu::CallLog>((cache + "/kannu/voice.log").toStdString());
#endif
}

}  // namespace

int main(int argc, char* argv[]) {
    // Plasma's platform theme gives a QApplication the org.kde.desktop style, which draws its
    // controls with QStyle; a QGuiApplication would get org.kde.breeze instead.
    QApplication app(argc, argv);
    QApplication::setApplicationName("Kannu");
    QApplication::setDesktopFileName("app.kannu");
    QApplication::setWindowIcon(QIcon::fromTheme("app.kannu"));

    const std::string relay = testRelay(QApplication::arguments());
    const QString settings = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    kannu::models::AudioDevicesModel audioDevices(
        std::make_shared<kannu::WebRTCAudioDeviceSource>(), settings + "/settings.ini");
    kannu::models::CallChoicesModel callChoices(
        std::make_unique<kannu::models::PortalTalkKey>(kannu::models::PortalTalkKey::Descriptions{
            .alone = QCoreApplication::translate("main", "Push to talk"),
            .withShift = QCoreApplication::translate("main", "Push to talk while Shift is held"),
            .withCtrl = QCoreApplication::translate("main", "Push to talk while Ctrl is held"),
            .mute = QCoreApplication::translate("main", "Mute and unmute"),
            .deafen = QCoreApplication::translate("main", "Deafen and hear again")}),
        settings + "/call-choices.ini", std::chrono::milliseconds(500),
        [devices = audioDevices.devices()] {
            // For a test of the microphone, whose links stay on this computer.
            kannu::WebRTCCallEngine::Options options;
            options.screen = nullptr;
            options.stunServers.clear();
            options.loopbackOnly = true;
            options.audioDevices = devices;
            return std::make_unique<kannu::WebRTCCallEngine>(options);
        });
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    kannu::models::MapPictures pictures(cache + (relay.empty() ? "/kannu/map" : "/kannu/map-test"),
                                        settings + "/map.ini");
    const auto log = callLog();
    const auto makeGuestRooms = [relay, devices = audioDevices.devices()](
                                    const kannu::Account& account,
                                    std::shared_ptr<kannu::ChatService> service,
                                    std::shared_ptr<kannu::VoiceRoom> voice) {
        const auto relays = kannu::Configuration::standard(relay).guestRelays;
        // A guest room shares no screen.
        kannu::WebRTCCallEngine::Options options;
        options.screen = nullptr;
        options.audioDevices = devices;
        auto room = std::make_shared<kannu::GuestRoomCall>(
            std::make_shared<kannu::WebRTCCallEngine>(options), [relays] {
                return std::make_shared<kannu::models::RelayGuestRoomTransport>(relays);
            });
        return std::make_shared<kannu::GuestRooms>(account, std::move(service), std::move(room),
                                                   std::move(voice));
    };
    using GuestRoomsFactory = kannu::models::SessionModel::GuestRoomsFactory;
    kannu::models::SessionModel session(
        [relay, log] {
            return std::make_shared<kannu::KannuClient>(kannu::Configuration::standard(relay),
                                                        nullptr, kannu::CallLog::lines(log));
        },
        std::chrono::seconds(1),
        [devices = audioDevices.devices()] {
            kannu::WebRTCCallEngine::Options options;
            options.audioDevices = devices;
            return std::make_shared<kannu::WebRTCCallEngine>(options);
        },
        kannu::Configuration::showsGuestRooms ? GuestRoomsFactory(makeGuestRooms)
                                              : GuestRoomsFactory(),
        &audioDevices, &callChoices, log);
    session.setMap(
        [relay, log](const kannu::Account& account, std::shared_ptr<kannu::ChatService> service) {
            const auto configuration = kannu::Configuration::standard(relay);
            auto transport = std::make_shared<kannu::models::RelayPositionTransport>(
                configuration.positionRelays);
            transport->setLog(kannu::CallLog::lines(log));
            auto shares = std::make_unique<kannu::LocationShares>(
                account, std::move(service), std::move(transport),
                std::make_shared<kannu::models::KeyringShareStore>(configuration.keychainService));
            shares->setLog(kannu::CallLog::lines(log));
            return shares;
        },
        &pictures);

    QObject::connect(&session, &kannu::models::SessionModel::finished, &app,
                     [] { QCoreApplication::exit(0); });
    // At once: a sign-out or a message that hangs would hold up the end of main as well. The next
    // start goes on from the mark or the draft it left.
    QObject::connect(&session, &kannu::models::SessionModel::endWanted, &app,
                     [] { std::_Exit(0); });

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{"session", QVariant::fromValue(&session)}});
    engine.loadFromModule("Kannu.Views", "Main");
    return QApplication::exec();
}
