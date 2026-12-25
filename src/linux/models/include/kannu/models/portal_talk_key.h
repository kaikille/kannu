#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QTimer>
#include <QVariantMap>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include "kannu/models/talk_key.h"

namespace kannu::models {

// The key through the desktop portal's GlobalShortcuts. The desktop's own dialog asks the person
// for it the first time and remembers the answer.
class PortalTalkKey final : public TalkKey {
    Q_OBJECT

public:
    // What that dialog calls the key, alone and while Shift or Ctrl is held. A desktop may compare
    // a key with its modifiers, as KDE does, and a game has a use for both.
    struct Descriptions {
        QString alone;
        QString withShift;
        QString withCtrl;
    };

    // A key that is held for longestHold counts as let go. Not every way to lose sight of a key is
    // told, such as a program that takes all of the desktop's shortcuts. A key that worked and is
    // lost is asked for again after lossPause, since the portal and the desktop's part of it may
    // end one after the other. Without busAddress it is the session's bus.
    explicit PortalTalkKey(Descriptions descriptions,
                           std::chrono::milliseconds longestHold = std::chrono::minutes(5),
                           std::chrono::milliseconds lossPause = std::chrono::seconds(1),
                           QString busAddress = {}, QObject* parent = nullptr);
    ~PortalTalkKey() override;

    void listen() override;
    void stop() override;
    void choose() override;

private slots:
    void sessionCreated(uint response, const QVariantMap& results);
    void shortcutsBound(uint response, const QVariantMap& results);
    void shortcutsChanged(const QDBusMessage& message);
    void keyDown();
    void keyUp();
    void screenLockChanged(bool isLocked);
    void lost();

private:
    void open();
    void close();
    void fail();
    void createSession();
    void install(const QVariant& shortcuts);
    void call(const QString& interface, const QString& method, const QVariantList& arguments,
              std::function<void(const QDBusMessage&)> then);
    // For a method that answers later, to the slot.
    void request(const QString& method, QVariantList arguments, QVariantMap options,
                 const char* slot);

    const Descriptions descriptions_;
    const QString busAddress_;
    bool isListening_ = false;
    // Whether the person may be looking at the desktop's dialog.
    bool isBinding_ = false;
    std::optional<QDBusConnection> bus_;
    // Owns the calls under way and the watch on the portal, for as long as bus_ is there.
    std::unique_ptr<QObject> calls_;
    QString session_;
    uint version_ = 0;
    int requests_ = 0;
    QTimer longestHold_;
    QTimer lossPause_;
};

}  // namespace kannu::models
