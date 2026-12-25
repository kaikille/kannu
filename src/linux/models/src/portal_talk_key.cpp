#include "kannu/models/portal_talk_key.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

#include <utility>

namespace kannu::models {

namespace {

const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString shortcutsInterface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
// The part of the portal that belongs to the desktop, which the portal does not say has ended.
const QString desktopsParts = QStringLiteral("org.freedesktop.impl.portal.desktop*");

struct Shortcut {
    QString id;
    QVariantMap options;
};

QDBusArgument& operator<<(QDBusArgument& argument, const Shortcut& shortcut) {
    argument.beginStructure();
    argument << shortcut.id << shortcut.options;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Shortcut& shortcut) {
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.options;
    argument.endStructure();
    return argument;
}

Shortcut asked(const char* id, const QString& description, const char* trigger) {
    return {QString::fromLatin1(id),
            {{QStringLiteral("description"), description},
             {QStringLiteral("preferred_trigger"), QString::fromLatin1(trigger)}}};
}

}  // namespace

}  // namespace kannu::models

Q_DECLARE_METATYPE(kannu::models::Shortcut)

namespace kannu::models {

PortalTalkKey::PortalTalkKey(Descriptions descriptions, std::chrono::milliseconds longestHold,
                             std::chrono::milliseconds lossPause, QString busAddress,
                             QObject* parent)
    : TalkKey(parent),
      descriptions_(std::move(descriptions)),
      busAddress_(std::move(busAddress)) {
    qDBusRegisterMetaType<Shortcut>();
    qDBusRegisterMetaType<QList<Shortcut>>();
    longestHold_.setSingleShot(true);
    longestHold_.setInterval(longestHold);
    connect(&longestHold_, &QTimer::timeout, this, &TalkKey::released);
    lossPause_.setSingleShot(true);
    lossPause_.setInterval(lossPause);
    connect(&lossPause_, &QTimer::timeout, this, &PortalTalkKey::open);
}

PortalTalkKey::~PortalTalkKey() { close(); }

void PortalTalkKey::listen() {
    if (isListening_) return;
    isListening_ = true;
    // The answer to an earlier question is still to come.
    if (isBinding_)
        set(Access::asking);
    else
        open();
}

void PortalTalkKey::stop() {
    if (!isListening_) return;
    isListening_ = false;
    // A dialog that is taken away counts as refused for good on KDE, so it stays until it is
    // answered.
    if (!isBinding_) close();
    set(Access::off);
}

void PortalTalkKey::open() {
    close();
    static int connections = 0;
    const QString name = QStringLiteral("kannu-talk-key-%1").arg(++connections);
    bus_ = busAddress_.isEmpty() ? QDBusConnection::connectToBus(QDBusConnection::SessionBus, name)
                                 : QDBusConnection::connectToBus(busAddress_, name);
    calls_ = std::make_unique<QObject>();
    if (!bus_->isConnected()) return fail();

    set(Access::asking);
    bus_->connect(portal, portalPath, shortcutsInterface, "Activated", this, SLOT(keyDown()));
    bus_->connect(portal, portalPath, shortcutsInterface, "Deactivated", this, SLOT(keyUp()));
    bus_->connect(portal, portalPath, shortcutsInterface, "ShortcutsChanged", this,
                  SLOT(shortcutsChanged(QDBusMessage)));
    for (const char* screenSaver : {"org.freedesktop.ScreenSaver", "org.gnome.ScreenSaver"})
        bus_->connect({}, {}, screenSaver, "ActiveChanged", this, SLOT(screenLockChanged(bool)));
    auto* watcher = new QDBusServiceWatcher(
        portal, *bus_, QDBusServiceWatcher::WatchForUnregistration, calls_.get());
    watcher->addWatchedService(desktopsParts);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &PortalTalkKey::lost);

    // The portal gives keys to an app it can name only. It refuses the name of an app that is not
    // installed, and may know the app all the same by how the desktop started it.
    call("org.freedesktop.host.portal.Registry", "Register",
         {QStringLiteral("app.kannu"), QVariantMap()}, [this](const QDBusMessage&) {
             call("org.freedesktop.DBus.Properties", "Get",
                  {shortcutsInterface, QStringLiteral("version")}, [this](const QDBusMessage& reply) {
                      if (reply.type() != QDBusMessage::ReplyMessage) return fail();
                      version_ =
                          reply.arguments().value(0).value<QDBusVariant>().variant().toUInt();
                      createSession();
                  });
         });
}

void PortalTalkKey::close() {
    longestHold_.stop();
    lossPause_.stop();
    isBinding_ = false;
    session_.clear();
    calls_.reset();
    if (!bus_) return;
    const QString name = bus_->name();
    bus_.reset();
    QDBusConnection::disconnectFromBus(name);
}

void PortalTalkKey::fail() {
    close();
    if (isListening_) set(Access::unavailable);
}

void PortalTalkKey::createSession() {
    request("CreateSession", {}, {{QStringLiteral("session_handle_token"), QStringLiteral("kannu")}},
            SLOT(sessionCreated(uint, QVariantMap)));
}

void PortalTalkKey::sessionCreated(uint response, const QVariantMap& results) {
    session_ = results.value(QStringLiteral("session_handle")).toString();
    if (response != 0 || session_.isEmpty()) return fail();
    bus_->connect(portal, session_, "org.freedesktop.portal.Session", "Closed", this, SLOT(lost()));
    isBinding_ = true;
    const QList<Shortcut> shortcuts{
        asked("push-to-talk", descriptions_.alone, "F8"),
        asked("push-to-talk-shift", descriptions_.withShift, "SHIFT+F8"),
        asked("push-to-talk-ctrl", descriptions_.withCtrl, "CTRL+F8")};
    request("BindShortcuts",
            {QVariant::fromValue(QDBusObjectPath(session_)), QVariant::fromValue(shortcuts),
             QString()},
            {}, SLOT(shortcutsBound(uint, QVariantMap)));
}

void PortalTalkKey::shortcutsBound(uint response, const QVariantMap& results) {
    isBinding_ = false;
    if (!isListening_) return close();
    // 1 is the person's no.
    if (response > 1) return fail();
    install(results.value(QStringLiteral("shortcuts")));
}

void PortalTalkKey::shortcutsChanged(const QDBusMessage& message) {
    if (access() == Access::ready || access() == Access::none)
        install(message.arguments().value(1));
}

void PortalTalkKey::install(const QVariant& shortcuts) {
    QString name;
    // That of the key alone, or of whichever of the three has one.
    for (const auto& shortcut : qdbus_cast<QList<Shortcut>>(shortcuts)) {
        const QString trigger =
            shortcut.options.value(QStringLiteral("trigger_description")).toString();
        if (!trigger.isEmpty() && (name.isEmpty() || shortcut.id == "push-to-talk")) name = trigger;
    }
    set(name.isEmpty() ? Access::none : Access::ready, name, version_ >= 2);
}

void PortalTalkKey::choose() {
    if (!canChoose()) return;
    call(shortcutsInterface, "ConfigureShortcuts",
         {QVariant::fromValue(QDBusObjectPath(session_)), QString(), QVariantMap()},
         [](const QDBusMessage&) {});
}

void PortalTalkKey::keyDown() {
    if (access() != Access::ready) return;
    longestHold_.start();
    emit pressed();
}

// Of several shortcuts with one key, KDE may tell of another one's end than of the one that began.
void PortalTalkKey::keyUp() {
    longestHold_.stop();
    emit released();
}

void PortalTalkKey::screenLockChanged(bool isLocked) {
    if (isLocked) keyUp();
}

void PortalTalkKey::lost() {
    keyUp();
    if (access() != Access::ready && access() != Access::none) return fail();
    close();
    set(Access::asking);
    lossPause_.start();
}

void PortalTalkKey::call(const QString& interface, const QString& method,
                         const QVariantList& arguments,
                         std::function<void(const QDBusMessage&)> then) {
    auto message = QDBusMessage::createMethodCall(portal, portalPath, interface, method);
    message.setArguments(arguments);
    auto* watcher = new QDBusPendingCallWatcher(bus_->asyncCall(message), calls_.get());
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, then = std::move(then)] {
                watcher->deleteLater();
                then(watcher->reply());
            });
}

void PortalTalkKey::request(const QString& method, QVariantList arguments, QVariantMap options,
                            const char* slot) {
    const QString token = QStringLiteral("kannu%1").arg(++requests_);
    options.insert(QStringLiteral("handle_token"), token);
    arguments.append(options);
    // The portal's rule for where the answer comes from, so that none is missed.
    QString sender = bus_->baseService().mid(1);
    sender.replace('.', '_');
    bus_->connect(portal, portalPath + "/request/" + sender + "/" + token,
                  "org.freedesktop.portal.Request", "Response", this, slot);
    call(shortcutsInterface, method, arguments, [this](const QDBusMessage& reply) {
        if (reply.type() != QDBusMessage::ReplyMessage) fail();
    });
}

}  // namespace kannu::models
