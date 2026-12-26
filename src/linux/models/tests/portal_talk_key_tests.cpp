#include <gtest/gtest.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <functional>
#include <map>

#include "eventually.h"
#include "kannu/models/portal_talk_key.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using Access = TalkKey::Access;
using Use = TalkKey::Use;

const QString portalName = "org.freedesktop.portal.Desktop";
const QString portalPath = "/org/freedesktop/portal/desktop";
const QString shortcutsInterface = "org.freedesktop.portal.GlobalShortcuts";

// The shortcuts by their ids, each with its options. Written with the key alone last: the portal
// promises no order.
using Shortcuts = std::map<QString, QVariantMap, std::greater<>>;

Shortcuts read(const QVariant& value) {
    Shortcuts shortcuts;
    const auto list = value.value<QDBusArgument>();
    list.beginArray();
    while (!list.atEnd()) {
        QString id;
        QVariantMap options;
        list.beginStructure();
        list >> id >> options;
        list.endStructure();
        shortcuts[id] = options;
    }
    list.endArray();
    return shortcuts;
}

QVariant written(const Shortcuts& shortcuts) {
    QDBusArgument list;
    list.beginArray(QMetaType::fromName("kannu::models::Shortcut"));
    for (const auto& [id, options] : shortcuts) {
        list.beginStructure();
        list << id << options;
        list.endStructure();
    }
    list.endArray();
    return QVariant::fromValue(list);
}

// A desktop portal with global shortcuts that asks nobody anything.
class FakePortal final : public QDBusVirtualObject {
public:
    explicit FakePortal(const QString& address)
        : name_(QString("fake-portal-%1").arg(++made)),
          bus_(QDBusConnection::connectToBus(address, name_)) {
        start();
    }
    ~FakePortal() override { QDBusConnection::disconnectFromBus(name_); }

    QString introspect(const QString&) const override { return {}; }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override {
        const auto arguments = message.arguments();
        calls << message.member();
        client = message.service();
        if (message.member() == "Register") {
            registered = arguments.value(0).toString();
            return bus.send(isInstalled ? message.createReply()
                                        : message.createErrorReply("org.freedesktop.DBus.Error."
                                                                   "InvalidArgs",
                                                                   "App info not found"));
        }
        if (message.member() == "Get")
            return bus.send(version ? message.createReply(
                                          QVariant::fromValue(QDBusVariant(QVariant(version))))
                                    : message.createErrorReply(QDBusError::UnknownInterface,
                                                               "No such interface"));
        if (message.member() == "ConfigureShortcuts") return bus.send(message.createReply());
        const auto options = qdbus_cast<QVariantMap>(arguments.last());
        request_ = portalPath + "/request/" + client.mid(1).replace('.', '_') + "/" +
                   options.value("handle_token").toString();
        if (message.member() == "CreateSession" && !givesSessions)
            return bus.send(message.createErrorReply("org.freedesktop.portal.Error.NotAllowed",
                                                     "An app id is required"));
        bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath(request_))));
        if (message.member() == "CreateSession") {
            respond(0, {{"session_handle", session}});
        } else {
            asked = read(arguments.value(1));
            if (!asksThePerson) answer();
        }
        return true;
    }

    // What the person says in the desktop's dialog: yes to the suggested keys, or something else.
    void answer(uint response = 0, bool withKeys = true) {
        Shortcuts given;
        for (const auto& [id, options] : asked) {
            QString trigger = withKeys ? options.value("preferred_trigger").toString() : "";
            given[id] = {{"trigger_description", trigger.replace("SHIFT", "Shift")}};
        }
        respond(response, response ? QVariantMap()
                                   : QVariantMap{{"shortcuts", written(given)}});
    }

    void tell(const QString& signal, const QString& id) {
        send(portalPath, shortcutsInterface, signal,
             {QVariant::fromValue(QDBusObjectPath(session)), id, qulonglong(1), QVariantMap()});
    }
    void change(const Shortcuts& shortcuts) {
        send(portalPath, shortcutsInterface, "ShortcutsChanged",
             {QVariant::fromValue(QDBusObjectPath(session)), written(shortcuts)});
    }
    void closeSession() { send(session, "org.freedesktop.portal.Session", "Closed", {}); }
    void lockScreen(const QString& interface, bool isLocked = true) {
        auto signal = QDBusMessage::createSignal("/ScreenSaver", interface, "ActiveChanged");
        signal << isLocked;
        bus_.send(signal);
    }
    // The part that belongs to the desktop, and then the portal itself.
    void endDesktopsPart() { bus_.unregisterService(desktopsPart); }
    void end() { bus_.unregisterService(portalName); }
    void start() {
        bus_.registerVirtualObject(portalPath, this, QDBusConnection::SubPath);
        bus_.registerService(desktopsPart);
        bus_.registerService(portalName);
    }

    // Whether the app still has its connection, and with it its session.
    bool hasClient() { return bus_.interface()->isServiceRegistered(client); }

    const QString session = portalPath + "/session/1_1/kannu";
    bool isInstalled = true;
    bool givesSessions = true;
    bool asksThePerson = false;
    uint version = 2;
    QStringList calls;
    QString registered;
    QString client;
    Shortcuts asked;

private:
    void respond(uint response, const QVariantMap& results) {
        send(request_, "org.freedesktop.portal.Request", "Response", {response, results});
    }
    void send(const QString& path, const QString& interface, const QString& name,
              const QVariantList& arguments) {
        auto signal = QDBusMessage::createTargetedSignal(client, path, interface, name);
        signal.setArguments(arguments);
        bus_.send(signal);
    }

    inline static int made = 0;
    const QString desktopsPart = "org.freedesktop.impl.portal.desktop.fake";
    const QString name_;
    QDBusConnection bus_;
    QString request_;
};

// Over a bus of the test's own, which starts no program: the desktop's own portal would show its
// dialog.
class PortalTalkKeyTest : public ::testing::Test {
protected:
    void SetUp() override {
        const QString program = QStandardPaths::findExecutable("dbus-daemon");
        if (program.isEmpty()) GTEST_SKIP() << "no dbus-daemon";
        QFile configuration(folder.filePath("bus.conf"));
        ASSERT_TRUE(configuration.open(QFile::WriteOnly));
        configuration.write("<busconfig><listen>tcp:host=127.0.0.1,port=0</listen>"
                            "<auth>ANONYMOUS</auth><allow_anonymous/><policy context='default'>"
                            "<allow send_destination='*' eavesdrop='true'/>"
                            "<allow eavesdrop='true'/><allow own='*'/></policy></busconfig>");
        configuration.close();
        daemon.start(program, {"--config-file=" + configuration.fileName(), "--nofork",
                               "--print-address=1"});
        ASSERT_TRUE(daemon.waitForReadyRead(10000)) << daemon.readAllStandardError().toStdString();
        // With the family it names, no address is found on a computer without a network.
        address = QString::fromUtf8(daemon.readLine()).trimmed().remove("family=ipv4,");
        portal = std::make_unique<FakePortal>(address);
        make();
    }
    void TearDown() override {
        key.reset();
        portal.reset();
        daemon.kill();
        daemon.waitForFinished();
    }

    void make(std::chrono::milliseconds longestHold = 1h) {
        key = std::make_unique<PortalTalkKey>(
            PortalTalkKey::Descriptions{"Talk", "Talk with Shift", "Talk with Ctrl", "Mute",
                                        "Deafen"},
            longestHold, 100ms, address);
        QObject::connect(key.get(), &TalkKey::pressed, [this] { ++presses; });
        QObject::connect(key.get(), &TalkKey::released, [this] { ++releases; });
        QObject::connect(key.get(), &TalkKey::mutePressed, [this] { ++mutes; });
        QObject::connect(key.get(), &TalkKey::deafenPressed, [this] { ++deafens; });
    }
    bool becomes(Access access, Use use = Use::talk) {
        return eventually([&] { return key->access(use) == access; });
    }
    void give(const Shortcuts& keys) {
        portal->change(keys);
        ASSERT_TRUE(becomes(Access::ready, Use::mute));
        ASSERT_TRUE(becomes(Access::ready, Use::deafen));
    }
    void hold() {
        const int before = presses;
        portal->tell("Activated", "push-to-talk");
        ASSERT_TRUE(eventually([&] { return presses == before + 1; }));
        releases = 0;
    }
    static void settle() {
        for (int i = 0; i < 10; ++i) {
            QThread::msleep(5);
            QCoreApplication::processEvents();
        }
    }

    static constexpr TalkKey::Wanted talk{.talk = true};
    static constexpr TalkKey::Wanted switches{.switches = true};
    const Shortcuts bothKeys{{"mute", {{"trigger_description", "F9"}}},
                             {"deafen", {{"trigger_description", "F10"}}}};

    QTemporaryDir folder;
    QProcess daemon;
    QString address;
    std::unique_ptr<FakePortal> portal;
    std::unique_ptr<PortalTalkKey> key;
    int presses = 0;
    int releases = 0;
    int mutes = 0;
    int deafens = 0;
};

TEST_F(PortalTalkKeyTest, theKeyIsAskedForAloneAndWithShiftAndCtrl) {
    key->listen(talk);
    EXPECT_EQ(key->access(), Access::asking);
    ASSERT_TRUE(becomes(Access::ready));
    EXPECT_EQ(key->name(), "F8");
    EXPECT_TRUE(key->canChoose());
    EXPECT_EQ(portal->registered, "app.kannu");
    EXPECT_EQ(portal->calls,
              (QStringList{"Register", "Get", "CreateSession", "BindShortcuts"}));
    ASSERT_EQ(portal->asked.size(), 3u);
    const auto has = [&](const char* id, const char* description, const char* trigger) {
        const auto options = portal->asked[id];
        return options.value("description") == description &&
               options.value("preferred_trigger") == trigger;
    };
    EXPECT_TRUE(has("push-to-talk", "Talk", "F8"));
    EXPECT_TRUE(has("push-to-talk-shift", "Talk with Shift", "SHIFT+F8"));
    EXPECT_TRUE(has("push-to-talk-ctrl", "Talk with Ctrl", "CTRL+F8"));
}

TEST_F(PortalTalkKeyTest, everyOneOfTheThreeIsTheKey) {
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    for (const char* id : {"push-to-talk", "push-to-talk-shift", "push-to-talk-ctrl"}) {
        presses = releases = 0;
        portal->tell("Activated", id);
        ASSERT_TRUE(eventually([&] { return presses == 1; })) << id;
        EXPECT_EQ(releases, 0);
        // KDE may name another one that has the same key.
        portal->tell("Deactivated", "push-to-talk");
        ASSERT_TRUE(eventually([&] { return releases == 1; })) << id;
    }
}

TEST_F(PortalTalkKeyTest, aLockedScreenLetsTheKeyGo) {
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    for (const char* interface : {"org.freedesktop.ScreenSaver", "org.gnome.ScreenSaver"}) {
        hold();
        portal->lockScreen(interface, false);
        settle();
        EXPECT_EQ(releases, 0) << interface;
        portal->lockScreen(interface);
        EXPECT_TRUE(eventually([&] { return releases == 1; })) << interface;
    }
}

TEST_F(PortalTalkKeyTest, aKeyWhoseEndIsNeverToldIsLetGo) {
    make(50ms);
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    hold();
    EXPECT_TRUE(eventually([&] { return releases == 1; }));
    // One that ended starts no second end.
    hold();
    portal->tell("Deactivated", "push-to-talk");
    ASSERT_TRUE(eventually([&] { return releases == 1; }));
    QThread::msleep(60);
    settle();
    EXPECT_EQ(releases, 1);
}

TEST_F(PortalTalkKeyTest, aLostKeyIsLetGoAndAskedForAgain) {
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    const std::vector<std::function<void()>> losses{
        [this] { portal->closeSession(); },
        [this] { portal->endDesktopsPart(); },
        // Both at a restart of the portal.
        [this] {
            portal->end();
            settle();
            portal->endDesktopsPart();
            portal->start();
        }};
    for (const auto& lose : losses) {
        hold();
        portal->calls.clear();
        lose();
        ASSERT_TRUE(eventually([&] { return portal->calls.contains("BindShortcuts"); }));
        EXPECT_GE(releases, 1);
        ASSERT_TRUE(becomes(Access::ready));
        hold();
        portal->tell("Deactivated", "push-to-talk");
        ASSERT_TRUE(eventually([&] { return releases == 1; }));
    }
    // Not after a stop.
    portal->calls.clear();
    portal->closeSession();
    ASSERT_TRUE(becomes(Access::asking));
    key->stop();
    QThread::msleep(110);
    settle();
    EXPECT_TRUE(portal->calls.empty());

    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    portal->end();
    EXPECT_TRUE(becomes(Access::unavailable));
}

TEST_F(PortalTalkKeyTest, aPortalThatKeepsEndingIsNotAskedForEver) {
    portal->asksThePerson = true;
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    portal->closeSession();
    EXPECT_TRUE(becomes(Access::unavailable));
    settle();
    EXPECT_EQ(portal->calls.count("BindShortcuts"), 1);
    // Until the next call.
    portal->asksThePerson = false;
    key->stop();
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::ready));
}

TEST_F(PortalTalkKeyTest, aPersonWhoPickedNoKeyCanDoSoLater) {
    portal->asksThePerson = true;
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    EXPECT_EQ(key->access(), Access::asking);
    portal->answer(1);
    ASSERT_TRUE(becomes(Access::none));
    portal->tell("Activated", "push-to-talk");
    settle();
    EXPECT_EQ(presses, 0);

    ASSERT_TRUE(key->canChoose());
    key->choose();
    ASSERT_TRUE(eventually([&] { return portal->calls.last() == "ConfigureShortcuts"; }));
    portal->change({{"push-to-talk", {{"trigger_description", ""}}},
                    {"push-to-talk-ctrl", {{"trigger_description", "Ctrl+M"}}}});
    ASSERT_TRUE(becomes(Access::ready));
    EXPECT_EQ(key->name(), "Ctrl+M");
    portal->change({{"push-to-talk", {{"trigger_description", "M"}}},
                    {"push-to-talk-ctrl", {{"trigger_description", "Ctrl+M"}}}});
    ASSERT_TRUE(eventually([&] { return key->name() == "M"; }));
    portal->change({{"push-to-talk", {{"trigger_description", ""}}}});
    EXPECT_TRUE(becomes(Access::none));
}

// KDE remembers a refusal, asks no more and gives the shortcuts without their keys.
TEST_F(PortalTalkKeyTest, shortcutsWithoutKeysAreNoKey) {
    portal->asksThePerson = true;
    portal->version = 1;
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    portal->answer(0, false);
    ASSERT_TRUE(becomes(Access::none));
    EXPECT_FALSE(key->canChoose());
    key->choose();
    settle();
    EXPECT_FALSE(portal->calls.contains("ConfigureShortcuts"));
}

TEST_F(PortalTalkKeyTest, aDesktopWithoutSuchKeysSaysSo) {
    portal->version = 0;
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::unavailable));
    key->stop();
    EXPECT_EQ(key->access(), Access::off);

    portal->version = 2;
    portal->givesSessions = false;
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::unavailable));
    key->stop();

    portal->givesSessions = portal->asksThePerson = true;
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    portal->answer(2);
    EXPECT_TRUE(becomes(Access::unavailable));
    key->stop();

    portal->end();
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::unavailable));
}

TEST_F(PortalTalkKeyTest, withoutABusThereIsNoKey) {
    address = "unix:path=" + folder.filePath("none");
    make();
    key->listen(talk);
    EXPECT_EQ(key->access(), Access::unavailable);
}

// The desktop may know it all the same by how it started it.
TEST_F(PortalTalkKeyTest, anAppThatIsNotInstalledIsStillAsked) {
    portal->isInstalled = false;
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::ready));
}

TEST_F(PortalTalkKeyTest, stoppingGivesTheKeyBack) {
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    ASSERT_TRUE(portal->hasClient());
    key->stop();
    EXPECT_EQ(key->access(), Access::off);
    EXPECT_TRUE(eventually([&] { return !portal->hasClient(); }));
    key->listen(talk);
    EXPECT_TRUE(becomes(Access::ready));
}

// A dialog that is taken away counts as refused on KDE, for good.
TEST_F(PortalTalkKeyTest, theDialogStaysUntilItIsAnswered) {
    portal->asksThePerson = true;
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    key->stop();
    EXPECT_EQ(key->access(), Access::off);
    settle();
    EXPECT_TRUE(portal->hasClient());
    portal->answer();
    EXPECT_TRUE(eventually([&] { return !portal->hasClient(); }));
    EXPECT_EQ(key->access(), Access::off);

    portal->asked.clear();
    key->listen(talk);
    ASSERT_TRUE(eventually([&] { return !portal->asked.empty(); }));
    key->stop();
    key->listen(talk);
    EXPECT_EQ(key->access(), Access::asking);
    portal->answer();
    EXPECT_TRUE(becomes(Access::ready));
    EXPECT_EQ(portal->calls.count("BindShortcuts"), 2);
}

// The person picks both, from no key at all.
TEST_F(PortalTalkKeyTest, theKeysForMuteAndDeafenAreAskedForWithoutASuggestion) {
    key->listen(switches);
    ASSERT_TRUE(becomes(Access::none, Use::mute));
    EXPECT_EQ(key->access(Use::deafen), Access::none);
    EXPECT_EQ(key->access(Use::talk), Access::off);
    EXPECT_TRUE(key->canChoose());
    ASSERT_EQ(portal->asked.size(), 2u);
    EXPECT_EQ(portal->asked["mute"], (QVariantMap{{"description", "Mute"}}));
    EXPECT_EQ(portal->asked["deafen"], (QVariantMap{{"description", "Deafen"}}));
    portal->tell("Activated", "mute");
    settle();
    EXPECT_EQ(mutes, 0);

    portal->change({{"mute", {{"trigger_description", "F9"}}}});
    ASSERT_TRUE(becomes(Access::ready, Use::mute));
    EXPECT_EQ(key->name(Use::mute), "F9");
    EXPECT_EQ(key->access(Use::deafen), Access::none);
    portal->tell("Activated", "deafen");
    portal->tell("Activated", "mute");
    EXPECT_TRUE(eventually([&] { return mutes == 1; }));
    EXPECT_EQ(deafens, 0);
}

TEST_F(PortalTalkKeyTest, aHeldMuteKeyCountsOnce) {
    key->listen(switches);
    ASSERT_TRUE(becomes(Access::none, Use::mute));
    ASSERT_NO_FATAL_FAILURE(give(bothKeys));
    // A desktop may repeat a held key.
    for (int i = 0; i < 3; ++i) portal->tell("Activated", "mute");
    portal->tell("Activated", "deafen");
    ASSERT_TRUE(eventually([&] { return deafens == 1; }));
    EXPECT_EQ(mutes, 1);
    portal->tell("Deactivated", "mute");
    portal->tell("Activated", "mute");
    EXPECT_TRUE(eventually([&] { return mutes == 2; }));
    // One whose end was never told counts again after a while.
    QThread::msleep(1100);
    portal->tell("Activated", "mute");
    EXPECT_TRUE(eventually([&] { return mutes == 3; }));
    EXPECT_EQ(presses, 0);
    EXPECT_EQ(releases, 0);
}

TEST_F(PortalTalkKeyTest, theMuteKeyLeavesAHeldTalkKeyAlone) {
    key->listen({true, true});
    ASSERT_TRUE(becomes(Access::ready));
    EXPECT_EQ(portal->asked.size(), 5u);
    Shortcuts all = bothKeys;
    all["push-to-talk"] = {{"trigger_description", "F8"}};
    ASSERT_NO_FATAL_FAILURE(give(all));
    ASSERT_NO_FATAL_FAILURE(hold());
    portal->tell("Activated", "mute");
    portal->tell("Deactivated", "mute");
    ASSERT_TRUE(eventually([&] { return mutes == 1; }));
    settle();
    EXPECT_EQ(releases, 0);
    portal->tell("Deactivated", "push-to-talk");
    EXPECT_TRUE(eventually([&] { return releases == 1; }));
}

TEST_F(PortalTalkKeyTest, moreKeysAreAskedForOnceNoQuestionIsOpen) {
    key->listen(talk);
    ASSERT_TRUE(becomes(Access::ready));
    ASSERT_NO_FATAL_FAILURE(hold());
    portal->asksThePerson = true;
    key->listen({true, true});
    EXPECT_EQ(releases, 1);
    EXPECT_EQ(key->access(), Access::asking);
    ASSERT_TRUE(eventually([&] { return portal->asked.size() == 5; }));

    // The dialog stays, and what is wanted now is asked for after it.
    const auto asks = portal->calls.count("BindShortcuts");
    key->listen(switches);
    settle();
    EXPECT_EQ(portal->calls.count("BindShortcuts"), asks);
    portal->answer();
    ASSERT_TRUE(eventually([&] { return portal->asked.size() == 2; }));
    EXPECT_EQ(portal->calls.count("BindShortcuts"), asks + 1);
    EXPECT_EQ(key->access(Use::mute), Access::asking);
    EXPECT_EQ(key->access(Use::talk), Access::off);
    portal->answer();
    EXPECT_TRUE(becomes(Access::none, Use::mute));
}

}  // namespace
}  // namespace kannu::models
