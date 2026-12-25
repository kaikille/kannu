#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

#include "kannu/win/view_model.h"

namespace kannu::win {

// A key of the keyboard or a button of the mouse, by its place and not by what it types.
struct TalkKey {
    enum class Device { keyboard, mouse };

    Device device = Device::keyboard;
    // The scan code, with its prefix 0xE0 or 0xE1 in the high byte, or the button's number: 3 for
    // the middle one, 4 and 5 for those at the side.
    std::uint16_t code = 0;

    // Whether it can be picked: not Escape, which ends the picking, Enter, which starts it, a key
    // that Windows tells no release of, or a mouse button that everything else is clicked with.
    bool canBePicked() const;

    bool operator==(const TalkKey&) const = default;
};

// Tells of keys that go down and up, all on the app's thread. Windows' raw input in the app.
class TalkKeySource {
public:
    enum class Listening {
        no,
        // One of the two, also while another program is in front.
        toKeyboard,
        toMouse,
        // Both, only while Kannu is in front.
        toPick,
    };

    struct Turn {
        TalkKey key;
        // Went down, or repeats while it is.
        bool isDown = false;
        // What isDown finds the key by: Windows' virtual key, which hangs on the keyboard layout of
        // the program in front.
        int id = 0;
    };

    virtual ~TalkKeySource() = default;

    // Replaces what was listened to.
    virtual void listen(Listening listening) = 0;
    // Whether Windows still has the key down. False too where it may not tell, as behind the
    // locked screen.
    virtual bool isDown(int id) const = 0;

    Signal<Turn> turned;
    // A release may go by unseen from here, as when the screen is locked.
    Signal<> lost;
};

// The key that is held to talk. It listens only while it is wanted, acts on the chosen key alone,
// and keeps nothing of the others.
class TalkKeys final : public ViewModel {
public:
    // While the key is held, the source is asked every lookInterval whether it still is.
    TalkKeys(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> source,
             std::chrono::milliseconds lookInterval = std::chrono::milliseconds(200));
    ~TalkKeys() override;

    const std::optional<TalkKey>& key() const { return key_; }
    void setKey(std::optional<TalkKey> key);
    // While this device is in a room with push to talk on.
    void setWanted(bool isWanted);
    bool isHeld() const { return isHeld_; }

    // Takes the next key that is pressed and released as the key, while this is wanted.
    void pick();
    void stopPicking();
    bool isPicking() const { return isPicking_; }

    // Apart from changed, since it comes all through a call.
    Signal<> heldChanged;

private:
    void turned(const TalkKeySource::Turn& turn);
    void picking(const TalkKeySource::Turn& turn);
    void setHeld(bool isHeld);
    void listen();
    void look();

    const std::shared_ptr<TalkKeySource> source_;
    const std::chrono::milliseconds lookInterval_;
    std::optional<TalkKey> key_;
    bool isWanted_ = false;
    bool isHeld_ = false;
    int heldId_ = 0;
    bool isPicking_ = false;
    // The last one pressed while picking.
    std::optional<TalkKey> pressed_;
    TalkKeySource::Listening listening_ = TalkKeySource::Listening::no;
    // Counts the presses, so that the looks of an earlier one stop.
    int press_ = 0;
    const Signal<TalkKeySource::Turn>::Connection turnedConnection_;
    const Signal<>::Connection lostConnection_;
};

}  // namespace kannu::win
