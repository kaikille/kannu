#include "kannu/win/call_choices_model.h"

#include <fstream>
#include <sstream>
#include <system_error>
#include <tuple>

namespace kannu::win {

namespace {

// What a key's line in the file begins with, in the order of Use.
constexpr std::array keyLines{"key", "mute-key", "deafen-key"};

// The lines of what is on at first and was turned off.
constexpr std::pair<const char*, bool CallChoices::State::*> offLines[]{
    {"no-chimes", &CallChoices::State::hasChimes},
    {"no-key-down-sound", &CallChoices::State::hasKeyDownSound},
    {"no-key-up-sound", &CallChoices::State::hasKeyUpSound},
    {"finds-no-speech", &CallChoices::State::findsSpeech},
    {"no-noise-suppression", &CallChoices::State::suppressesNoise},
};

// What the menu shows, all of which changed tells of.
auto inTheMenu(const CallChoices::State& state) {
    return std::tuple(state.isPushToTalk, state.hasChimes, state.findsSpeech, state.quietest,
                      state.releaseDelay, state.hasKeyDownSound, state.hasKeyUpSound,
                      state.suppressesNoise);
}

}  // namespace

CallChoicesModel::CallChoicesModel(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> keys,
                                   std::filesystem::path file,
                                   std::chrono::milliseconds keepDelay,
                                   MicrophoneTest::MakeEngine makeTestEngine)
    : ViewModel(dispatcher),
      file_(std::move(file)),
      keepDelay_(keepDelay),
      kept_(read(file_)),
      choices_(std::make_shared<CallChoices>(kept_.choices)),
      state_(choices_->state()),
      hasMuteKeys_(kept_.hasMuteKeys),
      keys_(dispatcher, std::move(keys)),
      microphone_(makeTestEngine ? std::make_shared<MicrophoneModel>(
                                       dispatcher, std::move(makeTestEngine), choices_)
                                 : nullptr) {
    // The one held to talk last, since a key the file has twice stays with the last.
    for (std::size_t i = TalkKeys::uses.size(); i-- > 0;)
        keys_.setKey(TalkKeys::uses[i], kept_.keys[i]);
    keys_.changed.connect([this] { keyChanged(); });
    keys_.heldChanged.connect([this](Use use) { turned(use); });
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
        for (const auto& [offLine, isOn] : offLines)
            if (choice == offLine) kept.choices.*isOn = false;
        if (choice == "push-to-talk") {
            kept.choices.isPushToTalk = true;
        } else if (choice == "quietest") {
            if (words >> number) kept.choices.quietest = number;
        } else if (choice == "release-delay") {
            if (words >> number) kept.choices.releaseDelay = std::chrono::milliseconds(number);
        } else if (choice == "muted") {
            kept.choices.isMuted = true;
        } else if (choice == "deafened") {
            kept.choices.isDeafened = true;
        } else if (choice == "mute-keys") {
            kept.hasMuteKeys = true;
        } else if (words >> of >> number) {
            if (choice == "volume") kept.choices.volumes[of] = number;
            const TalkKey key{of == "mouse" ? TalkKey::Device::mouse : TalkKey::Device::keyboard,
                              static_cast<std::uint16_t>(number)};
            for (std::size_t i = 0; i < keyLines.size(); ++i)
                if (choice == keyLines[i] && key.canBePicked()) kept.keys[i] = key;
        }
    }
    if (!kept.keys.front()) kept.choices.isPushToTalk = false;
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
    // Not state_, which hears of a mute only later.
    Kept now{choices_->state(), hasMuteKeys_, {}};
    now.choices.isKeyHeld = now.choices.isTesting = false;
    for (std::size_t i = 0; i < now.keys.size(); ++i) now.keys[i] = key(TalkKeys::uses[i]);
    if (now == kept_) return;
    kept_ = std::move(now);
    if (file_.empty()) return;
    std::ofstream stream(file_, std::ios::binary | std::ios::trunc);
    if (kept_.choices.isPushToTalk) stream << "push-to-talk\n";
    for (const auto& [line, isOn] : offLines)
        if (!(kept_.choices.*isOn)) stream << line << '\n';
    if (const CallChoices::State first; kept_.choices.quietest != first.quietest)
        stream << "quietest " << kept_.choices.quietest << '\n';
    if (const CallChoices::State first; kept_.choices.releaseDelay != first.releaseDelay)
        stream << "release-delay " << kept_.choices.releaseDelay.count() << '\n';
    if (kept_.choices.isMuted) stream << "muted\n";
    if (kept_.choices.isDeafened) stream << "deafened\n";
    if (kept_.hasMuteKeys) stream << "mute-keys\n";
    for (std::size_t i = 0; i < kept_.keys.size(); ++i)
        if (const auto& key = kept_.keys[i])
            stream << keyLines[i]
                   << (key->device == TalkKey::Device::mouse ? " mouse " : " keyboard ")
                   << key->code << '\n';
    for (const auto& [accountId, percent] : kept_.choices.volumes)
        stream << "volume " << accountId << ' ' << percent << '\n';
}

void CallChoicesModel::setVolume(const std::string& accountId, int percent) {
    choose([&](CallChoices& choices) { choices.setVolume(accountId, percent); });
}

void CallChoicesModel::setChimes(bool areOn) {
    choose([&](CallChoices& choices) { choices.setChimes(areOn); });
}

void CallChoicesModel::setReleaseDelay(std::chrono::milliseconds delay) {
    choose([&](CallChoices& choices) { choices.setReleaseDelay(delay); });
}

void CallChoicesModel::setKeyDownSound(bool isOn) {
    choose([&](CallChoices& choices) { choices.setKeyDownSound(isOn); });
}

void CallChoicesModel::setKeyUpSound(bool isOn) {
    choose([&](CallChoices& choices) { choices.setKeyUpSound(isOn); });
}

void CallChoicesModel::setFindsSpeech(bool finds) {
    choose([&](CallChoices& choices) { choices.setFindsSpeech(finds); });
}

void CallChoicesModel::setQuietest(int quietest) {
    choose([&](CallChoices& choices) { choices.setQuietest(quietest); });
}

void CallChoicesModel::setSuppressesNoise(bool suppresses) {
    choose([&](CallChoices& choices) { choices.setSuppressesNoise(suppresses); });
}

void CallChoicesModel::setPushToTalk(bool isOn) {
    if (isOn == isPushToTalk()) return;
    choose([&](CallChoices& choices) { choices.setPushToTalk(isOn); });
    if (!isOn || key()) return;
    pickKey();
    // Outside a room with the menu closed there is nothing to pick with.
    if (pickingKey() != Use::talk) setPushToTalk(false);
}

void CallChoicesModel::setMuteKeys(bool areOn) {
    if (std::exchange(hasMuteKeys_, areOn) == areOn) return;
    install();
    changed();
}

bool CallChoicesModel::switchesBy(const TalkKey& key) const {
    return isInCall_ && hasMuteKeys_ && (key == keys_.key(Use::mute) || key == keys_.key(Use::deafen));
}

void CallChoicesModel::setRoom(std::function<MicrophoneLevel()> microphone) {
    const bool isInCall = bool(microphone);
    if (microphone_) microphone_->setRoom(std::move(microphone));
    if (std::exchange(isInCall_, isInCall) != isInCall) install();
}

std::shared_ptr<void> CallChoicesModel::show() {
    if (auto shown = shown_.lock()) return shown;
    const std::shared_ptr<void> shown(new char, [this, post = poster()](char* mark) {
        delete mark;
        post([this] {
            // Another menu may have opened since.
            if (isShown()) return;
            keys_.stopPicking();
            if (microphone_) microphone_->setShown(false);
            install();
        });
    });
    shown_ = shown;
    if (microphone_) microphone_->setShown(true);
    install();
    return shown;
}

void CallChoicesModel::forget() {
    choices_->forget();
    hasMuteKeys_ = false;
    install();
    for (const auto use : TalkKeys::uses) keys_.setKey(use, std::nullopt);
    kept_ = {};
    std::error_code error;
    std::filesystem::remove(file_, error);
}

void CallChoicesModel::install() {
    const auto before = std::exchange(state_, choices_->state());
    using Wanted = TalkKeys::Wanted;
    const auto wanted = isInCall_ ? Wanted::inRoom : isShown() ? Wanted::toPick : Wanted::no;
    keys_.setWanted(Use::talk, state_.isPushToTalk ? wanted : Wanted::no);
    for (const auto use : {Use::mute, Use::deafen})
        keys_.setWanted(use, hasMuteKeys_ ? wanted : Wanted::no);
    keepSoon();
    if (inTheMenu(state_) != inTheMenu(before)) changed();
}

void CallChoicesModel::keyChanged() {
    if (isPushToTalk() && pickingKey() != Use::talk && !key()) return setPushToTalk(false);
    keepSoon();
    changed();
}

void CallChoicesModel::turned(Use use) {
    const bool isHeld = keys_.isHeld(use);
    if (use == Use::talk) return isHeld ? choices_->press() : choices_->release();
    if (!isHeld) return;
    use == Use::mute ? choices_->switchMute() : choices_->switchDeafen();
}

}  // namespace kannu::win
