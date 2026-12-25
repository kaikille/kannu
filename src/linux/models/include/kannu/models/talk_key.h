#pragma once

#include <QObject>
#include <QString>

namespace kannu::models {

// The push-to-talk key, whichever window the keyboard is in.
class TalkKey : public QObject {
    Q_OBJECT

public:
    enum class Access {
        // Nobody listens for it.
        off,
        // The desktop is asked for it, and may be asking the person.
        asking,
        ready,
        // The person picked none.
        none,
        // The desktop has none to give.
        unavailable,
    };

    using QObject::QObject;

    Access access() const { return access_; }
    // What the desktop calls the key, such as F8. Empty unless it is ready.
    const QString& name() const { return name_; }
    // Whether choose() has settings to open.
    bool canChoose() const { return canChoose_; }

    // Asks for the key and tells of it until stop().
    virtual void listen() = 0;
    virtual void stop() = 0;
    // Opens the desktop's own settings for the key.
    virtual void choose() = 0;

signals:
    void changed();
    void pressed();
    // The key is up, or can no longer be seen.
    void released();

protected:
    void set(Access access, const QString& name = {}, bool canChoose = false) {
        if (access == access_ && name == name_ && canChoose == canChoose_) return;
        access_ = access;
        name_ = name;
        canChoose_ = canChoose;
        emit changed();
    }

private:
    Access access_ = Access::off;
    QString name_;
    bool canChoose_ = false;
};

}  // namespace kannu::models
