#include "kannu/win/talk_keys.h"

#include <algorithm>

namespace kannu::win {

namespace {

constexpr std::uint16_t escape = 0x01;
constexpr std::uint16_t enter = 0x1C;
constexpr std::uint16_t keypadEnter = 0xE01C;
// Pause alone has this prefix.
constexpr std::uint16_t pausePrefix = 0xE1;

}  // namespace

bool TalkKey::canBePicked() const {
    if (device == Device::mouse) return code >= 3 && code <= 5;
    return code != 0 && code != escape && code != enter && code != keypadEnter &&
           code >> 8 != pausePrefix;
}

TalkKeys::TalkKeys(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> source,
                   std::chrono::milliseconds lookInterval)
    : ViewModel(dispatcher),
      source_(std::move(source)),
      lookInterval_(lookInterval),
      turnedConnection_(source_->turned.connect(
          [this](const TalkKeySource::Turn& turn) { turned(turn); })),
      lostConnection_(source_->lost.connect([this] { letGo(); })) {}

TalkKeys::~TalkKeys() {
    source_->turned.disconnect(turnedConnection_);
    source_->lost.disconnect(lostConnection_);
    source_->listen(TalkKeySource::Listening::no);
}

void TalkKeys::setKey(Use use, std::optional<TalkKey> key) {
    if (key == of(use).key) return;
    give(use, key);
    listen();
    changed();
}

void TalkKeys::give(Use use, std::optional<TalkKey> key) {
    for (const auto each : uses) {
        if (each != use && (!key || of(each).key != key)) continue;
        of(each).key.reset();
        setHeld(each, false);
    }
    of(use).key = key;
}

void TalkKeys::setWanted(Use use, Wanted wanted) {
    if (std::exchange(of(use).wanted, wanted) == wanted) return;
    if (wanted != Wanted::inRoom) setHeld(use, false);
    if (wanted == Wanted::no && picking_ == use) stopPicking();
    listen();
}

void TalkKeys::pick(Use use) {
    if (of(use).wanted == Wanted::no || picking_ == use) return;
    picking_ = use;
    pressed_.reset();
    letGo();
    listen();
    changed();
}

void TalkKeys::stopPicking() {
    if (!std::exchange(picking_, std::nullopt)) return;
    pressed_.reset();
    listen();
    changed();
}

void TalkKeys::turned(const TalkKeySource::Turn& turn) {
    if (picking_) return pickBy(turn);
    for (const auto use : uses) {
        if (of(use).wanted != Wanted::inRoom || turn.key != of(use).key) continue;
        of(use).heldId = turn.id;
        return setHeld(use, turn.isDown);
    }
}

// The last key pressed counts once it comes up. AltGr presses a Ctrl of its own before it, and
// the key that began the picking comes up in the middle of it.
void TalkKeys::pickBy(const TalkKeySource::Turn& turn) {
    const auto& key = turn.key;
    // Not as it goes down, so that the view can keep the whole press to itself.
    if (key == TalkKey{TalkKey::Device::keyboard, escape} && !turn.isDown) return stopPicking();
    if (!key.canBePicked()) return;
    const auto& talk = of(Use::talk);
    if (picking_ != Use::talk && talk.wanted != Wanted::no && talk.key == key) return;
    if (turn.isDown) {
        pressed_ = key;
    } else if (key == pressed_) {
        give(*std::exchange(picking_, std::nullopt), key);
        pressed_.reset();
        listen();
        changed();
    }
}

void TalkKeys::setHeld(Use use, bool isHeld) {
    auto& slot = of(use);
    if (std::exchange(slot.isHeld, isHeld) == isHeld) return;
    ++slot.press;
    if (isHeld) look(use);
    heldChanged(use);
}

void TalkKeys::letGo() {
    for (const auto use : uses) setHeld(use, false);
}

void TalkKeys::look(Use use) {
    after(lookInterval_, [this, use, press = of(use).press] {
        if (press != of(use).press) return;
        if (source_->isDown(of(use).heldId))
            look(use);
        else
            setHeld(use, false);
    });
}

void TalkKeys::listen() {
    using Listening = TalkKeySource::Listening;
    const auto hears = [this](TalkKey::Device device) {
        return std::ranges::any_of(slots_, [&](const Slot& slot) {
            return slot.wanted == Wanted::inRoom && slot.key && slot.key->device == device;
        });
    };
    auto listening = Listening::no;
    if (picking_)
        listening = Listening::toPick;
    else if (hears(TalkKey::Device::keyboard))
        listening = hears(TalkKey::Device::mouse) ? Listening::toBoth : Listening::toKeyboard;
    else if (hears(TalkKey::Device::mouse))
        listening = Listening::toMouse;
    if (std::exchange(listening_, listening) != listening) source_->listen(listening);
}

}  // namespace kannu::win
