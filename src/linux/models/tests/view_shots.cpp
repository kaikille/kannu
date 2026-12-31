// Renders each screen of the Linux app over the fake chat service with sample data and saves a
// PNG of it, so the views can be checked without a display, a keyring or the network:
//   kannu_view_shots <output folder> [<width>x<height> of the window [<part of the names>]]
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>

#include <QAccessible>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include "eventually.h"
#include "fake_audio_device_source.h"
#include "fake_call_engine.h"
#include "shared_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "fake_talk_key.h"
#include "generated_screen_source.h"
#include "kannu/configuration.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/guest_signal.h"
#include "kannu/models/audio_devices_model.h"
#include "kannu/models/call_choices_model.h"
#include "kannu/models/chat_list_model.h"
#include "kannu/models/group_models.h"
#include "kannu/models/location_map_model.h"
#include "kannu/models/location_shares_model.h"
#include "kannu/models/screen_zoom.h"
#include "kannu/models/session_model.h"
#include "kannu/models/sign_in_model.h"
#include "kannu/models/sign_out_models.h"
#include "location_devices.h"
#include "picture_server.h"

Q_IMPORT_QML_PLUGIN(Kannu_ModelsPlugin)
Q_IMPORT_QML_PLUGIN(Kannu_ViewsPlugin)

namespace {

using namespace kannu;
using kannu::models::SessionModel;
using kannu::test::eventually;
using kannu::test::FakeChatService;
using Phase = KannuEnums::Phase;

// The npubs of NIP-19's own examples, and one more of the same length.
const char* const ownNpub = "npub10elfcs4fr0l0r8af98jlmgdh9c8tcxjvz9qkw038js35mp4dma8qzvjptg";
const char* const miaNpub = "npub180cvv07tjdrrgpa0j7j7tmnyl2yr6yr7l8j4s3evf6u64th6gkwsyjh6w6";
const char* const leoNpub = "npub1lez9x2fz0kq3ut8wv5h7ng6dyr4am2c9pl0e3js8tx5kw7fq4zdhsy6n2v";

Timestamp minutesAgo(int minutes) {
    return static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch() - minutes * 60);
}

Account sam() {
    return {"5a3e", "5a3e", ownNpub, "Sam"};
}

ChatMessage text(const std::string& id, const std::string& sender, const std::string& body,
                 int minutes) {
    ChatMessage message;
    message.id = id;
    message.senderId = sender;
    message.senderName = sender;
    message.content = body;
    message.sentAt = minutesAgo(minutes);
    return message;
}

ChatMessage own(const std::string& id, const std::string& body, int minutes, Delivery delivery) {
    ChatMessage message = text(id, "5a3e", body, minutes);
    message.senderName = "Sam";
    message.isOwn = true;
    message.delivery = delivery;
    return message;
}

Conversation hiking() {
    Conversation conversation;
    conversation.title = {ChatTitle::Kind::named, "Hiking club", 4};
    conversation.memberCount = 4;
    conversation.canSend = true;
    conversation.canInvite = true;
    ChatMessage added = text("m1", "Mia", "", 27 * 60);
    added.content = SystemEvent{SystemEvent::Kind::memberAdded, "Mia", "Leo", std::nullopt};
    ChatMessage deleted = text("m5", "Leo", "", 40);
    deleted.content = DeletedMessage{};
    conversation.messages = {
        added,
        text("m2", "Mia",
             "Is everyone in for Saturday? https://example.com/nuuksio/trails?km=11&from=station",
             26 * 60),
        own("m3", "Yes! We could also try this one: https://example.com/haltia", 80,
            Delivery::sent),
        text("m4", "Leo",
             "The Nuuksio loop, about 11 km. Bring something warm: it was below zero there last "
             "weekend and the lake shore path is icy in the mornings.",
             60),
        deleted,
        text("m6", "Mia", "Saturday at 9 at the station?", 10),
        own("m7", "Works for me", 5, Delivery::pending),
        own("m8", "I can bring the thermos too", 2, Delivery::failed),
    };
    return conversation;
}

std::vector<Chat> chats(const std::string& clubName = "Hiking club") {
    Chat club;
    club.id = "hiking";
    club.title = {ChatTitle::Kind::named, clubName, 4};
    club.preview = ChatPreview{"Mia", false, std::string("Saturday at 9 at the station?"),
                               minutesAgo(10)};
    club.unreadCount = 2;
    club.lastActivity = minutesAgo(10);

    Chat family;
    family.id = "family";
    family.title = {ChatTitle::Kind::named, "Family", 5};
    family.preview =
        ChatPreview{std::nullopt, true, std::string("I'll bring the cake."), minutesAgo(26 * 60)};
    family.lastActivity = minutesAgo(26 * 60);

    Chat unnamed;
    unnamed.id = "unnamed";
    unnamed.title = {ChatTitle::Kind::unnamedGroup, "", 3};
    unnamed.preview = ChatPreview{
        std::nullopt, false,
        SystemEvent{SystemEvent::Kind::memberAdded, "Leo", "Mia", std::nullopt},
        minutesAgo(4 * 24 * 60)};
    unnamed.lastActivity = minutesAgo(4 * 24 * 60);

    Chat books;
    books.id = "books";
    books.title = {ChatTitle::Kind::named, "Book circle", 6};
    books.isInvitation = true;
    books.lastActivity = minutesAgo(30);

    return {club, family, unnamed, books};
}

SignInProgress::Step step(SignInProgress::StepKind kind, SignInProgress::Status status,
                          std::vector<SignInProgress::Action> actions = {},
                          std::vector<SignInProgress::Problem> problems = {}) {
    return {kind, status, std::move(actions), std::move(problems)};
}

SignInProgress deviceNotice() {
    using K = SignInProgress::StepKind;
    using S = SignInProgress::Status;
    using A = SignInProgress::Action;
    SignInProgress progress;
    progress.accountId = "5a3e";
    progress.revision = 1;
    progress.steps = {
        step(K::profile, S::passed),
        step(K::follows, S::passed),
        step(K::relays, S::passed),
        step(K::inboxRelays, S::passed),
        step(K::deviceNotice, S::needsInput, {A::continueAnyway, A::retry}),
        step(K::keyPackage, S::pending),
    };
    progress.otherDevices = SignInProgress::OtherDevices::possible;
    return progress;
}

SignInProgress relayProposal() {
    using K = SignInProgress::StepKind;
    using S = SignInProgress::Status;
    using P = SignInProgress::Problem;
    SignInProgress progress;
    progress.accountId = "5a3e";
    progress.revision = 1;
    progress.steps = {
        step(K::profile, S::passed),
        step(K::follows, S::skipped),
        step(K::relays, S::needsInput, {}, {P::missing, P::unreachable}),
        step(K::inboxRelays, S::pending),
        step(K::deviceNotice, S::pending),
        step(K::keyPackage, S::pending),
    };
    progress.proposal = SignInProgress::Proposal{
        K::relays, {"wss://relay.primal.net", "wss://nos.lol", "wss://relay.damus.io"}, true};
    return progress;
}

void settle(int milliseconds = 400) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(5);
    }
}

// The guest rooms run on guestEngine, over a relay in memory. Without a relay there are none.
std::unique_ptr<SessionModel> session(
    std::shared_ptr<FakeChatService> service, Phase until,
    std::shared_ptr<test::FakeCallEngine> engine = nullptr,
    std::shared_ptr<test::FakeGuestRelay> relay = nullptr,
    std::shared_ptr<test::FakeCallEngine> guestEngine = nullptr,
    kannu::models::AudioDevicesModel* devices = nullptr,
    kannu::models::CallChoicesModel* choices = nullptr,
    const std::function<void(SessionModel&)>& prepare = {}) {
    if (!engine) engine = std::make_shared<test::FakeCallEngine>();
    SessionModel::GuestRoomsFactory makeGuestRooms;
    if (relay)
        makeGuestRooms = [relay, guestEngine](const Account& account,
                                              std::shared_ptr<ChatService> chats,
                                              std::shared_ptr<VoiceRoom> voice) {
            auto call = std::make_shared<GuestRoomCall>(guestEngine, [relay] {
                return std::make_shared<test::FakeGuestRoomTransport>(relay);
            });
            return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                std::move(voice));
        };
    auto model = std::make_unique<SessionModel>(
        [service] { return service; }, std::chrono::milliseconds(50), [engine] { return engine; },
        std::move(makeGuestRooms), devices, choices);
    if (prepare) prepare(*model);
    model->load();
    if (!eventually([&] { return model->phase() == until; }))
        std::fprintf(stderr, "the session never reached phase %d\n", int(until));
    return model;
}

// A voice room event from another device of the group, sent now.
void voiceEvent(FakeChatService& service, const CallSignal& signal, const std::string& groupId,
                const std::string& sender, const std::string& session) {
    GroupMessage message;
    message.id = sender + session + std::to_string(signal.kind());
    message.senderId = sender;
    message.kind = signal.kind();
    message.content = signal.content(session);
    message.sentAt = minutesAgo(0);
    service.pushEvent(GroupEvent{sam().id, groupId, message});
}

// What the room calls its link to a device, from the offer it sent there.
std::string linkTo(FakeChatService& service, const std::string& session) {
    std::string link;
    eventually([&] {
        for (const auto& event : service.sentEvents()) {
            auto parsed = CallSignal::parse(event.kind, event.content);
            if (parsed && parsed->signal.type == CallSignal::Type::offer &&
                parsed->signal.to.sessionId == session) {
                link = parsed->signal.sdp.substr(std::string("offer:").size());
                return true;
            }
        }
        return false;
    });
    return link;
}

class Shots {
public:
    Shots(QString folder, QSize size, QString part)
        : folder_(std::move(folder)), size_(size), part_(std::move(part)) {}

    int failures() const { return failures_; }

    // An ApplicationWindow, as Main is.
    void window(const QString& name, const QVariantMap& properties,
                const std::function<void(QQuickWindow&)>& prepare = {}) {
        if (!name.contains(part_)) return;
        QQmlComponent component(&engine_);
        component.loadFromModule("Kannu.Views", "Main");
        std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
        auto* window = qobject_cast<QQuickWindow*>(object.get());
        if (!window) {
            std::fprintf(stderr, "%s: %s\n", qPrintable(name),
                         qPrintable(component.errorString()));
            ++failures_;
            return;
        }
        window->resize(size_);
        settle();
        if (prepare) prepare(*window);
        save(name, *window);
    }

    // A view that is not a window by itself, at the size its dialog gives it in this window.
    void view(const QString& type, const QString& name, const QVariantMap& properties,
              QSize size, const std::function<void(QQuickWindow&)>& prepare = {}) {
        if (!name.contains(part_)) return;
        QQuickView view(&engine_, nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setInitialProperties(properties);
        view.loadFromModule("Kannu.Views", type);
        if (view.status() != QQuickView::Ready) {
            for (const auto& error : view.errors())
                std::fprintf(stderr, "%s: %s\n", qPrintable(name), qPrintable(error.toString()));
            ++failures_;
            return;
        }
        view.resize(size.boundedTo(size_ - QSize(48, 48)));
        view.show();
        if (prepare) {
            settle();
            prepare(view);
        }
        save(name, view);
    }

private:
    void save(const QString& name, QQuickWindow& window) {
        settle();
        const QString path = QDir(folder_).filePath(name + ".png");
        if (!window.grabWindow().save(path)) {
            std::fprintf(stderr, "%s: could not save %s\n", qPrintable(name), qPrintable(path));
            ++failures_;
            return;
        }
        std::printf("%s\n", qPrintable(path));
    }

    QString folder_;
    QSize size_;
    QString part_;
    QQmlEngine engine_;
    int failures_ = 0;
};

// By the items' tree: what a Loader made is not among the window's QObject children.
QQuickItem* findView(QQuickItem* in, const char* type) {
    if (!in->isVisible()) return nullptr;
    if (QString::fromLatin1(in->metaObject()->className()).startsWith(type)) return in;
    for (auto* item : in->childItems())
        if (auto* found = findView(item, type)) return found;
    return nullptr;
}

QQuickItem* findView(QQuickWindow& window, const char* type) {
    return findView(window.contentItem(), type);
}

void pick(QQuickWindow& window, const char* chatId) {
    if (auto* view = findView(window, "ChatsView"))
        QMetaObject::invokeMethod(view, "open", Q_ARG(QVariant, QString(chatId)));
    else
        std::fprintf(stderr, "no ChatsView to pick a chat in\n");
    settle();
}

void click(QQuickWindow& window, const char* button) {
    if (auto* found = findView(window, button))
        QMetaObject::invokeMethod(found, "click");
    else
        std::fprintf(stderr, "no %s to click\n", button);
}

// The open menu or window over the others, scrolled as far as it goes.
void scrollToEnd(QQuickWindow& window) {
    settle();
    QQuickItem* popup = findView(window, "QQuickPopupItem");
    QQuickItem* view = popup ? findView(popup, "QQuickFlickable") : nullptr;
    if (!view) {
        std::fprintf(stderr, "nothing open to scroll\n");
        return;
    }
    view->setProperty("contentY", std::max(0.0, view->property("contentHeight").toDouble() -
                                                    view->height()));
}

// What has the keyboard is scrolled into sight.
void focus(QQuickItem* in, const QString& button) {
    if (!in->isVisible()) return;
    if (in->inherits("QQuickButton") && in->property("text") == button)
        in->forceActiveFocus(Qt::TabFocusReason);
    for (auto* item : in->childItems()) focus(item, button);
}

void focusLink(QQuickItem* in, const QString& address) {
    const auto* read = QAccessible::queryAccessibleInterface(in);
    if (read && read->role() == QAccessible::Link &&
        read->text(QAccessible::Name).startsWith(address))
        in->forceActiveFocus(Qt::TabFocusReason);
    for (auto* item : in->childItems()) focusLink(item, address);
}

const char* const longGroup = "The Saturday morning hiking club of northern Uusimaa and friends";
// The fake service names a member by the capitalised id.
const char* const longPerson = "alexandrina Wolfeschlegelsteinhausenbergerdorff of Hamburg";
const char* const crowd[] = {"mia", longPerson, "leo", "eve", "dan", "kim", "zoe"};

const char* const hikingClub = "Hiking club";

// The hiking club's chats with the voice room's sample devices: Mia and Leo, and Sam's phone. With
// guest rooms where the app has them, and in the pictures of those.
struct VoiceSample {
    explicit VoiceSample(const std::string& clubName = hikingClub,
                         bool hasGuestRooms = Configuration::showsGuestRooms) {
        service->setAccounts({sam()});
        service->setChats(chats(clubName));
        Conversation club = hiking();
        club.title.name = clubName;
        service->setConversation("hiking", club);
        Conversation family{{ChatTitle::Kind::named, "Family", 5}, 5, {}, false, true, true};
        family.messages = {own("f1", "I'll bring the cake.", 26 * 60, Delivery::sent)};
        service->setConversation("family", family);
        std::vector<std::string> members(std::begin(crowd), std::end(crowd));
        members.push_back("5a3e");
        for (const char* group : {"hiking", "family"}) service->setMembers(members, group);
        model = session(service, Phase::Ready, engine, hasGuestRooms ? relay : nullptr,
                        guestEngine, &devices, &choices);
    }

    // Turns push to talk on in the room this device is in.
    void pushToTalk() {
        choices.setPushToTalk(true);
        eventually([&] { return choices.key() == KannuEnums::TalkKey::Ready; });
        key->answer(kannu::models::TalkKey::Access::ready, {"F8"}, true);
    }

    // Lets a member's device into the voice room this device is in, and gives the link to it.
    std::string join(const char* person) {
        const std::string device = "00000000000000b" + std::to_string(++joined_);
        voiceEvent(*service, CallSignal::join(), "hiking", person, device);
        const std::string link = linkTo(*service, device);
        engine->report(CallLinkState::connected, link);
        return link;
    }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<test::FakeCallEngine> engine = std::make_shared<test::FakeCallEngine>();
    std::shared_ptr<test::FakeGuestRelay> relay = std::make_shared<test::FakeGuestRelay>();
    std::shared_ptr<test::FakeCallEngine> guestEngine = std::make_shared<test::FakeCallEngine>();
    std::shared_ptr<test::FakeAudioDeviceSource> sound =
        std::make_shared<test::FakeAudioDeviceSource>(AudioDeviceList{
            {{"in.pci", "Family 17h/19h HD Audio Controller Analog Stereo"},
             {"in.usb", "Arctis Nova 7 Mono"}},
            {{"out.pci", "Family 17h/19h HD Audio Controller Analog Stereo"},
             {"out.usb", "Arctis Nova 7 Analog Stereo"}}});
    QTemporaryDir settings;
    kannu::models::AudioDevicesModel devices{sound, settings.filePath("settings.ini"),
                                             std::chrono::milliseconds(50)};
    test::FakeTalkKey* const key = new test::FakeTalkKey();
    // Of the tests of the microphone.
    std::shared_ptr<test::FakeCallEngine> testEngine = std::make_shared<test::FakeCallEngine>();
    kannu::models::CallChoicesModel choices{
        std::unique_ptr<kannu::models::TalkKey>(key), settings.filePath("call-choices.ini"),
        std::chrono::milliseconds(500),
        [this] { return std::make_unique<test::SharedCallEngine>(testEngine); }};
    std::unique_ptr<SessionModel> model;

private:
    int joined_ = 0;
};

// A made-up land with a shore, woods and streets, which goes on from one picture to the next.
QByteArray mapPicture(const QByteArray& path) {
    const auto parts = path.split('/');
    const int zoom = parts.value(1).toInt(), x = parts.value(2).toInt(),
              y = parts.value(3).split('.').value(0).toInt();
    // Of one picture at zoom 13, from the one that the sample's people are in the middle of.
    const double scale = std::pow(2.0, zoom - 13) * 256;
    QImage image(256, 256, QImage::Format_RGB32);
    image.fill(QColor(242, 239, 233));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-x * 256.0, -y * 256.0);
    painter.scale(scale, scale);
    painter.translate(4663, 2371);
    QPainterPath sea(QPointF(-9, 0.9));
    for (double at = -9; at < 9; at += 1)
        sea.cubicTo({at + 0.3, 0.5}, {at + 0.6, 1.4}, {at + 1, 0.9});
    sea.lineTo(9, 9);
    sea.lineTo(-9, 9);
    painter.fillPath(sea, QColor(170, 211, 223));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(173, 209, 158));
    for (int i = -8; i < 8; ++i)
        painter.drawEllipse(QPointF(i * 1.1, -0.35 + 0.3 * (i % 3)), 0.28, 0.2);
    for (const auto& [color, width] : {std::pair(QColor(200, 190, 180), 0.05),
                                       std::pair(QColor(Qt::white), 0.035)}) {
        painter.setPen(QPen(color, width));
        for (int i = -16; i < 16; ++i) {
            painter.drawLine(QPointF(i * 0.5, -9), QPointF(i * 0.5 + 0.2, 0.6));
            painter.drawLine(QPointF(-9, i * 0.4 - 3), QPointF(9, i * 0.4 - 3.4));
        }
    }
    painter.end();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// The chats with their map: Mia and Leo share, Sam's phone does when told to.
struct MapSample {
    MapSample() {
        service->setAccounts({sam()});
        service->setChats(chats());
        service->setConversation("hiking", hiking());
        Conversation family{{ChatTitle::Kind::named, "Family", 5}, 5, {}, false, true, true};
        family.messages = {own("f1", "I'll bring the cake.", 26 * 60, Delivery::sent)};
        service->setConversation("family", family);
        QSettings(folder.filePath("map.ini"), QSettings::IniFormat)
            .setValue("map/pictures", server.address());
        server.answer = [](const QByteArray& path) {
            return test::PictureServer::Answer{.body = mapPicture(path)};
        };
        const auto computer = people.add(sam().id, {service});
        mia->start("hiking", {}, people.at(60.1712, 24.9414));
        auto last = people.at(60.1650, 24.9690);
        last.accuracy = 160;
        last.measuredAt -= 12 * 60;
        leo->start("hiking", QDateTime::currentSecsSinceEpoch() + 3 * 3600, last);
        pictures = std::make_unique<kannu::models::MapPictures>(folder.filePath("map"),
                                                                folder.filePath("map.ini"));
        model = session(service, Phase::Ready, nullptr,
                        Configuration::showsGuestRooms ? std::make_shared<test::FakeGuestRelay>()
                                                       : nullptr,
                        std::make_shared<test::FakeCallEngine>(), nullptr, nullptr,
                        [&](SessionModel& made) {
                            made.setMap(
                                [this, computer](const Account&, std::shared_ptr<ChatService>) {
                                    return people.make(sam().id, computer);
                                },
                                pictures.get());
                        });
    }
    ~MapSample() {
        model.reset();
        QThreadPool::globalInstance()->waitForDone();
    }

    QTemporaryDir folder;
    test::PictureServer server;
    test::LocationDevices people{{"hiking", "family"}, {"5a3e", "mia", "leo", "eve"}};
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    const std::unique_ptr<LocationShares> mia = people.phone("mia");
    const std::unique_ptr<LocationShares> leo = people.phone("leo");
    const std::unique_ptr<LocationShares> phone = people.phone(sam().id);
    std::unique_ptr<kannu::models::MapPictures> pictures;
    std::unique_ptr<SessionModel> model;
};

void openMap(QQuickWindow& window, const char* chatId = "hiking") {
    pick(window, chatId);
    if (auto* view = findView(window, "ChatsView")) view->setProperty("mapChatId", chatId);
    settle(1500);
}

const char* const miaSession = "00000000000000b0";
const char* const leoSession = "00000000000000c0";
const char* const phoneSession = "00000000000000a9";

}  // namespace

int main(int argc, char* argv[]) {
    int width = 960, height = 640;
    if (argc < 2 || argc > 4 ||
        (argc > 2 && std::sscanf(argv[2], "%dx%d", &width, &height) != 2)) {
        std::fprintf(stderr, "usage: kannu_view_shots <output folder> [<width>x<height> [<part of names>]]\n");
        return 2;
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    // The offscreen platform loads no platform theme, so the style Plasma's would pick is set
    // here.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle("org.kde.desktop");
    QApplication app(argc, argv);
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == "hicolor")
        QIcon::setThemeName("breeze");

    const QString folder = QString::fromLocal8Bit(argv[1]);
    QDir().mkpath(folder);
    Shots shots(folder, {width, height}, argc > 3 ? argv[3] : "");
    std::printf("style %s, icons %s\n", qPrintable(QQuickStyle::name()),
                qPrintable(QIcon::themeName()));

    {
        auto service = std::make_shared<FakeChatService>();
        service->setCreationFailure(Error(Error::Code::other, "no keyring"));
        auto model = session(service, Phase::Welcome);
        model->clearError();
        shots.window("welcome", {{"session", QVariant::fromValue(model.get())}});
        shots.window("welcome-key", {{"session", QVariant::fromValue(model.get())}},
                     [](QQuickWindow& window) {
                         if (auto* view = findView(window, "WelcomeView"))
                             view->setProperty("showsSignIn", true);
                     });
    }
    for (const auto& [name, progress] :
         {std::pair{"sign-in", deviceNotice()}, std::pair{"sign-in-relays", relayProposal()}}) {
        auto service = std::make_shared<FakeChatService>();
        service->setCreationFailure(Error(Error::Code::other, "no keyring"));
        service->setPending(progress);
        service->setSignInResults({progress, progress});
        auto model = session(service, Phase::Welcome);
        model->clearError();
        model->signInWithKey("nsec1sample");
        eventually([&] { return model->phase() == Phase::SigningIn; });
        shots.window(name, {{"session", QVariant::fromValue(model.get())}});
    }
    {
        auto service = std::make_shared<FakeChatService>();
        service->setAccounts({sam()});
        service->setChats(chats());
        service->setConversation("hiking", hiking());
        auto model = session(service, Phase::Ready);
        shots.window("chats", {{"session", QVariant::fromValue(model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.window("chats-link", {{"session", QVariant::fromValue(model.get())}},
                     [](QQuickWindow& window) {
                         pick(window, "hiking");
                         focusLink(window.contentItem(), "https://example.com/nuuksio");
                         settle();
                     });
    }
    {
        MapSample sample;
        const QVariantMap properties{{"session", QVariant::fromValue(sample.model.get())}};
        shots.window("map-first", properties, [](QQuickWindow& window) { openMap(window); });
        sample.pictures->explain();
        shots.window("map-nobody", properties,
                     [](QQuickWindow& window) { openMap(window, "family"); });
        sample.phone->start("hiking", {}, sample.people.at(60.1770, 24.9560));
        shots.window("map-picked", properties, [](QQuickWindow& window) {
            openMap(window);
            if (auto* panel = findView(window, "MapPanel"))
                QMetaObject::invokeMethod(panel, "pick", Q_ARG(QVariant, QString("leo")),
                                          Q_ARG(QVariant, false));
        });
        sample.service->setHoldsBack(true);
        shots.window("map-stop-waiting", properties, [&](QQuickWindow& window) {
            openMap(window);
            if (auto* panel = findView(window, "MapPanel"))
                panel->property("model").value<kannu::models::LocationMapModel*>()->stop();
        });
    }
    {
        // A server that gives no pictures.
        MapSample sample;
        sample.pictures->explain();
        sample.server.answer = [](const QByteArray&) {
            return test::PictureServer::Answer{.status = 503};
        };
        shots.window("map-without-pictures", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { openMap(window); });
    }
    {
        // Outside the room, with Mia seen in it.
        VoiceSample sample;
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "mia", miaSession);
        eventually([&] { return !sample.model->voiceRoom()->seen().isEmpty(); });
        shots.window("voice-room-join", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        sample.model->voiceRoom()->setMuted(true);
        eventually([&] { return sample.model->voiceRoom()->isMuted(); });
        shots.window("voice-room-join-muted",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // In the room, muted: Mia linked, Leo still linking, Sam's phone failed.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "mia", miaSession);
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "leo", leoSession);
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "5a3e", phoneSession);
        sample.engine->report(CallLinkState::connected, linkTo(*sample.service, miaSession));
        sample.engine->report(CallLinkState::failed, linkTo(*sample.service, phoneSession));
        voice->setMuted(true);
        eventually([&] { return voice->isMuted() && voice->participants()->count() == 3; });
        shots.window("voice-room-joined", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // In the room: Mia linked and speaking, Eve muted, Leo's link lost and coming back, Sam's
        // phone never reached.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        const std::string mias = sample.join("mia");
        const std::string eves = sample.join("eve");
        sample.engine->report(CallLinkState::failed, sample.join("leo"));
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "5a3e", phoneSession);
        sample.engine->report(CallLinkState::failed, linkTo(*sample.service, phoneSession));
        eventually([&] { return voice->participants()->count() == 4; });
        sample.engine->setLoudness(20, mias);
        sample.engine->setOwnLoudness(20);
        sample.engine->setLoudness(127, eves);
        sample.engine->setArrives(false, true, eves);
        eventually([&] {
            const auto people = voice->room()->state().participants;
            return voice->isSpeaking() &&
                   std::any_of(people.begin(), people.end(),
                               [](const auto& each) { return each.isMuted; });
        });
        shots.window("voice-room-people", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // In the room with a picked headset whose microphone is gone, choosing among the devices.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return sample.devices.speakers().size() == 3; });
        sample.devices.chooseMicrophone("in.usb");
        sample.devices.chooseSpeaker("out.usb");
        eventually([&] { return sample.devices.microphone() == "in.usb"; });
        auto left = sample.sound->devices();
        left.microphones.pop_back();
        sample.sound->plug(left);
        eventually([&] { return !sample.devices.missingMicrophone().isEmpty(); });
        shots.window("voice-room-devices", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) {
                         pick(window, "hiking");
                         click(window, "AudioDevicesButton");
                     });
    }
    {
        // Eve made louder and Leo silent, choosing how loud Eve is.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        const QVariantMap properties{{"session", QVariant::fromValue(sample.model.get())}};
        const auto open = [](QQuickWindow& window) { pick(window, "hiking"); };
        const auto openMenu = [](QQuickWindow& window) {
            pick(window, "hiking");
            click(window, "AudioDevicesButton");
        };
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        for (const char* person : {"mia", "leo", "eve"}) sample.join(person);
        sample.choices.setVolume("eve", 140);
        sample.choices.setVolume("leo", 0);
        eventually([&] {
            const auto& rows = voice->participantRows().rows();
            return rows.size() == 3 && rows.front().volume == 140;
        });
        shots.window("voice-room-volume", properties, [](QQuickWindow& window) {
            pick(window, "hiking");
            click(window, "PopupButton");
        });

        // Push to talk with the key up, the key held, muted, and with no key.
        sample.pushToTalk();
        eventually([&] { return voice->talking() == KannuEnums::Talking::Closed; });
        shots.window("voice-room-push-to-talk", properties, open);
        shots.window("voice-room-push-to-talk-menu", properties, openMenu);
        emit sample.key->pressed();
        eventually([&] { return voice->talking() == KannuEnums::Talking::Held; });
        shots.window("voice-room-push-to-talk-held", properties, open);
        emit sample.key->released();
        voice->setMuted(true);
        eventually([&] { return voice->isMuted(); });
        shots.window("voice-room-push-to-talk-muted", properties, open);
        voice->setMuted(false);
        eventually([&] { return !voice->isMuted(); });
        sample.key->answer(kannu::models::TalkKey::Access::none, {}, true);
        shots.window("voice-room-push-to-talk-no-key", properties, open);
        sample.key->answer(kannu::models::TalkKey::Access::unavailable);
        shots.window("voice-room-push-to-talk-unavailable", properties, openMenu);

        // Deafened, as Eve is, and with keys that mute and deafen.
        sample.pushToTalk();
        voice->setDeafened(true);
        voiceEvent(*sample.service, CallSignal::here(true, 1), "hiking", "eve",
                   "00000000000000b3");
        eventually([&] {
            const auto& rows = voice->participantRows().rows();
            return voice->isDeafened() && rows.front().isDeafened;
        });
        shots.window("voice-room-deafened", properties, open);
        sample.choices.setMuteKeys(true);
        sample.key->answer(kannu::models::TalkKey::Access::ready, {"F8", "F9", "F10"}, true);
        shots.window("voice-room-keys-menu", properties, openMenu);
    }
    {
        // When the others hear, and the test of the microphone: before a join, while speech is
        // found, with a loudness that the person set and nobody speaking, with a key, and through
        // the test.
        VoiceSample sample;
        const QVariantMap properties{{"session", QVariant::fromValue(sample.model.get())}};
        auto* microphone = sample.choices.microphone();
        const auto openMenu = [](QQuickWindow& window) {
            pick(window, "hiking");
            click(window, "AudioDevicesButton");
        };
        // With the end of the menu in sight.
        const auto openEnd = [&](QQuickWindow& window) {
            openMenu(window);
            scrollToEnd(window);
        };
        shots.window("microphone-before-a-join", properties, openEnd);
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        sample.join("mia");
        sample.engine->setOwnLoudness(31);
        shots.window("microphone-speech", properties, openEnd);
        sample.choices.setFindsSpeech(false);
        sample.engine->setOwnLoudness(64, false);
        shots.window("microphone-slider", properties, openEnd);
        sample.choices.setQuietest(100);
        sample.engine->setOwnLoudness(64);
        shots.window("microphone-slider-everything", properties, openEnd);
        sample.pushToTalk();
        shots.window("microphone-push-to-talk", properties, openMenu);
        sample.choices.setPushToTalk(false);
        sample.choices.setFindsSpeech(true);
        sample.testEngine->setOwnLoudness(38);
        const auto test = [&](const char* name, SayBack state) {
            sample.testEngine->setSayBack(state);
            shots.window(name, properties, [&](QQuickWindow& window) {
                openMenu(window);
                microphone->startTest();
                eventually([&] {
                    return microphone->test() ==
                           KannuEnums::MicrophoneTest(int(state) +
                                                      int(KannuEnums::MicrophoneTest::Waiting));
                });
                scrollToEnd(window);
            });
        };
        test("microphone-test-waiting", SayBack::waiting);
        test("microphone-test-keeping", SayBack::keeping);
        test("microphone-test-playing", SayBack::playing);
        sample.testEngine->setStartFailure(Error(Error::Code::microphoneUnavailable, "none"));
        shots.window("microphone-test-none", properties, [&](QQuickWindow& window) {
            openMenu(window);
            microphone->startTest();
            eventually([&] { return microphone->error() != KannuEnums::ErrorCode::None; });
            scrollToEnd(window);
        });
    }
    {
        // In the family's room alone, looking at it.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("family");
        eventually([&] { return voice->joinedGroupId() == "family"; });
        shots.window("voice-room-alone", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "family"); });
    }
    {
        // In the family's room, looking at the hiking club, whose room has Mia and Leo.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("family");
        eventually([&] { return voice->joinedGroupId() == "family"; });
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "mia", miaSession);
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "leo", leoSession);
        eventually([&] { return voice->seen().value("hiking").toList().size() == 2; });
        shots.window("voice-room-elsewhere",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // In the room and sharing, with Leo's screen shown: a generated picture of 1280 by 720.
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "mia", miaSession);
        voiceEvent(*sample.service, CallSignal::join(), "hiking", "leo", leoSession);
        const std::string toMia = linkTo(*sample.service, miaSession);
        const std::string toLeo = linkTo(*sample.service, leoSession);
        sample.engine->report(CallLinkState::connected, toMia);
        sample.engine->report(CallLinkState::connected, toLeo);
        sample.engine->sendPicture(
            {1280, 720,
             std::make_shared<std::vector<std::uint8_t>>(test::generatedPicture(40, 1280, 720))},
            toLeo);
        sample.engine->reportScreen(true, toLeo);
        voice->startScreenShare();
        eventually([&] {
            voice->watchScreen("leo", leoSession);
            return voice->isWatching() && voice->isSharingScreen();
        });
        shots.window("voice-room-screen", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.window("voice-room-share-settings",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) {
                         pick(window, "hiking");
                         click(window, "ShareSettingsButton");
                     });
        // Mia shares too, and Leo's screen is zoomed into.
        sample.engine->reportScreen(true, toMia);
        shots.window("voice-room-screen-zoomed",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) {
                         pick(window, "hiking");
                         auto* shared = findView(window, "SharedScreen");
                         if (auto* zoom = shared ? shared->findChild<kannu::models::ScreenZoom*>()
                                                 : nullptr)
                             zoom->zoomBy(3, {200, 100});
                     });
        voice->showScreenInOwnWindow();
        shots.window("voice-room-screen-elsewhere",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.view("SharedScreen", "screen-in-its-own-window",
                   {{"voice", QVariant::fromValue(voice)}}, {960, 540}, [](QQuickWindow& window) {
                       findView(window, "SharedScreen")->forceActiveFocus(Qt::TabFocusReason);
                   });
        voice->showScreenInRoom();
    }
    {
        VoiceSample sample;
        auto* voice = sample.model->voiceRoom();
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        sample.engine->setShareFailure(Error(Error::Code::screenNotPicked, "nothing was picked"));
        voice->startScreenShare();
        eventually([&] { return voice->error() == KannuEnums::ErrorCode::ScreenNotPicked; });
        shots.window("voice-room-nothing-picked",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        VoiceSample sample;
        sample.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no device"));
        sample.model->voiceRoom()->join("hiking");
        eventually([&] {
            return sample.model->voiceRoom()->error() == KannuEnums::ErrorCode::MicrophoneUnavailable;
        });
        shots.window("voice-room-no-microphone",
                     {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // Sam's guest room in the hiking club, with a visitor whom Sam silenced.
        VoiceSample sample(hikingClub, true);
        auto* guests = sample.model->guestRooms();
        guests->make("hiking");
        eventually([&] { return guests->joinedGroupId() == "hiking" && !guests->isWorking(); });
        const QString link = guests->links().value("hiking").toString();
        GuestRoomCall visitor(std::make_shared<test::FakeCallEngine>(), [relay = sample.relay] {
            return std::make_shared<test::FakeGuestRoomTransport>(relay);
        });
        visitor.join(GuestRoom::open(*GuestRoomCode::read(link.section('#', -1).toStdString())),
                     GuestRoomCall::Role::guest, "Visitor");
        eventually([&] { return guests->participants()->count() == 1; });
        for (const auto& offered : sample.guestEngine->offered())
            sample.guestEngine->report(CallLinkState::connected, offered);
        guests->setSilenced(QString::fromStdString(visitor.state().deviceKey.value_or("")), true);
        eventually([&] {
            const auto& rows = guests->participantRows().rows();
            return !rows.empty() && rows.front().isSilenced;
        });
        shots.window("guest-room-hosted", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.window("guest-room-question", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) {
                         pick(window, "hiking");
                         click(window, "LeavingButton");
                     });
        guests->setDeafened(true);
        eventually([&] { return guests->isDeafened(); });
        shots.window("guest-room-deafened", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // A guest room Mia opened in the hiking club, which Sam is not in.
        VoiceSample sample(hikingClub, true);
        const GuestKey key = GuestKey::make();
        const GuestRoomNotice opened =
            GuestRoomNotice::open(GuestRoom::codeOf(key), key.secretHex());
        GroupMessage message;
        message.id = "guest-room-open";
        message.senderId = "mia";
        message.kind = opened.kind();
        message.content = opened.content();
        message.sentAt = Timestamp(QDateTime::currentSecsSinceEpoch());
        sample.service->pushEvent(GroupEvent{sam().id, "hiking", message});
        auto* guests = sample.model->guestRooms();
        eventually([&] { return !guests->links().isEmpty(); });
        shots.window("guest-room-open", {{"session", QVariant::fromValue(sample.model.get())}},
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // Long names in the list, under another chat and in the room itself, which is full, with
        // two people sharing.
        VoiceSample sample(longGroup);
        auto* voice = sample.model->voiceRoom();
        const QVariantMap properties{{"session", QVariant::fromValue(sample.model.get())}};
        voice->join("hiking");
        eventually([&] { return voice->joinedGroupId() == "hiking"; });
        shots.window("long-room-bar", properties);
        shots.window("long-room-bar-devices", properties,
                     [](QQuickWindow& window) { click(window, "AudioDevicesButton"); });
        shots.window("long-room-bar-elsewhere", properties,
                     [](QQuickWindow& window) { pick(window, "family"); });
        std::vector<std::string> links;
        for (const char* person : crowd) links.push_back(sample.join(person));
        eventually([&] { return voice->participants()->count() == 7; });
        shots.window("full-voice-room", properties,
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        for (const auto& link : {links[0], links[1]}) {
            sample.engine->sendPicture(
                {1280, 720,
                 std::make_shared<std::vector<std::uint8_t>>(
                     test::generatedPicture(40, 1280, 720))},
                link);
            sample.engine->reportScreen(true, link);
        }
        voice->startScreenShare();
        eventually([&] {
            const auto& first = voice->participantRows().rows().front().id;
            voice->watchScreen(QString::fromStdString(first.accountId),
                               QString::fromStdString(first.sessionId));
            return voice->isWatching() && voice->isSharingScreen();
        });
        shots.window("full-voice-room-screens", properties,
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.window("full-voice-room-devices", properties, [](QQuickWindow& window) {
            pick(window, "hiking");
            click(window, "AudioDevicesButton");
        });
        sample.pushToTalk();
        shots.window("full-voice-room-push-to-talk", properties,
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        // A full guest room of a group with a long name.
        VoiceSample sample(longGroup, true);
        auto* guests = sample.model->guestRooms();
        const QVariantMap properties{{"session", QVariant::fromValue(sample.model.get())}};
        guests->make("hiking");
        eventually([&] { return guests->joinedGroupId() == "hiking" && !guests->isWorking(); });
        const QString link = guests->links().value("hiking").toString();
        const GuestRoom room =
            GuestRoom::open(*GuestRoomCode::read(link.section('#', -1).toStdString()));
        std::vector<std::unique_ptr<GuestRoomCall>> visitors;
        for (const char* person : crowd) {
            visitors.push_back(std::make_unique<GuestRoomCall>(
                std::make_shared<test::FakeCallEngine>(), [relay = sample.relay] {
                    return std::make_shared<test::FakeGuestRoomTransport>(relay);
                }));
            visitors.back()->join(room, GuestRoomCall::Role::guest, person);
        }
        eventually([&] { return guests->participants()->count() == int(visitors.size()); });
        for (const auto& offered : sample.guestEngine->offered())
            sample.guestEngine->report(CallLinkState::connected, offered);
        shots.window("full-guest-room", properties,
                     [](QQuickWindow& window) { pick(window, "hiking"); });
        shots.window("full-guest-room-elsewhere", properties,
                     [](QQuickWindow& window) { pick(window, "family"); });
        sample.pushToTalk();
        eventually([&] { return guests->talking() == KannuEnums::Talking::Closed; });
        shots.window("full-guest-room-push-to-talk", properties,
                     [](QQuickWindow& window) { pick(window, "hiking"); });
    }
    {
        auto service = std::make_shared<FakeChatService>();
        service->setAccounts({sam()});
        service->setSetupStates({AccountSetupState::publishing});
        service->setChats({});
        auto model = session(service, Phase::Ready);
        shots.window("chats-empty", {{"session", QVariant::fromValue(model.get())}});
    }
    {
        auto service = std::make_shared<FakeChatService>();
        service->setAccounts({sam()});
        service->setMemberOutcomes({MemberOutcome::Status::added,
                                    MemberOutcome::Status::notReachable});
        auto model = session(service, Phase::Ready);

        auto* group = model->newGroup();
        group->setName("Hiking club");
        for (const char* npub : {miaNpub, leoNpub}) {
            group->entry()->setReference(npub);
            bool added = false;
            group->entry()->add([&](bool) { added = true; });
            eventually([&] { return added; });
        }
        group->entry()->setReference("mia@example.com");
        bool checked = false;
        group->entry()->add([&](bool) { checked = true; });
        eventually([&] { return checked; });
        shots.view("NewGroupView", "new-group", {{"model", QVariant::fromValue(group)}},
                   {480, 560});

        auto* invite = model->invite("hiking");
        for (const char* npub : {miaNpub, leoNpub}) {
            invite->entry()->setReference(npub);
            bool added = false;
            invite->entry()->add([&](bool) { added = true; });
            eventually([&] { return added; });
        }
        invite->invite();
        eventually([&] { return !invite->isInviting() && !invite->notAdded().isEmpty(); });
        shots.view("InviteView", "invite", {{"model", QVariant::fromValue(invite)}}, {480, 480});

        shots.view("ProfileView", "your-key", {{"session", QVariant::fromValue(model.get())}},
                   {440, 560});
    }
    {
        // From the question to what is left, with the key shown in the question.
        auto service = std::make_shared<FakeChatService>();
        service->setAccounts({sam()});
        service->setChats(chats());
        service->setSecretKey("nsec1vl029mgpspedva04g90vltkh6fvh240zqtv9k0t9af8935ke9laqsnlfe5");
        OnlyAdminChats alone;
        alone.titles = {{ChatTitle::Kind::named, "Hiking club", 4},
                        {ChatTitle::Kind::unnamedGroup, "", 3}};
        alone.isComplete = false;
        service->setOnlyAdminChats(alone);
        SignOutResult left;
        left.groupsNotLeft = 2;
        left.groupsOfOtherDevice = 1;
        left.isKeyPackageLeft = true;
        left.areDevicesNotReached = true;
        left.isRemoved = false;
        service->setSignOutResult(left);
        std::atomic<bool> isHeld = true;
        service->onSignOut([&] {
            while (isHeld) QThread::msleep(5);
        });
        auto model = session(service, Phase::Ready);
        const QVariantMap properties{{"session", QVariant::fromValue(model.get())}};
        auto* question = model->signOutQuestion();
        auto* key = model->secretKey();
        key->show();
        eventually([&] { return question->isChecked() && !key->secretKey().isEmpty(); });
        shots.view("SignOutView", "sign-out-question",
                   {{"model", QVariant::fromValue(question)},
                    {"secretKey", QVariant::fromValue(key)}},
                   {480, 560});
        shots.view("SignOutView", "use-another-key",
                   {{"model", QVariant::fromValue(question)},
                    {"secretKey", QVariant::fromValue(key)},
                    {"isForOtherKey", true}},
                   {480, 560});
        question->checkOtherKey("npub1");
        eventually([&] { return question->error() != KannuEnums::ErrorCode::None; });
        shots.view("SignOutView", "use-another-key-refused",
                   {{"model", QVariant::fromValue(question)},
                    {"secretKey", QVariant::fromValue(key)},
                    {"isForOtherKey", true}},
                   {480, 560});
        question->clearError();
        // The view hid it as it went.
        key->show();
        eventually([&] { return !key->secretKey().isEmpty(); });
        key->copy();
        shots.view("SignOutView", "sign-out-question-copied",
                   {{"model", QVariant::fromValue(question)},
                    {"secretKey", QVariant::fromValue(key)}},
                   {480, 560},
                   [](QQuickWindow& window) { focus(window.contentItem(), "Copy"); });
        shots.window("signing-out", properties, [&](QQuickWindow&) { model->signOut(); });
        QVariantMap hanging = properties;
        hanging["closeAnywayAfter"] = 1;
        shots.window("signing-out-closed", hanging, [](QQuickWindow& window) { window.close(); });
        isHeld = false;
        eventually([&] { return model->phase() == Phase::Welcome; });
        shots.window("signed-out", properties);

        // The next account goes too while the clipboard still holds the first one's key.
        left = {};
        left.groupsNotLeft = 1;
        service->setSignOutResult(left);
        model->signOutWasRead();
        model->createAccount();
        eventually([&] { return model->phase() == Phase::Ready; });
        model->signOut();
        eventually([&] { return model->phase() == Phase::Welcome; });
        shots.window("signed-out-earlier-key", properties);
    }
    {
        auto service = std::make_shared<FakeChatService>();
        service->setAccounts({sam()});
        service->setChats(chats());
        service->setUnreadSignOut(SignOutResult::interrupted());
        auto model = session(service, Phase::Ready);
        shots.window("sign-out-unfinished", {{"session", QVariant::fromValue(model.get())}});
    }
    return shots.failures() == 0 ? 0 : 1;
}
