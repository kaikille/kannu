#include "kannu/win/call_choices_model.h"

#include <fstream>
#include <sstream>
#include <system_error>

namespace kannu::win {

CallChoicesModel::CallChoicesModel(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> keys,
                                   std::filesystem::path file,
                                   std::chrono::milliseconds keepDelay)
    : ViewModel(dispatcher),
      file_(std::move(file)),
      keepDelay_(keepDelay),
      kept_(read(file_)),
      choices_(std::make_shared<CallChoices>(kept_.choices)),
      state_(choices_->state()),
      keys_(dispatcher, std::move(keys)) {
    keys_.setKey(kept_.key);
    keys_.changed.connect([this] { keyChanged(); });
    keys_.heldChanged.connect([this] { keys_.isHeld() ? choices_->press() : choices_->release(); });
    changes_ = choices_->changes([this, post = poster()](const CallChoices::State&) {
        post([this] { install(); });
    });
}

CallChoicesModel::~CallChoicesModel() {
    changes_.reset();
    choices_->release();
    keep();
}

// A line for each choice that is not as at first. One that was cut short counts as none.
CallChoicesModel::Kept CallChoicesModel::read(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    Kept kept;
    for (std::string line; std::getline(stream, line) && !stream.eof();) {
        std::istringstream words(line);
        std::string choice;
        std::string of;
        int number = 0;
        words >> choice;
        if (choice == "push-to-talk") {
            kept.choices.isPushToTalk = true;
        } else if (choice == "no-chimes") {
            kept.choices.hasChimes = false;
        } else if (words >> of >> number) {
            if (choice == "volume") kept.choices.volumes[of] = number;
            const TalkKey key{of == "mouse" ? TalkKey::Device::mouse : TalkKey::Device::keyboard,
                              static_cast<std::uint16_t>(number)};
            if (choice == "key" && key.canBePicked()) kept.key = key;
        }
    }
    if (!kept.key) kept.choices.isPushToTalk = false;
    return kept;
}

void CallChoicesModel::keepSoon() {
    if (std::exchange(isKeptSoon_, true)) return;
    after(keepDelay_, [this] {
        isKeptSoon_ = false;
        keep();
    });
}

void CallChoicesModel::keep() {
    Kept now{state_, keys_.key()};
    now.choices.isKeyHeld = false;
    if (now == kept_) return;
    kept_ = std::move(now);
    if (file_.empty()) return;
    std::ofstream stream(file_, std::ios::binary | std::ios::trunc);
    if (kept_.choices.isPushToTalk) stream << "push-to-talk\n";
    if (!kept_.choices.hasChimes) stream << "no-chimes\n";
    if (const auto& key = kept_.key)
        stream << "key " << (key->device == TalkKey::Device::mouse ? "mouse " : "keyboard ")
               << key->code << '\n';
    for (const auto& [accountId, percent] : kept_.choices.volumes)
        stream << "volume " << accountId << ' ' << percent << '\n';
}

void CallChoicesModel::setVolume(const std::string& accountId, int percent) {
    choices_->setVolume(accountId, percent);
    install();
}

void CallChoicesModel::setChimes(bool areOn) {
    choices_->setChimes(areOn);
    install();
}

void CallChoicesModel::setPushToTalk(bool isOn) {
    if (isOn == isPushToTalk()) return;
    choices_->setPushToTalk(isOn);
    install();
    if (!isOn || key()) return;
    keys_.pick();
    // Outside a room there is nothing to pick with.
    if (!isPickingKey()) setPushToTalk(false);
}

void CallChoicesModel::setInCall(bool isInCall) {
    if (std::exchange(isInCall_, isInCall) != isInCall) install();
}

void CallChoicesModel::forget() {
    choices_->forget();
    install();
    keys_.setKey(std::nullopt);
    kept_ = {};
    std::error_code error;
    std::filesystem::remove(file_, error);
}

void CallChoicesModel::install() {
    const auto before = std::exchange(state_, choices_->state());
    keys_.setWanted(isInCall_ && state_.isPushToTalk);
    keepSoon();
    if (state_.isPushToTalk != before.isPushToTalk || state_.hasChimes != before.hasChimes)
        changed();
}

void CallChoicesModel::keyChanged() {
    if (isPushToTalk() && !isPickingKey() && !key()) return setPushToTalk(false);
    keepSoon();
    changed();
}

}  // namespace kannu::win
