#pragma once

#include <array>
#include <chrono>
#include <cstddef>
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
        // One of the two or both, also while another program is in front.
        toKeyboard,
        toMouse,
        toBoth,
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

// The key that is held to talk, and those that mute and deafen. It listens only while one of them is
// wanted, acts on the chosen keys alone, and keeps nothing of the others.
class TalkKeys final : public ViewModel {
public:
    enum class Use { talk, mute, deafen };
    static constexpr std::array uses{Use::talk, Use::mute, Use::deafen};

    // While a key is held, the source is asked every lookInterval whether it still is.
    TalkKeys(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> source,
             std::chrono::milliseconds lookInterval = std::chrono::milliseconds(200));
    ~TalkKeys() override;

    const std::optional<TalkKey>& key(Use use) const { return of(use).key; }
    // One key has one use: it leaves the one it had.
    void setKey(Use use, std::optional<TalkKey> key);
    enum class Wanted {
        no,
        // It can be picked, and does nothing yet.
        toPick,
        // This device is in a room that the key does something in.
        inRoom,
    };
    void setWanted(Use use, Wanted wanted);
    bool isHeld(Use use) const { return of(use).isHeld; }

    // Takes the next key that is pressed and released for that use, while it is wanted. The key
    // that is held to talk is not taken from there while it is wanted: without it nothing would
    // keep the microphone closed.
    void pick(Use use);
    void stopPicking();
    const std::optional<Use>& picking() const { return picking_; }

    // A key went down or came up, once each however long it is held. Apart from changed, since it
    // comes all through a call.
    Signal<Use> heldChanged;

private:
    struct Slot {
        std::optional<TalkKey> key;
        Wanted wanted = Wanted::no;
        bool isHeld = false;
        // What the source finds the held key by.
        int heldId = 0;
        // Counts the presses, so that the looks of an earlier one stop.
        int press = 0;
    };

    Slot& of(Use use) { return slots_[static_cast<std::size_t>(use)]; }
    const Slot& of(Use use) const { return slots_[static_cast<std::size_t>(use)]; }
    void turned(const TalkKeySource::Turn& turn);
    void pickBy(const TalkKeySource::Turn& turn);
    void give(Use use, std::optional<TalkKey> key);
    void setHeld(Use use, bool isHeld);
    void letGo();
    void listen();
    void look(Use use);

    const std::shared_ptr<TalkKeySource> source_;
    const std::chrono::milliseconds lookInterval_;
    std::array<Slot, uses.size()> slots_;
    std::optional<Use> picking_;
    // The last one pressed while picking.
    std::optional<TalkKey> pressed_;
    TalkKeySource::Listening listening_ = TalkKeySource::Listening::no;
    const Signal<TalkKeySource::Turn>::Connection turnedConnection_;
    const Signal<>::Connection lostConnection_;
};

}  // namespace kannu::win
