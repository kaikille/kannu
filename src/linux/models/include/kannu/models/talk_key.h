#pragma once

#include <QObject>
#include <QString>

#include <array>
#include <cstddef>
#include <utility>

namespace kannu::models {

// The push-to-talk key and the keys that mute and deafen, whichever window the keyboard is in.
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
    enum class Use { talk, mute, deafen };
    // The push-to-talk key, and the two that mute and deafen, which come together.
    struct Wanted {
        bool talk = false;
        bool switches = false;

        bool isAny() const { return talk || switches; }
        bool operator==(const Wanted&) const = default;
    };
    // What the desktop calls each key, such as F8, in the order of Use. Empty for one it has not.
    using Names = std::array<QString, 3>;

    using QObject::QObject;

    Access access(Use use = Use::talk) const {
        if (!(use == Use::talk ? state_.wanted.talk : state_.wanted.switches)) return Access::off;
        if (state_.access == Access::ready && name(use).isEmpty()) return Access::none;
        return state_.access;
    }
    const QString& name(Use use = Use::talk) const { return state_.names[std::size_t(use)]; }
    // Whether choose() has settings to open.
    bool canChoose() const { return state_.canChoose; }

    // Asks for the keys and tells of them until stop().
    virtual void listen(Wanted wanted) = 0;
    virtual void stop() = 0;
    // Opens the desktop's own settings for the keys.
    virtual void choose() = 0;

signals:
    void changed();
    void pressed();
    // The push-to-talk key is up, or can no longer be seen.
    void released();
    // Once for each time the key goes down, however long it is held.
    void mutePressed();
    void deafenPressed();

protected:
    struct State {
        Wanted wanted;
        // Of the desktop's answer to all that is wanted: never none, and ready without a name for
        // a key that the person did not pick.
        Access access = Access::off;
        Names names;
        bool canChoose = false;

        bool operator==(const State&) const = default;
    };

    const State& state() const { return state_; }
    void set(State state) {
        if (state == state_) return;
        state_ = std::move(state);
        emit changed();
    }

private:
    State state_;
};

}  // namespace kannu::models
