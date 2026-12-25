#include "kannu/win/talk_keys.h"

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
      lostConnection_(source_->lost.connect([this] { setHeld(false); })) {}

TalkKeys::~TalkKeys() {
    source_->turned.disconnect(turnedConnection_);
    source_->lost.disconnect(lostConnection_);
    source_->listen(TalkKeySource::Listening::no);
}

void TalkKeys::setKey(std::optional<TalkKey> key) {
    if (key == key_) return;
    key_ = key;
    setHeld(false);
    listen();
    changed();
}

void TalkKeys::setWanted(bool isWanted) {
    if (std::exchange(isWanted_, isWanted) == isWanted) return;
    if (!isWanted) {
        setHeld(false);
        stopPicking();
    }
    listen();
}

void TalkKeys::pick() {
    if (!isWanted_ || std::exchange(isPicking_, true)) return;
    pressed_.reset();
    setHeld(false);
    listen();
    changed();
}

void TalkKeys::stopPicking() {
    if (!std::exchange(isPicking_, false)) return;
    pressed_.reset();
    listen();
    changed();
}

void TalkKeys::turned(const TalkKeySource::Turn& turn) {
    if (isPicking_) return picking(turn);
    if (!isWanted_ || turn.key != key_) return;
    heldId_ = turn.id;
    setHeld(turn.isDown);
}

// The last key pressed counts once it comes up. AltGr presses a Ctrl of its own before it, and
// the key that began the picking comes up in the middle of it.
void TalkKeys::picking(const TalkKeySource::Turn& turn) {
    const auto& key = turn.key;
    // Not as it goes down, so that the view can keep the whole press to itself.
    if (key == TalkKey{TalkKey::Device::keyboard, escape} && !turn.isDown) return stopPicking();
    if (!key.canBePicked()) return;
    if (turn.isDown) {
        pressed_ = key;
    } else if (key == pressed_) {
        isPicking_ = false;
        pressed_.reset();
        key_ = key;
        listen();
        changed();
    }
}

void TalkKeys::setHeld(bool isHeld) {
    if (std::exchange(isHeld_, isHeld) == isHeld) return;
    ++press_;
    if (isHeld) look();
    heldChanged();
}

void TalkKeys::look() {
    after(lookInterval_, [this, press = press_] {
        if (press != press_) return;
        if (source_->isDown(heldId_))
            look();
        else
            setHeld(false);
    });
}

void TalkKeys::listen() {
    using Listening = TalkKeySource::Listening;
    auto listening = Listening::no;
    if (isWanted_ && isPicking_)
        listening = Listening::toPick;
    else if (isWanted_ && key_)
        listening = key_->device == TalkKey::Device::mouse ? Listening::toMouse
                                                           : Listening::toKeyboard;
    if (std::exchange(listening_, listening) != listening) source_->listen(listening);
}

}  // namespace kannu::win
